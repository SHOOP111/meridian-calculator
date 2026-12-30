#include "engine.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

const MdConstant md_constants[] = {
    {"pi", MD_PI, 0, NULL, "Circle constant"},
    {"tau", 2 * MD_PI, 0, NULL, "One full turn in radians"},
    {"e", 2.71828182845904523536, 0, NULL, "Natural logarithm base"},
    {"i", 0, 1, NULL, "Imaginary unit"},
    {"phi", 1.61803398874989484820, 0, NULL, "Golden ratio"},
    {"euler", 0.57721566490153286061, 0, NULL, "Euler-Mascheroni constant"},
    {"catalan", 0.91596559417721901505, 0, NULL, "Catalan's constant"},
    {"true", 1, 0, NULL, "Logical true"},
    {"false", 0, 0, NULL, "Logical false"},
    {"c0", 299792458, 0, "m/s", "Speed of light in vacuum"},
    {"g0", 9.80665, 0, "m/s^2", "Standard gravity"},
    {"G0", 6.67430e-11, 0, "m^3/(kg*s^2)", "Newtonian constant of gravitation"},
    {"hP", 6.62607015e-34, 0, "J*s", "Planck constant"},
    {"hbar", 6.62607015e-34 / (2 * MD_PI), 0, "J*s", "Reduced Planck constant"},
    {"qE", 1.602176634e-19, 0, "C", "Elementary charge"},
    {"kB", 1.380649e-23, 0, "J/K", "Boltzmann constant"},
    {"NA", 6.02214076e23, 0, "mol^-1", "Avogadro constant"},
    {"Rgas", 8.31446261815324, 0, "J/(mol*K)", "Molar gas constant"},
    {"Fconst", 96485.33212331002, 0, "C/mol", "Faraday constant"},
    {"sigmaSB", 5.67037441918443e-8, 0, "W/(m^2*K^4)", "Stefan-Boltzmann constant"},
    {"mElectron", 9.1093837139e-31, 0, "kg", "Electron rest mass"},
    {"mProton", 1.67262192595e-27, 0, "kg", "Proton rest mass"},
    {"mNeutron", 1.67492750056e-27, 0, "kg", "Neutron rest mass"},
    {"aBohr", 5.29177210544e-11, 0, "m", "Bohr radius"},
    {"eps0", 8.8541878188e-12, 0, "F/m", "Vacuum permittivity"},
    {"mu0", 1.25663706127e-6, 0, "N/A^2", "Vacuum permeability"},
    {"alphaFS", 7.2973525643e-3, 0, NULL, "Fine-structure constant"},
    {"atm0", 101325, 0, "Pa", "Standard atmosphere"},
    {"au0", 149597870700.0, 0, "m", "Astronomical unit"},
    {"earthR", 6371008.8, 0, "m", "Mean Earth radius"},
    {"sunR", 695700000, 0, "m", "Nominal solar radius"},
    {"sunL", 3.828e26, 0, "W", "Nominal solar luminosity"},
    {0}
};

const MdConstant *md_constant(const char *name)
{
    for (const MdConstant *c = md_constants; c->name; ++c)
        if (!strcmp(c->name, name)) return c;
    return NULL;
}

typedef enum {
    S_SIN, S_COS, S_TAN, S_COT, S_SEC, S_CSC, S_CIS, S_SINC,
    S_ASIN, S_ACOS, S_ATAN, S_SINH, S_COSH, S_TANH, S_ASINH, S_ACOSH, S_ATANH,
    S_EXP, S_LN, S_LOG, S_LOG2, S_LOG10, S_SQRT, S_CBRT,
    S_ABS, S_ARG, S_RE, S_IM, S_CONJ, S_SIGN, S_VALUE, S_SI,
    S_FACT, S_DFACT, S_GAMMA, S_LGAMMA, S_ERF, S_ERFC, S_EXPM1, S_LOG1P,
    S_CEIL, S_FLOOR, S_TRUNC, S_FRAC, S_ROUND, S_DEGREES, S_RADIANS,
    S_SOFTPLUS, S_LOGISTIC, S_PCT, S_DB, S_UNDB, S_MTOF, S_FTOM,
    S_LAMBERTW, S_ELLIPK, S_ELLIPE, S_FIB,
    S_POW, S_ROOT, S_COMPLEX, S_POLAR, S_ATAN2, S_HYPOT, S_BETA,
    S_GCD, S_LCM, S_CHOOSE, S_PERM, S_MOD, S_CLAMP, S_LERP, S_NEAR,
    S_FMA, S_RANGE, S_RAND, S_RANDINT, S_RANDN, S_RANDMAT,
    S_COUNT
} Science;

