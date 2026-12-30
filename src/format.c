#include "engine.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Move the point in a rounded decimal string. This works even when 10^e
   itself is too small to be representable as a double. */
static void exponential(MdBuf *out, int digits, double x, int engineering)
{
    char decimal[64], significant[20];
    snprintf(decimal, sizeof(decimal), "%.*e", digits - 1, fabs(x));
    char *e = strchr(decimal, 'e');
    if (!e) { md_puts(out, decimal); return; }
    int exponent = atoi(e+1);
    int shift = engineering ? (exponent % 3 + 3) % 3 : 0;
    int n = 0;
    for (char *p = decimal; p != e; ++p)
        if (*p >= '0' && *p <= '9') significant[n++] = *p;
    if (x < 0) md_putc(out, '-');
    for (int i = 0; i <= shift; ++i) md_putc(out, i < n ? significant[i] : '0');
    if (n > shift + 1) {
        md_putc(out, '.');
        md_putn(out, significant + shift + 1, (size_t)(n - shift - 1));
    }
    md_printf(out, "e%+03d", exponent - shift);
}

void md_format_real(MdBuf *out, const MdState *s, double x)
{
    if (!isfinite(x)) {
        md_puts(out, isnan(x) ? "NaN" : signbit(x) ? "-inf" : "inf");
        return;
    }
    if (x == 0) x = 0;
    switch (s->format) {
        case MD_FIXED: {
            /* Use the actual rounded digits to suppress a negative zero,
               including exact half-way cases. Precision is at most 17. */
            char fixed[DBL_MAX_10_EXP + 24];
            int n = snprintf(fixed, sizeof(fixed), "%.*f", s->precision, x);
            if (n < 0 || (size_t)n >= sizeof(fixed)) { out->failed = 1; break; }
            int skip = fixed[0] == '-' && !strpbrk(fixed, "123456789");
            md_putn(out, fixed + skip, (size_t)(n - skip));
            break;
        }
        case MD_SCI: case MD_ENG:
            exponential(out, s->precision, x, s->format == MD_ENG);
            break;
        case MD_AUTO: md_printf(out, "%.*g", s->precision, x); break;
    }
}

static void number(MdBuf *out, const MdState *s, MdNum z)
{
    double a = creal(z), b = cimag(z);
    if (a || !b) md_format_real(out, s, a);
    if (b) {
        if (a) md_puts(out, b < 0 ? " - " : " + ");
        else if (b < 0) md_putc(out, '-');
        if (fabs(b) != 1) md_format_real(out, s, fabs(b));
        md_putc(out, 'i');
    }
}

static void matrix(MdBuf *out, const MdState *s, const MdValue *v, int full)
{
    int large = !full && v->rows * v->cols > 144;
    int crop_rows = large && v->rows > 10;
    int crop_cols = large && v->cols > 12;
    if (crop_rows || crop_cols) md_printf(out, "%zu x %zu\n", v->rows, v->cols);
    md_putc(out, '[');
    for (size_t r = 0; r < v->rows && !out->failed; ++r) {
        if (r) md_puts(out, full || v->rows * v->cols <= 6 ? "; " : ";\n ");
        if (crop_rows && r == 6) {
            md_puts(out, "...\n ");
            r = v->rows - 3;
        }
        for (size_t c = 0; c < v->cols && !out->failed; ++c) {
            if (c) md_puts(out, ", ");
            if (crop_cols && c == 8) {
                md_puts(out, "..., ");
                c = v->cols - 3;
            }
            number(out, s, v->data[r*v->cols + c]);
        }
    }
    md_putc(out, ']');
}

void md_format_value(MdBuf *out, const MdState *s, const MdValue *v, int full)
{
    if (v->data) { matrix(out, s, v, full); return; }
    const MdUnit *u = &v->unit;
    MdNum z = u->label[0] ? md_unit_display(v->z, u) : v->z;
    int parens = u->label[0] && cimag(z);
    if (parens) md_putc(out, '(');
    number(out, s, z);
    if (parens) md_putc(out, ')');
    if (u->label[0]) md_printf(out, "[%s]", u->label);
}
