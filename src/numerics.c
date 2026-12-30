#include "md.h"

#include <float.h>
#include <math.h>
#include <string.h>

const MdFn md_numeric_fns[] = {
    {"integrate", 4, 5, "integrate(expr, x, a, b [,tol])",
     "Definite integral by adaptive Gauss-Kronrod quadrature."},
    {"solve", 4, 5, "solve(expr, x, a, b [,tol])",
     "Find a real zero of a continuous expression in a sign-changing bracket."},
    {"deriv", 3, 3, "deriv(expr, x, at)",
     "Estimate the first derivative from both sides."},
    {"deriv2", 3, 3, "deriv2(expr, x, at)",
     "Estimate the second derivative from both sides."},
    {"limit", 3, 4, "limit(expr, x, at [,side])",
     "Estimate a finite limit. Use -1 for left, 1 for right or 0 for both."},
    {"argmin", 4, 4, "argmin(expr, x, a, b)",
     "Locate a low point on a closed interval by scanning and refining minima."},
    {"argmax", 4, 4, "argmax(expr, x, a, b)",
     "Locate a high point on a closed interval by scanning and refining maxima."},
    {"sigma", 4, 5, "sigma(expr, k, lo, hi [,step])",
     "Compensated sum over an inclusive integer range. Default step is 1."},
    {"product", 4, 5, "product(expr, k, lo, hi [,step])",
     "Scaled product over an inclusive integer range. Default step is 1."},
    {"tabulate", 4, 5, "tabulate(expr, x, a, b [,count])",
     "Make a two-column sample table including both endpoints."},
    {"ode", 6, 7, "ode(rhs, x, y, x0, y0, x1 [,tol])",
     "Solve dy/dx = rhs from y(x0) = y0 and return y(x1)."},
    {"trajectory", 7, 8, "trajectory(rhs, x, y, x0, y0, x1, count [,tol])",
     "Sample an adaptive ODE solution at equally spaced x values."},
    {0}
};

/* Only sample the first argument under the temporary variable bindings.
   Bounds, initial conditions and options are evaluated in the caller's scope. */
typedef struct {
    MdCtx *ctx;
    const MdNode *body;
    const char *x, *y;
    int independent_x;
} Function;

static int real_arg(MdCtx *ctx, const MdNode *call, size_t i, double *out) {
    MdValue v;
    return md_eval(ctx, call->args[i], &v) && md_real(ctx, &v, out);
}

static int int_arg(MdCtx *ctx, const MdNode *call, size_t i,
                   long long lo, long long hi, long long *out) {
    MdValue v;
    return md_eval(ctx, call->args[i], &v) && md_integer(ctx, &v, lo, hi, out);
}

static int tolerance(MdCtx *ctx, const MdNode *call, size_t i, double *tol) {
    if (i >= call->argc) return 1;
    if (!real_arg(ctx, call, i, tol)) return 0;
    if (*tol < 16.0 * DBL_EPSILON || *tol > 0.1)
        return md_fail(ctx, "%s needs a tolerance between %.4g and 0.1",
                       call->name, 16.0 * DBL_EPSILON);
    return 1;
}

static int sample(const Function *f, double x, double *out) {
    return md_eval_at(f->ctx, f->body, f->x, x, NULL, 0.0, out);
}

static int finite_result(MdCtx *ctx, long double v, MdValue *out) {
    if (!isfinite(v) || fabsl(v) > DBL_MAX)
        return md_fail(ctx, "Numerical result is outside the finite real range");
    *out = md_scalar((double)v);
    return 1;
}

/* Work from the nearer endpoint to avoid losing a small coordinate near
   t = 1. Opposite signs can overflow b - a even when x is in range. */
static double between(double a, double b, double t) {
    if (t <= 0.0) return a;
    if (t >= 1.0) return b;
    if ((a < 0.0) != (b < 0.0)) return (1.0 - t) * a + t * b;
    return t <= 0.5 ? fma(t, b - a, a) : fma(1.0 - t, a - b, b);
}

static int same_point(double a, double b) {
    return a == b && (a != 0.0 || signbit(a) == signbit(b));
}

typedef struct {
    long double value, correction;
} Sum;

static void add(Sum *s, long double term) {
    long double next = s->value + term;
    if (fabsl(s->value) >= fabsl(term))
        s->correction += (s->value - next) + term;
    else
        s->correction += (term - next) + s->value;
    s->value = next;
}

static long double total(const Sum *s) {
    return s->value + s->correction;
}

/* Integer indices are exactly representable, including every intermediate
   index. The difference of two bounds also fits in a signed long long. */
