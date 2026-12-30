#include "engine.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Local input bindings let the model use the ordinary expression evaluator,
   including user functions and unit conversions, at every evaluation. */
enum {
    INPUT_LIMIT = 16,
    FIELD_LIMIT = INPUT_LIMIT + INPUT_LIMIT * (INPUT_LIMIT - 1) / 2 + 2,
    MIN_DRAWS = 256, MAX_DRAWS = 65536, STEP_LIMIT = 20
};

typedef long double Real;

typedef struct {
    MdBinding binding;
    double nominal, sigma;             /* coherent magnitudes */
    Real slope, effect, share;         /* signed change for +1 sigma */
    int nonlinear, boundary, unresolved;
} Input;

typedef struct {
    MdCtx *ctx;
    const char *source;
    MdNode *expr;
    Input input[INPUT_LIMIT];
    size_t count, rank, draws;
    int pairs, has_shares;
    double correlation[INPUT_LIMIT][INPUT_LIMIT];
    unsigned char specified[INPUT_LIMIT][INPUT_LIMIT];
    Real factor[INPUT_LIMIT][INPUT_LIMIT];
    double nominal;
    MdUnit output;
    Real standard, independent, reduced;
    const char *unstable, *candidate;
    Real mean, mean_shift, deviation, lower, median, upper;
} Budget;

static MdNode *parse_at(Budget *b, const char *text)
{
    MdCtx *ctx = b->ctx;
    size_t old = ctx->source_offset;
    ctx->source_offset += (size_t)(text - b->source);
    MdNode *node = md_parse(ctx, text);
    ctx->source_offset = old;
    return node;
}

/* Input specifications see the caller's workspace. Their parse trees can
   be released immediately because each result is a scalar stored by value. */
static int field_value(Budget *b, const char *text, MdValue *value)
{
    MdCtx *ctx = b->ctx;
    MdMark mark = md_mark(ctx);
    ctx->pos = ctx->source_offset + (size_t)(text - b->source);
    MdNode *tree = parse_at(b, text);
    int ok = tree && md_eval(ctx, tree, value);
    if (ok && (value->data || cimag(value->z) != 0 || !isfinite(creal(value->z))))
        ok = md_fail(ctx, "Uncertainty inputs require finite real scalars.");
    md_rewind(ctx, mark);
    return ok;
}

static size_t input_index(const Budget *b, const char *name)
{
    size_t i = 0;
    while (i < b->count && strcmp(b->input[i].binding.name, name))
        ++i;
    return i;
}

static int add_input(Budget *b, char *name, char *spec)
{
    MdCtx *ctx = b->ctx;
    if (!md_identifier(name) || !strcmp(name, "and") || !strcmp(name, "or")
        || !strcmp(name, "not") || !strcmp(name, "ans"))
        return md_fail(ctx, "Invalid uncertainty input name '%.64s'.", name);
    if (b->count >= INPUT_LIMIT)
        return md_fail(ctx, "Uncertainty analysis accepts at most %d inputs.", INPUT_LIMIT);
    if (input_index(b, name) != b->count)
        return md_fail(ctx, "Duplicate uncertainty input '%s'.", name);

    char *parts[2];
    size_t n;
    if (!md_split_from(ctx, b->source, spec, ',', parts, 2, &n))
        return 0;
    if (n != 2)
        return md_fail(ctx, "Supply both a nominal value and a standard uncertainty for '%s'.", name);
    Input *p = &b->input[b->count];
    MdValue spread;
    if (!field_value(b, parts[0], &p->binding.value) || !field_value(b, parts[1], &spread))
        return 0;
    const MdUnit *unit = &p->binding.value.unit;
    if (spread.unit.offset)
        return md_fail(ctx, "Use a temperature interval such as deltaC or deltaF for '%s'.", name);
    double sigma = creal(spread.z);
    if (sigma < 0)
        return md_fail(ctx, "The standard uncertainty of '%s' must be nonnegative.", name);
    if (md_unit_plain(&spread.unit) && !spread.unit.label[0]) {
        /* An unlabelled spread is a difference in the nominal display unit. */
        Real scaled = (Real)sigma * unit->scale;
        if (!isfinite(scaled) || scaled > DBL_MAX || (sigma && (double)scaled == 0))
            return md_fail(ctx, "The uncertainty of '%s' is outside the numeric range.", name);
        sigma = (double)scaled;
    } else if (!md_unit_same(unit, &spread.unit)) {
        return md_fail(ctx, "The nominal value and uncertainty of '%s' need matching units.", name);
    }
    p->nominal = creal(p->binding.value.z);
    p->sigma = sigma;
    p->binding.name = name;
    p->binding.next = b->count ? &b->input[b->count - 1].binding : ctx->locals;
    b->correlation[b->count][b->count] = 1;
    ++b->count;
    return 1;
}

