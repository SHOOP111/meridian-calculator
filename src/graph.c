#include "engine.h"

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The two renderers consume the same clipped, adaptively sampled segments.
   Coordinates in a segment are measured from the top left of the data area. */
enum {
    MAX_CURVES = 6,
    MAX_TICKS = 16,
    MAX_PROBES = 32768,
    TERM_COLS = 62,
    TERM_ROWS = 18,
    SVG_LEFT = 112,
    SVG_TOP = 126,
    SVG_WIDTH = 1032,
    SVG_HEIGHT = 548
};

typedef enum { CARTESIAN, PARAMETRIC, POLAR } GraphMode;

typedef struct {
    double x, y;
    int valid;
} Point;

typedef struct {
    double x0, y0, x1, y1;
} Segment;

typedef struct {
    const char *formula[2];
    const MdNode *node[2];
    int constant[2], cached[2];
    double value[2];
    Point *samples;
    Segment *segments;
    size_t used, capacity;
    int probes, gaps, trimmed;
    size_t first_pos;
    char first_error[MD_ERR_MAX];
} Curve;

typedef struct {
    double fraction;
    char label[16];
} Tick;

typedef struct {
    double lo, hi, offset;
    int count;
    Tick ticks[MAX_TICKS];
} Axis;

typedef struct {
    MdCtx *ctx;
    GraphMode mode;
    const char *file;
    const MdFn *direction;
    double begin, end, *grid;
    double width, height;
    int fixed_y, intervals;
    Axis x, y;
    Curve curve[MAX_CURVES];
    size_t count;
} Graph;

static const char *graph_title(const Graph *g)
{
    if (g->mode == PARAMETRIC) return "Parametric curve";
    if (g->mode == POLAR) return "Polar curve";
    return "Cartesian graph";
}

static int mode_prefix(char **text, const char *mode)
{
    size_t n = strlen(mode);
    if (strncmp(*text, mode, n) || !isspace((unsigned char)(*text)[n])) return 0;
    *text = md_trim(*text + n);
    return 1;
}

static MdNode *parse_field(MdCtx *ctx, const char *args, const char *field)
{
    size_t saved = ctx->source_offset;
    ctx->source_offset += (size_t)(field - args);
    MdNode *node = md_parse(ctx, field);
    ctx->source_offset = saved;
    return node;
}

static int bound(MdCtx *ctx, const char *args, const char *field, double *out)
{
    MdMark mark = md_mark(ctx);
    MdNode *node = parse_field(ctx, args, field);
    MdValue v;
    size_t pos = ctx->pos;
    if (node) ctx->pos = node->pos;
    ++ctx->sampling;
    int ok = node && md_eval(ctx, node, &v) && md_real(ctx, &v, out);
    --ctx->sampling;
    ctx->pos = pos;
    md_rewind(ctx, mark);
    return ok;
}

static int valid_span(double lo, double hi)
{
    return lo < hi && isfinite(hi - lo);
}

static int parse_graph(Graph *g, const char *command, char *args)
{
    MdCtx *ctx = g->ctx;
    char *parts[6], **fields = parts, *formulas[MAX_CURVES];
    size_t n, count;
    int svg = !strcmp(command, "svg");
    if (!md_split(ctx, args, ';', parts, svg ? 6 : 5, &n)) return 0;
    if (svg) {
        if (n < 2)
            return md_fail(ctx, "Give an output filename followed by a semicolon and a graph formula.");
        g->file = fields[0];
        ++fields;
        --n;
        if (!strcmp(g->file, "\"\""))
            return md_fail(ctx, "Give a filename for the SVG graph.");
        if (mode_prefix(&fields[0], "param")) g->mode = PARAMETRIC;
        else if (mode_prefix(&fields[0], "polar")) g->mode = POLAR;
        else mode_prefix(&fields[0], "plot");
    } else if (!strcmp(command, "param")) {
        g->mode = PARAMETRIC;
    } else if (!strcmp(command, "polar")) {
        g->mode = POLAR;
    } else if (strcmp(command, "plot")) {
        return md_fail(ctx, "Unknown graph command.");
    }
    if (n != 1 && n != 3 && !(g->mode == CARTESIAN && n == 5))
        return md_fail(ctx, g->mode == CARTESIAN
                       ? "Supply both x bounds, followed optionally by both y bounds."
                       : "Supply both t bounds or omit both.");
    if (!md_split_from(ctx, args, fields[0], ',', formulas, MAX_CURVES, &count)) return 0;
    if (g->mode == PARAMETRIC && count != 2)
        return md_fail(ctx, "A parametric graph needs x(t) and y(t) separated by a comma.");
    if (g->mode == POLAR && count != 1)
        return md_fail(ctx, "A polar graph needs a single radius formula in t.");
    g->count = g->mode == CARTESIAN ? count : 1;
    for (size_t i = 0; i < count; ++i) {
        Curve *curve = &g->curve[g->mode == PARAMETRIC ? 0 : i];
        size_t part = g->mode == PARAMETRIC ? i : 0;
        curve->formula[part] = formulas[i];
        curve->node[part] = parse_field(ctx, args, formulas[i]);
        if (!curve->node[part]) return 0;
        curve->constant[part] = !md_references(curve->node[part], g->mode == CARTESIAN ? "x" : "t");
    }
    static const double turns[] = {2.0 * MD_PI, 360.0, 400.0, 1.0};
    g->begin = g->mode == CARTESIAN ? -10.0 : 0.0;
    g->end = g->mode == CARTESIAN ? 10.0 : turns[ctx->state.angle];
    if (g->mode == POLAR) {
        const MdGroup *group;
        g->direction = md_builtin("cis", &group);
        if (!g->direction || group->list != md_scalar_fns)
            return md_hard_fail(ctx, "Polar graphs require the cis function.");
    }
    if (n >= 3 && (!bound(ctx, args, fields[1], &g->begin) ||
                   !bound(ctx, args, fields[2], &g->end))) return 0;
    if (!valid_span(g->begin, g->end))
        return md_fail(ctx, "Use increasing %c bounds with a finite span.",
                       g->mode == CARTESIAN ? 'x' : 't');
    if (n == 5) {
        g->fixed_y = 1;
        if (!bound(ctx, args, fields[3], &g->y.lo) ||
            !bound(ctx, args, fields[4], &g->y.hi)) return 0;
        if (!valid_span(g->y.lo, g->y.hi))
            return md_fail(ctx, "Use increasing y bounds with a finite span.");
    }
    g->width = g->file ? SVG_WIDTH : 2 * TERM_COLS - 1;
    g->height = g->file ? SVG_HEIGHT : 4 * TERM_ROWS - 1;
    g->intervals = g->file ? 512 : 192;
    return 1;
}