#define SINGLE(id,fn,desc) [S_##id] = {#fn,1,1,#fn "(x)",desc}
const MdFn md_scalar_fns[] = {
    SINGLE(SIN,sin,"Sine in the active mode or an explicit angle unit."),
    SINGLE(COS,cos,"Cosine in the active mode or an explicit angle unit."),
    SINGLE(TAN,tan,"Tangent."),
    SINGLE(COT,cot,"Cotangent."),
    SINGLE(SEC,sec,"Secant."),
    SINGLE(CSC,csc,"Cosecant."),
    SINGLE(CIS,cis,"Complex unit phasor exp(i*x) with angle conversion."),
    SINGLE(SINC,sinc,"Unnormalized sin(x)/x, continued at zero. Uses radians or an explicit angle."),
    SINGLE(ASIN,asin,"Principal inverse sine in the active mode."),
    SINGLE(ACOS,acos,"Principal inverse cosine in the active mode."),
    SINGLE(ATAN,atan,"Principal inverse tangent in the active mode."),
    SINGLE(SINH,sinh,"Hyperbolic sine."),
    SINGLE(COSH,cosh,"Hyperbolic cosine."),
    SINGLE(TANH,tanh,"Hyperbolic tangent."),
    SINGLE(ASINH,asinh,"Inverse hyperbolic sine."),
    SINGLE(ACOSH,acosh,"Inverse hyperbolic cosine."),
    SINGLE(ATANH,atanh,"Inverse hyperbolic tangent."),
    SINGLE(EXP,exp,"Exponential."),
    SINGLE(LN,ln,"Natural logarithm on the principal branch."),
    [S_LOG] = {"log",1,2,"log(x [,base])","Natural logarithm or logarithm in the given base."},
    SINGLE(LOG2,log2,"Binary logarithm."),
    SINGLE(LOG10,log10,"Common logarithm."),
    SINGLE(SQRT,sqrt,"Principal square root, including quantities."),
    SINGLE(CBRT,cbrt,"Real cube root of real values or principal complex cube root."),
    SINGLE(ABS,abs,"Absolute value or complex magnitude."),
    SINGLE(ARG,arg,"Principal phase in the active angle mode."),
    SINGLE(RE,re,"Real component."),
    SINGLE(IM,im,"Imaginary component."),
    SINGLE(CONJ,conj,"Complex conjugate."),
    SINGLE(SIGN,sign,"Sign or complex direction, with zero mapped to zero."),
    SINGLE(VALUE,value,"Read a number in its displayed unit and drop the label."),
    SINGLE(SI,si,"Read the coherent magnitude and drop the unit."),
    SINGLE(FACT,fact,"Factorial of an integer in [0,170]. Also written x!."),
    SINGLE(DFACT,dfact,"Double factorial of an integer in [-1,300]. Also written x!!."),
    SINGLE(GAMMA,gamma,"Real gamma function."),
    SINGLE(LGAMMA,lgamma,"Natural log of the absolute value of gamma."),
    SINGLE(ERF,erf,"Gaussian error function."),
    SINGLE(ERFC,erfc,"Complementary error function."),
    SINGLE(EXPM1,expm1,"Accurate real exp(x)-1 near zero."),
    SINGLE(LOG1P,log1p,"Accurate real ln(1+x) near zero."),
    SINGLE(CEIL,ceil,"Round toward positive infinity."),
    SINGLE(FLOOR,floor,"Round toward negative infinity."),
    SINGLE(TRUNC,trunc,"Truncate toward zero."),
    SINGLE(FRAC,frac,"Signed fractional part."),
    [S_ROUND] = {"round",1,2,"round(x [,digits])","Round halves away from zero. Digits range from -308 to 308."},
    SINGLE(DEGREES,degrees,"Convert radians to degrees."),
    SINGLE(RADIANS,radians,"Convert degrees to radians."),
    SINGLE(SOFTPLUS,softplus,"Stable ln(1+exp(x))."),
    SINGLE(LOGISTIC,logistic,"Stable logistic function."),
    SINGLE(PCT,pct,"Express x percent as a fraction."),
    SINGLE(DB,db,"Amplitude ratio in decibels."),
    SINGLE(UNDB,undb,"Decibels to amplitude ratio."),
    SINGLE(MTOF,mtof,"MIDI note to Hz with A4 at 440 Hz."),
    SINGLE(FTOM,ftom,"Frequency in Hz or an explicit frequency unit to MIDI note number."),
    [S_LAMBERTW] = {"lambertw",1,2,"lambertw(x [,branch])","Real Lambert W on branch 0 or -1."},
    SINGLE(ELLIPK,ellipk,"Complete elliptic integral K with parameter m, 0 <= m < 1."),
    SINGLE(ELLIPE,ellipe,"Complete elliptic integral E with parameter m, 0 <= m <= 1."),
    SINGLE(FIB,fib,"Fibonacci number, index 0 through 1476."),
    [S_POW] = {"pow",2,2,"pow(x, y)","Raise x to the power y."},
    [S_ROOT] = {"root",2,2,"root(x, n)","Integer index with 1 <= |n| <= 1000000. Odd roots of real inputs are real."},
    [S_COMPLEX] = {"complex",2,2,"complex(a, b)","Build the complex number a + b*i."},
    [S_POLAR] = {"polar",2,2,"polar(r, theta)","Complex number from modulus and phase."},
    [S_ATAN2] = {"atan2",2,2,"atan2(y, x)","Quadrant-aware direction in the active angle mode."},
    [S_HYPOT] = {"hypot",2,MD_MAX_ARGS,"hypot(x, y, ...)","Euclidean length of real coordinates."},
    [S_BETA] = {"beta",2,2,"beta(a, b)","Euler beta function for positive real arguments."},
    [S_GCD] = {"gcd",2,MD_MAX_ARGS,"gcd(a, b, ...)","Nonnegative greatest common divisor of 53-bit integers."},
    [S_LCM] = {"lcm",2,MD_MAX_ARGS,"lcm(a, b, ...)","Least common multiple of 53-bit integers. Zero if any input is zero."},
    [S_CHOOSE] = {"choose",2,2,"choose(n, k)","Binomial coefficient for integers 0 <= k <= n."},
    [S_PERM] = {"perm",2,2,"perm(n, k)","Ordered selections without replacement for integers 0 <= k <= n."},
    [S_MOD] = {"mod",2,2,"mod(x, y)","Modulo with the sign of the divisor. Accepts matching linear units."},
    [S_CLAMP] = {"clamp",3,3,"clamp(x, lo, hi)","Constrain x to a closed interval in compatible units."},
    [S_LERP] = {"lerp",3,3,"lerp(a, b, t)","Linear interpolation or extrapolation."},
    [S_NEAR] = {"near",2,3,"near(a, b [,tol])","Test |a-b| <= tol*max(1,|a|,|b|) in coherent units. Default tol is 1e-12."},
    [S_FMA] = {"fma",3,3,"fma(x, y, z)","Fused real multiply-add. The dimensions of x*y and z must agree."},
    [S_RANGE] = {"range",2,3,"range(start, end [,step])","Row of distinct, equally spaced values including a reachable end."},
    [S_RAND] = {"rand",0,0,"rand()","Uniform sample in [0,1)."},
    [S_RANDINT] = {"randint",2,2,"randint(lo, hi)","Uniform integer, inclusive endpoints."},
    [S_RANDN] = {"randn",0,2,"randn([mean [,sd]])","Normal sample, standard normal by default."},
    [S_RANDMAT] = {"randmat",2,2,"randmat(rows, cols)","Matrix of independent uniform samples in [0,1)."},
    [S_COUNT] = {0}
};
#undef SINGLE