static int sequence(const Function *f, const MdNode *call, int multiply, MdValue *out) {
    const long long limit = 9007199254740991LL;
    long long lo, hi, step = 1;
    if (!int_arg(f->ctx, call, 2, -limit, limit, &lo) ||
        !int_arg(f->ctx, call, 3, -limit, limit, &hi) ||
        (call->argc == 5 && !int_arg(f->ctx, call, 4, -limit, limit, &step))) return 0;
    if (!step) return md_fail(f->ctx, "%s needs a nonzero step", call->name);
    if ((step > 0 && lo > hi) || (step < 0 && lo < hi)) {
        *out = md_scalar(multiply ? 1.0 : 0.0);
        return 1;
    }
    long long count = 1 + (hi - lo) / step;
    if (count > 1000000)
        return md_fail(f->ctx, "%s is limited to 1000000 terms", call->name);
    if (f->independent_x) {
        double term;
        if (!sample(f, (double)lo, &term)) return 0;
        if (!multiply) return finite_result(f->ctx, (long double)term * count, out);
        long double value = powl(term, (long double)count);
        if (term && fabsl(value) <= DBL_MAX && (double)value == 0.0)
            return md_fail(f->ctx, "Product is too small to represent");
        return finite_result(f->ctx, value, out);
    }
    if (!md_work(f->ctx, (size_t)count * 2)) return 0;

    Sum sum = {0}, large = {0};
    long double mantissa = 1.0L;
    long long power = 0;
    for (long long i = 0, k = lo; i < count; ++i, k += step) {
        double value;
        if (!sample(f, (double)k, &value)) return 0;
        if (!multiply) {
            /* On targets where long double has the same range as double,
               even a finite sum may temporarily overflow. Scale only the
               largest terms so small, including subnormal, terms survive. */
            if (LDBL_MAX_EXP < DBL_MAX_EXP + 20 && fabs(value) > DBL_MAX * 0x1p-21)
                add(&large, value * 0x1p-21);
            else
                add(&sum, value);
        } else if (mantissa != 0.0L) {
            int shift, adjust;
            double fraction = frexp(value, &shift);
            mantissa = frexpl(mantissa * fraction, &adjust);
            power += shift + adjust;
        }
    }
    if (!multiply) {
        if (total(&large) == 0.0L) return finite_result(f->ctx, total(&sum), out);
        add(&large, sum.value * 0x1p-21L);
        add(&large, sum.correction * 0x1p-21L);
        return finite_result(f->ctx, ldexpl(total(&large), 21), out);
    }
    if (mantissa == 0.0L) return finite_result(f->ctx, 0.0L, out);
    if (power > DBL_MAX_EXP)
        return md_fail(f->ctx, "Product exceeds the finite real range");
    if (power < DBL_MIN_EXP - DBL_MANT_DIG)
        return md_fail(f->ctx, "Product is too small to represent");
    long double value = ldexpl(mantissa, (int)power);
    if (fabsl(value) <= DBL_MAX && (double)value == 0.0)
        return md_fail(f->ctx, "Product is too small to represent");
    return finite_result(f->ctx, value, out);
}

static int tabulate(const Function *f, double a, double b, size_t n, MdValue *out) {
    if (!md_work(f->ctx, n) || !md_array(f->ctx, n, 2, out)) return 0;
    double y = 0.0;
    for (size_t i = 0; i < n; ++i) {
        double x = between(a, b, (double)i / (double)(n - 1));
        /* Adjacent grid coordinates can round to the same double. */
        if ((!i || (!f->independent_x && !same_point(x, creal(out->data[2*i - 2])))) &&
            !sample(f, x, &y)) return 0;
        out->data[2*i] = x;
        out->data[2*i + 1] = y;
    }
    return 1;
}

/* Map [0,1] to the requested interval using 3t^2 - 2t^3. Its derivative
   vanishes at both ends, smoothing integrable square-root singularities.
   Reflect about the midpoint to preserve precision near the right endpoint. */
typedef struct {
    const Function *f;
    double a, b;
    long double width;
    int exponent;
} Integral;

static int integrand(const Integral *q, double t, double *y, long double *jacobian) {
    double u = t <= 0.5 ? t : 1.0 - t;
    double s = u * u * (3.0 - 2.0 * u);
    double x = t <= 0.5 ? between(q->a, q->b, s) : between(q->b, q->a, s);
    *jacobian = 6.0L * u * (1.0L - u);
    return sample(q->f, x, y);
}

typedef struct {
    double lo, hi, peak_at, peak;
    long double area, error;
} Panel;

/* The 7-point Gauss nodes are a subset of the 15-point Kronrod nodes.
   The mean absolute deviation rescales the embedded error estimate. */
static int quadrature(const Integral *q, double lo, double hi, Panel *panel) {
    static const double node[7] = {
        0.99145537112081263921, 0.94910791234275852453, 0.86486442335976907279,
        0.74153118559939443986, 0.58608723546769113029, 0.40584515137739716691,
        0.20778495500789846760
    };
    static const long double wk[8] = {
        0.02293532201052922496L, 0.06309209262997855329L, 0.10479001032225018384L,
        0.14065325971552591875L, 0.16900472663926790283L, 0.19035057806478540991L,
        0.20443294007529889241L, 0.20948214108472782801L
    };
    static const long double wg[4] = {
        0.12948496616886969327L, 0.27970539148927666790L,
        0.38183005050511894495L, 0.41795918367346938776L
    };
    double mid = (lo + hi) * 0.5, half = (hi - lo) * 0.5;
    double samples[15];
    long double v[15];
    if (!md_work(q->f->ctx, 48) || !integrand(q, mid, samples, v)) return 0;
    panel->peak_at = mid;
    panel->peak = fabs(samples[0]);
    for (int j = 0; j < 7; ++j) {
        double delta = half * node[j];
        for (int k = 0; k < 2; ++k) {
            int index = 2*j + 1 + k;
            double t = k ? mid + delta : mid - delta;
            if (!integrand(q, t, &samples[index], &v[index])) return 0;
            if (fabs(samples[index]) > panel->peak) {
                panel->peak_at = t;
                panel->peak = fabs(samples[index]);
            }
        }
    }
    /* Normalize extreme samples before multiplying by the Jacobian or
       adding pairs. Restore the scale together with the interval width. */
    int shift = 0;
    if (panel->peak > DBL_MAX / 16 || (panel->peak && panel->peak < DBL_MIN * 0x1p64)) {
        frexp(panel->peak, &shift);
        if (shift < 1 - DBL_MAX_EXP) shift = 1 - DBL_MAX_EXP;
    }
    long double multiplier = ldexpl(1.0L, -shift);
    for (int i = 0; i < 15; ++i) v[i] *= samples[i] * multiplier;
    Sum ksum = {wk[7] * v[0], 0}, gsum = {wg[3] * v[0], 0};
    long double magnitude = wk[7] * fabsl(v[0]);
    for (int j = 0; j < 7; ++j) {
        long double left = v[2*j+1], right = v[2*j+2];
        add(&ksum, wk[j] * (left + right));
        magnitude += wk[j] * (fabsl(left) + fabsl(right));
        if (j % 2) add(&gsum, wg[j/2] * (left + right));
    }
    long double kronrod = total(&ksum), gauss = total(&gsum);
    long double mean = kronrod * 0.5L;
    long double deviation = wk[7] * fabsl(v[0] - mean);
    for (int j = 0; j < 7; ++j)
        deviation += wk[j] * (fabsl(v[2*j+1] - mean) + fabsl(v[2*j+2] - mean));
    long double err = fabsl(kronrod - gauss);
    if (deviation > 0.0L && err > 0.0L) {
        long double ratio = err >= deviation / 200 ? 1.0L : 200.0L * err / deviation;
        err = deviation * ratio * sqrtl(ratio);
    }
    long double scale = half * q->width;
    int exponent = shift + q->exponent;
    panel->lo = lo;
    panel->hi = hi;
    panel->area = ldexpl(scale * kronrod, exponent);
    panel->error = ldexpl(scale * fmaxl(err, 12.0L * DBL_EPSILON * magnitude), exponent);
    if (!isfinite(panel->area) || !isfinite(panel->error))
        return md_fail(q->f->ctx, "Integral overflowed while estimating a subinterval");
    return 1;
}