static double parameter(const Graph *g, int i)
{
    if (i == 0) return g->begin;
    if (i == g->intervals) return g->end;
    /* Stagger the interior samples to reduce aliasing when a period is an
       exact multiple of the grid spacing. Keep the center and symmetry. */
    int mirror = g->intervals - i;
    int j = i < mirror ? i : mirror;
    double shift = 0.4 * (fmod(j * 0.61803398874989485, 1.0) - 0.5);
    double position = i + (i < mirror ? shift : i > mirror ? -shift : 0.0);
    return fma(position / g->intervals, g->end - g->begin, g->begin);
}

/* Sample constant coordinates once, under the same restrictions as all
   other samples. Preserve the first error in case no real point exists. */
static int sample_coordinate(const Graph *g, Curve *curve, int part, double u, double *value)
{
    if (curve->cached[part]) {
        if (curve->cached[part] < 0) return 0;
        *value = curve->value[part];
        return 1;
    }
    MdCtx *ctx = g->ctx;
    const char *var = g->mode == CARTESIAN ? "x" : "t";
    const MdNode *node = curve->node[part];
    size_t saved = ctx->pos;
    ctx->pos = node->pos;
    int ok = md_eval_at(ctx, node, var, u, NULL, 0, value);
    ctx->pos = saved;
    if (!ok) {
        if (ctx->fatal) return 0;
        if (!curve->gaps) {
            memcpy(curve->first_error, ctx->error, sizeof(curve->first_error));
            curve->first_pos = ctx->column ? ctx->column - 1 : node->pos;
        }
        curve->gaps = 1;
        if (curve->constant[part]) curve->cached[part] = -1;
        ctx->error[0] = 0;
        ctx->column = 0;
        return 0;
    }
    if (curve->constant[part]) {
        curve->cached[part] = 1;
        curve->value[part] = *value;
    }
    return 1;
}

static int evaluate_point(const Graph *g, Curve *curve, double u, Point *point)
{
    if (++curve->probes > MAX_PROBES)
        return md_fail(g->ctx, "This curve needs too many samples. Narrow the plotted range.");
    if (!md_work(g->ctx, 8)) return 0;
    double first, second = 0.0;
    if (!sample_coordinate(g, curve, 0, u, &first) ||
        (g->mode == PARAMETRIC && !sample_coordinate(g, curve, 1, u, &second))) {
        *point = (Point){0};
        return !g->ctx->fatal;
    }
    if (g->mode == CARTESIAN) {
        *point = (Point){u, first, 1};
    } else if (g->mode == PARAMETRIC) {
        *point = (Point){first, second, 1};
    } else {
        /* Use the same phase reduction and exact quadrants as sin and cos. */
        MdValue angle = md_scalar(u), direction;
        if (!md_scalar_apply(g->ctx, g->direction, &angle, 1, &direction)) return 0;
        *point = (Point){first * creal(direction.z), first * cimag(direction.z), 1};
    }
    return 1;
}

static int compare_double(const void *a, const void *b)
{
    double left = *(const double *)a, right = *(const double *)b;
    return (left > right) - (left < right);
}

static double coordinate(Point p, int horizontal)
{
    return horizontal ? p.x : p.y;
}

/* A missing sample, opposite tails in adjacent samples or an extreme
   endpoint can indicate a pole. Apply a percentile-based tail limit in
   those cases. Each curve contributes its own range to the shared window. */
static void extend_axis(const Graph *g, Curve *curve, int horizontal, Axis *axis,
                        double *sorted, size_t index)
{
    size_t n = 0;
    for (int i = 0; i <= g->intervals; ++i) {
        Point p = curve->samples[i];
        if (p.valid) sorted[n++] = coordinate(p, horizontal);
    }
    qsort(sorted, n, sizeof(*sorted), compare_double);
    double lo = sorted[0], hi = sorted[n-1];
    long double lower = sorted[n/20], upper = sorted[n-1-n/20];
    long double span = upper - lower;
    if (n >= 40 && span > 0.0L) {
        long double low_gate = lower - 2.5L * span, high_gate = upper + 2.5L * span;
        int low_tail = 0, high_tail = 0;
        for (int i = 0; i < g->intervals; ++i) {
            Point a = curve->samples[i], b = curve->samples[i+1];
            double x = coordinate(a, horizontal), y = coordinate(b, horizontal);
            if (!a.valid || !b.valid) {
                if (a.valid || b.valid) {
                    double v = a.valid ? x : y;
                    low_tail |= v < low_gate;
                    high_tail |= v > high_gate;
                }
            } else {
                low_tail |= (x < low_gate && y > upper) || (y < low_gate && x > upper);
                high_tail |= (x > high_gate && y < lower) || (y > high_gate && x < lower);
                if (!i || i + 1 == g->intervals) {
                    double edge = i ? y : x, neighbor = i ? x : y;
                    if (fabs(edge) > 1e8L * fmax(1.0, fabs(neighbor))) {
                        low_tail |= edge < low_gate;
                        high_tail |= edge > high_gate;
                    }
                }
            }
        }
        if (low_tail) lo = (double)(lower - 0.5L * span);
        if (high_tail) hi = (double)(upper + 0.5L * span);
        if (low_tail || high_tail) curve->trimmed = 1;
    }
    if (!index || lo < axis->lo) axis->lo = lo;
    if (!index || hi > axis->hi) axis->hi = hi;
}

