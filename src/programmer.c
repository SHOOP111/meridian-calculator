/* Fixed-width word operations and inspection of finite IEEE 754 values. */
#include "engine.h"

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

enum {
    P_BAND, P_BOR, P_BXOR, P_BNOT, P_SHL, P_SHR, P_SAR, P_ROL, P_ROR,
    P_POPCNT, P_CLZ, P_CTZ, P_BITLEN, P_BITREV, P_BSWAP, P_BTEST, P_BSET,
    P_BCLEAR, P_BTOGGLE, P_BMASK, P_BFIELD, P_BPUT, P_SIGNEXT, P_I32,
    P_U32, P_PACK8, P_UNPACK8,
    P_NEXTUP, P_NEXTDOWN, P_ULP, P_F16, P_F32, P_F16BITS, P_F32BITS,
    P_F64BITS, P_BITSF16, P_BITSF32, P_BITSF64, P_END
};

const MdFn md_programmer_fns[] = {
    [P_BAND]     = {"band",     2, 2, "band(a,b)",       "32-bit AND, also a & b"},
    [P_BOR]      = {"bor",      2, 2, "bor(a,b)",        "32-bit OR, also a | b"},
    [P_BXOR]     = {"bxor",     2, 2, "bxor(a,b)",       "32-bit exclusive OR"},
    [P_BNOT]     = {"bnot",     1, 1, "bnot(x)",         "Complement all 32 bits, also ~x"},
    [P_SHL]      = {"shl",      2, 2, "shl(x,n)",        "Shift left by 0 to 31 bits, also x << n"},
    [P_SHR]      = {"shr",      2, 2, "shr(x,n)",        "Logical right shift by 0 to 31 bits, also x >> n"},
    [P_SAR]      = {"sar",      2, 2, "sar(x,n)",        "Right shift with sign fill, returning an unsigned word"},
    [P_ROL]      = {"rol",      2, 2, "rol(x,n)",        "Rotate a 32-bit word left by 0 to 31 positions"},
    [P_ROR]      = {"ror",      2, 2, "ror(x,n)",        "Rotate a 32-bit word right by 0 to 31 positions"},
    [P_POPCNT]   = {"popcnt",   1, 1, "popcnt(x)",       "Count set bits in a 32-bit word"},
    [P_CLZ]      = {"clz",      1, 1, "clz(x)",          "Count leading zero bits, 32 for zero"},
    [P_CTZ]      = {"ctz",      1, 1, "ctz(x)",          "Count trailing zero bits, 32 for zero"},
    [P_BITLEN]   = {"bitlen",   1, 1, "bitlen(x)",       "Width of the unsigned value in bits, 0 for zero"},
    [P_BITREV]   = {"bitrev",   1, 1, "bitrev(x)",       "Reverse the order of all 32 bits"},
    [P_BSWAP]    = {"bswap",    1, 1, "bswap(x)",        "Reverse the order of four bytes"},
    [P_BTEST]    = {"btest",    2, 2, "btest(x,i)",      "Read bit i as 0 or 1, counting from the right at 0"},
    [P_BSET]     = {"bset",     2, 2, "bset(x,i)",       "Set bit i to 1"},
    [P_BCLEAR]   = {"bclear",   2, 2, "bclear(x,i)",     "Set bit i to 0"},
    [P_BTOGGLE]  = {"btoggle",  2, 2, "btoggle(x,i)",    "Flip bit i"},
    [P_BMASK]    = {"bmask",    2, 2, "bmask(i,w)",      "Mask of w consecutive bits starting at bit i"},
    [P_BFIELD]   = {"bfield",   3, 3, "bfield(x,i,w)",   "Extract w bits starting at bit i and align them to bit 0"},
    [P_BPUT]     = {"bput",     4, 4, "bput(x,i,w,v)",   "Replace w bits at bit i with a value that fits the field"},
    [P_SIGNEXT]  = {"signext",  2, 2, "signext(x,w)",    "Read the low w bits as a signed integer, 1 to 32 bits"},
    [P_I32]      = {"i32",      1, 1, "i32(x)",          "Interpret a word as a signed two's complement integer"},
    [P_U32]      = {"u32",      1, 1, "u32(x)",          "Interpret a word as an unsigned integer"},
    [P_PACK8]    = {"pack8",    1, 4, "pack8(a[,b,c,d])","Pack one to four bytes or a vector, most significant first"},
    [P_UNPACK8]  = {"unpack8",  1, 2, "unpack8(x[,n])",  "Row of the low n bytes, most significant first, default 4"},
    [P_NEXTUP]   = {"nextup",   1, 1, "nextup(x)",       "Next larger finite binary64 number"},
    [P_NEXTDOWN] = {"nextdown", 1, 1, "nextdown(x)",     "Next smaller finite binary64 number"},
    [P_ULP]      = {"ulp",      1, 1, "ulp(x)",          "Place value of the last binary64 significand bit"},
    [P_F16]      = {"f16",      1, 1, "f16(x)",          "Round to binary16, ties to even"},
    [P_F32]      = {"f32",      1, 1, "f32(x)",          "Round to binary32, ties to even"},
    [P_F16BITS]  = {"f16bits",  1, 1, "f16bits(x)",      "Unsigned IEEE 754 binary16 encoding"},
    [P_F32BITS]  = {"f32bits",  1, 1, "f32bits(x)",      "Unsigned IEEE 754 binary32 encoding"},
    [P_F64BITS]  = {"f64bits",  1, 1, "f64bits(x)",      "Binary64 encoding as a row of high and low 32-bit words"},
    [P_BITSF16]  = {"bitsf16",  1, 1, "bitsf16(bits)",   "Decode a finite binary16 value from a 16-bit pattern"},
    [P_BITSF32]  = {"bitsf32",  1, 1, "bitsf32(bits)",   "Decode a finite binary32 value from a word"},
    [P_BITSF64]  = {"bitsf64",  1, 2, "bitsf64(hi,lo)",  "Decode a finite binary64 value from two words or a vector"},
    [P_END] = {0}
};