static int plain(MdCtx *ctx, const MdValue *v)
{
    if (!v->data && md_unit_plain(&v->unit)) return 1;
    return md_fail(ctx, "Expected a dimensionless scalar. Use value(x) to read its displayed number.");
}

static int angle(MdCtx *ctx, const MdValue *v, MdNum *out)
{
    if (md_is_angle(&v->unit)) {
        *out = v->z;
        /* In particular, 100 * (pi / 200) can differ from pi / 2 by one
           ulp. Only snap exact multiples in the input's own scale. */
        double scale = v->unit.scale;
        if (scale == MD_PI / 200 || scale == MD_PI / 180) {
            double q = nearbyint(creal(v->z) / (MD_PI / 2));
            double quarter = scale == MD_PI / 200 ? 100 : 90;
            if (fabs(q) < 0x1p24 && (q * quarter) * scale == creal(v->z))
                *out = q * (MD_PI / 2) + I * cimag(v->z);
        }
        return 1;
    }
    if (!md_unit_plain(&v->unit))
        return md_fail(ctx, "Expected an angle or dimensionless number.");
    if (ctx->state.angle == MD_RAD) {
        *out = v->z;
        return 1;
    }
    /* Reduce the phase before converting. Large whole turns otherwise
       overflow or acquire a spurious fractional part in radians. */
    double quarter = ctx->state.angle == MD_DEG ? 90 : ctx->state.angle == MD_GRAD ? 100 : 0.25;
    double x = remainder(creal(v->z), 4 * quarter);
    double scale = md_angle_scale(ctx);
    double y = cimag(v->z) * scale;
    if (!isfinite(y)) return md_fail(ctx, "Imaginary angle outside floating-point range.");
    double q = nearbyint(x / quarter);
    *out = (q * quarter == x ? q * (MD_PI / 2) : x * scale) + I * y;
    return 1;
}

/* Preserve exact axis values for representable small quarter turns. */
static void circle(double x, double *s, double *c)
{
    double q = nearbyint(x / (MD_PI / 2));
    if (fabs(q) < 0x1p24 && q * (MD_PI / 2) == x) {
        static const double quadrants[] = {0,1,0,-1};
        unsigned k = (unsigned)(int)q & 3u;
        *s = quadrants[k];
        *c = quadrants[(k + 1) & 3u];
    } else {
        *s = sin(x);
        *c = cos(x);
    }
}

static int trigonometry(MdCtx *ctx, Science fn, const MdValue *a, MdValue *out)
{
    MdNum z, s = 0, c = 0;
    if (!angle(ctx, a, &z)) return 0;
    if (!cimag(z)) {
        double rs, rc;
        circle(creal(z), &rs, &rc);
        s = rs;
        c = rc;
    } else {
        if (fn == S_CIS) { out->z = cexp(I * z); return 1; }
        if (fn == S_TAN) { out->z = ctan(z); return 1; }
        if (fn == S_COT && fabs(cimag(z)) > 1) { out->z = 1.0 / ctan(z); return 1; }
        if ((fn == S_SEC || fn == S_CSC) && fabs(cimag(z)) > 20) {
            /* The discarded exponential is below working precision here.
               Form the reciprocals directly, before cosh or sinh overflows. */
            double rs, rc, sign = copysign(1.0, cimag(z));
            circle(creal(z), &rs, &rc);
            double amplitude = exp(log(2.0) - fabs(cimag(z)));
            out->z = amplitude * (fn == S_SEC ? rc + I * sign * rs : rs - I * sign * rc);
            return 1;
        }
        if (fn != S_COS && fn != S_SEC) s = csin(z);
        if (fn != S_SIN && fn != S_CSC) c = ccos(z);
    }
    if (((fn == S_SEC || fn == S_TAN) && c == 0) ||
        ((fn == S_COT || fn == S_CSC) && s == 0))
        return md_fail(ctx, "Undefined at this angle.");
    switch (fn) {
        case S_SIN: out->z = s; break;
        case S_COS: out->z = c; break;
        case S_TAN: out->z = s/c; break;
        case S_COT: out->z = c/s; break;
        case S_SEC: out->z = 1.0/c; break;
        case S_CSC: out->z = 1.0/s; break;
        default: out->z = c + I*s; break;
    }
    return 1;
}

static MdNum natural(MdNum z)
{
    if (!cimag(z)) {
        if (creal(z) >= 0) return log(creal(z));
        return log(-creal(z)) + I * MD_PI;
    }
    return clog(z);
}