static int set_span(Axis *axis, long double half)
{
    if (!(half > 0.0L) || !isfinite(half) || !isfinite(axis->hi - axis->lo)) return 0;
    half = fminl(half, DBL_MAX / 2);
    long double mid = 0.5L * axis->lo + 0.5L * axis->hi;
    long double lo = mid - half, hi = mid + half;
    /* Shift any margin that would overflow to the other side. Preserve
       finite extrema if a half-span rounds inward near a spacing change. */
    if (lo < -DBL_MAX) { lo = -DBL_MAX; hi = lo + 2 * half; }
    if (hi > DBL_MAX) { hi = DBL_MAX; lo = hi - 2 * half; }
    double left = fmin(axis->lo, (double)lo);
    double right = fmax(axis->hi, (double)hi);
    if (!valid_span(left, right)) return valid_span(axis->lo, axis->hi);
    axis->lo = left;
    axis->hi = right;
    return 1;
}

static int fit_window(Graph *g)
{
    if (g->mode == CARTESIAN) {
        g->x.lo = g->begin;
        g->x.hi = g->end;
        if (g->fixed_y) return 1;
        long double half = 0.565L * ((long double)g->y.hi - g->y.lo);
        if (half == 0.0L) half = fmaxl(1.0L, 0.05L * fabs(g->y.lo));
        return set_span(&g->y, half) ||
               md_fail(g->ctx, "Automatic y range is too wide. Supply explicit y bounds.");
    }
    if (g->mode == POLAR) {
        g->x.lo = fmin(0.0, g->x.lo);
        g->x.hi = fmax(0.0, g->x.hi);
        g->y.lo = fmin(0.0, g->y.lo);
        g->y.hi = fmax(0.0, g->y.hi);
    }
    /* Work with complete spans. A per-pixel step can underflow even when
       both window endpoints and the curve itself remain representable. */
    long double aspect = (long double)g->width / g->height;
    long double dx = (long double)g->x.hi - g->x.lo;
    long double dy = (long double)g->y.hi - g->y.lo;
    long double half = 0.565L * fmaxl(dx / aspect, dy);
    if (dx == 0 && dy == 0)
        half = fmaxl(1.0L, 0.05L * fmax(fabs(g->x.lo), fabs(g->y.lo)));
    /* At a large offset the narrower coordinate may otherwise round to
       one point. Expand both spans together to keep circles round. */
    long double spacing = DBL_EPSILON * fmaxl(fabsl(g->x.lo) / aspect, fabsl(g->y.lo));
    half = fmaxl(half, fmaxl(spacing, DBL_TRUE_MIN));
    half = fminl(half, (DBL_MAX / 2) / aspect);
    if (dx > DBL_MAX || dy > DBL_MAX / aspect ||
        !set_span(&g->x, half * aspect) || !set_span(&g->y, half))
        return md_fail(g->ctx, "Cannot resolve this coordinate range. Rescale the formulas.");
    return 1;
}

static int sample_domain(Graph *g)
{
    /* Rounding can map many grid positions to the same double, especially
       for narrow intervals far from zero. Share just the distinct samples. */
    g->grid = md_alloc(g->ctx, ((size_t)g->intervals + 1) * sizeof(*g->grid));
    if (!g->grid) return 0;
    size_t n = 0;
    for (int i = 0; i <= g->intervals; ++i) {
        double u = parameter(g, i);
        if ((!n || u > g->grid[n - 1]) && u <= g->end) g->grid[n++] = u;
    }
    g->intervals = (int)n - 1;
    double *sorted = NULL;
    if (!g->fixed_y) {
        sorted = md_alloc(g->ctx, n * sizeof(*sorted));
        if (!sorted) return 0;
    }
    for (size_t i = 0; i < g->count; ++i) {
        Curve *curve = &g->curve[i];
        curve->samples = md_alloc(g->ctx, n * sizeof(*curve->samples));
        if (!curve->samples) return 0;
        int valid = 0;
        for (int j = 0; j <= g->intervals; ++j) {
            if (!evaluate_point(g, curve, g->grid[j], &curve->samples[j])) return 0;
            valid |= curve->samples[j].valid;
        }
        if (!valid)
            return md_error_at(g->ctx, curve->first_pos,
                               "Curve %zu has no finite real samples in this interval. %s",
                               i + 1, curve->first_error);
        if (!g->fixed_y) {
            if (g->mode != CARTESIAN) extend_axis(g, curve, 1, &g->x, sorted, i);
            extend_axis(g, curve, 0, &g->y, sorted, i);
        }
    }
    return fit_window(g);
}

/* Keep remote points finite until the line is clipped. No off-screen
   coordinate is converted to an integer by either renderer. */
static double project_coord(double value, const Axis *axis, double length, int reverse)
{
    long double d = reverse ? (long double)axis->hi - value : (long double)value - axis->lo;
    long double v = d / ((long double)axis->hi - axis->lo) * length;
    return (double)fminl(1e12L, fmaxl(-1e12L, v));
}