/* The entire signed and unsigned input range fits in both long long and
   binary64. The conversion to uint32_t is defined modulo 2^32. */
static int word_arg(MdCtx *ctx, const MdValue *arg, uint32_t *out)
{
    long long n;
    if (!md_integer(ctx, arg, INT32_MIN, UINT32_MAX, &n)) return 0;
    *out = (uint32_t)n;
    return 1;
}

static int small_arg(MdCtx *ctx, const MdValue *arg, unsigned lo, unsigned hi,
                     unsigned *out)
{
    long long n;
    if (!md_integer(ctx, arg, lo, hi, &n)) return 0;
    *out = (unsigned)n;
    return 1;
}

static int scalar_result(MdValue *out, double value)
{
    *out = md_scalar(value);
    return 1;
}

/* All widths are in 1..32. All shift counts are in 0..31. */
static uint32_t low_mask(unsigned width)
{
    return UINT32_MAX >> (32 - width);
}

static uint32_t shift_left(uint32_t x, unsigned n)
{
    return (uint32_t)((uint64_t)x << n);
}

static long long signed_value(uint32_t word, unsigned width)
{
    uint32_t part = word & low_mask(width);
    long long sign = 1LL << (width - 1);
    return (long long)part - (part >= (uint32_t)sign ? 2 * sign : 0);
}

static unsigned ones_count(uint32_t x)
{
    unsigned n = 0;
    while (x) {
        x &= x - 1;
        ++n;
    }
    return n;
}

static unsigned zero_count(uint32_t x, int leading)
{
    for (unsigned n = 0; n < 32; ++n)
        if ((x >> (leading ? 31 - n : n)) & 1u) return n;
    return 32;
}

static uint32_t swap_bytes(uint32_t x)
{
    x = ((x >> 8) & UINT32_C(0x00ff00ff)) | ((x & UINT32_C(0x00ff00ff)) << 8);
    return (x >> 16) | shift_left(x, 16);
}