/* A max-heap lets each refinement address the largest absolute error in
   the entire integral, including narrow features and cancelling regions. */
static void push_panel(Panel *heap, size_t *size, Panel p) {
    size_t i = (*size)++;
    while (i && heap[(i - 1)/2].error < p.error) {
        heap[i] = heap[(i - 1)/2];
        i = (i - 1)/2;
    }
    heap[i] = p;
}

static Panel pop_panel(Panel *heap, size_t *size) {
    Panel result = heap[0], tail = heap[--(*size)];
    size_t i = 0;
    while (2*i + 1 < *size) {
        size_t child = 2*i + 1;
        if (child + 1 < *size && heap[child + 1].error > heap[child].error) ++child;
        if (tail.error >= heap[child].error) break;
        heap[i] = heap[child];
        i = child;
    }
    heap[i] = tail;
    return result;
}

static int integrate(const Function *f, double a, double b, double tol, MdValue *out) {
    if (a == b) return finite_result(f->ctx, 0.0L, out);
    Integral q = {f, fmin(a, b), fmax(a, b), 0, 0};
    if (q.a < 0 && q.b > 0 && (q.b > DBL_MAX / 2 || q.a < -DBL_MAX / 2)) {
        q.width = frexpl(0.5L * q.b - 0.5L * q.a, &q.exponent);
        ++q.exponent;
    } else {
        q.width = frexpl((long double)q.b - q.a, &q.exponent);
    }
    if (f->independent_x) {
        double value;
        int shift;
        if (!sample(f, a, &value)) return 0;
        long double fraction = frexpl(value, &shift);
        long double area = ldexpl(q.width * fraction, q.exponent + shift);
        return finite_result(f->ctx, a < b ? area : -area, out);
    }
    Panel local[4], *heap = local;
    size_t size = 1, cap = 4;
    if (!quadrature(&q, 0.0, 1.0, &heap[0])) return 0;
    Sum area = {heap[0].area, 0}, error = {heap[0].error, 0};
    int stalled = 0;
    for (;;) {
        long double estimate = total(&area);
        if (!isfinite(estimate) || !isfinite(total(&error)))
            return md_fail(f->ctx, "Integral exceeded the working range");
        if (size > 1 && total(&error) <= tol * fmaxl(1.0L, fabsl(estimate)))
            return finite_result(f->ctx, a < b ? estimate : -estimate, out);
        if (size + 2 > 4096 || stalled >= 48)
            return md_fail(f->ctx, "Integral did not converge after %zu subintervals. "
                           "Split the interval or relax the tolerance", size);
        if (size + 2 > cap) {
            cap *= 2;
            Panel *more = md_alloc(f->ctx, cap * sizeof(*more));
            if (!more) return 0;
            memcpy(more, heap, size * sizeof(*more));
            heap = more;
        }
        Panel old = pop_panel(heap, &size);
        add(&area, -old.area);
        add(&error, -old.error);
        /* Thirds retain a sample at the parent's center after subdivision. */
        double width = (old.hi - old.lo) / 3.0;
        double edge[4] = {old.lo, old.lo + width, old.hi - width, old.hi};
        Panel children[3];
        Sum refined = {0};
        long double replaced = 0.0L;
        for (int j = 0; j < 3; ++j) {
            if (edge[j] >= edge[j+1])
                return md_fail(f->ctx, "Integral reached floating-point resolution");
            Panel p;
            if (!quadrature(&q, edge[j], edge[j+1], &p)) return 0;
            /* A child rule can completely miss a sharp peak seen by its
               parent. Keep refining that region until either the peak is
               sampled again or its estimated contribution is negligible. */
            if (old.peak_at >= p.lo && old.peak_at <= p.hi && p.peak < old.peak / 8) {
                p.peak_at = old.peak_at;
                p.peak = old.peak;
                p.error = fmaxl(p.error, old.error / 3);
            }
            children[j] = p;
            add(&refined, p.area);
            replaced += p.error;
        }
        /* If the two estimates disagree beyond both error budgets, probe
           the children again before trusting an apparently accurate rule. */
        long double discrepancy = fabsl(old.area - total(&refined));
        long double floor_error = discrepancy > old.error + replaced ? discrepancy / 3 : 0;
        replaced = 0;
        for (int j = 0; j < 3; ++j) {
            Panel p = children[j];
            p.error = fmaxl(p.error, floor_error);
            add(&area, p.area);
            add(&error, p.error);
            replaced += p.error;
            push_panel(heap, &size, p);
        }
        stalled = replaced >= 0.995L * old.error ? stalled + 1 : 0;
    }
}