static Point project(const Graph *g, Point p)
{
    if (p.valid) {
        p.x = project_coord(p.x, &g->x, g->width, 0);
        p.y = project_coord(p.y, &g->y, g->height, 1);
    }
    return p;
}

static int outside(const Graph *g, Point p)
{
    return (p.x < 0 ? 1 : p.x > g->width ? 2 : 0) |
           (p.y < 0 ? 4 : p.y > g->height ? 8 : 0);
}

/* Cohen-Sutherland clipping. A shared outside half-plane rejects the
   entire chord, leaving only crossings with a nonzero denominator. */
static int clip(const Graph *g, Point *a, Point *b)
{
    for (int i = 0; i < 8; ++i) {
        int ca = outside(g, *a), cb = outside(g, *b);
        if (!(ca | cb)) return 1;
        if (ca & cb) return 0;
        int side = ca ? ca : cb;
        Point p = ca ? *a : *b, q = ca ? *b : *a;
        if (side & 12) {
            double y = side & 4 ? 0.0 : g->height;
            p.x = fma((y - p.y) / (q.y - p.y), q.x - p.x, p.x);
            p.y = y;
        } else {
            double x = side & 1 ? 0.0 : g->width;
            p.y = fma((x - p.x) / (q.x - p.x), q.y - p.y, p.y);
            p.x = x;
        }
        if (ca) *a = p;
        else *b = p;
    }
    return 0;
}

static int store_segment(const Graph *g, Curve *curve, Point a, Point b)
{
    if (!a.valid || !b.valid || !clip(g, &a, &b)) return 1;
    if (curve->used) {
        /* Merge consecutive straight runs without joining gaps or losing
           a reversal. This also removes duplicate isolated points. */
        Segment *last = &curve->segments[curve->used - 1];
        if (last->x1 == a.x && last->y1 == a.y) {
            double dx = a.x - last->x0, dy = a.y - last->y0;
            double ex = b.x - a.x, ey = b.y - a.y;
            if (dx * ey == dy * ex && dx * ex + dy * ey >= 0) {
                last->x1 = b.x;
                last->y1 = b.y;
                return 1;
            }
        }
    }
    if (curve->used == curve->capacity) {
        size_t cap = curve->capacity ? 2 * curve->capacity : 512;
        if (cap > 2 * MAX_PROBES)
            return md_fail(g->ctx, "Graph detail limit reached. Narrow the plotted range.");
        Segment *more = md_alloc(g->ctx, cap * sizeof(*more));
        if (!more) return 0;
        if (curve->used) memcpy(more, curve->segments, curve->used * sizeof(*more));
        curve->segments = more;
        curve->capacity = cap;
    }
    curve->segments[curve->used++] = (Segment){a.x, a.y, b.x, b.y};
    return 1;
}

static int trace_interval(const Graph *g, Curve *curve, double lo, Point a,
                          double hi, Point b, unsigned depth)
{
    if (depth && !a.valid && !b.valid) return 1;
    double mid = lo + 0.5 * (hi - lo);
    if (mid <= lo || mid >= hi) {
        if (!a.valid) return store_segment(g, curve, b, b);
        if (!b.valid) return store_segment(g, curve, a, a);
        return store_segment(g, curve, a, b);
    }
    Point m;
    if (!evaluate_point(g, curve, mid, &m)) return 0;
    if (!a.valid && !b.valid && !m.valid) return 1;
    m = project(g, m);
    if (a.valid && b.valid && m.valid) {
        if (outside(g, a) & outside(g, m) & outside(g, b)) return 1;
        /* The nearest representable midpoint may be off center. Compare
           against the chord at its actual parameter to avoid false bends. */
        double t = (mid - lo) / (hi - lo);
        double dx = m.x - fma(t, b.x - a.x, a.x);
        double dy = m.y - fma(t, b.y - a.y, a.y);
        double bend = fmax(fabs(dx), fabs(dy));
        if (bend < 0.035) return store_segment(g, curve, a, b);
        if (bend <= (g->file ? 0.35 : 0.5))
            return store_segment(g, curve, a, m) && store_segment(g, curve, m, b);
    }
    if (depth < 11)
        return trace_interval(g, curve, lo, a, mid, m, depth + 1) &&
               trace_interval(g, curve, mid, m, hi, b, depth + 1);

    /* Unresolved curvature at this scale is often a jump or a pole.
       Preserve individual visible samples without drawing a bridge. */
    curve->gaps = 1;
    return store_segment(g, curve, a, a) && store_segment(g, curve, m, m) &&
           store_segment(g, curve, b, b);
}

static int trace_curves(Graph *g)
{
    int visible = 0;
    for (size_t i = 0; i < g->count; ++i) {
        Curve *curve = &g->curve[i];
        Point a = project(g, curve->samples[0]);
        double lo = g->begin;
        for (int j = 1; j <= g->intervals; ++j) {
            double hi = g->grid[j];
            Point b = project(g, curve->samples[j]);
            if (!trace_interval(g, curve, lo, a, hi, b, 0)) return 0;
            lo = hi;
            a = b;
        }
        if (curve->used) visible = 1;
    }
    return visible || md_fail(g->ctx, "No curve is visible. Adjust the plot bounds.");
}

static void short_number(char label[16], double value)
{
    if (value == 0.0) value = 0.0;
    for (int precision = 6; precision >= 3; --precision) {
        int n = snprintf(label, 16, "%.*g", precision, value);
        if (n < 0 || n >= 16) { strcpy(label, "?"); continue; }
        char *exponent = strchr(label, 'e');
        if (exponent) {
            int power = atoi(exponent + 1);
            snprintf(exponent, 16 - (size_t)(exponent - label), "e%d", power);
        }
        if (strlen(label) <= 11) break;
    }
}