static uint32_t reverse_bits(uint32_t x)
{
    /* Reverse each byte in parallel, then reverse the four bytes. */
    x = ((x >> 1) & UINT32_C(0x55555555)) | ((x & UINT32_C(0x55555555)) << 1);
    x = ((x >> 2) & UINT32_C(0x33333333)) | ((x & UINT32_C(0x33333333)) << 2);
    x = ((x >> 4) & UINT32_C(0x0f0f0f0f)) | ((x & UINT32_C(0x0f0f0f0f)) << 4);
    return swap_bytes(x);
}

/* Accept a vector as a single packed argument or a list of scalars.
   The caller supplies bounded local storage for the former. */
static int vector_args(MdCtx *ctx, const MdValue **args, size_t *argc,
                       MdValue *items, size_t limit)
{
    const MdValue *v = *args;
    if (*argc != 1 || !v->data) return 1;
    if ((v->rows != 1 && v->cols != 1) || !v->rows || !v->cols ||
        v->rows > limit || v->cols > limit)
        return md_fail(ctx, "Expected a vector of up to %zu entries.", limit);
    *argc = v->rows * v->cols;
    for (size_t i = 0; i < *argc; ++i)
        items[i] = md_scalar(v->data[i]);
    *args = items;
    return 1;
}

static int pack_bytes(MdCtx *ctx, const MdValue *args, size_t argc, MdValue *out)
{
    MdValue items[4];
    if (!vector_args(ctx, &args, &argc, items, 4)) return 0;
    uint32_t word = 0;
    for (size_t i = 0; i < argc; ++i) {
        unsigned octet;
        if (!small_arg(ctx, &args[i], 0, 255, &octet)) return 0;
        word = shift_left(word, 8) | octet;
    }
    return scalar_result(out, word);
}

static int unpack_bytes(MdCtx *ctx, uint32_t x, const MdValue *args,
                        size_t argc, MdValue *out)
{
    unsigned n = 4;
    if (argc == 2 && !small_arg(ctx, &args[1], 1, 4, &n)) return 0;
    if (!md_array(ctx, 1, n, out)) return 0;
    for (unsigned i = 0; i < n; ++i)
        out->data[i] = (x >> (8 * (n - i - 1))) & 255u;
    return 1;
}

static int field_call(MdCtx *ctx, int op, const MdValue *args, MdValue *out)
{
    uint32_t x = 0;
    if (op != P_BMASK) {
        if (!word_arg(ctx, &args[0], &x)) return 0;
        ++args;
    }
    unsigned pos, width;
    if (!small_arg(ctx, &args[0], 0, 31, &pos) ||
        !small_arg(ctx, &args[1], 1, 32 - pos, &width)) return 0;
    uint32_t low = low_mask(width), mask = shift_left(low, pos);
    if (op == P_BMASK) return scalar_result(out, mask);
    if (op == P_BFIELD) return scalar_result(out, (x >> pos) & low);
    uint32_t field;
    if (!word_arg(ctx, &args[2], &field)) return 0;
    if (field > low)
        return md_fail(ctx, "The replacement value must fit in %u bits.", width);
    return scalar_result(out, (x & ~mask) | shift_left(field, pos));
}

static int position_call(MdCtx *ctx, int op, uint32_t x, const MdValue *arg,
                         MdValue *out)
{
    unsigned n;
    if (!small_arg(ctx, arg, 0, 31, &n)) return 0;
    uint32_t bit = shift_left(1, n);
    uint32_t r;
    switch (op) {
    case P_BTEST:   r = (x >> n) & 1u; break;
    case P_BSET:    r = x | bit; break;
    case P_BCLEAR:  r = x & ~bit; break;
    case P_BTOGGLE: r = x ^ bit; break;
    case P_SHL:     r = shift_left(x, n); break;
    case P_SHR:     r = x >> n; break;
    case P_SAR:
        r = x >> n;
        if (x >> 31) r |= (uint32_t)~low_mask(32 - n);
        break;
    case P_ROL: r = n ? shift_left(x, n) | (x >> (32 - n)) : x; break;
    case P_ROR: r = n ? (x >> n) | shift_left(x, 32 - n) : x; break;
    default: return md_hard_fail(ctx, "Invalid bit position operation.");
    }
    return scalar_result(out, r);
}

