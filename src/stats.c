#include "md.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef long double Real;

typedef enum {
    S_COUNT, S_SUM, S_PROD, S_MIN, S_MAX, S_MEAN, S_GEOMEAN, S_HARMEAN, S_RMS,
    S_VARIANCE, S_VARP, S_STDEV, S_STDEVP, S_SEM, S_SKEW, S_KURTOSIS,
    S_MEDIAN, S_MODE, S_IQR, S_MAD, S_SUMMARY, S_SORT,
    S_QUANTILE, S_TRIMMEAN, S_RANKDATA, S_ZSCORE, S_HISTOGRAM, S_MOVAVG, S_EWMA,
    S_WMEAN, S_WVAR, S_COV, S_COVP, S_CORR, S_SPEARMAN, S_LINFIT, S_LINPRED,
    S_THEILSEN, S_POLYFIT, S_POLYVAL, S_CORRMAT,
    S_MEANCI, S_PROPCI,
    S_NORMPDF, S_NORMCDF, S_NORMSF, S_NORMINV,
    S_TPDF, S_TCDF, S_TSF, S_TINV,
    S_CHI2PDF, S_CHI2CDF, S_CHI2SF, S_CHI2INV,
    S_FPDF, S_FCDF, S_FSF, S_FINV,
    S_BETAPDF, S_BETACDF, S_BETASF, S_BETAINV,
    S_GAMMAPDF, S_GAMMACDF, S_GAMMASF, S_GAMMAINV,
    S_BINOMPMF, S_BINOMCDF, S_BINOMSF, S_BINOMINV,
    S_POISSONPMF, S_POISSONCDF, S_POISSONSF, S_POISSONINV,
    S_FV, S_PV, S_PMT, S_NPER, S_RATE, S_IPMT, S_PPMT, S_AMORT,
    S_NPV, S_IRR, S_XNPV, S_XIRR, S_MIRR, S_DURATION,
    S_CAGR, S_EFFECT, S_NOMINAL, S_REALRATE, S_DRAWDOWN, S_SHARPE,
    S_END
} StatFn;

const MdFn md_stats_fns[] = {
    [S_COUNT] = {"count", 1, MD_MAX_ARGS, "count(data, ...)", "Number of observations."},
    [S_SUM] = {"sum", 1, MD_MAX_ARGS, "sum(data, ...)", "Compensated sum."},
    [S_PROD] = {"prod", 1, MD_MAX_ARGS, "prod(data, ...)", "Product of observations."},
    [S_MIN] = {"min", 1, MD_MAX_ARGS, "min(data, ...)", "Smallest observation."},
    [S_MAX] = {"max", 1, MD_MAX_ARGS, "max(data, ...)", "Largest observation."},
    [S_MEAN] = {"mean", 1, MD_MAX_ARGS, "mean(data, ...)", "Arithmetic mean."},
    [S_GEOMEAN] = {"geomean", 1, MD_MAX_ARGS, "geomean(data, ...)", "Geometric mean of nonnegative data."},
    [S_HARMEAN] = {"harmean", 1, MD_MAX_ARGS, "harmean(data, ...)", "Harmonic mean of positive data."},
    [S_RMS] = {"rms", 1, MD_MAX_ARGS, "rms(data, ...)", "Root mean square."},
    [S_VARIANCE] = {"variance", 1, MD_MAX_ARGS, "variance(data, ...)", "Sample variance (n - 1)."},
    [S_VARP] = {"varp", 1, MD_MAX_ARGS, "varp(data, ...)", "Population variance."},
    [S_STDEV] = {"stdev", 1, MD_MAX_ARGS, "stdev(data, ...)", "Sample standard deviation (n - 1)."},
    [S_STDEVP] = {"stdevp", 1, MD_MAX_ARGS, "stdevp(data, ...)", "Population standard deviation."},
    [S_SEM] = {"sem", 1, MD_MAX_ARGS, "sem(data, ...)", "Standard error of the sample mean."},
    [S_SKEW] = {"skew", 1, MD_MAX_ARGS, "skew(data, ...)", "Adjusted sample skewness."},
    [S_KURTOSIS] = {"kurtosis", 1, MD_MAX_ARGS, "kurtosis(data, ...)", "Bias-corrected sample excess kurtosis."},
    [S_MEDIAN] = {"median", 1, MD_MAX_ARGS, "median(data, ...)", "Middle value or mean of the middle two."},
    [S_MODE] = {"mode", 1, MD_MAX_ARGS, "mode(data, ...)", "Most frequent value, smallest in a tie."},
    [S_IQR] = {"iqr", 1, MD_MAX_ARGS, "iqr(data, ...)", "Interquartile range."},
    [S_MAD] = {"mad", 1, MD_MAX_ARGS, "mad(data, ...)", "Median absolute deviation from the median."},
    [S_SUMMARY] = {"summary", 1, MD_MAX_ARGS, "summary(data, ...)", "Row of n, mean, sample SD, min, Q1, median, Q3, max."},
    [S_SORT] = {"sort", 1, MD_MAX_ARGS, "sort(data, ...)", "All observations in an ascending row."},
    [S_QUANTILE] = {"quantile", 2, 2, "quantile(data, p)", "Interpolated quantiles for probabilities in [0,1]."},
    [S_TRIMMEAN] = {"trimmean", 2, 2, "trimmean(data, fraction)", "Mean after trimming a fraction from each tail."},
    [S_RANKDATA] = {"rankdata", 1, 1, "rankdata(data)", "One-based ranks with ties averaged."},
    [S_ZSCORE] = {"zscore", 1, 1, "zscore(data)", "Center and divide by the sample standard deviation."},
    [S_HISTOGRAM] = {"histogram", 2, 2, "histogram(data, edges)", "Rows of lower edge, upper edge and count."},
    [S_MOVAVG] = {"movavg", 2, 2, "movavg(data, width)", "Running means for complete windows."},
    [S_EWMA] = {"ewma", 2, 2, "ewma(data, alpha)", "Exponential smoothing starting at the first value."},
    [S_WMEAN] = {"wmean", 2, 2, "wmean(data, weights)", "Weighted mean with nonnegative weights."},
    [S_WVAR] = {"wvar", 2, 2, "wvar(data, weights)", "Weighted population variance."},
    [S_COV] = {"cov", 2, 2, "cov(x, y)", "Sample covariance of paired observations."},
    [S_COVP] = {"covp", 2, 2, "covp(x, y)", "Population covariance of paired observations."},
    [S_CORR] = {"corr", 2, 2, "corr(x, y)", "Pearson correlation."},
    [S_SPEARMAN] = {"spearman", 2, 2, "spearman(x, y)", "Pearson correlation of average ranks."},
    [S_LINFIT] = {"linfit", 2, 2, "linfit(x, y)", "Least squares [slope, intercept]."},
    [S_LINPRED] = {"linpred", 3, 3, "linpred(x, y, at)", "Evaluate the fitted line at new inputs."},
    [S_THEILSEN] = {"theilsen", 2, 2, "theilsen(x, y)", "Robust median slope and median residual intercept."},
    [S_POLYFIT] = {"polyfit", 3, 3, "polyfit(x, y, degree)", "Least squares polynomial, highest power first."},
    [S_POLYVAL] = {"polyval", 2, 2, "polyval(coefficients, x)", "Evaluate a polynomial, highest power first."},
    [S_CORRMAT] = {"corrmat", 1, 1, "corrmat(matrix)", "Correlation matrix with one variable per column."},
    [S_MEANCI] = {"meanci", 1, 2, "meanci(data [, confidence])", "Two-sided Student t interval for the mean, default 0.95."},
    [S_PROPCI] = {"propci", 2, 3, "propci(k, n [, confidence])", "Wilson interval for a proportion, default 0.95."},
    [S_NORMPDF] = {"normpdf", 1, 3, "normpdf(x [, mean [, sd]])", "Normal density, default N(0,1)."},
    [S_NORMCDF] = {"normcdf", 1, 3, "normcdf(x [, mean [, sd]])", "Normal lower tail."},
    [S_NORMSF] = {"normsf", 1, 3, "normsf(x [, mean [, sd]])", "Normal upper tail."},
    [S_NORMINV] = {"norminv", 1, 3, "norminv(p [, mean [, sd]])", "Normal quantile."},
    [S_TPDF] = {"tpdf", 2, 2, "tpdf(x, df)", "Student t density."},
    [S_TCDF] = {"tcdf", 2, 2, "tcdf(x, df)", "Student t lower tail."},
    [S_TSF] = {"tsf", 2, 2, "tsf(x, df)", "Student t upper tail."},
    [S_TINV] = {"tinv", 2, 2, "tinv(p, df)", "Student t quantile."},
    [S_CHI2PDF] = {"chi2pdf", 2, 2, "chi2pdf(x, df)", "Chi-square density."},
    [S_CHI2CDF] = {"chi2cdf", 2, 2, "chi2cdf(x, df)", "Chi-square lower tail."},
    [S_CHI2SF] = {"chi2sf", 2, 2, "chi2sf(x, df)", "Chi-square upper tail."},
    [S_CHI2INV] = {"chi2inv", 2, 2, "chi2inv(p, df)", "Chi-square quantile."},
    [S_FPDF] = {"fpdf", 3, 3, "fpdf(x, df1, df2)", "F density."},
    [S_FCDF] = {"fcdf", 3, 3, "fcdf(x, df1, df2)", "F lower tail."},
    [S_FSF] = {"fsf", 3, 3, "fsf(x, df1, df2)", "F upper tail."},
    [S_FINV] = {"finv", 3, 3, "finv(p, df1, df2)", "F quantile."},
    [S_BETAPDF] = {"betapdf", 3, 3, "betapdf(x, a, b)", "Beta density on [0,1]."},
    [S_BETACDF] = {"betacdf", 3, 3, "betacdf(x, a, b)", "Beta lower tail."},
    [S_BETASF] = {"betasf", 3, 3, "betasf(x, a, b)", "Beta upper tail."},
    [S_BETAINV] = {"betainv", 3, 3, "betainv(p, a, b)", "Beta quantile."},
    [S_GAMMAPDF] = {"gammapdf", 3, 3, "gammapdf(x, shape, scale)", "Gamma density using a scale parameter."},
    [S_GAMMACDF] = {"gammacdf", 3, 3, "gammacdf(x, shape, scale)", "Gamma lower tail."},
    [S_GAMMASF] = {"gammasf", 3, 3, "gammasf(x, shape, scale)", "Gamma upper tail."},
    [S_GAMMAINV] = {"gammainv", 3, 3, "gammainv(p, shape, scale)", "Gamma quantile."},
    [S_BINOMPMF] = {"binompmf", 3, 3, "binompmf(k, n, p)", "Binomial probability at k."},
    [S_BINOMCDF] = {"binomcdf", 3, 3, "binomcdf(k, n, p)", "Binomial probability of at most k."},
    [S_BINOMSF] = {"binomsf", 3, 3, "binomsf(k, n, p)", "Binomial probability of more than k."},
    [S_BINOMINV] = {"binominv", 3, 3, "binominv(q, n, p)", "Smallest count with binomial CDF >= q."},
    [S_POISSONPMF] = {"poissonpmf", 2, 2, "poissonpmf(k, lambda)", "Poisson probability at k."},
    [S_POISSONCDF] = {"poissoncdf", 2, 2, "poissoncdf(k, lambda)", "Poisson probability of at most k."},
    [S_POISSONSF] = {"poissonsf", 2, 2, "poissonsf(k, lambda)", "Poisson probability of more than k."},
    [S_POISSONINV] = {"poissoninv", 2, 2, "poissoninv(q, lambda)", "Smallest count with Poisson CDF >= q."},
    [S_FV] = {"fv", 3, 5, "fv(rate, n, pmt [, pv, due])", "Signed future value of a level annuity."},
    [S_PV] = {"pv", 3, 5, "pv(rate, n, pmt [, fv, due])", "Signed present value of a level annuity."},
    [S_PMT] = {"pmt", 3, 5, "pmt(rate, n, pv [, fv, due])", "Signed payment each period."},
    [S_NPER] = {"nper", 3, 5, "nper(rate, pmt, pv [, fv, due])", "Number of payment periods."},
    [S_RATE] = {"rate", 3, 6, "rate(n, pmt, pv [, fv, due, guess])", "Periodic annuity rate near a guess."},
    [S_IPMT] = {"ipmt", 4, 6, "ipmt(rate, i, n, pv [, fv, due])", "Interest component of payment i."},
    [S_PPMT] = {"ppmt", 4, 6, "ppmt(rate, i, n, pv [, fv, due])", "Principal component of payment i."},
    [S_AMORT] = {"amort", 3, 5, "amort(rate, n, pv [, fv, due])", "Rows of period, payment, interest, principal and balance."},
    [S_NPV] = {"npv", 2, MD_MAX_ARGS, "npv(rate, flows, ...)", "Net present value with the first cash flow at time zero."},
    [S_IRR] = {"irr", 1, 2, "irr(flows [, guess])", "Periodic internal rate of return."},
    [S_XNPV] = {"xnpv", 3, 3, "xnpv(rate, flows, days)", "Dated net present value, actual days over 365."},
    [S_XIRR] = {"xirr", 2, 3, "xirr(flows, days [, guess])", "Annualized internal rate of return, actual days over 365."},
    [S_MIRR] = {"mirr", 3, 3, "mirr(flows, finance, reinvest)", "Modified internal rate of return."},
    [S_DURATION] = {"duration", 2, 2, "duration(rate, flows)", "Present-value-weighted time, starting at zero."},
    [S_CAGR] = {"cagr", 3, 3, "cagr(start, end, periods)", "Compound growth rate per period."},
    [S_EFFECT] = {"effect", 2, 2, "effect(nominal, frequency)", "Effective annual rate."},
    [S_NOMINAL] = {"nominal", 2, 2, "nominal(effective, frequency)", "Nominal annual rate."},
    [S_REALRATE] = {"realrate", 2, 2, "realrate(rate, inflation)", "Inflation-adjusted return."},
    [S_DRAWDOWN] = {"drawdown", 1, 1, "drawdown(values)", "Largest fractional drop from a previous peak."},
    [S_SHARPE] = {"sharpe", 1, 3, "sharpe(returns [, riskfree, frequency])", "Sample Sharpe ratio with optional annualization."},
    [S_END] = {0}
};