/* Shift labels for intervals far from zero so nearby ticks stay distinct.
   The offset is always printed next to the graph when this happens. */
static void make_ticks(Axis *axis, int target)
{
    long double span = (long double)axis->hi - axis->lo;
    if (fabsl(axis->lo) > 500.0L * span) axis->offset = axis->lo;
    long double start = (long double)axis->lo - axis->offset;
    long double desired = span / target;
    long double unit = desired > 0.0L ? powl(10.0L, floorl(log10l(desired))) : 0.0L;
    long double step = span;
    if (unit > 0.0L && isfinite(unit)) {
        long double r = desired / unit;
        long double nice = r <= 1.0L ? 1.0L : r <= 2.0L ? 2.0L :
                           r <= 2.5L ? 2.5L : r <= 5.0L ? 5.0L : 10.0L;
        step = unit * nice;
    }
    step = fmaxl(step, DBL_TRUE_MIN);
    long double first = ceill(start / step - 1e-11L);
    for (int i = 0; i < MAX_TICKS; ++i) {
        long double v = (first + i) * step;
        if (fabsl(v) < DBL_MIN) v = (double)v;
        long double fraction = (v - start) / span;
        if (fraction < -1e-10L) continue;
        if (fraction > 1.0L + 1e-10L) break;
        Tick *tick = &axis->ticks[axis->count];
        tick->fraction = (double)fminl(1.0L, fmaxl(0.0L, fraction));
        if (fabsl(v) < 1e-10L * step) v = 0.0L;
        short_number(tick->label, (double)fminl(DBL_MAX, fmaxl(-DBL_MAX, v)));
        if (!axis->count || strcmp(tick->label, axis->ticks[axis->count - 1].label))
            ++axis->count;
    }
}

static int origin(const Axis *axis, int limit, int reverse)
{
    if (axis->lo > 0.0 || axis->hi < 0.0) return -1;
    return (int)lround(project_coord(0.0, axis, limit, reverse));
}

/* Formula strings have already passed through the expression parser.
   Truncate labels only at a UTF-8 boundary and escape all XML metacharacters. */
static void formula_text(MdBuf *out, const char *s, size_t limit, int xml)
{
    while (*s && limit) {
        const char *next = s + 1;
        while (((unsigned char)*next & 0xc0u) == 0x80u) ++next;
        if (limit == 1 && *next) {
            md_puts(out, u8"\u2026");
            return;
        }
        --limit;
        if (isspace((unsigned char)*s)) {
            md_putc(out, ' ');
            while (isspace((unsigned char)*s)) ++s;
        } else if (xml && *s == '&') {
            md_puts(out, "&amp;");
            ++s;
        } else if (xml && *s == '<') {
            md_puts(out, "&lt;");
            ++s;
        } else if (xml && *s == '>') {
            md_puts(out, "&gt;");
            ++s;
        } else if (xml && *s == '"') {
            md_puts(out, "&quot;");
            ++s;
        } else if (xml && *s == '\'') {
            md_puts(out, "&apos;");
            ++s;
        } else {
            md_putn(out, s, (size_t)(next - s));
            s = next;
        }
    }
}

static void curve_label(MdBuf *out, const Graph *g, size_t i, size_t limit, int xml)
{
    const Curve *c = &g->curve[i];
    if (g->mode == PARAMETRIC) {
        md_puts(out, "x = ");
        formula_text(out, c->formula[0], (limit - 12)/2, xml);
        md_puts(out, "    y = ");
        formula_text(out, c->formula[1], (limit - 12)/2, xml);
    } else {
        md_puts(out, g->mode == POLAR ? "r = " : "y = ");
        formula_text(out, c->formula[0], limit - 4, xml);
    }
}

static void domain_label(MdBuf *out, const Graph *g)
{
    static const char *const units[] = {"radians", "degrees", "gradians", "turns"};
    char a[16], b[16];
    short_number(a, g->begin);
    short_number(b, g->end);
    if (!strcmp(a, b))
        md_printf(out, "%c in [%.17g, %.17g]", g->mode == CARTESIAN ? 'x' : 't',
                  g->begin, g->end);
    else
        md_printf(out, "%c in [%s, %s]", g->mode == CARTESIAN ? 'x' : 't', a, b);
    md_printf(out, u8"    \u00b7    %s", units[g->ctx->state.angle]);
}

static const char *graph_note(const Graph *g)
{
    int gaps = 0, trimmed = 0;
    for (size_t i = 0; i < g->count; ++i) {
        gaps |= g->curve[i].gaps;
        trimmed |= g->curve[i].trimmed;
    }
    if (trimmed && gaps) return "Extremes clipped automatically. Gaps mark undefined values or abrupt changes.";
    if (trimmed) return "Automatic scaling clips extreme values near a break.";
    if (gaps) return "Gaps mark undefined values or unresolved changes.";
    return NULL;
}

typedef struct {
    unsigned char dots[TERM_ROWS][TERM_COLS];
} Raster;

static void braille(MdBuf *out, unsigned bits)
{
    if (!bits) {
        md_putc(out, ' ');
        return;
    }
    unsigned code = 0x2800u + bits;
    char bytes[3] = {(char)0xe2, (char)(0x80u | ((code >> 6) & 63u)),
                     (char)(0x80u | (code & 63u))};
    md_putn(out, bytes, 3);
}

/* Dashes follow arc length across segment boundaries. The same patterns
   are used to draw the key on a terminal without color or ANSI escapes. */