static int word_call(MdCtx *ctx, int op, const MdValue *args, size_t argc,
                     MdValue *out)
{
    if (op == P_PACK8) return pack_bytes(ctx, args, argc, out);
    if (op == P_BMASK || op == P_BFIELD || op == P_BPUT)
        return field_call(ctx, op, args, out);

    uint32_t x;
    if (!word_arg(ctx, &args[0], &x)) return 0;
    switch (op) {
    case P_BAND: case P_BOR: case P_BXOR: {
        uint32_t y;
        if (!word_arg(ctx, &args[1], &y)) return 0;
        uint32_t value = op == P_BAND ? (x & y) : op == P_BOR ? (x | y) : (x ^ y);
        return scalar_result(out, value);
    }
    case P_BNOT:    return scalar_result(out, (uint32_t)~x);
    case P_POPCNT:  return scalar_result(out, ones_count(x));
    case P_CLZ:     return scalar_result(out, zero_count(x, 1));
    case P_CTZ:     return scalar_result(out, zero_count(x, 0));
    case P_BITLEN:  return scalar_result(out, 32 - zero_count(x, 1));
    case P_BITREV:  return scalar_result(out, reverse_bits(x));
    case P_BSWAP:   return scalar_result(out, swap_bytes(x));
    case P_SIGNEXT: {
        unsigned width;
        if (!small_arg(ctx, &args[1], 1, 32, &width)) return 0;
        return scalar_result(out, (double)signed_value(x, width));
    }
    case P_I32:     return scalar_result(out, (double)signed_value(x, 32));
    case P_U32:     return scalar_result(out, x);
    case P_UNPACK8: return unpack_bytes(ctx, x, args, argc, out);
    default:        return position_call(ctx, op, x, &args[1], out);
    }
}

/* The encoding is built numerically. This avoids aliasing, depends on no
   byte order, and handles binary16 directly from the binary64 input. */
typedef struct {
    int width, exponent_bits, fraction_bits, bias;
} BinaryFormat;

static const BinaryFormat binary16 = {16, 5, 10, 15};
static const BinaryFormat binary32 = {32, 8, 23, 127};
static const BinaryFormat binary64 = {64, 11, 52, 1023};

typedef struct {
    int negative, field, exponent;
    uint64_t fraction, significand;
} BinaryParts;

static int binary_supported(MdCtx *ctx)
{
#if FLT_RADIX == 2 && DBL_MANT_DIG == 53 && DBL_MIN_EXP == -1021 && DBL_MAX_EXP == 1024 \
    && (!defined(DBL_HAS_SUBNORM) || DBL_HAS_SUBNORM != 0)
    (void)ctx;
    return 1;
#else
    return md_fail(ctx, "Floating-point inspection requires binary64 with subnormal values.");
#endif
}

static int reserved_field(BinaryFormat f)
{
    return (1 << f.exponent_bits) - 1;
}

static BinaryParts split_pattern(uint64_t pattern, BinaryFormat f)
{
    BinaryParts p;
    uint64_t hidden = UINT64_C(1) << f.fraction_bits;
    p.negative = (int)((pattern >> (f.width - 1)) & 1u);
    p.field = (int)((pattern >> f.fraction_bits) & (uint64_t)reserved_field(f));
    p.exponent = (p.field ? p.field : 1) - f.bias;
    p.fraction = pattern & (hidden - 1);
    p.significand = p.fraction | (p.field ? hidden : 0);
    return p;
}

/* The argument is finite, nonnegative and at most 2^53. All intermediate
   integer values, including the rounded result, are exactly representable. */
static uint64_t nearest_even(double a)
{
    uint64_t n = (uint64_t)a;
    double tail = a - (double)n;
    if (tail > 0.5 || (tail == 0.5 && (n & 1u))) ++n;
    return n;
}