static int add_pair(Budget *b, char *list, char *expression)
{
    MdCtx *ctx = b->ctx;
    char *parts[2];
    size_t n = strlen(list);
    if (n < 2 || list[0] != '(' || list[n-1] != ')')
        return md_fail(ctx, "Write a correlation as corr(x,y)=rho.");
    list[n-1] = 0;
    if (!md_split_from(ctx, b->source, list + 1, ',', parts, 2, &n))
        return 0;
    if (n != 2)
        return md_fail(ctx, "A correlation requires two input names.");
    size_t i = input_index(b, parts[0]), j = input_index(b, parts[1]);
    if (i == b->count || j == b->count)
        return md_fail(ctx, "Declare both inputs before corr(%.63s,%.63s).", parts[0], parts[1]);
    if (i == j || b->specified[i][j])
        return md_fail(ctx, "Specify each distinct pair of correlated inputs once.");
    if (!b->input[i].sigma || !b->input[j].sigma)
        return md_fail(ctx, "A correlation requires two inputs with positive uncertainties.");
    MdValue value;
    double rho;
    if (!field_value(b, expression, &value) || !md_real(ctx, &value, &rho))
        return 0;
    if (rho < -1 || rho > 1)
        return md_fail(ctx, "A correlation coefficient must be between -1 and 1.");
    b->correlation[i][j] = b->correlation[j][i] = rho;
    b->specified[i][j] = b->specified[j][i] = 1;
    ++b->pairs;
    return 1;
}

static int parse_budget(Budget *b, char *input)
{
    MdCtx *ctx = b->ctx;
    char *fields[FIELD_LIMIT];
    size_t n;
    if (!input || !*input)
        return md_fail(ctx, "Supply a model followed by measurements in the form name=nominal,sigma.");
    b->source = input;
    if (!md_split(ctx, input, ';', fields, FIELD_LIMIT, &n))
        return 0;
    b->expr = parse_at(b, fields[0]);
    if (!b->expr)
        return 0;
    for (size_t i = 1; i < n; ++i) {
        ctx->pos = ctx->source_offset + (size_t)(fields[i] - input);
        char *eq = strchr(fields[i], '=');
        if (!eq)
            return md_fail(ctx, "Write each measurement as name=nominal,sigma.");
        *eq = 0;
        char *name = md_trim(fields[i]), *rhs = md_trim(eq + 1);
        if (!*rhs)
            return md_fail(ctx, "Missing value after '='.");
        if (!strcmp(name, "samples")) {
            if (b->draws)
                return md_fail(ctx, "Specify the number of samples only once.");
            MdValue value;
            long long count;
            if (!field_value(b, rhs, &value) || !md_integer(ctx, &value, MIN_DRAWS, MAX_DRAWS, &count))
                return 0;
            b->draws = (size_t)count;
        } else {
            char *list = !strncmp(name, "corr", 4) ? md_trim(name + 4) : NULL;
            if (list && *list == '(') {
                if (!add_pair(b, list, rhs))
                    return 0;
            } else if (!add_input(b, name, rhs)) {
                return 0;
            }
        }
    }
    ctx->pos = b->expr->pos;
    if (!b->count)
        return md_fail(ctx, "Add at least one input as name=nominal,sigma.");
    return 1;
}

/* Pivoted Cholesky keeps the input order on the rows of L. Zero residual
   directions are legitimate, for example when two instruments share the
   very same error. Both methods use R = L L^T on the uncertain inputs. */