static int complex_math(MdCtx *ctx, Science fn, const MdValue *a, size_t n, MdValue *out)
{
    if (fn <= S_CIS) return trigonometry(ctx, fn, a, out);
    if (!(fn == S_SINC && md_is_angle(&a->unit)) && !plain(ctx, a)) return 0;
    double x = creal(a->z);
    int real = cimag(a->z) == 0;
    MdNum z = real ? (MdNum)x : a->z;
    double scale = md_angle_scale(ctx);
    switch (fn) {
        case S_SINC:
            if (z == 0) out->z = 1;
            else if (!real) out->z = csin(z)/z;
            else {
                double s, c;
                circle(x, &s, &c);
                out->z = s / x;
            }
            break;
        case S_ASIN: out->z = (real && fabs(x) <= 1 ? asin(x) : casin(z)) / scale; break;
        case S_ACOS: out->z = (real && fabs(x) <= 1 ? acos(x) : cacos(z)) / scale; break;
        case S_ATAN:
            if (!x && fabs(cimag(z)) == 1) return md_fail(ctx, "atan is undefined at i and -i.");
            out->z = (real ? atan(x) : catan(z)) / scale;
            break;
        case S_SINH: out->z = real ? sinh(x) : csinh(z); break;
        case S_COSH: out->z = real ? cosh(x) : ccosh(z); break;
        case S_TANH: out->z = real ? tanh(x) : ctanh(z); break;
        case S_ASINH: out->z = real ? asinh(x) : casinh(z); break;
        case S_ACOSH: out->z = real && x >= 1 ? acosh(x) : cacosh(z); break;
        case S_ATANH:
            if (real && fabs(x) == 1) return md_fail(ctx, "atanh is undefined at 1 and -1.");
            out->z = real && fabs(x)<1 ? atanh(x) : catanh(z);
            break;
        case S_EXP:
            if (real) out->z = exp(x);
            else {
                double s, c;
                circle(cimag(z), &s, &c);
                if (x > 709) {
                    /* Either component can still be finite when exp(x) isn't. */
                    double half = exp(x/2);
                    out->z = half * (half * (c + I*s));
                } else out->z = exp(x) * (c + I*s);
            }
            break;
        case S_LN: case S_LOG: case S_LOG2: case S_LOG10:
            if (z == 0) return md_fail(ctx, "Logarithm of zero is undefined.");
            if (fn == S_LOG2 && real && x > 0) out->z = log2(x);
            else if (fn == S_LOG10 && real && x > 0) out->z = log10(x);
            else {
                out->z = natural(z);
                if (fn == S_LOG2) out->z /= log(2.0);
                if (fn == S_LOG10) out->z /= log(10.0);
            }
            if (n == 2) {
                if (!plain(ctx, a+1)) return 0;
                if (a[1].z == 0 || a[1].z == 1)
                    return md_fail(ctx, "Logarithm base cannot be zero or one.");
                out->z /= natural(a[1].z);
            }
            break;
        default: return md_fail(ctx, "Unknown transcendental function.");
    }
    return 1;
}

static int root_value(MdCtx *ctx, const MdValue *v, long long k, MdValue *out)
{
    if (k == 0) return md_fail(ctx, "A root needs a nonzero index.");
    if (k == 1) { *out = *v; return 1; }
    if (!md_unit_plain(&v->unit)) {
        char why[192] = {0};
        if (!md_unit_power(&v->unit, 1.0/k, &out->unit, why, sizeof(why)))
            return md_fail(ctx, "%s", why);
    }
    if (k % 2 && cimag(v->z) == 0.0) {
        double x = creal(v->z);
        if (!x && k < 0) return md_fail(ctx, "Zero has no reciprocal root.");
        if (k == 3 || k == -3) out->z = k == 3 ? cbrt(x) : 1 / cbrt(x);
        else out->z = copysign(pow(fabs(x), 1.0/k), x);
        return 1;
    }
    return md_power(ctx, v->z, 1.0/k, &out->z);
}

static int components(MdCtx *ctx, Science fn, const MdValue *v, MdValue *out)
{
    MdNum z = v->z;
    switch (fn) {
        case S_SQRT: return root_value(ctx, v, 2, out);
        case S_CBRT: return root_value(ctx, v, 3, out);
        case S_VALUE: out->z = md_unit_display(z, &v->unit); break;
        case S_SI: out->z = z; break;
        case S_ARG:
            if (z == 0) return md_fail(ctx, "Zero has no defined phase.");
            out->z = atan2(cimag(z) == 0 ? 0 : cimag(z), creal(z)) / md_angle_scale(ctx);
            break;
        case S_SIGN:
            if (z == 0) out->z = 0;
            else if (!cimag(z)) out->z = copysign(1.0, creal(z));
            else {
                double scale = fmax(fabs(creal(z)), fabs(cimag(z)));
                double x = creal(z) / scale, y = cimag(z) / scale;
                out->z = (x + I*y) / hypot(x, y);
            }
            break;
        case S_ABS:
            if (v->unit.offset) return md_fail(ctx, "Convert offset temperatures to kelvin before taking abs.");
            *out = *v;
            out->z = cabs(z);
            break;
        case S_RE: *out = *v; out->z = creal(z); break;
        case S_IM:
            if (v->unit.offset) return md_fail(ctx, "Offset temperatures have no imaginary component.");
            *out = *v; out->z = cimag(z); break;
        case S_CONJ: *out = *v; out->z = conj(z); break;
        default: return md_fail(ctx, "Unknown component.");
    }
    return 1;
}

/* Monotone bisection of log(|w|)+w = log(|x|) avoids overflow at the
   extremes of binary64. Near the branch point use the shifted equation
   log(1-u)+u = log(-e*x) and its local inverse series instead. */
static int lambert(MdCtx *ctx, double x, long long branch, MdValue *out)
{
    const double em = 0.36787944117144232159552377016146;
    if (x < -em || (branch == -1 && x >= 0))
        return md_fail(ctx, "Real Lambert W needs x >= -1/e and branch -1 needs x < 0.");
    if (x == -em) { out->z = -1; return 1; }
    if (!branch && fabs(x) < 1e-8) { out->z = x*(1 - x + 1.5*x*x); return 1; }
    if (x < -em + 1e-7) {
        double delta = fma(2.718281828459045, x, 1) + 1.4456468917292502e-16*x;
        double p = sqrt(2.0 * fmax(0.0, delta)) * (branch ? -1 : 1);
        out->z = -1 + p*(1 + p*(-1.0/3 + p*(11.0/72 + p*(-43.0/540 + 769*p/17280))));
        return 1;
    }
    double target = log(fabs(x));
    double lo = branch ? -800 : (x < 0 ? -1 : 0);
    double hi = branch ? -1 : (x < 0 ? 0 : fmax(1.0, target));
    int increasing = branch || x > 0;
    if (!md_work(ctx, 96)) return 0;
    for (int k = 0; k < 96; ++k) {
        double mid = lo + 0.5*(hi-lo);
        if (mid == lo || mid == hi) break;
        if ((mid + log(fabs(mid)) < target) == increasing) lo = mid;
        else hi = mid;
    }
    out->z = lo + (hi-lo)*0.5;
    return 1;
}