static int encode_finite(double value, BinaryFormat f, uint64_t *pattern)
{
    uint64_t sign = signbit(value) ? UINT64_C(1) << (f.width - 1) : 0;
    double a = fabs(value);
    if (!a) {
        *pattern = sign;
        return 1;
    }
    int power;
    double m = frexp(a, &power);
    int field = power - 1 + f.bias;
    if (field >= reserved_field(f)) return 0;
    if (field <= 0) {
        /* Subnormals have uniform spacing. Rounding can also produce the
           minimum normal, whose encoding follows the last subnormal. */
        *pattern = sign | nearest_even(ldexp(a, f.bias - 1 + f.fraction_bits));
        return 1;
    }
    uint64_t hidden = UINT64_C(1) << f.fraction_bits;
    uint64_t sig = nearest_even(ldexp(m, f.fraction_bits + 1));
    if (sig == 2 * hidden) {
        sig = hidden;
        if (++field == reserved_field(f)) return 0;
    }
    *pattern = sign | ((uint64_t)field << f.fraction_bits) | (sig - hidden);
    return 1;
}

static int decode_finite(uint64_t pattern, BinaryFormat f, double *value)
{
    BinaryParts p = split_pattern(pattern, f);
    if (p.field == reserved_field(f)) return 0;
    double magnitude = ldexp((double)p.significand, p.exponent - f.fraction_bits);
    *value = p.negative ? -magnitude : magnitude;
    return 1;
}

static int decode_args(MdCtx *ctx, int op, const MdValue *args, size_t argc,
                       MdValue *out)
{
    BinaryFormat f;
    uint64_t pattern;
    if (op == P_BITSF16) {
        unsigned half;
        if (!small_arg(ctx, &args[0], 0, 65535, &half)) return 0;
        f = binary16;
        pattern = half;
    } else if (op == P_BITSF32) {
        uint32_t word;
        if (!word_arg(ctx, &args[0], &word)) return 0;
        f = binary32;
        pattern = word;
    } else {
        MdValue items[2];
        if (!vector_args(ctx, &args, &argc, items, 2)) return 0;
        if (argc != 2)
            return md_fail(ctx, "Use bitsf64(hi,lo) or a vector of two words.");
        uint32_t hi, lo;
        if (!word_arg(ctx, &args[0], &hi) || !word_arg(ctx, &args[1], &lo))
            return 0;
        f = binary64;
        pattern = ((uint64_t)hi << 32) | lo;
    }
    double value;
    if (!decode_finite(pattern, f, &value))
        return md_fail(ctx, "This binary%d pattern encodes infinity or NaN.", f.width);
    return scalar_result(out, value);
}

static double unit_in_last_place(double value)
{
    int power;
    (void)frexp(value, &power);
    if (value == 0 || power < DBL_MIN_EXP) power = DBL_MIN_EXP;
    return ldexp(1.0, power - DBL_MANT_DIG);
}

static int neighbor(double value, int upward, double *next)
{
    double end = upward ? DBL_MAX : -DBL_MAX;
    if (value == end) return 0;
    *next = nextafter(value, end);
    return 1;
}

static int floating_call(MdCtx *ctx, int op, const MdValue *args, size_t argc,
                         MdValue *out)
{
    if (!binary_supported(ctx)) return 0;
    if (op == P_BITSF16 || op == P_BITSF32 || op == P_BITSF64)
        return decode_args(ctx, op, args, argc, out);
    double x;
    if (!md_real(ctx, &args[0], &x)) return 0;
    if (op == P_NEXTUP || op == P_NEXTDOWN) {
        double next;
        if (!neighbor(x, op == P_NEXTUP, &next))
            return md_fail(ctx, "No further finite binary64 value in this direction.");
        return scalar_result(out, next);
    }
    if (op == P_ULP) return scalar_result(out, unit_in_last_place(x));

    BinaryFormat f = op == P_F64BITS ? binary64 :
                     (op == P_F16BITS || op == P_F16) ? binary16 : binary32;
    uint64_t bits;
    if (!encode_finite(x, f, &bits))
        return md_fail(ctx, "Rounding exceeds the finite binary%d range.", f.width);
    if (op == P_F64BITS) {
        /* A single binary64 number cannot preserve every 64-bit integer. */
        if (!md_array(ctx, 1, 2, out)) return 0;
        out->data[0] = (uint32_t)(bits >> 32);
        out->data[1] = (uint32_t)bits;
        return 1;
    }
    if (op == P_F16BITS || op == P_F32BITS)
        return scalar_result(out, (double)bits);
    double result;
    if (!decode_finite(bits, f, &result))
        return md_fail(ctx, "Cannot decode this floating-point result.");
    return scalar_result(out, result);
}