static int factor_correlations(Budget *b)
{
    Real residual[INPUT_LIMIT][INPUT_LIMIT];
    int done[INPUT_LIMIT] = {0};
    size_t shared[INPUT_LIMIT];
    size_t n = b->count;
    const Real tolerance = 32 * n * (Real)DBL_EPSILON;
    /* A fixed input never participates in a correlation or a draw. */
    if (!b->pairs) {
        for (size_t i = 0; i < n; ++i)
            if (b->input[i].sigma)
                b->factor[i][b->rank++] = 1;
        return md_work(b->ctx, n);
    }
    if (!md_work(b->ctx, n * n * n))
        return 0;
    for (size_t i = 0; i < n; ++i) {
        done[i] = !b->input[i].sigma;
        shared[i] = i;
        /* For rho = +/-1 the two rows must agree up to the same sign.
           Factor only one row so a rounded pivot cannot introduce a
           fictitious independent component after other eliminations. */
        for (size_t j = 0; j < i; ++j) {
            double rho = b->correlation[i][j];
            if (fabs(rho) != 1)
                continue;
            for (size_t k = 0; k < n; ++k) {
                double expected = rho * b->correlation[j][k];
                double actual = b->correlation[i][k];
                if (fabs(actual - expected) > tolerance * fmax(fabs(expected), fabs(actual)))
                    return md_fail(b->ctx, "Perfect correlation between '%s' and '%s' "
                                   "conflicts with their correlations with '%s'.",
                                   b->input[i].binding.name, b->input[j].binding.name,
                                   b->input[k].binding.name);
            }
            shared[i] = j;
            done[i] = 1;
            break;
        }
        for (size_t j = 0; j < n; ++j)
            residual[i][j] = b->correlation[i][j];
    }
    for (size_t k = 0; k < n; ++k) {
        size_t pivot = n;
        Real largest = 0;
        for (size_t i = 0; i < n; ++i) {
            if (!done[i] && residual[i][i] > largest) {
                largest = residual[i][i];
                pivot = i;
            }
        }
        for (size_t i = 0; i < n; ++i) {
            if (done[i])
                continue;
            if (residual[i][i] < -tolerance)
                return md_fail(b->ctx, "The correlation matrix must be positive semidefinite.");
            /* Every remaining 2-by-2 principal minor must also be
               positive semidefinite, even when a third pivot is large. */
            for (size_t j = 0; j < i; ++j) {
                if (done[j])
                    continue;
                Real limit = (fmaxl(0, residual[i][i]) + tolerance)
                           * (fmaxl(0, residual[j][j]) + tolerance);
                if (residual[i][j] * residual[i][j] > limit)
                    return md_fail(b->ctx, "The correlations are inconsistent for '%s' and '%s'.",
                                   b->input[i].binding.name, b->input[j].binding.name);
            }
        }
        if (pivot == n)
            break;
        Real root = sqrtl(largest);
        done[pivot] = 1;
        b->factor[pivot][k] = root;
        for (size_t i = 0; i < n; ++i)
            if (!done[i])
                b->factor[i][k] = residual[i][pivot] / root;
        for (size_t i = 0; i < n; ++i) {
            if (done[i])
                continue;
            for (size_t j = 0; j <= i; ++j) {
                if (done[j])
                    continue;
                Real value = fmal(-b->factor[i][k], b->factor[j][k], residual[i][j]);
                residual[i][j] = value;
                if (i != j)
                    residual[j][i] = value;
            }
        }
        ++b->rank;
    }
    for (size_t i = 0; i < n; ++i) {
        size_t j = shared[i];
        if (j != i)
            for (size_t k = 0; k < b->rank; ++k)
                b->factor[i][k] = b->correlation[i][j] * b->factor[j][k];
    }
    return 1;
}

/* A missing point can be retried closer to the nominal value. A change of
   dimension, an exhausted budget or a structural error ends the command. */
static int observe(Budget *b, double *y)
{
    MdCtx *ctx = b->ctx;
    MdValue v;
    MdMark mark = md_mark(ctx);
    int ok = md_eval(ctx, b->expr, &v);
    if (ok && (v.data || !md_unit_same(&v.unit, &b->output))) {
        md_rewind(ctx, mark);
        md_fail(ctx, "The uncertainty model changed output dimensions or shape.");
        return -1;
    }
    md_rewind(ctx, mark);
    if (!ok) {
        if (ctx->fatal)
            return -1;
        ctx->error[0] = 0;
        ctx->column = 0;
        return 0;
    }
    if (cimag(v.z) != 0 || !isfinite(creal(v.z)))
        return 0;
    *y = creal(v.z);
    return 1;
}