static int ink(size_t series, double distance)
{
    unsigned p = (unsigned)floor(distance + 0.5);
    switch (series) {
        case 1: return p % 11 < 7;
        case 2: return p % 3 == 0;
        case 3: return p % 12 < 6 || p % 12 == 8;
        case 4: return p % 6 < 3;
        case 5: return p % 15 < 6 || (p % 15 >= 9 && p % 15 < 12);
        default: return 1;
    }
}

static void rasterize(Raster *r, const Curve *curve, size_t series)
{
    static const unsigned char bit[4][2] = {{1, 8}, {2, 16}, {4, 32}, {64, 128}};
    double phase = 0.0, last_x = -1.0, last_y = -1.0;
    for (size_t i = 0; i < curve->used; ++i) {
        Segment s = curve->segments[i];
        if (s.x0 != last_x || s.y0 != last_y) phase = 0.0;
        double dx = s.x1 - s.x0, dy = s.y1 - s.y0;
        double length = hypot(dx, dy);
        int steps = (int)ceil(2.0 * length);
        for (int j = 0; j <= steps; ++j) {
            double t = steps ? (double)j / steps : 0.0;
            if (steps && !ink(series, phase + t * length)) continue;
            int x = (int)lround(s.x0 + t * dx);
            int y = (int)lround(s.y0 + t * dy);
            r->dots[y/4][x/2] |= bit[y%4][x%2];
        }
        phase += length;
        last_x = s.x1;
        last_y = s.y1;
    }
}

static void term_border(MdBuf *out, const int *ticks, int top)
{
    md_printf(out, "%11s ", top ? "y" : "");
    md_puts(out, top ? u8"\u256d" : u8"\u2570");
    for (int col = 0; col < TERM_COLS; ++col) {
        if (ticks[col]) md_puts(out, top ? u8"\u252c" : u8"\u2534");
        else md_puts(out, u8"\u2500");
    }
    md_puts(out, top ? u8"\u256e\n" : u8"\u256f\n");
}

static void term_key(MdBuf *out, const Graph *g)
{
    for (size_t i = 0; i < g->count; ++i) {
        md_puts(out, "  ");
        for (int j = 0; j < 10; ++j) {
            unsigned left = ink(i, 2*j) ? 6u : 0u;
            unsigned right = ink(i, 2*j + 1) ? 48u : 0u;
            braille(out, left | right);
        }
        md_puts(out, "  ");
        curve_label(out, g, i, g->curve[i].used ? 64 : 52, 0);
        if (!g->curve[i].used) md_puts(out, "  [outside]");
        md_putc(out, '\n');
    }
    if (g->x.offset) md_printf(out, "  Add %.17g to x tick labels.\n", g->x.offset);
    if (g->y.offset) md_printf(out, "  Add %.17g to y tick labels.\n", g->y.offset);
    const char *note = graph_note(g);
    if (note) md_printf(out, "  %s\n", note);
}

static int render_terminal(const Graph *g, MdBuf *out)
{
    Raster r = {0};
    for (size_t i = 0; i < g->count; ++i) rasterize(&r, &g->curve[i], i);
    const char *labels[TERM_ROWS] = {0};
    int ticks[TERM_COLS] = {0};
    char numbers[TERM_COLS];
    memset(numbers, ' ', sizeof(numbers));
    int free_col = 0;
    for (int i = 0; i < g->x.count; ++i) {
        const Tick *t = &g->x.ticks[i];
        int col = (int)lround(t->fraction * g->width) / 2;
        int len = (int)strlen(t->label);
        int start = col - len/2;
        if (start < 0) start = 0;
        if (start + len > TERM_COLS) start = TERM_COLS - len;
        if (start >= free_col) {
            ticks[col] = 1;
            memcpy(numbers + start, t->label, (size_t)len);
            free_col = start + len + 1;
        }
    }
    for (int i = 0; i < g->y.count; ++i) {
        const Tick *t = &g->y.ticks[i];
        int row = (int)lround((1.0 - t->fraction) * g->height) / 4;
        labels[row] = t->label;
    }
    int xzero = origin(&g->x, 2 * TERM_COLS - 1, 0);
    int yzero = origin(&g->y, 4 * TERM_ROWS - 1, 1);
    if (xzero >= 0) xzero /= 2;
    if (yzero >= 0) yzero /= 4;
    md_printf(out, "  %s%s", graph_title(g),
              fabs(g->begin) > 1e5L * ((long double)g->end - g->begin) ? "\n  " : "    ");
    domain_label(out, g);
    md_putc(out, '\n');
    term_border(out, ticks, 1);
    for (int row = 0; row < TERM_ROWS; ++row) {
        md_printf(out, "%11s ", labels[row] ? labels[row] : "");
        md_puts(out, labels[row] ? u8"\u251c" : u8"\u2502");
        for (int col = 0; col < TERM_COLS; ++col) {
            unsigned bits = r.dots[row][col];
            if (bits) braille(out, bits);
            else if (row == yzero && col == xzero) md_puts(out, u8"\u253c");
            else if (row == yzero) md_puts(out, u8"\u2500");
            else if (col == xzero) md_puts(out, u8"\u2502");
            else if (labels[row] && ticks[col]) md_puts(out, u8"\u00b7");
            else md_putc(out, ' ');
        }
        md_puts(out, labels[row] ? u8"\u2524\n" : u8"\u2502\n");
    }
    term_border(out, ticks, 0);
    md_puts(out, "             ");
    md_putn(out, numbers, sizeof(numbers));
    md_puts(out, "  x\n");
    term_key(out, g);
    return !out->failed || md_fail(g->ctx, "Cannot allocate the terminal graph.");
}