int md_programmer_apply(MdCtx *ctx, const MdFn *fn, const MdValue *args,
                        size_t argc, MdValue *out)
{
    int op = (int)(fn - md_programmer_fns);
    if (argc < (size_t)fn->min_args || argc > (size_t)fn->max_args)
        return md_hard_fail(ctx, "Wrong argument count. Use %s.", fn->usage);
    if (op >= P_NEXTUP)
        return floating_call(ctx, op, args, argc, out);
    return word_call(ctx, op, args, argc, out);
}

int md_programmer_call(MdCtx *ctx, const char *name, const MdValue *args,
                       size_t argc, MdValue *out)
{
    for (const MdFn *fn = md_programmer_fns; fn->name; ++fn)
        if (!strcmp(fn->name, name)) return md_programmer_apply(ctx, fn, args, argc, out);
    return md_hard_fail(ctx, "Unknown programmer function '%s'.", name);
}

static void write_binary(MdBuf *out, uint64_t word, int count, int group)
{
    char bits[128]; /* up to 64 binary digits and 63 separators */
    size_t n = 0;
    for (int bit = count - 1; bit >= 0; --bit) {
        bits[n++] = ((word >> bit) & 1u) ? '1' : '0';
        if (bit && group && bit % group == 0) bits[n++] = ' ';
    }
    md_putn(out, bits, n);
}

static void write_octets(MdBuf *out, uint32_t word, int little)
{
    for (unsigned i = 0; i < 4; ++i) {
        unsigned shift = 8 * (little ? i : 3 - i);
        if (i) md_putc(out, ' ');
        md_printf(out, "%02X", (unsigned)((word >> shift) & 255u));
    }
}

static void write_word(MdBuf *out, uint32_t word)
{
    unsigned long long u = word;
    md_puts(out, "32-bit word\n");
    md_printf(out, "  Unsigned    %-18llu  Signed      %lld\n", u, signed_value(word, 32));
    md_printf(out, "  Hex         0x%08llX          Octal       0o%011llo\n", u, u);
    md_puts(out, "  Positions   31..24      23..16      15..8       7..0\n"
                 "  Binary      ");
    for (int i = 3; i >= 0; --i) {
        if (i < 3) md_puts(out, "   ");
        write_binary(out, word >> (8 * i), 8, 4);
    }
    md_puts(out, "\n  Bytes       ");
    write_octets(out, word, 0);
    md_puts(out, "  big-endian       ");
    write_octets(out, word, 1);
    md_puts(out, "  little-endian\n");
    unsigned set = ones_count(word);
    md_printf(out, "  Counts      %u set, %u clear    %u leading zeros    %u trailing zeros\n",
              set, 32u - set, zero_count(word, 1), zero_count(word, 0));
    md_puts(out, "  As binary32 ");
    double value;
    if (decode_finite(word, binary32, &value)) {
        md_printf(out, "%.17g", value);
    } else {
        BinaryParts p = split_pattern(word, binary32);
        md_puts(out, p.fraction ? "NaN" : p.negative ? "-infinity" : "+infinity");
    }
}