typedef struct {
    Real minus, plus;
    double low, high;
} Stencil;

static int nearby(Budget *b, Input *p, double step, Stencil *s)
{
    if (!md_work(b->ctx, 16))
        return -1;
    Real lo = (Real)p->nominal - step, hi = (Real)p->nominal + step;
    if (lo < -DBL_MAX || hi > DBL_MAX)
        return 0;
    double lower = (double)lo, upper = (double)hi;
    s->minus = (Real)p->nominal - lower;
    s->plus = (Real)upper - p->nominal;
    if (s->minus <= 0 || s->plus <= 0)
        return 0;
    p->binding.value.z = lower;
    int status = observe(b, &s->low);
    if (status > 0) {
        p->binding.value.z = upper;
        status = observe(b, &s->high);
    }
    p->binding.value.z = p->nominal;
    return status;
}

/* Refine a two-sided stencil. The distances use the actual representable
   input coordinates. Extrapolate the central slopes to cancel the leading
   quadratic error and compare one-sided limits to catch cusps. */
static int differentiate(Budget *b, Input *p)
{
    double magnitude = fabs(p->nominal);
    double step = fmax(magnitude, p->sigma) / 64;
    /* Stay local for a narrow input distribution without starting so
       close that the very first subtraction loses all useful digits. */
    if (step > p->sigma)
        step = fmax(p->sigma, ldexp(magnitude, -16));
    /* Leave room for several halvings even for subnormal measurements. */
    step = fmax(step, ldexp(DBL_MIN, 8 - DBL_MANT_DIG));
    Real last_l = 0, last_r = 0, last_d = 0, last_est = 0, last_gap = 0;
    Real last_size = 0, last_change = LDBL_MAX, initial = 0, best = 0, best_error = LDBL_MAX;
    Stencil prev = {0};
    int consecutive = 0, moving = 0, incompatible = 0, found = 0;
    for (int level = 0; level < STEP_LIMIT && step > 0; ++level, step *= 0.5) {
        /* A spread much larger than a nonzero nominal can keep every
           original stencil on opposite sides of a nearby singularity. */
        if (level == 4 && magnitude && step >= magnitude && 0.25 * magnitude > 0) {
            step = 0.25 * magnitude;
            consecutive = incompatible = 0;
            last_change = LDBL_MAX;
        }
        Stencil s;
        int status = nearby(b, p, step, &s);
        if (status < 0)
            return -1;
        if (!status) {
            /* A smaller invalid stencil invalidates any earlier estimate.
               Retry inside a nearby domain boundary such as x = 0. */
            consecutive = moving = incompatible = found = 0;
            best_error = last_change = LDBL_MAX;
            if (magnitude && step > magnitude)
                step = magnitude;
            continue;
        }
        if (s.low != b->nominal || s.high != b->nominal)
            moving = 1;
        Real l = ((Real)b->nominal - s.low) / s.minus;
        Real r = ((Real)s.high - b->nominal) / s.plus;
        Real d = l + (r - l) * (s.minus / (s.plus + s.minus));
        Real size = fmaxl(fabsl(l), fabsl(r));
        Real amplitude = fmaxl(fabs(b->nominal), fmax(fabs(s.low), fabs(s.high)));
        Real noise = 8 * DBL_EPSILON * amplitude / fminl(s.minus, s.plus);
        if (!isfinite(d) || !isfinite(size) || !isfinite(noise))
            break;
        if (!consecutive)
            initial = size;
        if (moving && noise > 0.02L * size)
            break;
        if (consecutive) {
            if (prev.minus <= s.minus || prev.plus <= s.plus)
                break;
            Real q = (s.minus / prev.minus) * (s.plus / prev.plus);
            Real estimate = d + (d - last_d) * q / (1 - q);
            Real left = l + (l - last_l) * s.minus / (prev.minus - s.minus);
            Real right = r + (r - last_r) * s.plus / (prev.plus - s.plus);
            Real gap = fabsl(right - left);
            if (!isfinite(estimate) || !isfinite(gap))
                break;
            if (consecutive >= 2) {
                Real change = fabsl(estimate - last_est);
                Real tolerance = 2e-6L * size + 4 * noise;
                int smooth = gap <= tolerance || gap <= 0.75L * last_gap;
                int tending_to_zero = size <= initial * 1e-9L && size <= 0.75L * last_size;
                int stable = change <= tolerance || tending_to_zero;
                Real error = change + gap + noise;
                incompatible = smooth && (stable || change < 0.98L * last_change)
                             ? 0 : incompatible + 1;
                last_change = change;
                if (smooth && stable && (error < best_error ||
                    (found && fabsl(estimate - best) > 8 * (error + best_error)))) {
                    best_error = error;
                    best = fabsl(estimate) <= noise || (tending_to_zero && change > tolerance)
                         ? 0 : estimate;
                    found = 1;
                }
                if (found && consecutive >= 5 && smooth && stable && noise > 8 * best_error)
                    break;
            }
            last_est = estimate;
            last_gap = gap;
        }
        ++consecutive;
        prev = s;
        last_l = l;
        last_r = r;
        last_d = d;
        last_size = size;
    }
    if (!found || incompatible >= 3)
        return 0;
    p->unresolved = !moving;
    p->slope = best;
    p->effect = best * p->sigma;
    return isfinite(p->effect) && (!best || p->effect != 0);
}