/* Work on private copies. Sorting and ranking never change a stored value. */
typedef struct {
    Real *x;
    size_t n;
} Series;

static int result(MdCtx *ctx, MdValue *out, Real x)
{
    if (!isfinite(x) || fabsl(x) > DBL_MAX)
        return md_fail(ctx, "The result is outside the finite real range.");
    *out = md_scalar((double)x);
    return 1;
}

static int entry(MdCtx *ctx, MdValue *out, size_t i, Real x)
{
    if (!out->data)
        return result(ctx, out, x);
    if (!isfinite(x) || fabsl(x) > DBL_MAX)
        return md_fail(ctx, "Output entry %zu is outside the finite real range.", i + 1);
    out->data[i] = (double)x;
    return 1;
}

static int same_shape(MdCtx *ctx, const MdValue *v, MdValue *out)
{
    if (v->data)
        return md_array(ctx, v->rows, v->cols, out);
    *out = md_scalar(0);
    return 1;
}

static int read_real(MdCtx *ctx, const MdValue *v, Real *x)
{
    double value;
    if (!md_real(ctx, v, &value))
        return 0;
    *x = value;
    return 1;
}

static int data_length(MdCtx *ctx, const MdValue *v, size_t *length)
{
    if (!md_unit_plain(&v->unit))
        return md_fail(ctx, "Data must be dimensionless.");
    if (v->data && (!v->rows || !v->cols || v->rows > MD_MAX_CELLS / v->cols))
        return md_fail(ctx, "Invalid dataset dimensions.");
    *length = v->data ? v->rows * v->cols : 1;
    return 1;
}

static int observation(MdCtx *ctx, const MdValue *v, size_t i, Real *x)
{
    MdNum z = v->data ? v->data[i] : v->z;
    if (cimag(z) != 0 || !isfinite(creal(z))) {
        if (!v->data)
            return md_fail(ctx, "Expected a finite real number.");
        return md_fail(ctx, "Expected a finite real number at row %zu, column %zu.",
                       i / v->cols + 1, i % v->cols + 1);
    }
    *x = creal(z);
    return 1;
}

static int collect(MdCtx *ctx, const MdValue *args, size_t argc, Series *s)
{
    size_t n = 0;
    for (size_t i = 0; i < argc; ++i) {
        size_t length;
        if (!data_length(ctx, args + i, &length))
            return 0;
        if (length > MD_MAX_CELLS - n)
            return md_fail(ctx, "A dataset can contain at most %d values.", MD_MAX_CELLS);
        n += length;
    }
    if (n == 0)
        return md_fail(ctx, "A dataset must contain at least one observation.");
    if (!md_work(ctx, 3 * n))
        return 0;
    s->n = n;
    s->x = md_alloc(ctx, n * sizeof(*s->x));
    if (!s->x)
        return 0;
    size_t k = 0;
    for (size_t i = 0; i < argc; ++i) {
        const MdValue *v = args + i;
        size_t length = v->data ? v->rows * v->cols : 1;
        for (size_t j = 0; j < length; ++j, ++k)
            if (!observation(ctx, v, j, s->x + k))
                return 0;
    }
    return 1;
}

typedef struct {
    Real sum, correction, remainder;
} Accumulator;

static Real roundoff(Real a, Real b, Real sum)
{
    return fabsl(a) >= fabsl(b) ? (a - sum) + b : (b - sum) + a;
}

static void add(Accumulator *acc, Real value)
{
    Real t = acc->sum + value;
    Real error = roundoff(acc->sum, value, t);
    acc->sum = t;
    /* A moving window can lose both its largest and second largest
       observations. Retain the roundoff of the correction as well. */
    if (error != 0) {
        t = acc->correction + error;
        acc->remainder += roundoff(acc->correction, error, t);
        acc->correction = t;
    }
}

static Real finish_sum(Accumulator acc, Real *error)
{
    Real high = acc.sum + acc.correction;
    Real residual = roundoff(acc.sum, acc.correction, high);
    Real low = residual + acc.remainder;
    Real value = high + low;
    *error = roundoff(high, low, value) + roundoff(residual, acc.remainder, low);
    return value;
}

static Real total(Accumulator acc)
{
    Real error;
    Real value = finish_sum(acc, &error);
    return value + error;
}

/* Retain the low part of a mean falling between nearby observations.
   Combine the sum first, as its two largest components can cancel. */
static Real average(Accumulator sum, size_t n, Real *correction)
{
    Real error;
    Real value = finish_sum(sum, &error);
    Real mean = value / n;
    Real residual = (fmal(-(Real)n, mean, value) + error) / n;
    if (!correction)
        return mean + residual;
    *correction = residual;
    return mean;
}

/* Scaling by powers of two preserves the spacing of nearby observations. */
static Real binary_scale(Real largest)
{
    int exponent;
    if (largest == 0)
        return 1;
    frexpl(largest, &exponent);
    return ldexpl(1, exponent - 1);
}

static Real scale_of(Series s)
{
    Real largest = 0;
    for (size_t i = 0; i < s.n; ++i)
        largest = fmaxl(largest, fabsl(s.x[i]));
    return binary_scale(largest);
}

static Accumulator scaled_sum(Series s, Real scale)
{
    Accumulator acc = {0};
    for (size_t i = 0; i < s.n; ++i)
        add(&acc, s.x[i] / scale);
    return acc;
}

/* Sums need only enough headroom for n terms. Scaling to the largest
   observation can otherwise erase smaller entries in later windows. */
static Real sum_scale(Series s, size_t n)
{
    if (n == 1 || LDBL_MAX / n >= DBL_MAX)
        return 1;
    Real scale = 1;
    if (scale_of(s) > LDBL_MAX / (2 * n))
        while (scale < 2 * n)
            scale *= 2;
    return scale;
}

typedef struct {
    Real scale, mean, correction, ss;
} Moments;

static Real deviation(Moments m, Real x)
{
    return (x / m.scale - m.mean) - m.correction;
}

static Moments moments(Series s)
{
    Moments m = {0};
    m.scale = scale_of(s);
    size_t distinct = 1;
    while (distinct < s.n && s.x[distinct] == s.x[0])
        ++distinct;
    if (distinct == s.n) {
        m.mean = s.x[0] / m.scale;
        return m;
    }
    m.mean = average(scaled_sum(s, m.scale), s.n, &m.correction);
    Accumulator ss = {0};
    for (size_t i = 0; i < s.n; ++i) {
        Real dx = deviation(m, s.x[i]);
        add(&ss, dx * dx);
    }
    m.ss = total(ss);
    return m;
}

static Real blend(Real a, Real b, Real t)
{
    if (t == 0 || a == b)
        return a;
    if (t == 1)
        return b;
    if ((a < 0) != (b < 0)) {
        Real right = t * b;
        Real correction = fmal(t, b, -right) + a * roundoff(1, -t, 1 - t);
        return fmal(1 - t, a, right) + correction;
    }
    return t <= 0.5L ? fmal(t, b - a, a) : fmal(1 - t, a - b, b);
}

static int compare_reals(const void *left, const void *right)
{
    Real a = *(const Real *)left, b = *(const Real *)right;
    return (a > b) - (a < b);
}

static int sort_series(MdCtx *ctx, Series s)
{
    size_t levels = 1;
    for (size_t m = s.n; m > 1; m >>= 1)
        ++levels;
    if (!md_work(ctx, s.n * levels))
        return 0;
    qsort(s.x, s.n, sizeof(*s.x), compare_reals);
    return 1;
}

static Real quantile(Series sorted, Real p)
{
    Real pos = p * (sorted.n - 1);
    size_t low = (size_t)pos;
    if (low == sorted.n - 1)
        return sorted.x[low];
    return blend(sorted.x[low], sorted.x[low + 1], pos - low);
}

static int product_of(MdCtx *ctx, Series s, MdValue *out)
{
    /* Carry the exponent separately so large and small factors can cancel. */
    Real fraction = 1;
    long long exponent = 0;
    for (size_t i = 0; i < s.n; ++i) {
        if (s.x[i] == 0)
            return result(ctx, out, 0);
        int a, b;
        Real f = frexpl(s.x[i], &a);
        fraction = frexpl(fraction * f, &b);
        exponent += a + b;
    }
    /* Match product(expr, k, lo, hi) at the binary64 range boundaries. */
    if (exponent > DBL_MAX_EXP)
        return md_fail(ctx, "Product exceeds the finite real range.");
    if (exponent < DBL_MIN_EXP - DBL_MANT_DIG)
        return md_fail(ctx, "Product is too small to represent.");
    Real value = ldexpl(fraction, (int)exponent);
    if (fabsl(value) <= DBL_MAX && (double)value == 0)
        return md_fail(ctx, "Product is too small to represent.");
    return result(ctx, out, value);
}

static int basic_measure(MdCtx *ctx, StatFn fn, Series s, MdValue *out)
{
    if (fn == S_COUNT)
        return result(ctx, out, s.n);
    if (fn == S_PROD)
        return product_of(ctx, s, out);
    if (fn == S_SUM || fn == S_MEAN || fn == S_RMS) {
        if (fn == S_RMS) {
            Real scale = scale_of(s);
            Accumulator squares = {0};
            for (size_t i = 0; i < s.n; ++i) {
                Real x = s.x[i] / scale;
                add(&squares, x * x);
            }
            return result(ctx, out, scale * sqrtl(average(squares, s.n, NULL)));
        }
        Real scale = sum_scale(s, s.n);
        Accumulator sum = scaled_sum(s, scale);
        return result(ctx, out, (fn == S_MEAN ? average(sum, s.n, NULL) : total(sum)) * scale);
    }

    Real low = s.x[0], high = s.x[0];
    for (size_t i = 1; i < s.n; ++i) {
        low = fminl(low, s.x[i]);
        high = fmaxl(high, s.x[i]);
    }
    if (fn == S_MIN || fn == S_MAX)
        return result(ctx, out, fn == S_MIN ? low : high);
    if (fn == S_GEOMEAN && low < 0)
        return md_fail(ctx, "geomean requires nonnegative observations.");
    if (fn == S_HARMEAN && low <= 0)
        return md_fail(ctx, "harmean requires positive observations.");
    if (low == high || low == 0)
        return result(ctx, out, low);
    Accumulator acc = {0};
    for (size_t i = 0; i < s.n; ++i)
        add(&acc, fn == S_GEOMEAN ? logl(s.x[i]) : low / s.x[i]);
    Real value = fn == S_GEOMEAN ? expl(total(acc) / s.n) : low * (s.n / total(acc));
    return result(ctx, out, fmaxl(low, fminl(high, value)));
}