static void svg_grid(MdBuf *doc, const Graph *g)
{
    const int left = SVG_LEFT, top = SVG_TOP;
    const int right = left + SVG_WIDTH, bottom = top + SVG_HEIGHT;
    md_printf(doc, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" fill=\"#f8fbfc\"/>\n",
              left, top, SVG_WIDTH, SVG_HEIGHT);
    md_puts(doc, "<g fill=\"#486071\" font-family=\"Consolas,monospace\" font-size=\"14\">\n");
    int previous = -1;
    for (int i = 0; i < g->x.count; ++i) {
        const Tick *t = &g->x.ticks[i];
        int x = left + (int)lround(t->fraction * SVG_WIDTH);
        if (previous >= 0 && x - previous >= 110)
            md_printf(doc, "<path d=\"M%d %dv%d\" stroke=\"#eaf0f3\"/>\n",
                      (previous + x)/2, top, SVG_HEIGHT);
        previous = x;
        md_printf(doc, "<path d=\"M%d %dv%d\" stroke=\"#dae5eb\"/>"
                       "<path d=\"M%d %dv6\" stroke=\"#9dafbb\"/>"
                       "<text x=\"%d\" y=\"%d\" text-anchor=\"middle\">%s</text>\n",
                  x, top, SVG_HEIGHT, x, bottom, x, bottom + 28, t->label);
    }
    previous = -1;
    for (int i = 0; i < g->y.count; ++i) {
        const Tick *t = &g->y.ticks[i];
        int y = bottom - (int)lround(t->fraction * SVG_HEIGHT);
        if (previous >= 0 && previous - y >= 95)
            md_printf(doc, "<path d=\"M%d %dh%d\" stroke=\"#eaf0f3\"/>\n",
                      left, (previous + y)/2, SVG_WIDTH);
        previous = y;
        md_printf(doc, "<path d=\"M%d %dh%d\" stroke=\"#dae5eb\"/>"
                       "<path d=\"M%d %dh-6\" stroke=\"#9dafbb\"/>"
                       "<text x=\"%d\" y=\"%d\" text-anchor=\"end\">%s</text>\n",
                  left, y, SVG_WIDTH, left, y, left - 14, y + 5, t->label);
    }
    md_puts(doc, "</g>\n");
    int x0 = origin(&g->x, SVG_WIDTH, 0), y0 = origin(&g->y, SVG_HEIGHT, 1);
    if (x0 >= 0)
        md_printf(doc, "<path d=\"M%d %dv%d\" stroke=\"#879eae\" stroke-width=\"1.6\"/>\n",
                  left + x0, top, SVG_HEIGHT);
    if (y0 >= 0)
        md_printf(doc, "<path d=\"M%d %dh%d\" stroke=\"#879eae\" stroke-width=\"1.6\"/>\n",
                  left, top + y0, SVG_WIDTH);
    md_printf(doc, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" "
                   "fill=\"none\" stroke=\"#b7cbd6\"/>\n", left, top, SVG_WIDTH, SVG_HEIGHT);
    md_printf(doc, "<g font-style=\"italic\" font-weight=\"600\" font-size=\"17\">"
                   "<text x=\"%d\" y=\"%d\">x</text><text x=\"%d\" y=\"%d\">y</text></g>\n",
              right + 14, bottom + 5, left - 19, top - 17);
}

/* Lengths are in tenths of an SVG user unit. Integer path coordinates
   keep the SVG syntax independent of the host's decimal separator. */
static void svg_stroke(MdBuf *doc, size_t index, int width)
{
    static const char *const color[MAX_CURVES] = {
        "#00736d", "#285cbf", "#ba4d16", "#7146b1", "#b62a60", "#5a7519"
    };
    static const char *const dash[MAX_CURVES] = {
        "", "105 55", "2 58", "104 48 2 48", "48 42", "105 43 42 43"
    };
    md_printf(doc, " stroke=\"%s\" stroke-width=\"%d\"", color[index], width);
    if (*dash[index]) md_printf(doc, " stroke-dasharray=\"%s\"", dash[index]);
}

static void svg_curves(MdBuf *doc, const Graph *g)
{
    md_printf(doc, "<g clip-path=\"url(#viewport)\"><g transform=\"translate(%d %d) scale(.1)\" "
                   "fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n",
              SVG_LEFT, SVG_TOP);
    for (size_t i = 0; i < g->count; ++i) {
        const Curve *c = &g->curve[i];
        if (!c->used) continue;
        md_puts(doc, "<g><title>");
        curve_label(doc, g, i, SIZE_MAX, 1);
        md_puts(doc, "</title><path");
        svg_stroke(doc, i, 28);
        md_puts(doc, " d=\"");
        int last_x = -1, last_y = -1;
        for (size_t j = 0; j < c->used && !doc->failed; ++j) {
            const Segment *s = &c->segments[j];
            int x0 = (int)lround(10.0 * s->x0), y0 = (int)lround(10.0 * s->y0);
            int x1 = (int)lround(10.0 * s->x1), y1 = (int)lround(10.0 * s->y1);
            if (x0 != last_x || y0 != last_y) md_printf(doc, "M%d %d", x0, y0);
            else if (x0 == x1 && y0 == y1) continue;
            md_printf(doc, "L%d %d", x1, y1);
            last_x = x1;
            last_y = y1;
        }
        md_puts(doc, "\"/></g>\n");
    }
    md_puts(doc, "</g></g>\n");
}