/* Inspect the actual change one standard uncertainty away. A well-resolved
   local derivative can still be a poor model over the measurement range. */
static int inspect_range(Budget *b, Input *p)
{
    Stencil s;
    int status = nearby(b, p, p->sigma, &s);
    if (status < 0)
        return 0;
    if (!status) {
        p->boundary = 1;
        return 1;
    }
    Real up = (Real)s.high - b->nominal, down = (Real)b->nominal - s.low;
    Real rounding = fmaxl(fabsl(s.plus - p->sigma), fabsl(s.minus - p->sigma));
    p->boundary = rounding > 0.05L * p->sigma;
    Real predicted_up = p->slope * s.plus, predicted_down = p->slope * s.minus;
    Real error = fmaxl(fabsl(up - predicted_up), fabsl(down - predicted_down));
    Real change = fmaxl(fmaxl(fabsl(predicted_up), fabsl(predicted_down)),
                        fmaxl(fabsl(up), fabsl(down)));
    Real noise = 32 * DBL_EPSILON * fmax(fabs(b->nominal), fmax(fabs(s.low), fabs(s.high)));
    p->nonlinear = !isfinite(error) || error > 0.05L * change + noise;
    return 1;
}

static int propagate(Budget *b)
{
    if (!md_work(b->ctx, b->count * (8 + 6 * b->rank)))
        return 0;
    Real largest = 0;
    for (size_t i = 0; i < b->count; ++i) {
        Input *p = &b->input[i];
        if (p->sigma == 0)
            continue;
        int status = differentiate(b, p);
        if (status < 0)
            return 0;
        if (!status) {
            b->unstable = p->binding.name;
            if (b->draws)
                return 1;
            return md_fail(b->ctx, "No stable two-sided sensitivity for '%s'. "
                           "For a distribution estimate, append samples=4096 as another field.",
                           b->unstable);
        }
        if (!inspect_range(b, p))
            return 0;
        largest = fmaxl(largest, fabsl(p->effect));
        b->independent = hypotl(b->independent, p->effect);
    }
    if (largest == 0)
        return 1;

    /* Divide effects by their maximum magnitude before applying L^T.
       A norm of the projection stays nonnegative even near cancellation. */
    Real normalized[INPUT_LIMIT], projected[INPUT_LIMIT] = {0};
    for (size_t i = 0; i < b->count; ++i)
        normalized[i] = b->input[i].effect / largest;
    Real norm = 0;
    for (size_t k = 0; k < b->rank; ++k) {
        Real sum = 0, correction = 0;
        for (size_t i = 0; i < b->count; ++i) {
            Real term = normalized[i] * b->factor[i][k];
            Real next = sum + term;
            correction += fabsl(sum) >= fabsl(term) ? (sum - next) + term
                                                    : (term - next) + sum;
            sum = next;
        }
        projected[k] = sum + correction;
        norm = hypotl(norm, projected[k]);
    }
    b->standard = norm * largest;
    if (!isfinite(b->standard) || !isfinite(b->independent))
        return md_fail(b->ctx, "Propagated uncertainty exceeds the numeric range.");
    b->has_shares = norm > 4096 * (Real)DBL_EPSILON * b->count;
    if (b->has_shares) {
        /* Share i = c_i (R c)_i / (c^T R c), splitting each cross term
           equally. An input can reduce total variance under correlation. */
        Real best = norm;
        for (size_t i = 0; i < b->count; ++i) {
            if (!normalized[i])
                continue;
            Real covariance = 0, revised = 0;
            for (size_t k = 0; k < b->rank; ++k) {
                covariance += b->factor[i][k] * (projected[k] / norm);
                /* Recalculate the norm with just this sigma halved. The
                   largest share alone cannot predict this under correlation. */
                Real shift = 0.5L * normalized[i] * b->factor[i][k];
                revised = hypotl(revised, projected[k] - shift);
            }
            b->input[i].share = normalized[i] / norm * covariance;
            if (b->count > 1 && revised < best - 1e-10L * norm) {
                best = revised;
                b->candidate = b->input[i].binding.name;
                b->reduced = revised * largest;
            }
        }
    }
    return 1;
}

