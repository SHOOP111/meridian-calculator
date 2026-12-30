#include "engine.h"

#include <float.h>
#include <math.h>
#include <string.h>

/* Both components can be near DBL_MAX while the quotient is near one.
   Keep the intermediate division wide where the target supports it. */
static int quotient(MdCtx *ctx, MdNum a, MdNum b, MdNum *out)
{
    if (!cimag(b)) {
        *out = cimag(a) ? a / creal(b) : creal(a) / creal(b);
        return 1;
    }
    long double complex z = (long double complex)a / b;
    if (!isfinite(creall(z)) || !isfinite(cimagl(z)) ||
        fabsl(creall(z)) > DBL_MAX || fabsl(cimagl(z)) > DBL_MAX)
        return md_fail(ctx, "Complex quotient exceeds the finite numeric range.");
    *out = (MdNum)z;
    return 1;
}

int md_power(MdCtx *ctx, MdNum a, MdNum b, MdNum *out)
{
    if (b == 0.0 || a == 1.0) { *out = 1.0; return 1; }
    if (b == 1.0) { *out = a; return 1; }
    if (a == 0.0) {
        if (cimag(b) || creal(b) < 0)
            return md_fail(ctx, "Zero cannot have a negative or nonreal exponent.");
        *out = 0;
        return 1;
    }
    if (!cimag(b)) {
        double p = creal(b);
        if (p == 0.5 || p == -0.5) {
            MdNum root = cimag(a) ? csqrt(a)
                       : creal(a) < 0 ? I*sqrt(-creal(a)) : sqrt(creal(a));
            if (p < 0) return quotient(ctx, 1, root, out);
            *out = root;
            return 1;
        }
        int integer = isfinite(p) && trunc(p) == p;
        if (!cimag(a) && (creal(a) >= 0 || integer)) {
            *out = pow(creal(a), p);
            return 1;
        }
        /* Half-integer powers of negative reals lie on the imaginary axis.
           Reducing the exponent before multiplying by pi keeps that exact. */
        if (!cimag(a) && fabs(p - trunc(p)) == 0.5) {
            *out = I * copysign(pow(-creal(a), p), remainder(p, 2));
            return 1;
        }
        if (integer && !creal(a)) {
            /* The quadrant remains known even for exponents above 2^53. */
            int quadrant = (int)fmod(p, 4);
            if (cimag(a) < 0) quadrant = -quadrant;
            double magnitude = pow(fabs(cimag(a)), p);
            switch ((unsigned)quadrant & 3u) {
                case 0: *out = magnitude; break;
                case 1: *out = I * magnitude; break;
                case 2: *out = -magnitude; break;
                default: *out = -I * magnitude; break;
            }
            return 1;
        }
        if (integer && fabs(p) <= 0x1p53) {
            if (fabs(p) >= 16 && !md_work(ctx, (size_t)ilogb(fabs(p)))) return 0;
            uint64_t n = (uint64_t)fabs(p);
            MdNum base = a;
            if (p < 0 && !quotient(ctx, 1, a, &base)) return 0;
            MdNum r = 1;
            while (n) {
                if (n & 1) r *= base;
                n >>= 1;
                if (n) base *= base;
            }
            *out = r;
            return 1;
        }
    }
    *out = cpow(cimag(a) ? a : (MdNum)creal(a), b);
    return 1;
}

static int matching(MdCtx *ctx, const MdValue *a, const MdValue *b)
{
    if (md_unit_same(&a->unit, &b->unit)) return 1;
    return md_fail(ctx, "Dimensions differ between [%s] and [%s].",
                   a->unit.label[0] ? a->unit.label : "1",
                   b->unit.label[0] ? b->unit.label : "1");
}