static int dispersion(MdCtx *ctx, StatFn fn, Series s, MdValue *out)
{
    int population = fn == S_VARP || fn == S_STDEVP;
    size_t minimum = population ? 1 : fn == S_SKEW ? 3 : fn == S_KURTOSIS ? 4 : 2;
    if (s.n < minimum)
        return md_fail(ctx, "%s needs at least %zu observations.", md_stats_fns[fn].name, minimum);
    Moments m = moments(s);
    Real n = s.n;
    Real variance = m.ss / (population ? n : n - 1);
    if (fn == S_VARIANCE || fn == S_VARP)
        return result(ctx, out, ldexpl(variance, 2 * ilogbl(m.scale)));
    Real sd = sqrtl(variance);
    if (fn == S_SKEW || fn == S_KURTOSIS) {
        if (sd == 0)
            return md_fail(ctx, "%s is undefined for constant data.", md_stats_fns[fn].name);
        Accumulator powers = {0};
        for (size_t i = 0; i < s.n; ++i) {
            Real z = deviation(m, s.x[i]) / sd;
            add(&powers, fn == S_SKEW ? z * z * z : (z * z) * (z * z));
        }
        if (fn == S_SKEW)
            return result(ctx, out, n * total(powers) / ((n - 1) * (n - 2)));
        Real fourth = n * (n + 1) * total(powers) / (n - 1);
        return result(ctx, out, (fourth - 3 * (n - 1) * (n - 1)) / ((n - 2) * (n - 3)));
    }
    if (fn == S_SEM)
        return result(ctx, out, m.scale * (sd / sqrtl(n)));
    return result(ctx, out, sd * m.scale);
}

static int ordered_measure(MdCtx *ctx, StatFn fn, Series s, MdValue *out)
{
    if (!sort_series(ctx, s))
        return 0;
    if (fn == S_SORT) {
        if (!md_array(ctx, 1, s.n, out))
            return 0;
        for (size_t i = 0; i < s.n; ++i)
            out->data[i] = (double)s.x[i];
        return 1;
    }
    if (fn == S_MODE) {
        size_t longest = 0;
        Real value = 0;
        for (size_t i = 0, j; i < s.n; i = j) {
            j = i + 1;
            while (j < s.n && s.x[j] == s.x[i])
                ++j;
            if (j - i > longest) {
                longest = j - i;
                value = s.x[i];
            }
        }
        return result(ctx, out, value);
    }
    Real median = quantile(s, 0.5L);
    if (fn == S_MEDIAN)
        return result(ctx, out, median);
    if (fn == S_MAD) {
        Real scale = scale_of(s);
        for (size_t i = 0; i < s.n; ++i)
            s.x[i] = fabsl(s.x[i] / scale - median / scale);
        return sort_series(ctx, s) && result(ctx, out, quantile(s, 0.5L) * scale);
    }
    Real q1 = quantile(s, 0.25L), q3 = quantile(s, 0.75L);
    if (fn == S_IQR)
        return result(ctx, out, q3 - q1);
    if (s.n < 2)
        return md_fail(ctx, "summary needs at least two values for the sample standard deviation.");
    Moments m = moments(s);
    Real values[] = {(Real)s.n, (m.mean + m.correction) * m.scale,
                     sqrtl(m.ss / (s.n - 1)) * m.scale,
                     s.x[0], q1, median, q3, s.x[s.n - 1]};
    if (!md_array(ctx, 1, 8, out))
        return 0;
    for (size_t i = 0; i < 8; ++i)
        if (!entry(ctx, out, i, values[i]))
            return 0;
    return 1;
}

typedef struct {
    Real value;
    size_t index;
} Ranked;

static int compare_ranked(const void *left, const void *right)
{
    const Ranked *a = left, *b = right;
    return (a->value > b->value) - (a->value < b->value);
}

static int rank_series(MdCtx *ctx, Series s)
{
    if (!md_work(ctx, 18 * s.n))
        return 0;
    Ranked *pairs = md_alloc(ctx, s.n * sizeof(*pairs));
    if (!pairs)
        return 0;
    for (size_t i = 0; i < s.n; ++i)
        pairs[i] = (Ranked){s.x[i], i};
    qsort(pairs, s.n, sizeof(*pairs), compare_ranked);
    for (size_t i = 0, j; i < s.n; i = j) {
        j = i + 1;
        while (j < s.n && pairs[j].value == pairs[i].value)
            ++j;
        Real rank = (i + 1 + j) / 2.0L;
        for (size_t k = i; k < j; ++k)
            s.x[pairs[k].index] = rank;
    }
    return 1;
}

static int histogram(MdCtx *ctx, Series s, Series edges, MdValue *out)
{
    if (edges.n < 2 || edges.n - 1 > MD_MAX_CELLS / 3)
        return md_fail(ctx, "histogram needs 2 to %d edges.", MD_MAX_CELLS / 3 + 1);
    size_t bins = edges.n - 1;
    for (size_t i = 0; i < bins; ++i)
        if (edges.x[i] >= edges.x[i + 1])
            return md_fail(ctx, "Histogram edges must be strictly increasing.");
    if (!md_array(ctx, bins, 3, out) || !md_work(ctx, s.n * 16))
        return 0;
    for (size_t i = 0; i < bins; ++i) {
        out->data[i * 3] = (double)edges.x[i];
        out->data[i * 3 + 1] = (double)edges.x[i + 1];
    }
    for (size_t i = 0; i < s.n; ++i) {
        Real x = s.x[i];
        if (x < edges.x[0] || x > edges.x[bins])
            continue;
        size_t lo = 0, hi = bins;
        while (hi - lo > 1) {
            size_t mid = lo + (hi - lo) / 2;
            if (x < edges.x[mid])
                hi = mid;
            else
                lo = mid;
        }
        out->data[lo * 3 + 2] += 1;
    }
    return 1;
}

static int transform(MdCtx *ctx, StatFn fn, const MdValue *args, Series s, MdValue *out)
{
    if (fn == S_HISTOGRAM) {
        Series edges;
        return collect(ctx, args + 1, 1, &edges) && histogram(ctx, s, edges, out);
    }
    if (fn == S_QUANTILE) {
        Series p;
        if (!collect(ctx, args + 1, 1, &p))
            return 0;
        for (size_t i = 0; i < p.n; ++i)
            if (p.x[i] < 0 || p.x[i] > 1)
                return md_fail(ctx, "Quantile probability %zu must lie in [0,1].", i + 1);
        if (!sort_series(ctx, s) || !same_shape(ctx, args + 1, out))
            return 0;
        for (size_t i = 0; i < p.n; ++i) {
            if (!entry(ctx, out, i, quantile(s, p.x[i])))
                return 0;
        }
        return 1;
    }
    if (fn == S_TRIMMEAN) {
        Real fraction;
        if (!read_real(ctx, args + 1, &fraction))
            return 0;
        if (fraction < 0 || fraction >= 0.5L)
            return md_fail(ctx, "Trim a fraction from 0 up to, but excluding, 0.5 per tail.");
        size_t cut = (size_t)((double)fraction * (double)s.n);
        if (cut && !sort_series(ctx, s))
            return 0;
        Series middle = {s.x + cut, s.n - 2 * cut};
        return basic_measure(ctx, S_MEAN, middle, out);
    }
    if (fn == S_MOVAVG) {
        long long width;
        if (!md_integer(ctx, args + 1, 1, (long long)s.n, &width))
            return 0;
        size_t w = (size_t)width;
        if (!md_array(ctx, 1, s.n - w + 1, out))
            return 0;
        Real scale = sum_scale(s, w);
        Accumulator window = {0};
        for (size_t i = 0; i + w <= s.n; ++i) {
            /* Rebuild once per window length to bound accumulated error. */
            if (i % w == 0) {
                window = (Accumulator){0};
                for (size_t j = 0; j < w; ++j)
                    add(&window, s.x[i + j] / scale);
            } else {
                add(&window, -s.x[i - 1] / scale);
                add(&window, s.x[i + w - 1] / scale);
            }
            if (!entry(ctx, out, i, scale * average(window, w, NULL)))
                return 0;
        }
        return 1;
    }
    if (!same_shape(ctx, args, out))
        return 0;
    if (fn == S_RANKDATA) {
        if (!rank_series(ctx, s))
            return 0;
    } else if (fn == S_ZSCORE) {
        Moments m = moments(s);
        if (s.n < 2 || m.ss == 0)
            return md_fail(ctx, "zscore needs at least two distinct values.");
        Real sd = sqrtl(m.ss / (s.n - 1));
        for (size_t i = 0; i < s.n; ++i)
            s.x[i] = deviation(m, s.x[i]) / sd;
    } else {
        Real alpha;
        if (!read_real(ctx, args + 1, &alpha))
            return 0;
        if (alpha <= 0 || alpha > 1)
            return md_fail(ctx, "ewma requires 0 < alpha <= 1.");
        for (size_t i = 1; i < s.n; ++i)
            s.x[i] = blend(s.x[i - 1], s.x[i], alpha);
    }
    for (size_t i = 0; i < s.n; ++i)
        if (!entry(ctx, out, i, s.x[i]))
            return 0;
    return 1;
}

static int pair_result(MdCtx *ctx, MdValue *out, Real first, Real second)
{
    return md_array(ctx, 1, 2, out) &&
           entry(ctx, out, 0, first) && entry(ctx, out, 1, second);
}

static int weighted(MdCtx *ctx, StatFn fn, Series x, Series weights, MdValue *out)
{
    Real max_weight = 0, lo = INFINITY, hi = -INFINITY;
    for (size_t i = 0; i < x.n; ++i) {
        if (weights.x[i] < 0)
            return md_fail(ctx, "Weights must be nonnegative.");
        if (weights.x[i] == 0)
            continue;
        lo = fminl(lo, x.x[i]);
        hi = fmaxl(hi, x.x[i]);
        max_weight = fmaxl(max_weight, weights.x[i]);
    }
    if (max_weight == 0)
        return md_fail(ctx, "At least one weight must be positive.");
    if (lo == hi)
        return result(ctx, out, fn == S_WMEAN ? lo : 0);
    Real scale = binary_scale(fmaxl(fabsl(lo), fabsl(hi)));
    Real weight_scale = binary_scale(max_weight);
    Accumulator sum = {0}, weighted_sum = {0};
    for (size_t i = 0; i < x.n; ++i) {
        if (weights.x[i] == 0)
            continue;
        x.x[i] /= scale;
        weights.x[i] /= weight_scale;
        add(&sum, weights.x[i]);
        Real product = x.x[i] * weights.x[i];
        add(&weighted_sum, product);
        add(&weighted_sum, fmal(x.x[i], weights.x[i], -product));
    }
    Real weight = total(sum), mean = total(weighted_sum) / weight;
    if (fn == S_WMEAN)
        return result(ctx, out, fmaxl(lo, fminl(hi, mean * scale)));
    Accumulator residual = {0}, ss = {0};
    for (size_t i = 0; i < x.n; ++i)
        if (weights.x[i] != 0)
            add(&residual, weights.x[i] * (x.x[i] - mean));
    Real correction = total(residual) / weight;
    for (size_t i = 0; i < x.n; ++i) {
        if (weights.x[i] == 0)
            continue;
        Real dx = (x.x[i] - mean) - correction;
        add(&ss, weights.x[i] * dx * dx);
    }
    return result(ctx, out, ldexpl(total(ss) / weight, 2 * ilogbl(scale)));
}

static Real correlation(Real r)
{
    return fminl(1, fmaxl(-1, r));
}

static int paired(MdCtx *ctx, StatFn fn, Series x, Series y, const MdValue *at, MdValue *out)
{
    if (fn == S_SPEARMAN && (!rank_series(ctx, x) || !rank_series(ctx, y)))
        return 0;
    if (x.n < 2 && fn != S_COVP)
        return md_fail(ctx, "%s needs at least two pairs.", md_stats_fns[fn].name);
    Moments a = moments(x), b = moments(y);
    Accumulator cross = {0};
    for (size_t i = 0; i < x.n; ++i)
        add(&cross, deviation(a, x.x[i]) * deviation(b, y.x[i]));
    Real xy = total(cross);
    if (fn == S_COV || fn == S_COVP) {
        size_t divisor = fn == S_COV ? x.n - 1 : x.n;
        return result(ctx, out, ldexpl(xy / divisor, ilogbl(a.scale) + ilogbl(b.scale)));
    }
    if (fn == S_CORR || fn == S_SPEARMAN) {
        if (a.ss == 0 || b.ss == 0)
            return md_fail(ctx, "Correlation requires variation in both inputs.");
        return result(ctx, out, correlation(xy / sqrtl(a.ss) / sqrtl(b.ss)));
    }
    if (a.ss == 0)
        return md_fail(ctx, "Line fitting requires at least two distinct x values.");
    Real slope = xy / a.ss;
    if (fn == S_LINFIT) {
        Real intercept = fmal(-slope, a.mean, b.mean)
                       + fmal(-slope, a.correction, b.correction);
        return pair_result(ctx, out, ldexpl(slope, ilogbl(b.scale) - ilogbl(a.scale)),
                           intercept * b.scale);
    }
    Series points;
    if (!collect(ctx, at, 1, &points) || !same_shape(ctx, at, out))
        return 0;
    for (size_t i = 0; i < points.n; ++i) {
        Real fitted = slope == 0 ? b.mean + b.correction
                                 : fmal(slope, deviation(a, points.x[i]), b.mean) + b.correction;
        if (!entry(ctx, out, i, fitted * b.scale))
            return 0;
    }
    return 1;
}