static void write_narrow(MdBuf *out, double x, BinaryFormat f)
{
    uint64_t pattern;
    double rounded;
    md_printf(out, "  Binary%d    ", f.width);
    if (!encode_finite(x, f, &pattern) || !decode_finite(pattern, f, &rounded)) {
        md_puts(out, "outside finite range");
        return;
    }
    md_printf(out, "0x%0*llX%s  %-24.17g  %s", f.width / 4,
              (unsigned long long)pattern, f.width == 16 ? "    " : "",
              rounded, rounded == x ? "exact" : !rounded ? "rounded to zero" : "rounded");
}

static void write_double(MdBuf *out, double x, uint64_t pattern)
{
    BinaryParts p = split_pattern(pattern, binary64);
    const char *kind = p.field ? "normal" : p.fraction ? "subnormal" : "zero";
    md_puts(out, "IEEE 754 binary64\n");
    md_printf(out, "  Value       %.17g  (%s)\n", x, kind);
    md_printf(out, "  Encoding    0x%016llX\n", (unsigned long long)pattern);
    md_printf(out, "  Sign        %d  (%s)\n", p.negative, p.negative ? "negative" : "positive");
    md_puts(out, "  Exponent    ");
    write_binary(out, (uint64_t)p.field, binary64.exponent_bits, 0);
    if (p.field)
        md_printf(out, "  (%d - %d = %+d)", p.field, binary64.bias, p.exponent);
    else if (p.fraction)
        md_printf(out, "  (subnormal exponent %d)", p.exponent);
    else
        md_puts(out, "  (zero)");
    md_puts(out, "\n  Fraction    ");
    write_binary(out, p.fraction, binary64.fraction_bits, 4);

    /* Strip factors of two for a compact exact integer times a power of two. */
    md_puts(out, "\n  Exact       ");
    if (p.negative) md_putc(out, '-');
    if (!p.significand) {
        md_putc(out, '0');
    } else {
        int power = p.exponent - binary64.fraction_bits;
        while (!(p.significand & 1u)) {
            p.significand >>= 1;
            ++power;
        }
        md_printf(out, "%llu * 2^%d", (unsigned long long)p.significand, power);
    }
    md_printf(out, "\n  ULP         %.17g\n", unit_in_last_place(x));
    for (int up = 0; up < 2; ++up) {
        double next;
        md_puts(out, up ? "  Next up     " : "  Next down   ");
        if (neighbor(x, up, &next))
            md_printf(out, "%.17g\n", next);
        else
            md_puts(out, "no finite neighbor\n");
    }
    write_narrow(out, x, binary32);
    md_putc(out, '\n');
    write_narrow(out, x, binary16);
}

static int bits_help(const char *s)
{
    if (!s) return 1;
    while (isspace((unsigned char)*s)) ++s;
    if (!*s) return 1;
    if (!strncmp(s, "--help", 6)) s += 6;
    else if (!strncmp(s, "-h", 2)) s += 2;
    else return 0;
    while (isspace((unsigned char)*s)) ++s;
    return !*s;
}

int md_bits(MdCtx *ctx, const char *input, MdBuf *out)
{
    if (bits_help(input)) {
        md_puts(out,
            ":bits expression\n"
            "  Inspect a finite real value, its binary64 fields and its neighbors.\n"
            "  Integers from -2147483648 to 4294967295 also show a 32-bit word.\n"
            "  :bits 0x1234_ABCD\n"
            "  :bits rol(0x80000001, 4)\n"
            "  :bits 0.1 + 0.2");
        return 1;
    }
    if (!binary_supported(ctx)) return 0;
    MdMark mark = md_mark(ctx);
    MdNode *root = md_parse(ctx, input);
    MdValue v;
    double x;
    int ok = root && md_eval(ctx, root, &v) && md_real(ctx, &v, &x);
    md_rewind(ctx, mark);
    if (!ok) return 0;
    uint64_t pattern;
    if (!encode_finite(x, binary64, &pattern))
        return md_fail(ctx, "Value outside the binary64 range.");
    if (x >= INT32_MIN && x <= UINT32_MAX && trunc(x) == x) {
        write_word(out, (uint32_t)(long long)x);
        md_puts(out, "\n\n");
    }
    write_double(out, x, pattern);
    return 1;
}