static int add(MdCtx *ctx, const MdValue *a, const MdValue *b, int minus, MdValue *out)
{
    if (!matching(ctx, a, b)) return 0;
    if (!minus && a->unit.offset && b->unit.offset)
        return md_fail(ctx, "Use deltaC or deltaF to add a temperature interval.");
    *out = *a;
    out->z = minus ? a->z - b->z : a->z + b->z;
    if (a->unit.offset && b->unit.offset) {
        /* The interval keeps the left reading's scale, with no zero shift. */
        out->unit.offset = 0;
        strcpy(out->unit.label, a->unit.scale == 1 ? "deltaC" : "deltaF");
    } else if (!minus && b->unit.offset) {
        out->unit = b->unit;
    }
    if (out->unit.offset && cimag(out->z))
        return md_fail(ctx, "Offset temperatures require real values.");
    return 1;
}

static int compare(MdCtx *ctx, const char *op, const MdValue *a, const MdValue *b, MdValue *out)
{
    if (!matching(ctx, a, b)) return 0;
    int result;
    if (*op == '=' || *op == '!') {
        result = *op == '=' ? a->z == b->z : a->z != b->z;
    } else {
        if (cimag(a->z) || cimag(b->z))
            return md_fail(ctx, "Ordering requires real numbers. Use abs(z) to compare magnitudes.");
        double x = creal(a->z), y = creal(b->z);
        if (*op == '<') result = op[1] ? x <= y : x < y;
        else result = op[1] ? x >= y : x > y;
    }
    *out = md_scalar(result);
    return 1;
}

int md_binary(MdCtx *ctx, const char *op, const MdValue *a, const MdValue *b, MdValue *out)
{
    if (!op || !*op || (*op == '.' && !op[1]))
        return md_fail(ctx, "Missing binary operator.");
    if (a->data || b->data) return md_linear_binary(ctx, op, a, b, out);
    if (*op == '.') ++op;
    if (*op == '+' || *op == '-') return add(ctx, a, b, *op == '-', out);
    if (*op == '&' || *op == '|' || !strcmp(op, "<<") || !strcmp(op, ">>")) {
        const char *name = *op == '&' ? "band" : *op == '|' ? "bor" : *op == '<' ? "shl" : "shr";
        MdValue args[] = {*a, *b};
        return md_programmer_call(ctx, name, args, 2, out);
    }
    if (strchr("<>=!", *op)) return compare(ctx, op, a, b, out);
    if (*op == '%') {
        if (!matching(ctx, a, b)) return 0;
        if (cimag(a->z) || cimag(b->z) || a->unit.offset || b->unit.offset)
            return md_fail(ctx, "Remainder needs real values without offset units.");
        if (b->z == 0) return md_fail(ctx, "Remainder by zero.");
        *out = *a;
        out->z = fmod(creal(a->z), creal(b->z));
        return 1;
    }

    char err[256];
    if (*op == '^') {
        if (!md_unit_plain(&b->unit))
            return md_fail(ctx, "An exponent must be dimensionless.");
        if (b->z == 1) { *out = *a; return 1; }
        *out = md_scalar(0);
        if (!md_unit_plain(&a->unit)) {
            if (cimag(b->z)) return md_fail(ctx, "A quantity needs a real exponent.");
            if (!md_unit_power(&a->unit, creal(b->z), &out->unit, err, sizeof(err)))
                return md_fail(ctx, "%s", err);
        }
        return md_power(ctx, a->z, b->z, &out->z);
    }
    if (*op != '*' && *op != '/') return md_fail(ctx, "Unknown operation '%s'.", op);
    int divide = *op == '/';
    if (divide && b->z == 0) return md_fail(ctx, "Division by zero.");
    *out = md_scalar(0);
    if (!md_unit_combine(&a->unit, &b->unit, divide, &out->unit, err, sizeof(err)))
        return md_fail(ctx, "%s", err);
    if (divide) return quotient(ctx, a->z, b->z, &out->z);
    if (!cimag(a->z) && !cimag(b->z)) out->z = creal(a->z) * creal(b->z);
    else out->z = a->z * b->z;
    return 1;
}