static int theil_sen(MdCtx *ctx, Series x, Series y, MdValue *out)
{
    if (x.n < 2 || x.n > 360)
        return md_fail(ctx, "theilsen accepts 2 to 360 pairs.");
    size_t capacity = x.n * (x.n - 1) / 2;
    if (!md_work(ctx, capacity * 3))
        return 0;
    Series slopes = {md_alloc(ctx, capacity * sizeof(Real)), 0};
    if (!slopes.x)
        return 0;
    Real sx = scale_of(x), sy = scale_of(y);
    for (size_t i = 0; i < x.n; ++i) {
        x.x[i] /= sx;
        y.x[i] /= sy;
        for (size_t j = 0; j < i; ++j)
            if (x.x[i] != x.x[j])
                slopes.x[slopes.n++] = (y.x[i] - y.x[j]) / (x.x[i] - x.x[j]);
    }
    if (!slopes.n)
        return md_fail(ctx, "theilsen needs at least two distinct x values.");
    if (!sort_series(ctx, slopes))
        return 0;
    Real slope = quantile(slopes, 0.5L);
    if (!isfinite(slope))
        return md_fail(ctx, "The Theil-Sen slope exceeds working precision.");
    for (size_t i = 0; i < x.n; ++i)
        y.x[i] = fmal(-slope, x.x[i], y.x[i]);
    if (!sort_series(ctx, y))
        return 0;
    return pair_result(ctx, out, ldexpl(slope, ilogbl(sy) - ilogbl(sx)),
                       quantile(y, 0.5L) * sy);
}

static Real dot_product(const Real *x, const Real *y, size_t length)
{
    Accumulator acc = {0};
    for (size_t i = 0; i < length; ++i)
        add(&acc, x[i] * y[i]);
    return total(acc);
}

static int correlation_matrix(MdCtx *ctx, const MdValue *v, Series s, MdValue *out)
{
    size_t n = v->rows, p = v->cols;
    if (!v->data || n < 2 || !p)
        return md_fail(ctx, "corrmat needs at least two observations per column.");
    if (p > MD_MAX_CELLS / p)
        return md_fail(ctx, "The requested correlation matrix is too large.");
    if (!md_work(ctx, s.n * (p + 6)) || !md_array(ctx, p, p, out))
        return 0;
    Real *columns = md_alloc(ctx, s.n * sizeof(*columns));
    if (!columns)
        return 0;
    for (size_t j = 0; j < p; ++j) {
        Series col = {columns + j * n, n};
        for (size_t i = 0; i < n; ++i)
            col.x[i] = s.x[i * p + j];
        Moments m = moments(col);
        if (m.ss == 0)
            return md_fail(ctx, "Column %zu is constant and has undefined correlations.", j + 1);
        Real norm = sqrtl(m.ss);
        for (size_t i = 0; i < n; ++i)
            col.x[i] = deviation(m, col.x[i]) / norm;
        out->data[j * p + j] = 1;
        for (size_t k = 0; k < j; ++k) {
            Real r = correlation(dot_product(col.x, columns + k * n, n));
            out->data[j * p + k] = out->data[k * p + j] = (double)r;
        }
    }
    return 1;
}

#define MAX_DEGREE 12

static int poly_fit(MdCtx *ctx, Series x, Series y, const MdValue *degree_arg, MdValue *out)
{
    long long degree;
    if (!md_integer(ctx, degree_arg, 0, MAX_DEGREE, &degree))
        return 0;
    size_t n = x.n, p = (size_t)degree + 1;
    if (n < p)
        return md_fail(ctx, "A degree %lld polynomial needs at least %zu pairs.", degree, p);
    if (degree == 1)
        return paired(ctx, S_LINFIT, x, y, NULL, out);
    if (!md_work(ctx, n * (2 * p * p + 5 * p + 3)) || !md_array(ctx, 1, p, out))
        return 0;
    if (degree == 0) {
        Real scale = sum_scale(y, n);
        return entry(ctx, out, 0, scale * average(scaled_sum(y, scale), n, NULL));
    }
    Moments response = moments(y);
    Real sy = response.scale;
    Real sx = scale_of(x);
    Real lo = x.x[0] / sx, hi = lo;
    for (size_t i = 1; i < n; ++i) {
        lo = fminl(lo, x.x[i] / sx);
        hi = fmaxl(hi, x.x[i] / sx);
    }
    if (hi == lo)
        return md_fail(ctx, "polyfit needs distinct x values.");
    Real center = (hi + lo) / 2;
    Real radius = fmaxl(hi - center, center - lo);

    /* Column-major powers of the centered abscissas, all in [-1,1]. */
    Real *a = md_alloc(ctx, n * p * sizeof(*a));
    if (!a)
        return 0;
    for (size_t i = 0; i < n; ++i) {
        Real t = (x.x[i] / sx - center) / radius;
        a[i] = 1;
        for (size_t j = 1; j < p; ++j)
            a[j * n + i] = t * a[(j - 1) * n + i];
        y.x[i] = deviation(response, y.x[i]);
    }

    /* Apply the Householder reflections to the design matrix and the response. */
    Real tolerance = 64 * DBL_EPSILON * p * sqrtl(n);
    for (size_t j = 0; j < p; ++j) {
        Real *v = a + j * n + j;
        Real norm = sqrtl(dot_product(v, v, n - j));
        if (norm <= tolerance)
            return md_fail(ctx, "The polynomial fit is rank deficient. Try a smaller degree.");
        Real diagonal = -copysignl(norm, v[0]);
        v[0] -= diagonal;
        Real denominator = -diagonal * v[0];
        for (size_t k = j + 1; k <= p; ++k) {
            Real *target = (k == p ? y.x : a + k * n) + j;
            Real factor = dot_product(v, target, n - j) / denominator;
            for (size_t i = 0; i < n - j; ++i)
                target[i] = fmal(-factor, v[i], target[i]);
        }
        v[0] = diagonal;
    }
    for (size_t j = p; j-- > 0;) {
        for (size_t k = j + 1; k < p; ++k)
            y.x[j] = fmal(-a[k * n + j], y.x[k], y.x[j]);
        y.x[j] /= a[j * n + j];
    }
    y.x[0] = (y.x[0] + response.mean) + response.correction;

    /* Compose with (x/sx - center)/radius by Horner's rule. */
    Real coef[MAX_DEGREE + 1] = {0};
    coef[0] = y.x[p - 1];
    for (size_t d = 1; d < p; ++d) {
        for (size_t k = d; k > 0; --k)
            coef[k] = fmal(-center, coef[k], coef[k - 1]) / radius;
        coef[0] = fmal(-center / radius, coef[0], y.x[p - 1 - d]);
    }
    for (size_t j = 0; j < p; ++j) {
        int exponent = ilogbl(sy) - (int)j * ilogbl(sx);
        if (!entry(ctx, out, p - 1 - j, ldexpl(coef[j], exponent)))
            return 0;
    }
    return 1;
}

static int fit_or_compare(MdCtx *ctx, StatFn fn, const MdValue *args, MdValue *out)
{
    Series x, y;
    if (!collect(ctx, args, 1, &x))
        return 0;
    if (fn == S_CORRMAT)
        return correlation_matrix(ctx, args, x, out);
    if (!collect(ctx, args + 1, 1, &y))
        return 0;
    if (fn == S_POLYVAL) {
        if (x.n > SIZE_MAX / y.n)
            return md_fail(ctx, "Too many polynomial evaluations.");
        if (!md_work(ctx, x.n * y.n) || !same_shape(ctx, args + 1, out))
            return 0;
        for (size_t i = 0; i < y.n; ++i) {
            Real value = x.x[0];
            for (size_t j = 1; j < x.n; ++j)
                value = fmal(value, y.x[i], x.x[j]);
            if (!entry(ctx, out, i, value))
                return 0;
        }
        return 1;
    }
    if (x.n != y.n)
        return md_fail(ctx, "%s needs inputs of equal length.", md_stats_fns[fn].name);
    if (fn == S_WMEAN || fn == S_WVAR)
        return weighted(ctx, fn, x, y, out);
    if (fn == S_THEILSEN)
        return theil_sen(ctx, x, y, out);
    if (fn == S_POLYFIT)
        return poly_fit(ctx, x, y, args + 2, out);
    return paired(ctx, fn, x, y, fn == S_LINPRED ? args + 2 : NULL, out);
}

/* Probability calculations keep the requested tail in log space. */
static const Real log_sqrt_2pi = 0.91893853320467274178032973640561764L;
static const Real sqrt_2 = 1.41421356237309504880168872420969808L;
static const Real log_2 = 0.69314718055994530941723212145817657L;

static Real log_complement(Real log_p)
{
    if (log_p >= 0)
        return -INFINITY;
    return log_p < -log_2 ? log1pl(-expl(log_p)) : logl(-expm1l(log_p));
}

static Real softplus(Real x)
{
    return x > 0 ? x + log1pl(expl(-x)) : log1pl(expl(x));
}

static Real log1p_minus_x(Real x)
{
    if (fabsl(x) > 0.03125L)
        return log1pl(x) - x;
    Real h = 0;
    for (int k = 16; k >= 2; --k)
        h = 1.0L / k - x * h;
    return -x * x * h;
}

/* Remainder in log Gamma for arguments of at least 16. */
static Real stirling(Real x)
{
    Real inverse = 1 / x;
    Real z = inverse * inverse;
    Real p = 1.0L / 156;
    p = -691.0L / 360360 + z * p;
    p = 1.0L / 1188 + z * p;
    p = -1.0L / 1680 + z * p;
    p = 1.0L / 1260 + z * p;
    p = -1.0L / 360 + z * p;
    return (1.0L / 12 + z * p) / x;
}

long double md_positive_log_gamma(long double x)
{
    if (!(x > 0))
        return x == 0 ? INFINITY : NAN;
    if (!isfinite(x))
        return x;
    if (x == 1 || x == 2)
        return 0;
    /* log Gamma(1+u) = -EulerGamma*u + sum((-u)^k*zeta(k)/k, k>=2).
       Taking the log of a rounded gamma near either zero of log Gamma
       can erase the entire result. Use the recurrence at x near 2. */
    Real u = x < 1.5L ? x - 1 : x - 2;
    if (fabsl(u) <= 1.0L / 128) {
        static const Real coefficients[] = {
            -0.57721566490153286060651209008240243L,
             0.82246703342411321823620758332301259L,
            -0.40068563438653142846657938717048333L,
             0.27058080842778454787900092413529198L,
            -0.20738555102867398526627309729140683L,
             0.16955717699740818995241965496515342L,
            -0.14404989676884611811997107854997097L,
             0.12550966952474304242233565481358156L,
            -0.11133426586956469049087252991471245L,
             0.10009945751278180853371459589003190L
        };
        Real series = 0;
        for (size_t i = sizeof(coefficients) / sizeof(*coefficients); i-- > 0;)
            series = fmal(series, u, coefficients[i]);
        return fmal(u, series, x < 1.5L ? 0 : log1pl(u));
    }
    if (x < 0.5L)
        return md_positive_log_gamma(1 + x) - logl(x);
    if (x < 16)
        return logl(tgammal(x));
    return fmal(x - 0.5L, logl(x), -x) + log_sqrt_2pi + stirling(x);
}

/* Shared with beta(a,b), whose positive arguments can be much larger
   than the shape parameters allowed for probability distributions. */