static int elliptic(MdCtx *ctx, double m, int second, MdValue *out)
{
    if (m == 1 && second) { out->z = 1; return 1; }
    if (m < 0 || m >= 1)
        return md_fail(ctx, "%s", second ? "ellipe needs 0 <= m <= 1." : "ellipk needs 0 <= m < 1.");
    double a = 1, b = sqrt(1-m), correction = m/2, weight = 1;
    size_t steps = 0;
    for (; steps < 24; ++steps) {
        double c = 0.5*(a-b);
        if (fabs(c) <= DBL_EPSILON*a) break;
        if (second) {
            correction += weight*c*c;
            weight *= 2;
        }
        double old = a;
        a = (a+b)/2;
        b = sqrt(old*b);
    }
    out->z = MD_PI/(2*a) * (second ? 1-correction : 1);
    return md_work(ctx, steps);
}

/* Some libm implementations of lgamma write the process-wide signgam.
   For negative nonintegers use Gamma(x) Gamma(1-x) = pi / sin(pi*x).
   Reduce x first so the sine retains the distance to a nearby pole. */
static int log_abs_gamma(MdCtx *ctx, double x, MdValue *out)
{
    long double result;
    if (x > 0) {
        result = md_positive_log_gamma(x);
    } else {
        long double r = fabsl(remainderl(x, 1.0L));
        long double pi = acosl(-1.0L);
        /* Avoid rounding a subnormal pi*r before taking its logarithm. */
        long double reflection = r < 0.5L * sqrtl(LDBL_EPSILON)
                               ? -logl(r) : logl(pi) - logl(sinl(pi*r));
        result = reflection - md_positive_log_gamma(1.0L - x);
    }
    if (!isfinite(result) || fabsl(result) > DBL_MAX)
        return md_fail(ctx, "Log gamma exceeds binary64 range.");
    out->z = (double)result;
    return 1;
}

static int real_math(MdCtx *ctx, Science fn, const MdValue *a, size_t n, MdValue *out)
{
    double x;
    long long k = 0;
    if (fn == S_FTOM && !md_unit_plain(&a->unit)) {
        static const MdUnit hertz = { .dim = {0, 0, -1}, .scale = 1 };
        if (!md_unit_same(&a->unit, &hertz) || cimag(a->z))
            return md_fail(ctx, "ftom expects a real frequency in Hz or a compatible unit.");
        x = creal(a->z);
    } else if (!md_real(ctx, a, &x)) return 0;
    switch (fn) {
        case S_FACT: case S_DFACT: {
            if (!md_integer(ctx, a, fn == S_FACT ? 0 : -1, fn == S_FACT ? 170 : 300, &k)) return 0;
            if (!md_work(ctx, (size_t)(fn == S_FACT ? k : (k+1)/2))) return 0;
            double p = 1;
            for (; k > 1; k -= fn == S_FACT ? 1 : 2) p *= k;
            out->z = p;
            break;
        }
        case S_GAMMA: case S_LGAMMA:
            if (x <= 0 && x == trunc(x)) return md_fail(ctx, "Gamma has a pole at this integer.");
            if (fn == S_LGAMMA) return log_abs_gamma(ctx, x, out);
            out->z = tgamma(x);
            break;
        case S_ERF: out->z = erf(x); break;
        case S_ERFC: out->z = erfc(x); break;
        case S_EXPM1: out->z = expm1(x); break;
        case S_LOG1P:
            if (x <= -1) return md_fail(ctx, "log1p needs x > -1.");
            out->z = log1p(x); break;
        case S_CEIL: out->z = ceil(x); break;
        case S_FLOOR: out->z = floor(x); break;
        case S_TRUNC: out->z = trunc(x); break;
        case S_FRAC: out->z = x-trunc(x); break;
        case S_ROUND: {
            if (n == 2 && !md_integer(ctx, a+1, -308, 308, &k)) return 0;
            if (!k) { out->z = round(x); break; }
            double factor = pow(10, fabs((double)k));
            /* A decimal step below the spacing of representable numbers
               cannot affect x. Scaling and unscaling it can lose an ulp. */
            if (k < 0) out->z = fabs(x)/factor >= 0x1p53 ? x : round(x/factor)*factor;
            else out->z = fabs(x) >= 0x1p53/factor ? x : round(x*factor)/factor;
            break;
        }
        case S_DEGREES: out->z = x * (180 / MD_PI); break;
        case S_RADIANS: out->z = x * (MD_PI / 180); break;
        case S_SOFTPLUS: out->z = fmax(x,0) + log1p(exp(-fabs(x))); break;
        case S_LOGISTIC: {
            double tail = exp(-fabs(x));
            out->z = (x < 0 ? tail : 1) / (1 + tail);
            break;
        }
        case S_PCT: out->z = x / 100; break;
        case S_DB: case S_FTOM:
            if (x <= 0) return md_fail(ctx, "Expected a positive value.");
            out->z = fn == S_DB ? 20 * log10(x) : 69 + 12*(log2(x)-log2(440.0));
            break;
        case S_UNDB: out->z = pow(10, x/20); break;
        case S_MTOF: {
            double octaves = (x - 69) / 12;
            out->z = octaves < DBL_MIN_EXP ? exp2(octaves + log2(440.0)) : 440 * exp2(octaves);
            break;
        }
        case S_LAMBERTW:
            if (n == 2 && !md_integer(ctx, a+1, -1, 0, &k)) return 0;
            return lambert(ctx, x, k, out);
        case S_ELLIPK: case S_ELLIPE: return elliptic(ctx, x, fn == S_ELLIPE, out);
        case S_FIB: {
            if (!md_integer(ctx, a, 0, 1476, &k) || !md_work(ctx, (size_t)k)) return 0;
            double f = 0, g = 1;
            /* F(1476) fits in a double. Its successor does not. */
            for (long long i = 1; i < k; ++i) {
                double next = f + g;
                f = g;
                g = next;
            }
            out->z = k ? g : 0;
            break;
        }
        default: return md_fail(ctx, "Unknown real function.");
    }
    return 1;
}