/* Interpolate x as a function of f in coordinates where a = 0 and b = 1.
   Discard an unusable quadratic fit and try the bracket's secant instead. */
static double root_trial(double a, double b, double c, double fa, double fb, double fc) {
    double scale = fmax(fabs(fa), fabs(fb));
    if (fc != fa && fc != fb) {
        long double peak = fmax(scale, fabs(fc));
        long double u = fa / peak, v = fb / peak, w = fc / peak;
        long double pos = ((long double)c - a) / ((long double)b - a);
        if (u != v && u != w && v != w && isfinite(pos)) {
            long double t = (u / (u - v)) * (w / (w - v)) +
                            pos * (u / (u - w)) * (v / (v - w));
            if (t > 0.0L && t < 1.0L) {
                double x = between(a, b, (double)t);
                if (x > a && x < b) return x;
            }
        }
    }
    double u = fabs(fa) / scale, v = fabs(fb) / scale;
    return between(a, b, u / (u + v));
}

static int solve(const Function *f, double a, double b, double tol, MdValue *out) {
    double fa, fb;
    if (!sample(f, a, &fa)) return 0;
    if (fa == 0.0) return finite_result(f->ctx, a, out);
    if (a == b) return md_fail(f->ctx, "solve needs distinct bounds or a zero endpoint");
    if (f->independent_x) return md_fail(f->ctx, "A nonzero constant has no root");
    if (!sample(f, b, &fb)) return 0;
    if (fb == 0.0) return finite_result(f->ctx, b, out);
    if ((fa < 0.0) == (fb < 0.0))
        return md_fail(f->ctx, "solve needs opposite signs at the bounds or a zero endpoint");
    if (b < a) {
        double tmp = a;
        a = b;
        b = tmp;
        tmp = fa;
        fa = fb;
        fb = tmp;
    }
    double c = a, fc = fa;
    double initial = fmax(fabs(fa), fabs(fb)), local = 0.0;
    int checks = 0;
    for (int i = 0; i < 3400; ++i) {
        double best = fabs(fa) <= fabs(fb) ? a : b;
        double residual = fmax(fabs(fa), fabs(fb));
        double target = tol * fmax(1.0, fabs(best));
        int close = b - a <= target;
        /* A large early drop in |f| says little about a jump inside a
           tiny final bracket. Look for progress near the candidate too. */
        if (!local && b - a <= 4.0 * target) local = residual;
        if (close) {
            if (residual <= initial && residual < 0.999 * local)
                return finite_result(f->ctx, best, out);
            if (++checks > 16)
                return md_fail(f->ctx, "solve found a sign change near %.12g without "
                               "approaching zero. Check for a jump or pole", best);
        }
        if (!md_work(f->ctx, 8)) return 0;
        double mid = between(a, b, 0.5);
        if (mid <= a || mid >= b) {
            /* Interpolation can land directly on adjacent doubles. */
            if (close && checks == 1 && (!i || residual <= 0.5 * initial))
                return finite_result(f->ctx, best, out);
            return md_fail(f->ctx, "solve cannot resolve a zero here. Check continuity and the bracket");
        }
        /* Every third step halves the bracket even if interpolation stalls. */
        double x = close || i % 3 == 2 ? mid : root_trial(a, b, c, fa, fb, fc);
        if (!(x > a && x < b)) x = mid;
        double fx;
        if (!sample(f, x, &fx)) return 0;
        if (fx == 0.0) return finite_result(f->ctx, x, out);
        if ((fx < 0.0) == (fa < 0.0)) {
            c = a;
            fc = fa;
            a = x;
            fa = fx;
        } else {
            c = b;
            fc = fb;
            b = x;
            fb = fx;
        }
    }
    return md_fail(f->ctx, "solve exhausted its refinement budget");
}

typedef struct {
    const Function *f;
    double best_x, best_score;
    int maximize;
} Search;

static int score(Search *s, double x, double *out) {
    double y;
    if (same_point(x, s->best_x) && isfinite(s->best_score)) {
        *out = s->best_score;
        return 1;
    }
    if (!md_work(s->f->ctx, 8) || !sample(s->f, x, &y)) return 0;
    *out = s->maximize ? -y : y;
    if (*out < s->best_score || (*out == s->best_score && x < s->best_x)) {
        s->best_x = x;
        s->best_score = *out;
    }
    return 1;
}

/* Work in the local x coordinates. Normalizing the whole scan to [0,1]
   would lose small locations near the midpoint of a very wide interval.
   Normalize only the differences used to fit a parabola. */
static int refine(Search *s, double lo, double hi, double x, double fx) {
    const double golden = 0.3819660112501051518;
    const double floor_scale = fmin(1.0, hi - lo);
    double w = x, v = x, fw = fx, fv = fx;
    double step = 0.0, reach = 0.0;
    for (int i = 0; i < 96; ++i) {
        double mid = between(lo, hi, 0.5);
        double tol = DBL_EPSILON * fmax(fabs(x), floor_scale);
        if (mid <= lo || mid >= hi || fmax(x - lo, hi - x) <= 2.0 * tol) break;
        int fit = 0;
        if (fabs(reach) > tol && x != w && w != v && v != x) {
            double scale = fmax(fabs(fx), fmax(fabs(fw), fabs(fv)));
            if (scale > 0.0) {
                double span = fmax(fabs(x - w), fabs(x - v));
                double dw = (x - w) / span, dv = (x - v) / span;
                double r = dw * (fx / scale - fv / scale);
                double q = dv * (fx / scale - fw / scale);
                double p = dv * q - dw * r;
                q = 2.0 * (q - r);
                if (q > 0.0) p = -p;
                q = fabs(q);
                double trial = q ? (p / q) * span : INFINITY;
                if (fabs(trial) < 0.5 * fabs(reach) &&
                    trial > lo - x && trial < hi - x) {
                    fit = 1;
                    reach = step;
                    step = trial;
                    if (x + step - lo < 2.0 * tol || hi - x - step < 2.0 * tol)
                        step = copysign(tol, mid - x);
                }
            }
        }
        if (!fit) {
            reach = x >= mid ? lo - x : hi - x;
            step = golden * reach;
        }
        double u = x + (fabs(step) >= tol ? step : copysign(tol, step)), fu;
        if (u <= lo || u >= hi || u == x) break;
        if (!score(s, u, &fu)) return 0;
        if (fu <= fx) {
            if (u >= x) lo = x;
            else hi = x;
            v = w;
            fv = fw;
            w = x;
            fw = fx;
            x = u;
            fx = fu;
        } else {
            if (u < x) lo = u;
            else hi = u;
            if (fu <= fw || w == x) {
                v = w;
                fv = fw;
                w = u;
                fw = fu;
            } else if (fu <= fv || v == x || v == w) {
                v = u;
                fv = fu;
            }
        }
    }
    return 1;
}