long double md_log_beta(long double a, long double b)
{
    if (!(a > 0 && b > 0))
        return NAN;
    if (a == 1 || b == 1)
        return -logl(a == 1 ? b : a);
    Real small = fminl(a, b), large = fmaxl(a, b);
    Real n = large > LDBL_MAX - small ? INFINITY : large + small;
    if (small >= 16) {
        Real log_n = isfinite(n) ? logl(n) : logl(large) + log1pl(small / large);
        return log_sqrt_2pi - 0.5L * log_n
             - (a - 0.5L) * log1pl(b / a) - (b - 0.5L) * log1pl(a / b)
             + stirling(a) + stirling(b) - stirling(n);
    }
    if (large >= 16)
        return md_positive_log_gamma(small) - small * logl(large) + small
             - (n - 0.5L) * log1pl(small / large) + stirling(large) - stirling(n);
    return md_positive_log_gamma(a) + md_positive_log_gamma(b) - md_positive_log_gamma(n);
}

/* log(x^a (1-x)^b / B(a,b)). Close to the mode, cancel the
   linear terms analytically before multiplying by a large shape. */
static Real beta_kernel(Real a, Real b, Real log_x, Real log_y)
{
    if (a < 16 || b < 16)
        return a * log_x + b * log_y - md_log_beta(a, b);
    Real n = a + b;
    Real d = log_x < log_y ? fmal(n, expl(log_x), -a) : fmal(-n, expl(log_y), b);
    Real dev;
    if (fabsl(d) <= 0.25L * fminl(a, b))
        dev = a * log1p_minus_x(d / a) + b * log1p_minus_x(-d / b);
    else
        dev = a * (log_x + log1pl(b / a)) + b * (log_y + log1pl(a / b));
    return dev + 0.5L * logl(a * b / n) - log_sqrt_2pi
         - stirling(a) - stirling(b) + stirling(n);
}

static Real gamma_kernel(Real a, Real x, Real log_x)
{
    if (a >= 16 && fabsl(x - a) <= 0.5L * a)
        return a * log1p_minus_x((x - a) / a) + 0.5L * logl(a)
             - log_sqrt_2pi - stirling(a);
    return a * log_x - x - md_positive_log_gamma(a);
}

static Real safe_divisor(Real x)
{
    const Real tiny = LDBL_MIN / LDBL_EPSILON;
    return fabsl(x) < tiny ? copysignl(tiny, x) : x;
}

static int tail_result(MdCtx *ctx, Real value, int complement, Real *answer)
{
    if (isnan(value) || value > 1e-10L)
        return md_fail(ctx, "Could not resolve this probability to working precision.");
    *answer = complement ? log_complement(value) : fminl(0, value);
    return 1;
}

/* Evaluate the regularized incomplete beta at x given log(x/(1-x)).
   Swapping shapes and negating the log odds preserves tiny upper tails. */
static int beta_tail(MdCtx *ctx, Real a, Real b, Real odds, int upper, Real *answer)
{
    if (a == b && odds == 0) {
        *answer = -log_2;
        return 1;
    }
    /* I_x(a,1) = x^a and I_x(1,b) = 1 - (1-x)^b. */
    if (b == 1)
        return tail_result(ctx, -a * softplus(-odds), upper, answer);
    if (a == 1)
        return tail_result(ctx, -b * softplus(odds), !upper, answer);
    int swap = odds > log1pl(a) - log1pl(b);
    if (swap) {
        Real tmp = a;
        a = b;
        b = tmp;
        odds = -odds;
    }
    Real log_x = -softplus(-odds), log_y = -softplus(odds);
    Real x = expl(log_x);
    Real c = 1, d = 1 / safe_divisor(1 - (a + b) * x / (a + 1));
    Real h = d;
    for (int k = 1; k <= 16384; ++k) {
        if (k % 32 == 1 && !md_work(ctx, 128))
            return 0;
        Real t = a + 2 * k;
        Real r = k * (b - k) * x / ((t - 1) * t);
        d = 1 / safe_divisor(1 + r * d);
        c = safe_divisor(1 + r / c);
        h *= d * c;
        r = -(a + k) * (a + b + k) * x / (t * (t + 1));
        d = 1 / safe_divisor(1 + r * d);
        c = safe_divisor(1 + r / c);
        Real delta = d * c;
        h *= delta;
        if (fabsl(delta - 1) <= 16 * LDBL_EPSILON) {
            Real value = beta_kernel(a, b, log_x, log_y) + logl(h / a);
            return tail_result(ctx, value, upper != swap, answer);
        }
    }
    return md_fail(ctx, "The incomplete beta fraction did not converge.");
}

/* Series for P and continued fraction for Q, chosen by the argument. */
static int gamma_tail(MdCtx *ctx, Real a, Real log_x, int upper, Real *answer)
{
    if (log_x >= logl(DBL_MAX))
        return tail_result(ctx, -INFINITY, !upper, answer);
    Real x = expl(log_x);
    if (a == 1) {
        *answer = upper ? -x : x == 0 ? log_x : log_complement(-x);
        return 1;
    }
    Real kernel = gamma_kernel(a, x, log_x);
    if (x < a + 1) {
        Real term = 1, sum = 1;
        for (int k = 1; k <= 32768; ++k) {
            if (k % 32 == 1 && !md_work(ctx, 64))
                return 0;
            term *= x / (a + k);
            sum += term;
            if (term <= sum * 4 * LDBL_EPSILON)
                return tail_result(ctx, kernel + logl(sum / a), upper, answer);
        }
    } else {
        Real b = x - a + 1, c = LDBL_EPSILON / LDBL_MIN, d = 1 / b, h = d;
        for (int k = 1; k <= 32768; ++k) {
            if (k % 32 == 1 && !md_work(ctx, 96))
                return 0;
            Real r = k * (a - k);
            b += 2;
            d = 1 / safe_divisor(b + r * d);
            c = safe_divisor(b + r / c);
            Real delta = c * d;
            h *= delta;
            if (fabsl(delta - 1) <= 16 * LDBL_EPSILON)
                return tail_result(ctx, kernel + logl(h), !upper, answer);
        }
    }
    return md_fail(ctx, "The incomplete gamma calculation did not converge.");
}

/* Matching four-function blocks in the catalog above. */
typedef enum { NORMAL, STUDENT, CHI_SQUARE, FISHER, BETA_LAW, GAMMA_LAW } Family;
typedef enum { DENSITY, CUMULATIVE, SURVIVAL, QUANTILE } Operation;
typedef struct {
    Family family;
    Real a, b;
} Law;

static Real normal_log_tail(Real z)
{
    if (z < 8)
        return logl(erfcl(z / sqrt_2)) - log_2;
    /* Laplace's continued fraction for the Mills ratio. */
    Real r = 0;
    for (int k = 32; k > 0; --k)
        r = k / (z + r);
    return -0.5L * z * z - log_sqrt_2pi - logl(z + r);
}

/* Positive normal quantile from either a central probability or one
   tail. Newton steps on erf near zero and log(SF) in the tails avoid
   cancellation and never require division by a tiny density. */
static int normal_distance(MdCtx *ctx, Real central, Real tail, Real *value)
{
    if (!md_work(ctx, 128))
        return 0;
    int near_center = central <= 0.5L;
    Real target = near_center ? central : logl(tail);
    Real z = near_center ? central * 1.25331413731550025120788264240552263L
                         : sqrtl(-2 * target);
    for (int i = 0; i < 12; ++i) {
        Real log_inverse_pdf = z * z / 2 + log_sqrt_2pi;
        Real change;
        if (near_center) {
            change = (target - erfl(z / sqrt_2)) * expl(log_inverse_pdf - log_2);
        } else {
            Real estimate = normal_log_tail(z);
            change = (estimate - target) * expl(estimate + log_inverse_pdf);
        }
        z += change;
        if (fabsl(change) <= 4 * LDBL_EPSILON * z)
            break;
    }
    *value = z;
    return 1;
}

/* u is log(x) for positive x, or log odds for the beta distribution. */
static int positive_tail(MdCtx *ctx, Law law, Real u, int upper, Real *value)
{
    if (law.family == STUDENT) {
        Real q;
        if (!beta_tail(ctx, law.a / 2, 0.5L, logl(law.a) - 2 * u, 0, &q))
            return 0;
        *value = upper ? q - log_2 : log_complement(q - log_2);
        return 1;
    }
    if (law.family == FISHER)
        return beta_tail(ctx, law.a, law.b, u + logl(law.a / law.b), upper, value);
    if (law.family == BETA_LAW)
        return beta_tail(ctx, law.a, law.b, u, upper, value);
    return gamma_tail(ctx, law.a, u - logl(law.b), upper, value);
}

static int invert_tail(MdCtx *ctx, Law law, Real target, int upper, Real *value)
{
    if (!md_work(ctx, 192))
        return 0;
    Real floor_log = logl(DBL_TRUE_MIN) - log_2;
    Real lo = floor_log;
    Real hi = law.family == BETA_LAW ? -lo : logl(DBL_MAX);
    Real limit = hi;
    for (int i = 0; i < 96; ++i) {
        Real mid = (lo + hi) / 2;
        if (mid == lo || mid == hi)
            break;
        Real prob;
        if (law.family == STUDENT && !upper) {
            /* Probability between -x and x, reliable near the median. */
            if (!beta_tail(ctx, 0.5L, law.a / 2, 2 * mid - logl(law.a), 0, &prob))
                return 0;
        } else if (!positive_tail(ctx, law, mid, upper, &prob)) {
            return 0;
        }
        if (upper ? prob > target : prob < target)
            lo = mid;
        else
            hi = mid;
    }
    if (hi == limit && law.family != BETA_LAW)
        return md_fail(ctx, "The requested quantile exceeds the finite real range.");
    if (lo == floor_log) {
        *value = 0;
        return 1;
    }
    Real u = (lo + hi) / 2;
    *value = law.family == BETA_LAW ? expl(-softplus(-u)) : expl(u);
    return 1;
}

static int student_distance(MdCtx *ctx, Law law, Real central, Real tail, Real *value)
{
    if (central == 0) {
        *value = 0;
        return 1;
    }
    int upper = central > 0.5L;
    return invert_tail(ctx, law, logl(upper ? tail : central), upper, value);
}

static int continuous_quantile(MdCtx *ctx, Law law, Real p, Real *value)
{
    if (p <= 0 || p >= 1)
        return md_fail(ctx, "An inverse probability must lie strictly between 0 and 1.");
    if (law.family == NORMAL || law.family == STUDENT) {
        Real central = 2 * fabsl(p - 0.5L), tail = p < 0.5L ? p : 1 - p;
        Real z;
        if (law.family == NORMAL) {
            if (!normal_distance(ctx, central, tail, &z))
                return 0;
            *value = fmal(law.b, p < 0.5L ? -z : z, law.a);
        } else {
            if (!student_distance(ctx, law, central, tail, &z))
                return 0;
            *value = p < 0.5L ? -z : z;
        }
        return 1;
    }
    if (law.family == BETA_LAW && (law.a == 1 || law.b == 1)) {
        if (law.a == 1 && law.b == 1)
            *value = p;
        else if (law.a == 1)
            *value = -expm1l(log1pl(-p) / law.b);
        else
            *value = expl(logl(p) / law.a);
    } else if ((law.family == GAMMA_LAW || law.family == CHI_SQUARE) && law.a == 1) {
        *value = -law.b * log1pl(-p);
    } else if ((law.family == BETA_LAW || law.family == FISHER) &&
               law.a == law.b && p == 0.5L) {
        *value = law.family == FISHER ? 1 : 0.5L;
    } else {
        int upper = p > 0.5L;
        return invert_tail(ctx, law, upper ? log1pl(-p) : logl(p), upper, value);
    }
    return 1;
}