/* SplitMix64 with command-local state. Half a step of the 52-bit grid
   keeps both endpoints out of the Box-Muller transform. */
static double uniform_open(uint64_t *state)
{
    uint64_t z = (*state += UINT64_C(0x9e3779b97f4a7c15));
    z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
    return ((double)((z ^ (z >> 31)) >> 12) + 0.5) * 0x1p-52;
}

static void normals(uint64_t *state, double *z, size_t n)
{
    for (size_t i = 0; i < n; i += 2) {
        double radius = sqrt(-2 * log(uniform_open(state)));
        double phi = 2 * MD_PI * uniform_open(state);
        z[i] = radius * cos(phi);
        if (i + 1 < n)
            z[i + 1] = radius * sin(phi);
    }
}

static int compare_values(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static Real percentile(const double *ordered, size_t n, Real probability)
{
    Real index = probability * (n - 1);
    size_t lower = (size_t)index;
    if (lower >= n - 1)
        return ordered[n - 1];
    Real weight = index - lower;
    Real a = ordered[lower], b = ordered[lower + 1];
    if ((a < 0) == (b < 0))
        return a + weight * (b - a);
    return (1 - weight) * a + weight * b;
}

static int simulate(Budget *b)
{
    MdCtx *ctx = b->ctx;
    if (!b->rank) {
        b->mean = b->lower = b->median = b->upper = b->nominal;
        return 1;
    }
    /* Cache the nonzero columns once. Independent inputs then take one
       component per draw, and perfectly correlated inputs share draws. */
    unsigned char columns[INPUT_LIMIT][INPUT_LIMIT];
    size_t used[INPUT_LIMIT] = {0};
    size_t cost = b->count + 5 * b->rank + 12;
    for (size_t i = 0; i < b->count; ++i) {
        for (size_t k = 0; k < b->rank; ++k)
            if (b->factor[i][k])
                columns[i][used[i]++] = (unsigned char)k;
        cost += used[i];
    }
    for (size_t n = b->draws - 1; n; n >>= 1)
        ++cost;  /* Sorting the simulated outputs for percentiles. */
    if (!md_work(ctx, b->draws * cost))
        return 0;
    double *values = md_alloc(ctx, b->draws * sizeof(*values));
    if (!values)
        return 0;
    int moved[INPUT_LIMIT] = {0};
    uint64_t state = UINT64_C(0x3a2c85914ce7b60d);
    double scale = 0;
    int varied = 0;
    for (size_t s = 0; s < b->draws; ++s) {
        double z[INPUT_LIMIT];
        normals(&state, z, b->rank);
        for (size_t i = 0; i < b->count; ++i) {
            Input *p = &b->input[i];
            if (!p->sigma)
                continue;
            Real shift = 0;
            for (size_t j = 0; j < used[i]; ++j) {
                size_t k = columns[i][j];
                shift += b->factor[i][k] * z[k];
            }
            Real point = fmal(shift, p->sigma, p->nominal);
            if (!isfinite(point) || fabsl(point) > DBL_MAX)
                return md_fail(ctx, "Gaussian sample %zu overflowed input '%s'.", s + 1, p->binding.name);
            p->binding.value.z = (double)point;
            if ((double)point != p->nominal)
                moved[i] = 1;
        }
        int status = observe(b, &values[s]);
        if (status < 0)
            return 0;
        if (!status)
            return md_fail(ctx, "Gaussian sample %zu did not yield a finite real output. "
                           "Review the input ranges or omit samples.", s + 1);
        scale = fmax(scale, fabs(values[s]));
        if (s && values[s] != values[0])
            varied = 1;
    }
    for (size_t i = 0; i < b->count; ++i) {
        Input *p = &b->input[i];
        p->binding.value.z = p->nominal;
        if (p->sigma && !moved[i])
            return md_fail(ctx, "No sampled change in '%s' was numerically resolvable.", p->binding.name);
    }

    if (!varied) {
        b->mean = b->lower = b->median = b->upper = values[0];
        b->mean_shift = b->mean - b->nominal;
        return 1;
    }
    /* Shift and scale before Welford's update to keep narrow distributions
       accurate and avoid squaring unscaled, potentially huge magnitudes. */
    Real origin = values[0], mean = 0, sum_squares = 0;
    for (size_t i = 0; i < b->draws; ++i) {
        Real x = values[i];
        Real adjusted = (x < 0) == (origin < 0) ? (x - origin) / scale
                                                : x / scale - origin / scale;
        Real delta = adjusted - mean;
        mean += delta / (i + 1);
        sum_squares += delta * (adjusted - mean);
    }
    b->mean = fmal(mean, scale, origin);
    /* Preserve a small mean shift even if adding it back to a large
       nominal value would round to that very same nominal value. */
    b->mean_shift = (origin < 0) == (b->nominal < 0)
                  ? fmal(mean, scale, origin - b->nominal) : b->mean - b->nominal;
    b->deviation = scale * sqrtl(fmaxl(0, sum_squares) / (b->draws - 1));
    qsort(values, b->draws, sizeof(*values), compare_values);
    b->lower = percentile(values, b->draws, 0.025L);
    b->median = percentile(values, b->draws, 0.5L);
    b->upper = percentile(values, b->draws, 0.975L);
    return 1;
}

static const char *difference_label(const MdUnit *u)
{
    if (!u->offset)
        return u->label;
    return u->scale == 1 ? "deltaC" : "deltaF";
}

static void print_real(Budget *b, MdBuf *out, Real x)
{
    if (!isfinite(x) || fabsl(x) > DBL_MAX || (x != 0 && (double)x == 0)) {
        md_fail(b->ctx, "An uncertainty statistic is outside the display range. Try different units.");
        return;
    }
    md_format_real(out, &b->ctx->state, (double)x);
}

static void print_quantity(Budget *b, MdBuf *out, const MdUnit *u, Real x, int difference)
{
    const char *label = difference ? difference_label(u) : u->label;
    print_real(b, out, (x - (difference ? 0 : u->offset)) / u->scale);
    if (*label)
        md_printf(out, "[%s]", label);
}

static void report_line(Budget *b, MdBuf *out, const char *name, Real x, int difference)
{
    md_printf(out, "  %-26s", name);
    print_quantity(b, out, &b->output, x, difference);
    md_putc(out, '\n');
}

static void report_inputs(Budget *b, MdBuf *out)
{
    md_puts(out, "\nInput budget\n");
    for (size_t i = 0; i < b->count; ++i) {
        const Input *p = &b->input[i];
        const MdUnit *u = &p->binding.value.unit;
        md_printf(out, "  %s = ", p->binding.name);
        print_quantity(b, out, u, p->nominal, 0);
        if (p->sigma == 0) {
            md_puts(out, "  (fixed)\n");
            continue;
        }
        md_puts(out, "    u = ");
        print_quantity(b, out, u, p->sigma, 1);
        md_putc(out, '\n');
        if (b->unstable)
            continue;

        md_puts(out, "    Sensitivity ");
        print_real(b, out, p->slope * u->scale / b->output.scale);
        const char *from = difference_label(u), *to = difference_label(&b->output);
        if (*from || *to)
            md_printf(out, " [%s] per [%s]", *to ? to : "1", *from ? from : "1");
        md_puts(out, "    +1 sigma effect ");
        print_quantity(b, out, &b->output, p->effect, 1);
        if (b->has_shares)
            md_printf(out, "    Share %.6g%%", (double)(100 * p->share));
        md_putc(out, '\n');
        if (p->boundary)
            md_puts(out, "    A one-sigma change reaches a domain or precision limit.\n");
        if (p->nonlinear)
            md_puts(out, "    A one-sigma change differs appreciably from the local linear estimate.\n");
        if (p->unresolved)
            md_puts(out, "    No local response was resolved at the sampled step sizes.\n");
    }
    if (b->pairs) {
        md_puts(out, "\nInput correlations\n");
        for (size_t i = 0; i < b->count; ++i)
            for (size_t j = i + 1; j < b->count; ++j)
                if (b->specified[i][j])
                    md_printf(out, "  corr(%s,%s) = %.12g\n", b->input[i].binding.name,
                              b->input[j].binding.name, b->correlation[i][j]);
        if (b->has_shares)
            md_puts(out, "  Each pair splits its covariance term equally. Shares can be negative.\n");
    }
}

static int report_budget(Budget *b, MdBuf *out)
{
    md_puts(out, "Uncertainty analysis\n");
    report_line(b, out, "Nominal value", b->nominal, 0);
    if (b->unstable) {
        md_printf(out, "  First-order estimate unavailable. '%s' has no stable two-sided sensitivity.\n",
                  b->unstable);
    } else {
        report_line(b, out, "Standard uncertainty", b->standard, 1);
        report_line(b, out, "Expanded (k = 2)", 2 * b->standard, 1);
        if (b->nominal != 0 && !b->output.offset) {
            md_printf(out, "  %-26s", "Relative uncertainty");
            print_real(b, out, b->standard / fabs(b->nominal) * 100);
            md_puts(out, "%\n");
        }
        if (b->pairs)
            report_line(b, out, "Ignoring correlations", b->independent, 1);
        if (!b->has_shares)
            md_puts(out, "  Near-zero propagated variance makes percentage shares undefined.\n");
    }
    report_inputs(b, out);
    if (b->candidate) {
        md_printf(out, "\nHalving u(%s) gives the largest first-order reduction "
                  "with other inputs and correlations fixed.\n", b->candidate);
        report_line(b, out, "Revised uncertainty", b->reduced, 1);
    }
    if (b->draws) {
        md_printf(out, "\nGaussian Monte Carlo (%zu samples)\n", b->draws);
        report_line(b, out, "Mean", b->mean, 0);
        report_line(b, out, "Mean shift", b->mean_shift, 1);
        report_line(b, out, "Standard deviation", b->deviation, 1);
        report_line(b, out, "Median", b->median, 0);
        md_printf(out, "  %-26s", "Central 95% interval");
        print_quantity(b, out, &b->output, b->lower, 0);
        md_puts(out, " to ");
        print_quantity(b, out, &b->output, b->upper, 0);
        md_putc(out, '\n');
        if (!b->unstable && b->has_shares && b->standard > 0) {
            md_printf(out, "  %-26s", "SD / first-order u");
            print_real(b, out, b->deviation / b->standard);
            md_putc(out, '\n');
        }
    }
    if (out->failed)
        return md_fail(b->ctx, "Could not store the uncertainty report.");
    return !b->ctx->error[0];
}

static int analyse(Budget *b, char *input, MdBuf *out)
{
    if (!parse_budget(b, input) || !factor_correlations(b))
        return 0;
    MdCtx *ctx = b->ctx;
    ctx->locals = &b->input[b->count - 1].binding;
    MdValue v;
    if (!md_eval(ctx, b->expr, &v))
        return 0;
    if (v.data || cimag(v.z) != 0 || !isfinite(creal(v.z)))
        return md_fail(ctx, "The model must return a finite real scalar at the nominal inputs.");
    b->nominal = creal(v.z);
    b->output = v.unit;
    if (!propagate(b) || (b->draws && !simulate(b)))
        return 0;
    return report_budget(b, out);
}

int md_uncertainty(MdCtx *ctx, char *input, MdBuf *out)
{
    MdMark mark = md_mark(ctx);
    const MdBinding *saved = ctx->locals;
    size_t pos = ctx->pos;
    Budget *b = md_alloc(ctx, sizeof(*b));
    if (!b)
        return 0;
    *b = (Budget){.ctx = ctx};
    ++ctx->sampling;
    int ok = analyse(b, input, out);
    --ctx->sampling;
    ctx->locals = saved;
    ctx->pos = pos;
    md_rewind(ctx, mark);
    return ok;
}