static int extremum(const Function *f, double a, double b, int maximize, MdValue *out) {
    enum { grid = 64 };
    double lo = fmin(a, b), hi = fmax(a, b);
    Search s = {f, lo, INFINITY, maximize};
    double prev_x = lo, cur_x = between(lo, hi, 1.0/grid);
    double prev, cur;
    if (!score(&s, lo, &prev)) return 0;
    if (a == b) return finite_result(f->ctx, a, out);
    if (f->independent_x) return finite_result(f->ctx, lo, out);
    if (!score(&s, cur_x, &cur)) return 0;
    if (prev <= cur && !refine(&s, lo, cur_x, lo, prev)) return 0;
    for (int i = 2; i <= grid; ++i) {
        double next_x = between(lo, hi, (double)i/grid), next;
        if (!score(&s, next_x, &next)) return 0;
        if (cur <= prev && cur <= next && (cur < prev || cur < next) &&
            !refine(&s, prev_x, next_x, cur_x, cur))
            return 0;
        prev_x = cur_x;
        cur_x = next_x;
        prev = cur;
        cur = next;
    }
    if (cur <= prev && !refine(&s, prev_x, hi, hi, cur)) return 0;
    return finite_result(f->ctx, s.best_x, out);
}

/* Use the realized floating-point spacings on each side of the center. */
typedef struct {
    long double hp, hm, right, left;
} Slopes;

typedef struct {
    long double value, gap1, gap2;
} Difference;

static int derivative(const Function *f, double x, int order, MdValue *out) {
    double center;
    if (!sample(f, x, &center)) return 0;
    if (f->independent_x) return finite_result(f->ctx, 0, out);
    Slopes prev = {0};
    Difference old[4] = {{0}};
    int have_slopes = 0, depth = 0, inconsistent = 0;
    double h = 0.125 * fmax(1.0, fabs(x));
    const long double threshold = order == 1 ? 1e-5L : 1e-4L;
    long double best = 0.0L, best_err = INFINITY;
    long double previous_gap = INFINITY;
    for (int i = 0; i < 55 && h > 0.0; ++i, h *= 0.5) {
        if (!md_work(f->ctx, 18)) return 0;
        /* A very small nonzero x can be close to a singularity at zero. */
        if (i == 28 && x != 0.0 && h > fabs(x)) {
            h = 0.25 * fabs(x);
            have_slopes = depth = inconsistent = 0;
            previous_gap = INFINITY;
        }
        double xp = x + h, xm = x - h, fp, fm;
        if (xp == x || xm == x) break;
        if (!isfinite(xp) || !isfinite(xm)) continue;
        int plus = md_probe(f->ctx, f->body, f->x, xp, NULL, 0.0, &fp);
        if (plus < 0) return 0;
        int minus = md_probe(f->ctx, f->body, f->x, xm, NULL, 0.0, &fm);
        if (minus < 0) return 0;
        if (!plus || !minus) {
            have_slopes = depth = inconsistent = 0;
            previous_gap = best_err = INFINITY;
            if (x != 0.0 && h > fabs(x)) h = 0.5 * fabs(x);
            continue;
        }
        Slopes s;
        s.hp = (long double)xp - x;
        s.hm = (long double)x - xm;
        s.right = ((long double)fp - center) / s.hp;
        s.left = ((long double)center - fm) / s.hm;
        if (have_slopes && (s.hp >= prev.hp || s.hm >= prev.hm)) break;
        Difference row[4] = {{0}};
        row[0].gap1 = s.right - s.left;
        long double noise = DBL_EPSILON * (((long double)fabs(fp) + fabs(center)) / s.hp +
                                          ((long double)fabs(fm) + fabs(center)) / s.hm);
        if (order == 1) {
            row[0].value = s.left + row[0].gap1 * (s.hm / (s.hm + s.hp));
        } else {
            if (!have_slopes) {
                prev = s;
                have_slopes = 1;
                continue;
            }
            row[0].value = 2.0L * row[0].gap1 / (s.hp + s.hm);
            row[0].gap2 = 2.0L * ((prev.right - s.right) / (prev.hp - s.hp) -
                                  (s.left - prev.left) / (prev.hm - s.hm));
            noise *= 2.0L / (s.hp + s.hm);
        }
        prev = s;
        have_slopes = 1;
        /* Central estimates have even-order truncation errors. Extrapolate
           the differences of the one-sided derivatives independently so a
           cusp cannot pass solely because central differences cancel. */
        for (int j = 1; j <= depth && j < 4; ++j) {
            long double d = 1 << j;
            Difference a = row[j-1], b = old[j-1];
            row[j].value = a.value + (a.value - b.value) / (d*d - 1.0L);
            row[j].gap1 = a.gap1 + (a.gap1 - b.gap1) / (d - 1.0L);
            row[j].gap2 = a.gap2 + (a.gap2 - b.gap2) / (d - 1.0L);
        }
        if (depth >= 3) {
            int j = depth == 3 ? 2 : 3;
            long double value = row[j].value;
            long double gap = fabsl(row[j].gap1);
            if (order == 2) gap = gap / h + fabsl(row[j].gap2);
            long double change = fabsl(value - old[j].value);
            long double err = change + gap + 2.0L * noise;
            /* A jump in slope is still a jump after rescaling the entire
               function by a tiny constant. Ignore differences buried in
               roundoff, but reject persistent, resolved disagreements. */
            long double mismatch = fmaxl(gap, change);
            if (mismatch > threshold * fabsl(value) + 16 * noise) {
                inconsistent = mismatch >= 0.98L * previous_gap ? inconsistent + 1 : 0;
                previous_gap = mismatch;
            } else if (16 * noise < previous_gap || mismatch <= threshold * fabsl(value)) {
                inconsistent = 0;
                previous_gap = INFINITY;
            }
            /* Prefer well-resolved differences. A finer, incompatible but
               stable estimate can reveal structure hidden at larger h. */
            if (isfinite(value) && isfinite(err) &&
                (err < best_err || fabsl(value - best) > 8.0L * (err + best_err))) {
                best = value;
                best_err = err;
            }
            /* Once subtraction noise dominates, finer samples carry less
               information. First allow a local stencil for tiny nonzero x. */
            if (i >= 12 && !inconsistent && (!x || h <= 0.25 * fabs(x)) &&
                best_err <= threshold * fmaxl(1.0L, fabsl(best)) && noise > 32 * best_err)
                break;
        }
        memcpy(old, row, sizeof(old));
        if (depth < 4) ++depth;
    }
    if (inconsistent >= 3 || best_err > threshold * fmaxl(1.0L, fabsl(best)))
        return md_fail(f->ctx, "Could not resolve a consistent two-sided derivative here");
    return finite_result(f->ctx, best, out);
}