static int continuous_point(MdCtx *ctx, Law law, Operation op, Real x, Real *value)
{
    if (op == QUANTILE)
        return continuous_quantile(ctx, law, x, value);
    Real a = law.a, b = law.b;
    int upper = op == SURVIVAL;
    if (law.family == NORMAL) {
        Real z = (x < 0) != (a < 0) ? x / b - a / b : (x - a) / b;
        if (op == DENSITY)
            *value = expl(-0.5L * z * z - log_sqrt_2pi - logl(b));
        else {
            Real t = upper ? z : -z;
            *value = t < 8 ? 0.5L * erfcl(t / sqrt_2) : expl(normal_log_tail(t));
        }
        return 1;
    }
    if (law.family == STUDENT) {
        Real u = x == 0 ? -INFINITY : logl(fabsl(x));
        if (op == DENSITY) {
            *value = expl(-0.5L * logl(a) - md_log_beta(0.5L, a / 2)
                          - 0.5L * (a + 1) * softplus(2 * u - logl(a)));
        } else if (x == 0) {
            *value = 0.5L;
        } else {
            Real log_p;
            if (!positive_tail(ctx, law, u, upper != (x < 0), &log_p))
                return 0;
            *value = expl(log_p);
        }
        return 1;
    }

    int right = law.family == BETA_LAW && x >= 1;
    if (x <= 0 || right) {
        if (op != DENSITY) {
            *value = right != upper;
            return 1;
        }
        *value = 0;
        if (x == 0 || (right && x == 1)) {
            Real shape = right ? b : a;
            if (shape < 1)
                return md_fail(ctx, "The density is infinite at that endpoint.");
            if (shape == 1) {
                if (law.family == BETA_LAW)
                    *value = right ? a : b;
                else
                    *value = law.family == FISHER ? 1 : 1 / b;
            }
        }
        return 1;
    }
    Real log_x = logl(x);
    Real u = law.family == BETA_LAW ? log_x - log1pl(-x) : log_x;
    Real log_p;
    if (op != DENSITY) {
        if (!positive_tail(ctx, law, u, upper, &log_p))
            return 0;
    } else if (law.family == BETA_LAW) {
        Real log_y = log1pl(-x);
        log_p = beta_kernel(a, b, log_x, log_y) - log_x - log_y;
    } else if (law.family == FISHER) {
        Real odds = log_x + logl(a / b);
        log_p = beta_kernel(a, b, -softplus(-odds), -softplus(odds)) - log_x;
    } else {
        Real v = log_x - logl(b);
        log_p = v > logl(DBL_MAX) ? -INFINITY : gamma_kernel(a, expl(v), v) - log_x;
    }
    *value = expl(log_p);
    return 1;
}

static int shape_ok(Real x)
{
    return x >= 0.01L && x <= 1000000;
}

static int continuous(MdCtx *ctx, StatFn fn, const MdValue *args, size_t argc, MdValue *out)
{
    int code = (int)fn - S_NORMPDF;
    Law law = {(Family)(code / 4), 0, 1};
    Operation op = (Operation)(code % 4);
    if ((argc > 1 && !read_real(ctx, args + 1, &law.a)) ||
        (argc > 2 && !read_real(ctx, args + 2, &law.b)))
        return 0;
    if (law.family == NORMAL) {
        if (law.b <= 0)
            return md_fail(ctx, "A normal standard deviation must be positive.");
    } else {
        if (!shape_ok(law.a) ||
            ((law.family == FISHER || law.family == BETA_LAW) && !shape_ok(law.b)))
            return md_fail(ctx, "Shape parameters and degrees of freedom must lie in [0.01,1000000].");
        if (law.family == GAMMA_LAW && law.b <= 0)
            return md_fail(ctx, "The gamma scale must be positive.");
        if (law.family == CHI_SQUARE) {
            law.a /= 2;
            law.b = 2;
        }
        if (law.family == FISHER) {
            law.a /= 2;
            law.b /= 2;
        }
    }
    size_t length;
    if (!data_length(ctx, args, &length) || !md_work(ctx, 2 * length) ||
        !same_shape(ctx, args, out))
        return 0;
    for (size_t i = 0; i < length; ++i) {
        Real x, value;
        if (!observation(ctx, args, i, &x) || !continuous_point(ctx, law, op, x, &value) ||
            !entry(ctx, out, i, value))
            return 0;
    }
    return 1;
}

/* A negative trial count selects Poisson. The other case is binomial. */
typedef struct {
    int trials;
    Real parameter;
} Counts;

static int count_point(MdCtx *ctx, Counts law, Operation op, int k, Real *value)
{
    int n = law.trials, upper = op == SURVIVAL;
    Real p = law.parameter;
    if (p == 0 || n == 0 || (n > 0 && p == 1)) {
        int fixed = p == 1 ? n : 0;
        *value = op == DENSITY ? k == fixed : upper ? k < fixed : k >= fixed;
        return 1;
    }
    if (k < 0 || (n > 0 && k > n)) {
        *value = op == DENSITY ? 0 : upper ? k < 0 : k >= 0;
        return 1;
    }
    if (n == 1) {
        if (op == DENSITY)
            *value = k ? p : 1 - p;
        else
            *value = k ? !upper : upper ? p : 1 - p;
        return 1;
    }
    if (k == 0) {
        Real log_zero = n < 0 ? -p : n * log1pl(-p);
        *value = upper ? -expm1l(log_zero) : expl(log_zero);
        return 1;
    }
    Real log_p;
    if (op == DENSITY) {
        if (n < 0)
            log_p = gamma_kernel(k, p, logl(p)) - logl(k);
        else if (k == n)
            log_p = n * logl(p);
        else
            log_p = beta_kernel(k, n - k, logl(p), log1pl(-p))
                  + logl((Real)n / k / (n - k));
    } else if (n < 0) {
        if (!gamma_tail(ctx, k + 1, logl(p), !upper, &log_p))
            return 0;
    } else if (k == n) {
        *value = !upper;
        return 1;
    } else if (k == n - 1) {
        Real log_all = n * logl(p);
        *value = upper ? expl(log_all) : -expm1l(log_all);
        return 1;
    } else if (p == 0.5L && 2 * k + 1 == n) {
        *value = 0.5L;
        return 1;
    } else if (!beta_tail(ctx, n - k, k + 1, log1pl(-p) - logl(p), upper, &log_p)) {
        return 0;
    }
    *value = expl(fminl(0, log_p));
    return 1;
}

static int count_quantile(MdCtx *ctx, Counts law, Real q, Real *value)
{
    if (q <= 0 || q >= 1)
        return md_fail(ctx, "An inverse probability must lie strictly between 0 and 1.");
    if (law.parameter == 0 || law.trials == 0 ||
        (law.trials > 0 && law.parameter == 1)) {
        *value = law.parameter == 1 ? law.trials : 0;
        return 1;
    }
    if (!md_work(ctx, 32))
        return 0;
    /* Chernoff bounds for either count law. The excluded lower tail
       is below exp(-800), and the upper tail below exp(-48), smaller
       than the least binary64 input and gap below one respectively. */
    Real mean = law.trials < 0 ? law.parameter : law.trials * law.parameter;
    Real root = sqrtl(mean);
    int lo = (int)fmaxl(0, mean - 40 * root);
    int hi = (int)ceill(mean + 10 * root + 32);
    if (law.trials >= 0 && hi > law.trials)
        hi = law.trials;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        Real cdf;
        if (!count_point(ctx, law, CUMULATIVE, mid, &cdf))
            return 0;
        /* Match the public CDF at a jump. Rounding its complement first
           can move an exact input boundary to the following count. */
        if ((double)cdf < (double)q)
            lo = mid + 1;
        else
            hi = mid;
    }
    *value = lo;
    return 1;
}

static int discrete(MdCtx *ctx, StatFn fn, const MdValue *args, MdValue *out)
{
    Operation op = (Operation)(((int)fn - S_BINOMPMF) % 4);
    Counts law = {-1, 0};
    if (fn < S_POISSONPMF) {
        long long trials;
        if (!md_integer(ctx, args + 1, 0, 1000000, &trials) ||
            !read_real(ctx, args + 2, &law.parameter))
            return 0;
        law.trials = (int)trials;
        if (law.parameter < 0 || law.parameter > 1)
            return md_fail(ctx, "The binomial success probability must be in [0,1].");
    } else {
        if (!read_real(ctx, args + 1, &law.parameter))
            return 0;
        if (law.parameter < 0 || law.parameter > 1000000)
            return md_fail(ctx, "The Poisson mean must be in [0,1000000].");
    }
    size_t length;
    if (!data_length(ctx, args, &length) || !md_work(ctx, 2 * length) ||
        !same_shape(ctx, args, out))
        return 0;
    for (size_t i = 0; i < length; ++i) {
        Real x, value;
        if (!observation(ctx, args, i, &x))
            return 0;
        if (op == QUANTILE) {
            if (!count_quantile(ctx, law, x, &value))
                return 0;
        } else {
            if (truncl(x) != x || fabsl(x) > 1000000000)
                return md_fail(ctx, "Counts must be integers from -1000000000 to 1000000000.");
            if (!count_point(ctx, law, op, (int)x, &value))
                return 0;
        }
        if (!entry(ctx, out, i, value))
            return 0;
    }
    return 1;
}

static int confidence_interval(MdCtx *ctx, StatFn fn, const MdValue *args, size_t argc,
                               MdValue *out)
{
    Real confidence = 0.95L;
    if (argc == (fn == S_MEANCI ? 2u : 3u) &&
        !read_real(ctx, args + argc - 1, &confidence))
        return 0;
    if (confidence <= 0 || confidence >= 1)
        return md_fail(ctx, "Confidence must lie strictly between 0 and 1.");
    Real q = (1 - confidence) / 2;
    Real critical;
    if (fn == S_MEANCI) {
        Series s;
        if (!collect(ctx, args, 1, &s))
            return 0;
        if (s.n < 2)
            return md_fail(ctx, "meanci requires at least two observations.");
        Law t = {STUDENT, (Real)s.n - 1, 1};
        if (!student_distance(ctx, t, confidence, q, &critical))
            return 0;
        Moments m = moments(s);
        Real half = critical * sqrtl(m.ss / (s.n - 1) / s.n);
        return pair_result(ctx, out, ((m.mean - half) + m.correction) * m.scale,
                           ((m.mean + half) + m.correction) * m.scale);
    }
    long long k, n;
    if (!md_integer(ctx, args + 1, 1, 1000000000, &n) ||
        !md_integer(ctx, args, 0, n, &k))
        return 0;
    if (!normal_distance(ctx, confidence, q, &critical))
        return 0;
    Real z2 = critical * critical;
    /* The Wilson roots have product k^2 / (n (n + z^2)). Obtain the
       smaller root without subtracting nearly equal quantities. */
    Real top = k + z2 / 2 + critical * sqrtl((Real)k * (n - k) / n + z2 / 4);
    Real proportion = (Real)k / n;
    Real lower = k == 0 ? 0 : (Real)k * k / (n * top);
    Real upper = k == n ? 1 : top / (n + z2);
    return pair_result(ctx, out, fminl(proportion, lower), fmaxl(proportion, upper));
}

/* Financial rates are per period. Searching in y = log(1 + rate) keeps
   every trial in range and covers positive and negative rates uniformly. */
typedef int (*Residual)(MdCtx *, const void *, Real, Real *);

static int checked_rate(MdCtx *ctx, MdValue *out, Real r)
{
    if (r <= -1 || (r < 0 && (double)r <= -1))
        return md_fail(ctx, "The rate is too close to -1 to represent.");
    return result(ctx, out, r);
}

static int rate_result(MdCtx *ctx, MdValue *out, Real y)
{
    return checked_rate(ctx, out, expm1l(y));
}

static Real growth_log(Real start, Real end)
{
    return fabsl(end - start) <= 0.5L * start ? log1pl((end - start) / start)
                                               : logl(end) - logl(start);
}

/* Once a bracket reaches zero, arithmetic bisection alone can need
   over a thousand iterations to locate a small but representable rate. */
static Real rate_midpoint(Real lo, Real hi)
{
    if (lo < 0 && hi > 0)
        return 0;
    Real small = fmaxl(DBL_TRUE_MIN, fminl(fabsl(lo), fabsl(hi)));
    Real large = fmaxl(fabsl(lo), fabsl(hi));
    if (large > 4 * small)
        return copysignl(sqrtl(small) * sqrtl(large), lo < 0 ? -1 : 1);
    return (lo + hi) / 2;
}

static int find_rate(MdCtx *ctx, Residual evaluate, const void *model,
                     Real guess, MdValue *out)
{
    if (guess <= -1)
        return md_fail(ctx, "A rate guess must be greater than -1.");
    Real minimum = logl(DBL_EPSILON / 2.0L), maximum = logl(DBL_MAX);
    Real center = log1pl(guess), start;
    if (!evaluate(ctx, model, center, &start))
        return 0;
    if (start == 0)
        return result(ctx, out, guess);

    Real prev[2] = {center, center}, fprev[2] = {start, start};
    Real lo = 0, hi = 0, flo = 0, step = 0.0125L;
    int bracket = 0;
    for (int i = 0; i < 48 && !bracket; ++i, step *= 1.6L) {
        for (int side = 0; side < 2 && !bracket; ++side) {
            Real next = side ? fminl(maximum, center + step) : fmaxl(minimum, center - step);
            if (next == prev[side])
                continue;
            /* Include zero in the search without skipping the next trial. */
            int crosses = (next < 0 && prev[side] > 0) || (next > 0 && prev[side] < 0);
            for (int pass = crosses; pass >= 0; --pass) {
                Real y = pass ? 0 : next, f;
                if (!evaluate(ctx, model, y, &f))
                    return 0;
                if (f == 0)
                    return rate_result(ctx, out, y);
                if ((f < 0) != (fprev[side] < 0)) {
                    lo = side ? prev[side] : y;
                    hi = side ? y : prev[side];
                    flo = side ? fprev[side] : f;
                    bracket = 1;
                    break;
                }
                prev[side] = y;
                fprev[side] = f;
            }
        }
        if (prev[0] == minimum && prev[1] == maximum)
            break;
    }
    if (!bracket)
        return md_fail(ctx, "No rate sign change found. Check the cash flows or try a different guess.");
    for (int i = 0; i < 128; ++i) {
        Real mid = rate_midpoint(lo, hi);
        if (mid == lo || mid == hi)
            break;
        Real fm;
        if (!evaluate(ctx, model, mid, &fm))
            return 0;
        if (fm == 0)
            return rate_result(ctx, out, mid);
        if ((fm < 0) == (flo < 0)) {
            lo = mid;
            flo = fm;
        } else {
            hi = mid;
        }
    }
    return rate_result(ctx, out, (lo + hi) / 2);
}