static void svg_key(MdBuf *doc, const Graph *g, int columns, int note_y)
{
    md_puts(doc, "<path d=\"M112 725H1144\" stroke=\"#dce7ec\"/>\n"
                 "<g font-family=\"Consolas,monospace\" font-size=\"15\">\n");
    for (size_t i = 0; i < g->count; ++i) {
        int x = SVG_LEFT + 532 * ((int)i % columns);
        int y = 757 + 34 * ((int)i / columns);
        md_printf(doc, "<path transform=\"translate(%d %d) scale(.1)\" d=\"M0 0h360\" "
                       "fill=\"none\" stroke-linecap=\"round\"", x, y - 5);
        svg_stroke(doc, i, 32);
        md_printf(doc, "/><text xml:space=\"preserve\" x=\"%d\" y=\"%d\">", x + 52, y);
        size_t limit = columns == 1 ? 104 : 48;
        if (!g->curve[i].used) limit -= 11;
        curve_label(doc, g, i, limit, 1);
        if (!g->curve[i].used) md_puts(doc, "  [outside]");
        md_puts(doc, "</text>\n");
    }
    md_puts(doc, "</g><g font-size=\"14\" fill=\"#516777\">\n");
    if (g->x.offset) {
        md_printf(doc, "<text x=\"112\" y=\"%d\">Add %.17g to x tick labels.</text>\n",
                  note_y, g->x.offset);
        note_y += 23;
    }
    if (g->y.offset) {
        md_printf(doc, "<text x=\"112\" y=\"%d\">Add %.17g to y tick labels.</text>\n",
                  note_y, g->y.offset);
        note_y += 23;
    }
    const char *note = graph_note(g);
    if (note) md_printf(doc, "<text x=\"112\" y=\"%d\">%s</text>\n", note_y, note);
    md_puts(doc, "</g>\n");
}

static void build_svg(MdBuf *doc, const Graph *g)
{
    int columns = g->count > 1 ? 2 : 1;
    for (size_t i = 0; i < g->count; ++i)
        if (strlen(g->curve[i].formula[0]) > 44) columns = 1;
    int rows = ((int)g->count + columns - 1) / columns;
    int notes = (g->x.offset != 0.0) + (g->y.offset != 0.0) + (graph_note(g) != NULL);
    int note_y = 757 + 34 * rows;
    int height = note_y + 23 * notes + 8;
    md_puts(doc, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    md_printf(doc, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"1200\" height=\"%d\" "
                   "viewBox=\"0 0 1200 %d\" role=\"img\" aria-labelledby=\"title\" "
                   "aria-describedby=\"description\">\n"
                   "<title id=\"title\">%s</title>\n<desc id=\"description\">",
              height, height, graph_title(g));
    domain_label(doc, g);
    md_printf(doc, ". Displayed x range from %.17g to %.17g and y range from %.17g to %.17g",
              g->x.lo, g->x.hi, g->y.lo, g->y.hi);
    for (size_t i = 0; i < g->count; ++i) {
        md_puts(doc, ". ");
        curve_label(doc, g, i, SIZE_MAX, 1);
    }
    md_puts(doc, ".</desc>\n");
    md_printf(doc, "<defs><clipPath id=\"viewport\"><rect x=\"%d\" y=\"%d\" "
                   "width=\"%d\" height=\"%d\"/></clipPath></defs>\n",
              SVG_LEFT, SVG_TOP, SVG_WIDTH, SVG_HEIGHT);
    md_puts(doc, "<rect width=\"100%\" height=\"100%\" fill=\"#ffffff\"/>\n"
                 "<g font-family=\"Segoe UI,Arial,sans-serif\" fill=\"#193548\">\n"
                 "<rect x=\"44\" y=\"32\" width=\"5\" height=\"53\" rx=\"2.5\" fill=\"#00736d\"/>\n");
    md_printf(doc, "<text x=\"65\" y=\"53\" font-size=\"28\" font-weight=\"600\">%s</text>\n",
              graph_title(g));
    md_puts(doc, "<text x=\"66\" y=\"82\" xml:space=\"preserve\" font-size=\"16\" fill=\"#516777\">");
    domain_label(doc, g);
    md_puts(doc, "</text>\n"
                 "<path d=\"M972 56C982 56 982 38 992 38S1002 66 1012 66S1022 48 1032 48\" "
                 "fill=\"none\" stroke=\"#00736d\" stroke-width=\"3\" stroke-linecap=\"round\"/>\n"
                 "<text x=\"1156\" y=\"58\" font-size=\"15\" letter-spacing=\"2.4\" "
                 "font-weight=\"600\" text-anchor=\"end\">MERIDIAN</text>\n");
    svg_grid(doc, g);
    svg_curves(doc, g);
    svg_key(doc, g, columns, note_y);
    md_puts(doc, "</g>\n</svg>\n");
}

static int export_svg(const Graph *g, MdBuf *out)
{
    MdBuf doc = {0};
    build_svg(&doc, g);
    if (doc.failed) {
        md_buf_free(&doc);
        return md_fail(g->ctx, "Could not buffer the SVG. Reduce the number of curves.");
    }
    md_printf(out, "Saved SVG graph to %s", g->file);
    int ok = out->failed ? md_hard_fail(g->ctx, "Could not prepare the SVG export report.")
                         : md_write_file(g->ctx, g->file, "SVG file", 0, md_write_buffer, &doc);
    md_buf_free(&doc);
    return ok;
}

int md_graph(MdCtx *ctx, const char *command, char *args, MdBuf *out)
{
    Graph graph = {.ctx = ctx};
    if (!parse_graph(&graph, command, args) || !sample_domain(&graph) ||
        !trace_curves(&graph)) return 0;
    make_ticks(&graph.x, graph.file ? 9 : 6);
    make_ticks(&graph.y, graph.file ? 7 : 6);
    return graph.file ? export_svg(&graph, out) : render_terminal(&graph, out);
}