typedef struct {
    long double value, relative_error, uncertainty;
} LimitEstimate;

static void consider_limit(LimitEstimate *best, long double value, long double raw,
                           long double change, long double previous_change, int approaching) {
    if (!isfinite(value) || !isfinite(change) || !isfinite(previous_change)) return;
    long double scale = fmaxl(fabsl(raw), fabsl(value));
    if (!approaching && fabsl(raw - value) > 0.125L * scale) return;
    long double error = fmaxl(change, previous_change);
    if (scale == 0 && error != 0) return;
    long double relative = scale == 0 ? 0 : error / scale;
    long double uncertainty = error + 32 * DBL_EPSILON * scale;
    if (relative < best->relative_error ||
        (relative < 1e-11L && uncertainty < best->uncertainty)) {
        best->value = value;
        best->relative_error = relative;
        best->uncertainty = uncertainty;
    }
}

/* Run two approach sequences with different initial offsets. Each sequence
   considers both polynomial extrapolation and Aitken's delta-squared rule
   for fractional-power convergence. Neither samples the limit point. */
static int limit_path(const Function *f, double x, double factor, LimitEstimate *out) {
    double h = (x == 0.0 ? 1.0 : fmax(DBL_MIN, fabs(x))) * factor;
    double last_x = x;
    long double prev[4] = {0}, prev_delta = 0.0L, prev_accel = 0.0L;
    long double change = INFINITY, accel_change = INFINITY;
    LimitEstimate best = {0.0L, INFINITY, INFINITY};
    int depth = 0, have_accel = 0, flat = 1, growing = 0;
    for (int i = 0; i < 50; ++i, h *= 0.5) {
        double at = x + h, value;
        if (at == x || at == last_x) break;
        if (!isfinite(at)) continue;
        if (!md_work(f->ctx, 12)) return 0;
        last_x = at;
        int ok = md_probe(f->ctx, f->body, f->x, at, NULL, 0.0, &value);
        if (ok < 0) return 0;
        if (!ok || (flat && depth >= 12 && value != prev[0])) {
            depth = have_accel = growing = 0;
            flat = 1;
            change = accel_change = best.relative_error = best.uncertainty = INFINITY;
            if (!ok) continue;
        }
        if (depth && value != prev[0]) flat = 0;
        long double row[4] = {value, 0, 0, 0};
        for (int j = 1; j <= depth && j < 4; ++j)
            row[j] = row[j-1] + (row[j-1] - prev[j-1]) / ((1 << j) - 1);
        long double delta = row[0] - prev[0];
        long double ratio = depth >= 2 && prev_delta != 0.0L ? delta / prev_delta : 0.0L;
        int approaching = ratio > 0.0L && ratio < 0.98L;
        /* A tiny scaled pole or logarithm can look nearly constant at first.
           Sustained, resolved increments that do not shrink contradict it. */
        long double size = fmaxl(fabsl(row[0]), fabsl(prev[0]));
        growing = ratio >= 0.995L && fabsl(delta) > 64 * DBL_EPSILON * size ? growing + 1 : 0;
        if (growing >= 4) best.relative_error = best.uncertainty = INFINITY;
        if (depth >= 4) {
            long double jump = fabsl(row[3] - prev[3]);
            if (depth >= 6 && !growing)
                consider_limit(&best, row[3], value, jump, change, approaching);
            change = jump;
        }
        if (approaching) {
            long double accel = row[0] + delta * ratio / (1.0L - ratio);
            long double jump = have_accel ? fabsl(accel - prev_accel) : INFINITY;
            if (depth >= 6) consider_limit(&best, accel, value, jump, accel_change, 1);
            prev_accel = accel;
            accel_change = jump;
            have_accel = 1;
        } else {
            have_accel = 0;
            accel_change = INFINITY;
        }
        prev_delta = delta;
        memcpy(prev, row, sizeof(prev));
        ++depth;
        /* Verify an apparently constant path closer to the limit point.
           Restart extrapolation above if the new scale reveals a change. */
        if (flat && depth == 12) h *= 0x1p-16;
        /* Stop before cancellation in the sampled expression overwhelms
           a stable early extrapolation, as in (1 - cos(x)) / x^2. */
        if (depth >= 17 && !growing && best.relative_error < 1e-8L &&
            (best.relative_error < 1e-11L ||
             change > 1000.0L * best.uncertainty))
            break;
    }
    if (best.relative_error >= 1e-8L)
        return md_fail(f->ctx, "Could not establish a finite limit from the %s",
                       factor < 0.0 ? "left" : "right");
    *out = best;
    return 1;
}