typedef struct {
    Real first, payment, last, periods;
    Real first_error, last_error;
} RateModel;

/* expm1(x)/x - 1 for |x| < 0.001, including its limit at zero. */
static Real relative_exp_change(Real x)
{
    Real series = 1;
    for (int i = 9; i >= 3; --i)
        series = 1 + x * series / i;
    return x * series / 2;
}

static int annuity_residual(MdCtx *ctx, const void *data, Real y, Real *value)
{
    const RateModel *m = data;
    if (!md_work(ctx, 16))
        return 0;
    Real h = fabsl(y), t = -m->periods * h;
    Real first = y >= 0 ? m->first : m->last;
    Real last = y >= 0 ? m->last : m->first;
    Real last_error = y >= 0 ? m->last_error : m->first_error;
    Real count = m->periods - 1;
    Accumulator sum = {0};
    add(&sum, first);
    add(&sum, y >= 0 ? m->first_error : m->last_error);
    if (t > -0.001L) {
        /* Keep the zero-rate series and its change separate. */
        Real base = m->payment * count;
        Real denom = relative_exp_change(h);
        add(&sum, base);
        add(&sum, fmal(m->payment, count, -base));
        add(&sum, base * ((relative_exp_change(-count * h) - denom) / (1 + denom)));
    } else {
        add(&sum, m->payment * (-expm1l(-count * h) / expm1l(h)));
    }
    if (t > -0.5L) {
        Real change = expm1l(t);
        add(&sum, last);
        add(&sum, last_error);
        add(&sum, last * change);
        add(&sum, last_error * change);
    } else {
        Real discount = expl(t);
        add(&sum, last * discount);
        add(&sum, last_error * discount);
    }
    *value = total(sum);
    return 1;
}

static int annuity_rate(MdCtx *ctx, Real n, Real pmt, Real pv, Real fv, int due,
                        Real guess, MdValue *out)
{
    if (n < 1 || n > 1000000000 || truncl(n) != n)
        return md_fail(ctx, "rate needs 1 to 1000000000 whole periods.");
    RateModel m = {pv + (due ? pmt : 0), n > 1 ? pmt : 0,
                   fv + (due ? 0 : pmt), n, 0, 0};
    if (due)
        m.first_error = roundoff(pv, pmt, m.first);
    else
        m.last_error = roundoff(fv, pmt, m.last);
    Real low = fminl(m.first, fminl(m.payment, m.last));
    Real high = fmaxl(m.first, fmaxl(m.payment, m.last));
    if (low >= 0 || high <= 0)
        return md_fail(ctx, "rate needs both positive and negative net cash flows.");
    /* Remove a zero endpoint before discounting at extreme trial rates. */
    if (m.first == 0) {
        m.first = pmt;
        --m.periods;
    }
    if (m.last == 0) {
        m.last = pmt;
        --m.periods;
    }
    return find_rate(ctx, annuity_residual, &m, guess, out);
}

/* Multiply by exp(t) even when exp(t) alone would overflow. */
static Real times_exp(Real x, Real t)
{
    if (x == 0)
        return 0;
    if (fabsl(t) < logl(LDBL_MAX) - 2)
        return x * expl(t);
    return copysignl(expl(logl(fabsl(x)) + t), x);
}

/* (1 + rate) * start + end, retaining small rates and cancellations. */
static Real one_period(Real rate, Real start, Real end)
{
    Real net = start + end;
    return fmal(rate, start, net) + roundoff(start, end, net);
}

static Real level_value(Real rate, Real n, Real pmt, Real lump, int due, int present)
{
    if (rate == 0)
        return -fmal(pmt, n, lump);
    if (n == 1) {
        if (present)
            return -(due ? one_period(rate, pmt, lump) : pmt + lump) / (1 + rate);
        return due ? -one_period(rate, lump + pmt, 0) : -one_period(rate, lump, pmt);
    }
    Real periods = present ? -n : n;
    Real t = periods * log1pl(rate);
    if (fabsl(t) < 0.001L && fabsl(rate) < 0.001L) {
        /* If the zero-rate cash flows cancel, retain the change in the
           annuity factor using the generalized binomial series. */
        Real change = 0, term = 1;
        for (int k = 1; k <= 10; ++k) {
            term *= (periods - k) * rate / (k + 1);
            change += term;
        }
        if (due)
            change += rate * (1 + change);
        Real initial = fmal(pmt, n, lump);
        Real delta = fmal(pmt * n, change, lump * expm1l(t));
        return -(initial + delta);
    }
    Real signed_pmt = present ? -pmt : pmt;
    if (t <= 1) {
        Real factor = expm1l(t) / rate;
        if (due)
            factor *= 1 + rate;
        return -fmal(signed_pmt, factor, lump * expl(t));
    }
    Real initial = due ? signed_pmt : 0;
    Real combined = lump + initial;
    Real base = fmal(rate, combined, signed_pmt) / rate + roundoff(lump, initial, combined);
    Real flow = due ? fmal(rate, signed_pmt, signed_pmt) / rate : signed_pmt / rate;
    return flow - times_exp(base, t);
}

/* Discount a positive rate from the end, or grow a negative rate from
   the start. Neither branch needs an exponentially large factor. */
static Real payment_factor(Real rate, Real n, Real t, int due)
{
    if (rate == 0)
        return n;
    Real factor = rate > 0 ? -expm1l(-t) / rate : expm1l(t) / rate;
    return due ? factor * (1 + rate) : factor;
}

static Real level_payment(Real rate, Real n, Real t, Real pv, Real fv, int due, Real factor)
{
    if (rate == 0)
        return -(pv + fv) / n;
    if (n == 1)
        return -one_period(rate, pv, fv) / (due ? 1 + rate : 1);
    if (pv == -fv)
        return -pv * (rate / (due ? 1 + rate : 1));
    Real near_flow = rate > 0 ? pv : fv;
    Real far_flow = rate > 0 ? fv : pv;
    Real decay = -fabsl(t);
    Real sum = decay > -0.5L ? fmal(far_flow, expm1l(decay), pv + fv)
                             : fmal(far_flow, expl(decay), near_flow);
    return -sum / factor;
}

static int level_periods(MdCtx *ctx, Real rate, Real pmt, Real pv, Real fv,
                         int due, MdValue *out)
{
    Real n;
    if (rate == 0) {
        if (pmt == 0)
            return md_fail(ctx, "A zero payment and zero rate cannot determine a term.");
        n = -(pv + fv) / pmt;
    } else {
        Real r = rate > 1 ? 1 : rate;
        Real d, u;
        if (rate > 1) {
            /* Combine any payment at time zero before adding pmt/rate. */
            Real initial = due ? pmt : 0;
            d = (pv + initial) + pmt / rate;
            u = (initial - fv) + pmt / rate;
        } else {
            Real payment = due ? fmal(rate, pmt, pmt) : pmt;
            d = fmal(r, pv, payment);
            u = fmal(-r, fv, payment);
        }
        if (d == 0 || u == 0 || (d < 0) != (u < 0))
            return md_fail(ctx, "These cash flows have no unique finite term.");
        Real change = -r * (pv + fv) / d;
        Real length = fabsl(change) < 0.5L ? log1pl(change) : logl(fabsl(u)) - logl(fabsl(d));
        n = length / log1pl(rate);
    }
    if (n < 0 || n > 1000000000)
        return md_fail(ctx, "The implied term is outside 0 to 1000000000 periods.");
    return result(ctx, out, n);
}

typedef struct {
    Real rate, log_rate, n, pv, fv, pmt, principal;
    int due;
} Loan;

/* Evaluate from the more stable end of the schedule. For a payment at
   the start of a period the last closing balance accrues one more period. */
static Real balance(Loan loan, Real i)
{
    if (i == 0)
        return loan.pv;
    if (i == loan.n || loan.pv == -loan.fv)
        return -loan.fv / (loan.due ? 1 + loan.rate : 1);
    if (loan.rate == 0) {
        Real future = i * loan.fv;
        return (fmal(loan.n - i, loan.pv, -future) - fmal(i, loan.fv, -future)) / loan.n;
    }
    Real h = loan.log_rate;
    if (loan.rate > 0) {
        Real left = loan.n - i;
        return fmal(loan.pmt, expm1l(-left * h) / loan.rate,
                    -loan.fv * expl(-(left + loan.due) * h));
    }
    return fmal(loan.pmt, expm1l(i * h) / loan.rate, loan.pv * expl((i - loan.due) * h));
}

static Real interest_part(Loan loan, Real i, Real previous)
{
    return loan.rate == 0 || (loan.due && i == 1) ? 0 : -loan.rate * previous;
}

static Real principal_part(Loan loan, Real i)
{
    if (loan.rate == 0 || (loan.due && i == 1))
        return loan.pmt;
    if (loan.n == 1)
        return -(loan.pv + loan.fv);
    /* Principal payments form a geometric progression. Derive them
       from pv + fv directly so an interest-only loan has zero principal. */
    Real periods = loan.rate > 0 ? i - 1 - loan.n : i - 1;
    return times_exp(loan.principal, periods * loan.log_rate);
}

static int schedule(MdCtx *ctx, StatFn fn, Loan loan, Real period, Real scale, MdValue *out)
{
    if (truncl(loan.n) != loan.n)
        return md_fail(ctx, "An amortization schedule needs whole periods.");
    if (fn != S_AMORT) {
        if (period < 1 || period > loan.n || truncl(period) != period)
            return md_fail(ctx, "The payment index must be an integer from 1 through n.");
        Real part = fn == S_IPMT ? interest_part(loan, period, balance(loan, period - 1))
                                : principal_part(loan, period);
        return result(ctx, out, scale * part);
    }
    if (loan.n > MD_MAX_CELLS / 5)
        return md_fail(ctx, "amort supports at most %d rows. Use ipmt or ppmt for one payment.",
                       MD_MAX_CELLS / 5);
    size_t n = (size_t)loan.n;
    if (!md_work(ctx, n * 12) || !md_array(ctx, n, 5, out))
        return 0;
    Real previous = loan.pv;
    for (size_t i = 0; i < n; ++i) {
        Real index = (Real)i + 1;
        Real interest = interest_part(loan, index, previous);
        Real principal = principal_part(loan, index);
        previous = balance(loan, index);
        Real row[] = {index, scale * loan.pmt, scale * interest, scale * principal,
                      scale * previous};
        for (size_t j = 0; j < 5; ++j)
            if (!entry(ctx, out, i * 5 + j, row[j]))
                return 0;
    }
    return 1;
}

static int annuity(MdCtx *ctx, StatFn fn, const MdValue *args, size_t argc, MdValue *out)
{
    Real v[6] = {0};
    for (size_t i = 0; i < argc; ++i)
        if (!read_real(ctx, args + i, v + i))
            return 0;
    int offset = fn == S_IPMT || fn == S_PPMT;
    Real timing = v[4 + offset];
    if (timing != 0 && timing != 1)
        return md_fail(ctx, "Payment timing must be 0 for period end or 1 for period start.");
    int due = timing == 1;
    if (fn != S_RATE && v[0] <= -1)
        return md_fail(ctx, "The rate must be greater than -1.");
    if (fn == S_RATE || fn == S_NPER) {
        Real scale = scale_of((Series){v + 1, 3});
        Real pmt = v[1] / scale, pv = v[2] / scale, fv = v[3] / scale;
        if (fn == S_RATE)
            return annuity_rate(ctx, v[0], pmt, pv, fv, due, argc > 5 ? v[5] : 0.1L, out);
        return level_periods(ctx, v[0], pmt, pv, fv, due, out);
    }
    Real r = v[0], n = v[1 + offset];
    if (n <= 0 || n > 1000000000)
        return md_fail(ctx, "The number of periods must be positive and at most 1000000000.");
    Real scale = scale_of((Series){v + 2 + offset, 2});
    Real a = v[2 + offset] / scale, b = v[3 + offset] / scale;
    if (fn == S_FV || fn == S_PV)
        return result(ctx, out, scale * level_value(r, n, a, b, due, fn == S_PV));
    Real log_rate = log1pl(r), t = n * log_rate;
    Real factor = payment_factor(r, n, t, due);
    Real pmt = level_payment(r, n, t, a, b, due, factor);
    if (fn == S_PMT)
        return result(ctx, out, scale * pmt);
    Loan loan = {r, log_rate, n, a, b, pmt, -(a + b) / factor, due};
    return schedule(ctx, fn, loan, v[1], scale, out);
}