#define SAFE_INT 9007199254740991LL

static int counting(MdCtx *ctx, Science fn, const MdValue *a, size_t n, MdValue *out)
{
    if (fn == S_GCD || fn == S_LCM) {
        long long value = fn == S_GCD ? 0 : 1;
        size_t steps = 0;
        int overflow = 0;
        for (size_t j = 0; j < n; ++j) {
            long long t;
            if (!md_integer(ctx, a+j, -SAFE_INT, SAFE_INT, &t)) return 0;
            t = llabs(t);
            /* A later zero makes the whole LCM zero, even if an earlier
               pair exceeded exact integer precision. Validate all inputs. */
            if (fn == S_LCM && (!t || !value)) {
                value = overflow = 0;
                continue;
            }
            if (overflow || (fn == S_GCD && value == 1)) continue;
            long long u = value, v = t;
            while (v) {
                ++steps;
                long long r = u % v;
                u = v;
                v = r;
            }
            if (fn == S_GCD) value = u;
            else if (value / u > SAFE_INT / t) overflow = 1;
            else value = (value / u) * t;
        }
        if (!md_work(ctx, steps)) return 0;
        if (overflow) return md_fail(ctx, "LCM exceeds 53-bit integer precision. Use :exact.");
        out->z = (double)value;
        return 1;
    }
    long long total, k;
    if (!md_integer(ctx, a, 0, SAFE_INT, &total) ||
        !md_integer(ctx, a+1, 0, total, &k)) return 0;
    if (fn == S_CHOOSE && total-k < k) k = total-k;
    if (k > 1024) return md_fail(ctx, "Result exceeds binary64 range. Use :exact.");
    if (!md_work(ctx, (size_t)k)) return 0;
    /* Each partial binomial coefficient is integral. With k <= 1024,
       SAFE_INT * k fits in a signed 64-bit intermediate. */
    long long exact = 1;
    long double p = 0;
    for (long long i = 1; i <= k; ++i) {
        long long factor = fn == S_CHOOSE ? total-k+i : total-i+1;
        long long divisor = fn == S_CHOOSE ? i : 1;
        if (!p && exact <= SAFE_INT * divisor / factor) {
            exact = exact * factor / divisor;
            continue;
        }
        if (!p) p = exact;
        long double ratio = (long double)factor / divisor;
        if (p > DBL_MAX / ratio)
            return md_fail(ctx, "Result exceeds binary64 range. Use :exact.");
        p *= ratio;
    }
    if (p > DBL_MAX) return md_fail(ctx, "Result exceeds binary64 range. Use :exact.");
    out->z = p ? (double)p : (double)exact;
    return 1;
}

/* SplitMix64 is a reproducible stream for simulation. Its state is part of
   the same snapshot as the result, so undo also restores the next draw. */