static int limit_value(const Function *f, double x, long long side, MdValue *out) {
    if (f->independent_x) {
        double value;
        return sample(f, x, &value) && finite_result(f->ctx, value, out);
    }
    LimitEstimate a, b;
    if (!limit_path(f, x, side > 0 ? 0.125 : -0.125, &a) ||
        !limit_path(f, x, side < 0 ? -0.09375 : 0.09375, &b)) return 0;
    long double scale = fmaxl(fabsl(a.value), fabsl(b.value));
    long double uncertainty = a.uncertainty + b.uncertainty;
    if (fabsl(a.value - b.value) > 1e-7L * scale + 4 * uncertainty)
        return md_fail(f->ctx, side ? "Limit estimates disagree" : "Left and right limits disagree");
    long double mean = a.value + 0.5L * (b.value - a.value);
    if (fabsl(mean) <= 0.5L * uncertainty) mean = 0;
    return finite_result(f->ctx, mean, out);
}

/* Express each row in differences from the first slope, using the known
   row sum. A constant slope then has exactly zero embedded error. Scaling
   by h first also avoids overflow for steep slopes over short intervals. */
static long double increment(const long double *weights, const double *k, int n,
                             long double h, long double row_sum) {
    long double first = h * k[0];
    Sum value = {row_sum * first, 0};
    for (int i = 1; i < n; ++i)
        add(&value, weights[i] * (h * k[i] - first));
    return total(&value);
}

/* One Dormand-Prince 5(4) step. k[0] is supplied by the caller. Keep the
   error in increment form to avoid subtracting two nearly equal states.
   Return 0 for a recoverable stage failure, -1 for an evaluator error. */
static int rk_step(const Function *f, double x, double y, double next, double k[7],
                   long double carry, double *yn, long double *next_carry, long double *error) {
    static const long double c[6] = {1.0L/5, 3.0L/10, 4.0L/5, 8.0L/9, 1, 1};
    static const long double a[6][6] = {
        {1.0L/5},
        {3.0L/40, 9.0L/40},
        {44.0L/45, -56.0L/15, 32.0L/9},
        {19372.0L/6561, -25360.0L/2187, 64448.0L/6561, -212.0L/729},
        {9017.0L/3168, -355.0L/33, 46732.0L/5247, 49.0L/176, -5103.0L/18656},
        {35.0L/384, 0, 500.0L/1113, 125.0L/192, -2187.0L/6784, 11.0L/84}
    };
    static const long double e[7] = {
        71.0L/57600, 0, -71.0L/16695, 71.0L/1920, -17253.0L/339200,
        22.0L/525, -1.0L/40
    };
    long double h = (long double)next - x;
    for (int i = 0; i < 6; ++i) {
        double xi = between(x, next, (double)c[i]);
        Sum state = {y, carry};
        add(&state, increment(a[i], k, i + 1, h, c[i]));
        long double yi = total(&state);
        if (!isfinite(yi) || fabsl(yi) > DBL_MAX) return 0;
        int ok = md_probe(f->ctx, f->body, f->x, xi, f->y, (double)yi, &k[i+1]);
        if (ok <= 0) return ok;
        if (i == 5) {
            *yn = (double)yi;
            *next_carry = (state.value - *yn) + state.correction;
        }
    }
    *error = fabsl(increment(e, k, 7, h, 0));
    return isfinite(*error) ? 1 : 0;
}

/* Shampine's quartic continuous extension of the accepted step. Sampling
   more rows changes only the output grid, leaving the adaptive mesh intact. */
static int emit_step(const Function *f, double x0, double end, size_t count,
                     size_t *row, MdValue *out, double x, double next, double y,
                     double yn, long double carry, long double next_carry, const double k[7]) {
    static const long double dense[7] = {
        -12715105075.0L/11282082432.0L, 0, 87487479700.0L/32700410799.0L,
        -10690763975.0L/1880347072.0L, 701980252875.0L/199316789632.0L,
        -1453857185.0L/822651844.0L, 69997945.0L/29380423.0L
    };
    long double h = (long double)next - x;
    long double r2 = 0, r3 = 0, r4 = 0, r5 = 0;
    int ready = 0;
    while (*row < count) {
        double at = between(x0, end, (double)*row / (double)(count - 1));
        if (end > x0 ? at > next : at < next) break;
        long double v;
        if (at == x) v = y;
        else if (at == next) v = yn;
        else {
            if (!ready) {
                r2 = ((long double)yn - y) + (next_carry - carry);
                r3 = h * k[0] - r2;
                r4 = r2 - h * k[6] - r3;
                r5 = increment(dense, k, 7, h, 0);
                ready = 1;
            }
            long double t = ((long double)at - x) / h;
            long double u = 1.0L - t;
            v = y + (carry + t * (r2 + u * (r3 + t * (r4 + u * r5))));
        }
        if (!isfinite(v) || fabsl(v) > DBL_MAX)
            return md_fail(f->ctx, "ODE interpolation exceeded the finite real range");
        size_t offset = 2 * (*row);
        out->data[offset] = at;
        out->data[offset + 1] = (double)v;
        ++(*row);
    }
    return 1;
}