typedef struct {
    Series flows;
    Real *days;
    size_t first, last;
} CashFlows;

static Real cash_interval(const CashFlows *cash, size_t i, size_t reference)
{
    return cash->days ? (cash->days[i] - cash->days[reference]) / 365 : (Real)i - reference;
}

/* Factor out the largest discount factor, so the remaining exponents
   are nonpositive. For rates near zero, keep the change as a separate sum. */
static int discounted(MdCtx *ctx, const CashFlows *cash, Real y, Real *value, Real *weighted_time)
{
    if (!md_work(ctx, 3 * (cash->last + 1 - cash->first)))
        return 0;
    size_t reference = y < 0 ? cash->last : cash->first;
    Accumulator sum = {0}, times = {0};
    for (size_t i = cash->first; i <= cash->last; ++i) {
        Real amount = cash->flows.x[i];
        if (amount == 0)
            continue;
        Real exponent = -y * cash_interval(cash, i, reference);
        Real present;
        if (exponent > -0.5L) {
            Real change = amount * expm1l(exponent);
            add(&sum, amount);
            add(&sum, change);
            present = amount + change;
        } else {
            present = amount * expl(exponent);
            add(&sum, present);
        }
        if (weighted_time)
            add(&times, cash_interval(cash, i, 0) * present);
    }
    *value = total(sum);
    if (weighted_time)
        *weighted_time = total(times);
    return 1;
}

static int cash_residual(MdCtx *ctx, const void *cash, Real y, Real *value)
{
    return discounted(ctx, cash, y, value, NULL);
}

static Real modified_sum(Series s, Real y, int positive)
{
    /* Accumulate each side in log space, avoiding materialization of
       a potentially very large terminal value. */
    Real highest = -INFINITY;
    for (size_t i = 0; i < s.n; ++i) {
        if (s.x[i] == 0 || (s.x[i] > 0) != positive)
            continue;
        Real t = positive ? (Real)(s.n - 1 - i) : -(Real)i;
        highest = fmaxl(highest, logl(fabsl(s.x[i])) + y * t);
    }
    Accumulator sum = {0};
    for (size_t i = 0; i < s.n; ++i) {
        if (s.x[i] == 0 || (s.x[i] > 0) != positive)
            continue;
        Real t = positive ? (Real)(s.n - 1 - i) : -(Real)i;
        add(&sum, expl(logl(fabsl(s.x[i])) + y * t - highest));
    }
    return highest + logl(total(sum));
}

static int cash_flows(MdCtx *ctx, StatFn fn, const MdValue *args, size_t argc, MdValue *out)
{
    int dated = fn == S_XNPV || fn == S_XIRR;
    int solve = fn == S_IRR || fn == S_XIRR;
    int has_rate = fn == S_NPV || fn == S_XNPV || fn == S_DURATION;
    Real rate = 0, guess = 0.1L, reinvest = 0;
    if (has_rate && !read_real(ctx, args, &rate))
        return 0;
    if (solve && argc > (dated ? 2u : 1u) && !read_real(ctx, args + argc - 1, &guess))
        return 0;
    if (fn == S_MIRR &&
        (!read_real(ctx, args + 1, &rate) || !read_real(ctx, args + 2, &reinvest)))
        return 0;
    if (rate <= -1 || reinvest <= -1)
        return md_fail(ctx, "All discount, finance and reinvestment rates must exceed -1.");
    if (guess <= -1)
        return md_fail(ctx, "A rate guess must be greater than -1.");

    Series flows;
    if (!collect(ctx, args + has_rate, fn == S_NPV ? argc - 1 : 1, &flows))
        return 0;
    CashFlows cash = {flows, NULL, 0, flows.n - 1};
    if (dated) {
        Series days;
        if (!collect(ctx, args + has_rate + 1, 1, &days))
            return 0;
        if (days.n != flows.n)
            return md_fail(ctx, "Each cash flow needs one day number.");
        for (size_t i = 1; i < days.n; ++i)
            if (days.x[i] <= days.x[i - 1])
                return md_fail(ctx, "Day numbers must be strictly increasing.");
        if (days.x[days.n - 1] - days.x[0] > 365000000000.0L)
            return md_fail(ctx, "The cash flows span more than 1000000000 years.");
        cash.days = days.x;
    }
    if ((fn == S_NPV || fn == S_XNPV) && rate == 0)
        return basic_measure(ctx, S_SUM, flows, out);
    int positive = 0, negative = 0;
    size_t nonzero = 0;
    for (size_t i = 0; i < flows.n; ++i) {
        positive |= flows.x[i] > 0;
        negative |= flows.x[i] < 0;
        if (flows.x[i] != 0) {
            if (!nonzero)
                cash.first = i;
            cash.last = i;
            ++nonzero;
        }
    }
    if ((solve || fn == S_MIRR) && !(positive && negative))
        return md_fail(ctx, "%s needs at least one inflow and one outflow.", md_stats_fns[fn].name);
    if (fn == S_DURATION && (negative || !positive))
        return md_fail(ctx, "duration needs nonnegative cash flows and at least one inflow.");
    if (!positive && !negative)
        return result(ctx, out, 0);
    if (nonzero == 2 && (solve || fn == S_MIRR)) {
        size_t first = cash.first, last = cash.last;
        if (solve) {
            Real growth = growth_log(fabsl(flows.x[first]), fabsl(flows.x[last]));
            Real rate_log = dated ? 365 * growth / (cash.days[last] - cash.days[first])
                                  : growth / (last - first);
            return rate_result(ctx, out, rate_log);
        }
        size_t cost = flows.x[first] < 0 ? first : last;
        size_t receipt = cost == first ? last : first;
        Real growth = growth_log(-flows.x[cost], flows.x[receipt]);
        growth += cost * log1pl(rate) + (flows.n - 1 - receipt) * log1pl(reinvest);
        return rate_result(ctx, out, growth / (flows.n - 1));
    }
    if (fn == S_MIRR) {
        Real future = modified_sum(flows, log1pl(reinvest), 1);
        Real present = modified_sum(flows, log1pl(rate), 0);
        return rate_result(ctx, out, (future - present) / (flows.n - 1));
    }
    Real scale = scale_of(flows);
    for (size_t i = 0; i < flows.n; ++i)
        flows.x[i] /= scale;
    if (solve)
        return find_rate(ctx, cash_residual, &cash, guess, out);

    Real y = log1pl(rate), value, weighted_time;
    if (!discounted(ctx, &cash, y, &value, fn == S_DURATION ? &weighted_time : NULL))
        return 0;
    if (fn == S_DURATION)
        return result(ctx, out, weighted_time / value);
    Real exponent = -y * cash_interval(&cash, y < 0 ? cash.last : cash.first, 0);
    Real present = times_exp(value, exponent);
    if (value != 0 && (present == 0 || !isfinite(present)))
        present = copysignl(expl(logl(fabsl(value)) + logl(scale) + exponent), value);
    else
        present *= scale;
    return result(ctx, out, present);
}

static int investment(MdCtx *ctx, StatFn fn, const MdValue *args, size_t argc, MdValue *out)
{
    if (fn == S_SHARPE || fn == S_DRAWDOWN) {
        Series s;
        if (!collect(ctx, args, 1, &s))
            return 0;
        if (fn == S_DRAWDOWN) {
            Real peak = s.x[0], worst = 0;
            if (peak <= 0)
                return md_fail(ctx, "drawdown needs a positive initial value.");
            for (size_t i = 1; i < s.n; ++i) {
                if (s.x[i] < 0)
                    return md_fail(ctx, "drawdown needs nonnegative values.");
                peak = fmaxl(peak, s.x[i]);
                worst = fmaxl(worst, (peak - s.x[i]) / peak);
            }
            return result(ctx, out, worst);
        }
        Real risk_free = 0;
        long long frequency = 1;
        if ((argc > 1 && !read_real(ctx, args + 1, &risk_free)) ||
            (argc > 2 && !md_integer(ctx, args + 2, 1, 1000000000, &frequency)))
            return 0;
        Moments m = moments(s);
        if (s.n < 2 || m.ss == 0)
            return md_fail(ctx, "sharpe needs at least two distinct period returns.");
        Real excess = -deviation(m, risk_free);
        return result(ctx, out, excess * sqrtl((Real)frequency * (s.n - 1) / m.ss));
    }

    Real a, b;
    if (!read_real(ctx, args, &a))
        return 0;
    if (fn == S_EFFECT || fn == S_NOMINAL) {
        long long frequency;
        if (!md_integer(ctx, args + 1, 1, 1000000000, &frequency))
            return 0;
        Real rate = fn == S_EFFECT ? a / frequency : a;
        if (rate <= -1)
            return md_fail(ctx, "The effective rate per period must exceed -1.");
        if (frequency == 1 || fabsl(a) < DBL_MIN)
            return result(ctx, out, a);
        if (fn == S_EFFECT)
            return rate_result(ctx, out, frequency * log1pl(rate));
        return result(ctx, out, frequency * expm1l(log1pl(rate) / frequency));
    }
    if (!read_real(ctx, args + 1, &b))
        return 0;
    if (fn == S_REALRATE) {
        if (a <= -1 || b <= -1)
            return md_fail(ctx, "The return and inflation rate must exceed -1.");
        return checked_rate(ctx, out, (a - b) / (1 + b));
    }
    Real periods;
    if (!read_real(ctx, args + 2, &periods))
        return 0;
    if (a <= 0 || b < 0 || periods <= 0)
        return md_fail(ctx, "cagr needs a positive start and term, and a nonnegative ending value.");
    if (b == 0)
        return result(ctx, out, -1);
    if (periods == 1)
        return checked_rate(ctx, out, (b - a) / a);
    return rate_result(ctx, out, growth_log(a, b) / periods);
}

/* Both the evaluator and the string lookup below pass an entry in md_stats_fns. */
int md_stats_apply(MdCtx *ctx, const MdFn *function, const MdValue *args, size_t argc, MdValue *out)
{
    if (argc < (size_t)function->min_args || argc > (size_t)function->max_args)
        return md_fail(ctx, "Wrong argument count. Use %s.", function->usage);
    StatFn fn = (StatFn)(function - md_stats_fns);
    if (fn <= S_EWMA) {
        Series data;
        if (!collect(ctx, args, fn <= S_SORT ? argc : 1, &data))
            return 0;
        if (fn <= S_RMS)
            return basic_measure(ctx, fn, data, out);
        if (fn <= S_KURTOSIS)
            return dispersion(ctx, fn, data, out);
        if (fn <= S_SORT)
            return ordered_measure(ctx, fn, data, out);
        return transform(ctx, fn, args, data, out);
    }
    if (fn <= S_CORRMAT)
        return fit_or_compare(ctx, fn, args, out);
    if (fn <= S_PROPCI)
        return confidence_interval(ctx, fn, args, argc, out);
    if (fn <= S_POISSONINV) {
        /* Map from the original argument even if the caller reuses
           its MdValue for the result. */
        MdValue mapped;
        int ok = fn <= S_GAMMAINV ? continuous(ctx, fn, args, argc, &mapped)
                                  : discrete(ctx, fn, args, &mapped);
        if (ok)
            *out = mapped;
        return ok;
    }
    if (fn <= S_AMORT)
        return annuity(ctx, fn, args, argc, out);
    if (fn <= S_DURATION)
        return cash_flows(ctx, fn, args, argc, out);
    return investment(ctx, fn, args, argc, out);
}

int md_stats_call(MdCtx *ctx, const char *name, const MdValue *args, size_t argc, MdValue *out)
{
    for (const MdFn *fn = md_stats_fns; fn->name; ++fn)
        if (strcmp(name, fn->name) == 0)
            return md_stats_apply(ctx, fn, args, argc, out);
    return md_fail(ctx, "Unknown statistics function '%s'.", name);
}