static uint64_t draw(MdCtx *ctx)
{
    uint64_t x = (ctx->state.rng += UINT64_C(0x9e3779b97f4a7c15));
    x = (x ^ (x >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    x = (x ^ (x >> 27)) * UINT64_C(0x94d049bb133111eb);
    return x ^ (x >> 31);
}

static double uniform(MdCtx *ctx)
{
    return (double)(draw(ctx) >> 11) * 0x1p-53;
}

static int draws(MdCtx *ctx, Science fn, const MdValue *a, size_t n, MdValue *out)
{
    if (ctx->sampling)
        return md_hard_fail(ctx, "Assign random draws to a variable before sampling a function.");
    if (fn == S_RAND) out->z = uniform(ctx);
    else if (fn == S_RANDINT) {
        long long lo, hi;
        if (!md_integer(ctx, a, -SAFE_INT, SAFE_INT, &lo) ||
            !md_integer(ctx, a+1, lo, SAFE_INT, &hi)) return 0;
        uint64_t span = (uint64_t)(hi-lo) + 1;
        uint64_t cutoff = (0 - span) % span;
        uint64_t sample;
        do {
            sample = draw(ctx);
            if (sample < cutoff && !md_work(ctx, 1)) return 0;
        } while (sample < cutoff);
        out->z = (double)(lo + (long long)(sample % span));
    } else if (fn == S_RANDN) {
        double mean = 0, sd = 1;
        if (n && !md_real(ctx, a, &mean)) return 0;
        if (n > 1 && !md_real(ctx, a+1, &sd)) return 0;
        if (sd < 0) return md_fail(ctx, "Standard deviation must be nonnegative.");
        double radius = sqrt(-2*log1p(-uniform(ctx)));
        out->z = fma(sd, radius*cos(2*MD_PI*uniform(ctx)), mean);
    } else {
        long long r, c;
        if (!md_integer(ctx, a, 1, MD_MAX_CELLS, &r) ||
            !md_integer(ctx, a+1, 1, MD_MAX_CELLS, &c) ||
            !md_array(ctx, (size_t)r, (size_t)c, out)) return 0;
        for (size_t i = 0; i < (size_t)(r*c); ++i) out->data[i] = uniform(ctx);
    }
    ctx->changed = 1;
    return 1;
}

static int range_row(MdCtx *ctx, double a, double b, double step, MdValue *out)
{
    if (!step || (b > a && step < 0) || (b < a && step > 0))
        return md_fail(ctx, "Choose a nonzero step toward the endpoint.");
    double count = signbit(a) != signbit(b) && fabs(a) > DBL_MAX - fabs(b)
                 ? b/step - a/step : (b-a)/step;
    if (!isfinite(count) || count >= MD_MAX_CELLS)
        return md_fail(ctx, "Range exceeds %d entries.", MD_MAX_CELLS);
    double closest = round(count);
    int hit = fabs(count-closest) <= 8*DBL_EPSILON*fabs(count);
    size_t len = (size_t)(hit ? closest : floor(count)) + 1;
    if (len > MD_MAX_CELLS)
        return md_fail(ctx, "Range exceeds %d entries.", MD_MAX_CELLS);
    if (!md_array(ctx, 1, len, out)) return 0;
    out->data[0] = a;
    for (size_t i = 1; i < len; ++i) {
        double x = hit && i == len - 1 ? b : fma((double)i, step, a);
        if (x == creal(out->data[i-1]))
            return md_fail(ctx, "Range step is too small to distinguish adjacent values.");
        out->data[i] = x;
    }
    return 1;
}

/* A common power of two keeps both norms and the difference in range.
   The absolute tolerance must be scaled by exactly the same factor. */
static int close_enough(MdNum a, MdNum b, double tol)
{
    if (a == b || tol >= 2) return 1;
    if (!tol) return 0;
    double peak = fmax(fmax(fabs(creal(a)), fabs(cimag(a))),
                       fmax(fabs(creal(b)), fabs(cimag(b))));
    int shift = peak > 1 ? -ilogb(peak) : 0;
    double ar = scalbn(creal(a), shift), ai = scalbn(cimag(a), shift);
    double br = scalbn(creal(b), shift), bi = scalbn(cimag(b), shift);
    double scale = fmax(scalbn(1.0, shift), fmax(hypot(ar, ai), hypot(br, bi)));
    return hypot(ar-br, ai-bi) / scale <= tol;
}

static double interpolate(double a, double b, double t)
{
    if (!t || a == b) return a;
    if (t == 1) return b;
    /* For opposite signs b-a can overflow. For equal signs weighted
       terms could overflow during extrapolation even if the result fits. */
    if ((a < 0 && b > 0) || (a > 0 && b < 0)) return fma(t, b, (1-t)*a);
    return fma(t, b-a, a);
}

static int coordinate_norm(MdCtx *ctx, const MdValue *a, size_t n, MdValue *out)
{
    double scale = 0;
    for (size_t i = 0; i < n; ++i) {
        if (cimag(a[i].z) || a[i].unit.offset || !md_unit_same(&a[i].unit, &a->unit))
            return md_fail(ctx, "hypot expects real coordinates with matching linear units.");
        scale = fmax(scale, fabs(creal(a[i].z)));
    }
    out->unit = a->unit;
    if (n == 2) {
        out->z = hypot(creal(a[0].z), creal(a[1].z));
        return 1;
    }
    if (!scale) return 1;
    /* Scale once and compensate the sum. Chaining pairwise hypot calls
       can lose every increment when all coordinates are subnormal. */
    double sum = 0, correction = 0;
    for (size_t i = 0; i < n; ++i) {
        double x = creal(a[i].z) / scale;
        double y = fma(x, x, -correction);
        double next = sum + y;
        correction = (next - sum) - y;
        sum = next;
    }
    out->z = scale * sqrt(sum);
    return 1;
}

static int real_arithmetic(MdCtx *ctx, Science fn, const MdValue *a, MdValue *out)
{
    if (cimag(a[0].z) || cimag(a[1].z) || (fn != S_MOD && cimag(a[2].z)))
        return md_fail(ctx, "%s requires real arguments.", md_scalar_fns[fn].name);
    double x = creal(a[0].z), y = creal(a[1].z);
    double z = fn == S_MOD ? 0 : creal(a[2].z);
    if (fn == S_FMA) {
        /* Combine dimensions only. Forming x*y first would defeat fma. */
        char why[192];
        MdUnit product;
        if (!md_unit_combine(&a[0].unit, &a[1].unit, 0, &product, why, sizeof(why)))
            return md_fail(ctx, "%s", why);
        if (!md_unit_same(&product, &a[2].unit))
            return md_fail(ctx, "fma requires x*y and z to have matching dimensions.");
        if (!md_unit_plain(&product)) out->unit = a[2].unit.offset ? a[2].unit : product;
        out->z = fma(x, y, z);
        return 1;
    }
    if (!md_unit_same(&a[0].unit, &a[1].unit) ||
        (fn == S_CLAMP && !md_unit_same(&a[0].unit, &a[2].unit)))
        return md_fail(ctx, "%s requires matching dimensions.", md_scalar_fns[fn].name);
    if (!md_unit_plain(&a[0].unit)) out->unit = a[0].unit;
    if (fn == S_CLAMP) {
        if (z < y) return md_fail(ctx, "Lower bound exceeds upper bound.");
        out->z = fmin(fmax(x, y), z);
    } else {
        if (a[0].unit.offset || a[1].unit.offset)
            return md_fail(ctx, "Modulo requires values without offset units.");
        if (!y) return md_fail(ctx, "Modulo by zero.");
        double r = fmod(x, y);
        if (r && ((r < 0) != (y < 0))) {
            r += y;
            if (r == y) r = nextafter(y, 0);
        }
        out->z = r;
    }
    return 1;
}

static int multi(MdCtx *ctx, Science fn, const MdValue *a, size_t n, MdValue *out)
{
    if (fn == S_POW) return md_binary(ctx, "^", a, a+1, out);
    if (fn == S_ROOT) {
        long long k;
        if (!md_integer(ctx, a+1, -1000000, 1000000, &k)) return 0;
        return root_value(ctx, a, k, out);
    }
    if (fn == S_POLAR) {
        if (cimag(a->z) || creal(a->z) < 0 || a->unit.offset)
            return md_fail(ctx, "A modulus must be real, nonnegative and linear.");
        if (cimag(a[1].z)) return md_fail(ctx, "Phase must be real.");
        if (!trigonometry(ctx, S_CIS, a+1, out)) return 0;
        out->z *= a->z;
        out->unit = a->unit;
        return 1;
    }
    if (fn >= S_GCD && fn <= S_PERM) return counting(ctx, fn, a, n, out);
    if (fn == S_MOD || fn == S_CLAMP || fn == S_FMA)
        return real_arithmetic(ctx, fn, a, out);
    if (fn == S_HYPOT) return coordinate_norm(ctx, a, n, out);
    if (fn == S_NEAR) {
        double tol = 1e-12;
        if (n == 3 && !md_real(ctx, a+2, &tol)) return 0;
        if (tol < 0 || !md_unit_same(&a->unit, &a[1].unit))
            return md_fail(ctx, "near expects matching dimensions and nonnegative tolerance.");
        out->z = close_enough(a[0].z, a[1].z, tol);
        return 1;
    }
    if (fn == S_LERP) {
        double t;
        if (!md_real(ctx, a+2, &t)) return 0;
        if (!md_unit_same(&a->unit, &a[1].unit))
            return md_fail(ctx, "Interpolation needs compatible units.");
        if ((a->unit.offset || a[1].unit.offset) && (cimag(a->z) || cimag(a[1].z)))
            return md_fail(ctx, "Offset temperatures require real endpoints.");
        *out = *a;
        out->z = interpolate(creal(a->z), creal(a[1].z), t)
               + I * interpolate(cimag(a->z), cimag(a[1].z), t);
        return 1;
    }
    if (fn == S_ATAN2 || fn == S_COMPLEX) {
        if (cimag(a->z) || cimag(a[1].z) || a->unit.offset || a[1].unit.offset ||
            !md_unit_same(&a->unit, &a[1].unit))
            return md_fail(ctx, "Expected two real numbers in compatible linear units.");
        if (fn == S_COMPLEX) {
            out->z = creal(a->z) + I*creal(a[1].z);
            out->unit = a->unit;
        } else {
            if (a->z == 0 && a[1].z == 0) return md_fail(ctx, "The origin has no direction.");
            out->z = atan2(creal(a->z), creal(a[1].z))/md_angle_scale(ctx);
        }
        return 1;
    }
    double x, y, z = 0;
    if (!md_real(ctx, a, &x) || !md_real(ctx, a+1, &y)) return 0;
    if (n > 2 && !md_real(ctx, a+2, &z)) return 0;
    switch (fn) {
        case S_BETA: {
            if (x <= 0 || y <= 0) return md_fail(ctx, "beta needs positive real inputs.");
            long double result = x == 1 || y == 1 ? 1.0L / (x == 1 ? y : x)
                                                 : expl(md_log_beta(x, y));
            if (result > DBL_MAX) return md_fail(ctx, "Beta exceeds binary64 range.");
            out->z = (double)result;
            break;
        }
        case S_RANGE: return range_row(ctx, x, y, n > 2 ? z : x <= y ? 1 : -1, out);
        default: return md_fail(ctx, "Unrecognized scalar operation.");
    }
    return 1;
}

static int calc(MdCtx *ctx, Science fn, const MdValue *a, size_t n, MdValue *out)
{
    *out = md_scalar(0);
    if (fn <= S_LOG10) return complex_math(ctx, fn, a, n, out);
    if (fn <= S_SI) return components(ctx, fn, a, out);
    if (fn <= S_FIB) return real_math(ctx, fn, a, n, out);
    if (fn >= S_RAND) return draws(ctx, fn, a, n, out);
    return multi(ctx, fn, a, n, out);
}

/* fn points into md_scalar_fns. Parsed expressions and polar graphs can
   reuse this pointer across samples without a second name lookup. */
int md_scalar_apply(MdCtx *ctx, const MdFn *fn, const MdValue *a, size_t n, MdValue *out)
{
    if (n < (size_t)fn->min_args || n > (size_t)fn->max_args)
        return md_hard_fail(ctx, "Wrong argument count. Use %s.", fn->usage);
    Science id = (Science)(fn - md_scalar_fns);
    if (id == S_POW && (a->data || a[1].data)) return md_binary(ctx, "^", a, a+1, out);
    for (size_t j = 1; j < n; ++j)
        if (a[j].data) return md_fail(ctx, "Argument %zu of %s must be scalar.", j+1, fn->name);
    if (!n || !a->data) return calc(ctx, id, a, n, out);
    if (id > S_FIB && id != S_ROOT)
        return md_fail(ctx, "Expected a scalar input to %s.", fn->name);
    if (!md_array(ctx, a->rows, a->cols, out)) return 0;
    MdValue item[2], result;
    item[0] = md_scalar(0);
    if (n == 2) item[1] = a[1];
    for (size_t j = 0; j < a->rows*a->cols; ++j) {
        item[0].z = a->data[j];
        if (!calc(ctx, id, item, n, &result)) {
            if (!ctx->fatal) {
                size_t used = strlen(ctx->error);
                snprintf(ctx->error + used, sizeof(ctx->error) - used,
                         " In %s at row %zu, column %zu.", fn->name,
                         j / a->cols + 1, j % a->cols + 1);
            }
            return 0;
        }
        out->data[j] = result.z;
    }
    return 1;
}

int md_scalar_call(MdCtx *ctx, const char *name, const MdValue *a, size_t n, MdValue *out)
{
    for (const MdFn *fn = md_scalar_fns; fn->name; ++fn)
        if (!strcmp(name, fn->name)) return md_scalar_apply(ctx, fn, a, n, out);
    return md_fail(ctx, "Unknown scalar function '%s'.", name);
}