static int evolve(const Function *f, double x0, double y0, double end,
                  size_t count, double tol, MdValue *out) {
    double x = x0, y = y0;
    if (count) {
        if (x != end && !md_work(f->ctx, 10 * (count - 2))) return 0;
        if (!md_array(f->ctx, count, 2, out)) return 0;
        size_t initial = x == end ? count : 1;
        for (size_t i = 0; i < initial; ++i) {
            out->data[2*i] = x;
            out->data[2*i + 1] = y;
        }
    }
    if (x == end) return count ? 1 : finite_result(f->ctx, y, out);
    double length = fabs(end - x);
    if (!isfinite(length))
        return md_fail(f->ctx, "ODE interval is too wide. Split it into smaller intervals");
    double k[7];
    if (!md_eval_at(f->ctx, f->body, f->x, x, f->y, y, &k[0])) return 0;
    double step = length / 32.0;
    if (k[0] != 0.0) step = fmin(step, 0.1 * fmax(1.0, fabs(y)) / fabs(k[0]));
    int attempts = 0, retry = 0;
    size_t row = 1;
    long double carry = 0;
    while (x != end) {
        if (++attempts > 100000)
            return md_fail(f->ctx, "ODE exceeded 100000 steps near x = %.12g", x);
        if (!md_work(f->ctx, 96)) return 0;
        double next = step >= fabs(end - x) ? end : x + copysign(step, end - x);
        if (next == x) next = nextafter(x, end);
        if (end > x ? next > end : next < end) next = end;
        double distance = fabs(next - x);
        double yn = y, factor = 0.25;
        long double error, next_carry = 0;
        int state = rk_step(f, x, y, next, k, carry, &yn, &next_carry, &error);
        if (state < 0) return 0;
        if (state > 0) {
            long double scale = fmax(1.0, fmax(fabs(y), fabs(yn)));
            long double norm = error / (tol * scale);
            long double proposed = norm < 1e-4L ? 5.0L : 0.9L * powl(norm, -0.2L);
            factor = (double)fmaxl(0.1L, fminl(5.0L, proposed));
            if (norm <= 1.0L) {
                if (count && !emit_step(f, x0, end, count, &row, out, x, next,
                                        y, yn, carry, next_carry, k))
                    return 0;
                x = next;
                y = yn;
                carry = next_carry;
                k[0] = k[6];  /* Last derivative is the next step's first. */
                if (retry) factor = fmin(1.0, factor);
                step = fmin(fabs(end - x), distance * factor);
                retry = 0;
                continue;
            }
        }
        if (next == nextafter(x, end))
            return md_fail(f->ctx, "ODE cannot advance near x = %.12g. Check the domain and tolerance", x);
        step = distance * fmin(0.5, factor);
        retry = 1;
    }
    return count ? 1 : finite_result(f->ctx, y, out);
}

int md_numeric_call(MdCtx *ctx, const MdNode *call, MdValue *out) {
    const char *name = call->name;
    if (call->args[1]->kind != MD_NAME)
        return md_hard_fail(ctx, "%s needs a variable name in argument 2", name);
    Function f = {ctx, call->args[0], call->args[1]->name, NULL, call->independent_x};
    if (!strcmp(name, "sigma") || !strcmp(name, "product"))
        return sequence(&f, call, !strcmp(name, "product"), out);

    int path = !strcmp(name, "trajectory");
    if (path || !strcmp(name, "ode")) {
        if (call->args[2]->kind != MD_NAME)
            return md_hard_fail(ctx, "%s needs a variable name in argument 3", name);
        f.y = call->args[2]->name;
        if (!strcmp(f.x, f.y))
            return md_hard_fail(ctx, "%s needs distinct independent and dependent variables", name);
        double x0, y0, end, tol = 1e-9;
        long long n = 0;
        if (!real_arg(ctx, call, 3, &x0) || !real_arg(ctx, call, 4, &y0) ||
            !real_arg(ctx, call, 5, &end) ||
            (path && !int_arg(ctx, call, 6, 2, MD_MAX_CELLS/2, &n)) ||
            !tolerance(ctx, call, path ? 7 : 6, &tol)) return 0;
        return evolve(&f, x0, y0, end, (size_t)n, tol, out);
    }

    double a, b;
    if (!real_arg(ctx, call, 2, &a)) return 0;
    if (!strcmp(name, "deriv")) return derivative(&f, a, 1, out);
    if (!strcmp(name, "deriv2")) return derivative(&f, a, 2, out);
    if (!strcmp(name, "limit")) {
        long long side = 0;
        if (call->argc == 4 && !int_arg(ctx, call, 3, -1, 1, &side)) return 0;
        return limit_value(&f, a, side, out);
    }
    if (!real_arg(ctx, call, 3, &b)) return 0;
    if (!strcmp(name, "argmin") || !strcmp(name, "argmax"))
        return extremum(&f, a, b, !strcmp(name, "argmax"), out);
    if (!strcmp(name, "tabulate")) {
        long long n = 101;
        if (call->argc == 5 && !int_arg(ctx, call, 4, 2, MD_MAX_CELLS/2, &n)) return 0;
        return tabulate(&f, a, b, (size_t)n, out);
    }
    if (!strcmp(name, "solve")) {
        double tol = 1e-12;
        if (!tolerance(ctx, call, 4, &tol)) return 0;
        return solve(&f, a, b, tol, out);
    }
    if (!strcmp(name, "integrate")) {
        double tol = 1e-10;
        if (!tolerance(ctx, call, 4, &tol)) return 0;
        return integrate(&f, a, b, tol, out);
    }
    return md_fail(ctx, "Unknown numerical function '%s'", name);
}
