/* Exact arithmetic for Meridian. Public values have a positive denominator
   and coprime components. Limb arrays become immutable when published. */
#include "engine.h"

#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    X_RADIX = 1000000000,
    X_MAX_WORDS = 2048,
    X_MAX_DIGITS = 9 * X_MAX_WORDS,
    X_WIDE_WORDS = 2 * X_MAX_WORDS + 2,
    X_MAX_PLACES = 10000,
    X_MAX_DEGREE = 64,
    X_MAX_INDEX = 100000,
    X_MAX_DEPTH = 64,
    X_MAX_ARGS = 256,
    X_MAX_STEPS = 4096,
    X_WORK = 64000000,
    X_POOL_WORDS = 8 * 1024 * 1024,
    X_BLOCK_WORDS = 4096
};

typedef struct XBlock {
    struct XBlock *prev;
    size_t used, capacity;
    uint32_t word[];
} XBlock;

typedef struct {
    uint32_t *v;
    size_t capacity;
} XScratch;

typedef struct {
    const char *input, *p, *at;
    char *err;
    size_t errcap, column, space, work;
    unsigned depth;
    XBlock *head;
    XScratch gcd_a, gcd_b, normalized;
    jmp_buf stop;
} Exact;

/* Magnitudes are little-endian in base 10^9. Zero has no limbs. */
typedef struct {
    const uint32_t *v;
    size_t n;
    int sign;
} Big;

typedef struct { Big n, d; } Rat;
typedef struct { Big q, r; } Division;

static const uint32_t powers10[] = {
    1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000
};
static const Big zero = {NULL, 0, 0};
static const Big one = {powers10, 1, 1};

/* All allocations belong to one command. The recovery point lives in a
   different stack frame from the context, so cleanup can read the arena
   after a nonlocal return. No partial result is written on a math error. */
static _Noreturn void xerr(Exact *c, const char *fmt, ...)
{
    c->column = (size_t)(c->at - c->input) + 1;
    if (c->err && c->errcap) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(c->err, c->errcap, fmt, args);
        va_end(args);
    }
    longjmp(c->stop, 1);
}

static void spend(Exact *c, size_t cost)
{
    if (cost > c->work)
        xerr(c, "exact arithmetic work limit reached");
    c->work -= cost;
}

/* Each word is handed out once, zero initialized. */
static uint32_t *words(Exact *c, size_t n)
{
    XBlock *b = c->head;
    if (!b || b->capacity - b->used < n) {
        size_t cap = n > X_BLOCK_WORDS ? n : X_BLOCK_WORDS;
        if (cap > c->space)
            xerr(c, "exact arithmetic memory limit reached");
        b = calloc(1, sizeof(*b) + cap * sizeof(uint32_t));
        if (!b)
            xerr(c, "out of memory in exact arithmetic");
        b->capacity = cap;
        b->prev = c->head;
        c->head = b;
        c->space -= cap;
    }
    uint32_t *result = b->word + b->used;
    b->used += n;
    return result;
}

/* These three scratch arrays are overwritten before use. No published
   value may retain a pointer into them. */
static uint32_t *scratch(Exact *c, XScratch *buffer, size_t n)
{
    if (n > buffer->capacity) {
        size_t capacity = 16;
        while (capacity < n) capacity *= 2;
        buffer->v = words(c, capacity);
        buffer->capacity = capacity;
    }
    return buffer->v;
}

static char *chars(Exact *c, size_t n)
{
    return (char *)words(c, (n + sizeof(uint32_t) - 1) / sizeof(uint32_t));
}

static void check_wide(Exact *c, size_t n)
{
    if (n > X_WIDE_WORDS)
        xerr(c, "exact intermediate exceeds the working digit limit");
}

static void check_size(Exact *c, size_t n)
{
    if (n > X_MAX_WORDS)
        xerr(c, "numerator or denominator exceeds %d digits", X_MAX_DIGITS);
}

static size_t trimmed(const uint32_t *v, size_t n)
{
    while (n && !v[n - 1])
        --n;
    return n;
}

static Big view(const uint32_t *v, size_t n, int sign)
{
    n = trimmed(v, n);
    return n ? (Big){v, n, sign} : zero;
}

/* All individual constants passed here are less than X_RADIX. */
static Big small(Exact *c, uint32_t value)
{
    if (value < 2)
        return value ? one : zero;
    uint32_t *p = words(c, 1);
    *p = value;
    return (Big){p, 1, 1};
}

static Big neg(Big a)
{
    a.sign = -a.sign;
    return a;
}

static Big mag(Big a)
{
    return a.sign < 0 ? neg(a) : a;
}

static int unit(Big a)
{
    return a.n == 1 && a.v[0] == 1;
}

static int odd(Big a)
{
    return a.n && (a.v[0] & 1u);
}

static uint32_t bounded(Exact *c, Big a, unsigned max, const char *what)
{
    if (a.sign < 0 || a.n > 1 || (a.n && a.v[0] > max))
        xerr(c, "%s must be between 0 and %u", what, max);
    return a.n ? a.v[0] : 0;
}

static int raw_cmp(const uint32_t *a, const uint32_t *b, size_t n)
{
    while (n) {
        --n;
        if (a[n] != b[n])
            return a[n] > b[n] ? 1 : -1;
    }
    return 0;
}

static int mag_cmp(Big a, Big b)
{
    if (a.n != b.n)
        return a.n > b.n ? 1 : -1;
    return raw_cmp(a.v, b.v, a.n);
}

static int big_cmp(Big a, Big b)
{
    if (a.sign != b.sign)
        return a.sign > b.sign ? 1 : -1;
    return a.sign * mag_cmp(a, b);
}

/* The low n words of a - b, with the final borrow as the return value.
   The destination may be a. The caller supplies n >= m. */
static uint32_t raw_sub(uint32_t *dst, const uint32_t *a, size_t n,
                        const uint32_t *b, size_t m)
{
    uint32_t borrow = 0;
    for (size_t i = 0; i < n; ++i) {
        uint32_t x = a[i], y = borrow + (i < m ? b[i] : 0);
        borrow = x < y;
        dst[i] = x + (borrow ? X_RADIX : 0) - y;
    }
    return borrow;
}

static Big add(Exact *c, Big a, Big b)
{
    if (!a.n) return b;
    if (!b.n) return a;
    int cmp = mag_cmp(a, b);
    if (cmp < 0) {
        Big t = a;
        a = b;
        b = t;
    }
    spend(c, a.n);
    if (a.sign != b.sign) {
        if (!cmp) return zero;
        uint32_t *v = words(c, a.n);
        raw_sub(v, a.v, a.n, b.v, b.n);
        return view(v, a.n, a.sign);
    }
    check_wide(c, a.n + 1);
    uint32_t *v = words(c, a.n + 1);
    uint32_t carry = 0;
    for (size_t i = 0; i < a.n; ++i) {
        uint32_t x = a.v[i] + carry + (i < b.n ? b.v[i] : 0);
        carry = x >= X_RADIX;
        v[i] = x - (carry ? X_RADIX : 0);
    }
    v[a.n] = carry;
    return view(v, a.n + 1, a.sign);
}

/* dst = src * factor + carry. Also used in place during digit conversion. */
static uint32_t raw_scale(uint32_t *dst, const uint32_t *src, size_t n,
                          uint32_t factor, uint32_t carry)
{
    for (size_t i = 0; i < n; ++i) {
        uint64_t x = (uint64_t)src[i] * factor + carry;
        dst[i] = (uint32_t)(x % X_RADIX);
        carry = (uint32_t)(x / X_RADIX);
    }
    return carry;
}

static Big scale(Exact *c, Big a, uint32_t factor)
{
    if (!a.n || !factor) return zero;
    if (factor == 1) return a;
    check_wide(c, a.n + 1);
    spend(c, a.n);
    uint32_t *v = words(c, a.n + 1);
    v[a.n] = raw_scale(v, a.v, a.n, factor, 0);
    return view(v, a.n + 1, a.sign);
}

/* dst must be zeroed, with n + m words. Even the largest accumulation is
   below 10^18 and fits in a standard uint64_t. */
static void raw_mul(Exact *c, uint32_t *dst, const uint32_t *a, size_t n,
                    const uint32_t *b, size_t m)
{
    /* A decimal shift can contribute thousands of low zero words. The
       corresponding output words are already zero. */
    size_t skip = 0;
    while (n > 1 && !*a) { ++a; --n; ++skip; }
    while (m > 1 && !*b) { ++b; --m; ++skip; }
    dst += skip;
    spend(c, skip + n * m);
    for (size_t i = 0; i < n; ++i) {
        if (!a[i]) continue;
        uint64_t carry = 0;
        for (size_t j = 0; j < m; ++j) {
            uint64_t x = (uint64_t)a[i] * b[j] + dst[i + j] + carry;
            dst[i + j] = (uint32_t)(x % X_RADIX);
            carry = x / X_RADIX;
        }
        dst[i + m] = (uint32_t)carry;
    }
}

static Big mul(Exact *c, Big a, Big b)
{
    if (!a.n || !b.n) return zero;
    if (b.n == 1) return scale(c, b.sign < 0 ? neg(a) : a, b.v[0]);
    if (a.n == 1) return scale(c, a.sign < 0 ? neg(b) : b, a.v[0]);
    size_t n = a.n + b.n;
    check_wide(c, n);
    uint32_t *v = words(c, n);
    raw_mul(c, v, a.v, a.n, b.v, b.n);
    return view(v, n, a.sign * b.sign);
}

static Big power(Exact *c, Big a, uint32_t n)
{
    Big r = one;
    while (n) {
        if (n & 1u)
            r = mul(c, r, a);
        n >>= 1;
        if (n)
            a = mul(c, a, a);
    }
    return r;
}

/* Decimal shifts only require one pass, including shifts by thousands of
   places. Lower whole limbs of the result are already zero. */
static Big shift10(Exact *c, Big a, size_t places)
{
    if (!a.n || !places) return a;
    size_t offset = places / 9;
    size_t digits = places % 9;
    size_t n = a.n + offset + (digits != 0);
    check_wide(c, n);
    spend(c, n);
    uint32_t *v = words(c, n);
    if (digits)
        v[n - 1] = raw_scale(v + offset, a.v, a.n, powers10[digits], 0);
    else
        memcpy(v + offset, a.v, a.n * sizeof *v);
    return view(v, n, a.sign);
}

/* q can be NULL when only the remainder matters, or alias u. */
static uint32_t raw_div_small(uint32_t *q, const uint32_t *u, size_t n,
                              uint32_t d)
{
    uint64_t r = 0;
    while (n) {
        --n;
        uint64_t x = r * X_RADIX + u[n];
        if (q) q[n] = (uint32_t)(x / d);
        r = x % d;
    }
    return (uint32_t)r;
}

static Big div_small(Exact *c, Big a, uint32_t d)
{
    if (!a.n || d == 1) return a;
    spend(c, a.n);
    uint32_t *v = words(c, a.n);
    raw_div_small(v, a.v, a.n, d);
    return view(v, a.n, a.sign);
}

/* Subtract digit * v from the n low words in u and the extra high word.
   An estimate at most one too large needs at most one add-back. */
static uint32_t subtract_digit(uint32_t *u, uint32_t high, const uint32_t *v,
                               size_t n, uint32_t digit)
{
    if (!digit) return 0;
    uint64_t borrow = 0;
    for (size_t i = 0; i < n; ++i) {
        uint64_t x = (uint64_t)digit * v[i] + borrow;
        uint32_t low = (uint32_t)(x % X_RADIX);
        borrow = x / X_RADIX;
        if (u[i] < low) {
            u[i] += X_RADIX;
            ++borrow;
        }
        u[i] -= low;
    }
    if (high < borrow) {
        --digit;
        uint32_t carry = 0;
        for (size_t i = 0; i < n; ++i) {
            uint32_t x = u[i] + v[i] + carry;
            carry = x >= X_RADIX;
            u[i] = x - (carry ? X_RADIX : 0);
        }
    }
    return digit;
}

/* Normalized long division (Knuth D). u has m+1 writable limbs,
   m >= n >= 2, q has m-n+1 or is NULL. The remainder replaces u. */
static size_t raw_div(Exact *c, uint32_t *u, size_t m,
                      const uint32_t *v, size_t n, uint32_t *q)
{
    spend(c, m + n + (m - n + 1) * n);
    uint32_t f = X_RADIX / (v[n - 1] + 1);
    if (f > 1) {
        uint32_t *tmp = scratch(c, &c->normalized, n);
        u[m] = raw_scale(u, u, m, f, 0);
        raw_scale(tmp, v, n, f, 0);
        v = tmp;
    } else {
        u[m] = 0;
    }
    for (size_t j = m - n + 1; j-- > 0;) {
        uint64_t top = (uint64_t)u[j + n] * X_RADIX + u[j + n - 1];
        uint64_t digit = top / v[n - 1], rem = top % v[n - 1];
        while (digit >= X_RADIX ||
               digit * v[n - 2] > rem * X_RADIX + u[j + n - 2]) {
            --digit;
            rem += v[n - 1];
            if (rem >= X_RADIX) break;
        }

        uint32_t actual = subtract_digit(u + j, u[j + n], v, n, (uint32_t)digit);
        if (q) q[j] = actual;
    }
    if (f > 1)
        raw_div_small(u, u, n, f);
    return trimmed(u, n);
}

/* Division of magnitudes. Signs are handled by the caller. */
static Division divide(Exact *c, Big a, Big b)
{
    if (!b.n) xerr(c, "division by zero");
    int cmp = mag_cmp(a, b);
    if (cmp < 0) return (Division){zero, mag(a)};
    if (!cmp) return (Division){one, zero};
    if (unit(b)) return (Division){mag(a), zero};

    size_t qn = a.n - b.n + 1;
    /* Dividing by a single shifted word only touches the high part of a.
       The discarded low words belong to the remainder unchanged. */
    if (b.n > 1 && !b.v[0] && !trimmed(b.v, b.n - 1)) {
        size_t low = b.n - 1;
        uint32_t d = b.v[low];
        spend(c, a.n);
        if (d == 1)
            return (Division){view(a.v + low, qn, 1), view(a.v, low, 1)};
        uint32_t *q = words(c, qn);
        uint32_t rem = raw_div_small(q, a.v + low, qn, d);
        Big r;
        if (!rem) {
            r = view(a.v, low, 1);
        } else {
            uint32_t *v = words(c, b.n);
            memcpy(v, a.v, low * sizeof *v);
            v[low] = rem;
            r = (Big){v, b.n, 1};
        }
        return (Division){view(q, qn, 1), r};
    }
    uint32_t *q = words(c, qn);
    Big r;
    if (b.n == 1) {
        spend(c, a.n);
        r = small(c, raw_div_small(q, a.v, a.n, b.v[0]));
    } else {
        uint32_t *u = words(c, a.n + 1);
        memcpy(u, a.v, a.n * sizeof(*u));
        size_t rn = raw_div(c, u, a.n, b.v, b.n, q);
        r = rn ? (Big){u, rn, 1} : zero;
    }
    return (Division){view(q, qn, 1), r};
}

/* b is a positive known divisor, usually a GCD. */
static Big cancel(Exact *c, Big a, Big b)
{
    if (unit(b) || !a.n) return a;
    if (b.n == 1) return div_small(c, a, b.v[0]);
    Big q = divide(c, a, b).q;
    return a.sign < 0 ? neg(q) : q;
}

static Big gcd_word(Exact *c, const uint32_t *a, size_t n, uint32_t d)
{
    if (d == 1) return one;
    spend(c, n);
    uint32_t r = raw_div_small(NULL, a, n, d);
    while (r) {
        uint32_t t = d % r;
        d = r;
        r = t;
    }
    return small(c, d);
}

/* Reuse both operands' scratch arrays throughout Euclid's algorithm.
   A long run of tiny quotients takes bounded space. */
static Big gcd_big(Exact *c, Big a, Big b)
{
    int cmp = mag_cmp(a, b);
    if (!cmp) return mag(a);
    if (cmp < 0) {
        Big t = a;
        a = b;
        b = t;
    }
    if (!b.n) return mag(a);
    if (b.n == 1) return gcd_word(c, a.v, a.n, b.v[0]);
    size_t m = a.n, n = b.n;
    uint32_t *u = scratch(c, &c->gcd_a, m + 1);
    uint32_t *v = scratch(c, &c->gcd_b, n + 1);
    memcpy(u, a.v, m * sizeof(*u));
    memcpy(v, b.v, n * sizeof(*v));
    while (n) {
        if (n == 1) return gcd_word(c, u, m, v[0]);
        size_t rn = raw_div(c, u, m, v, n, NULL);
        uint32_t *t = u;
        u = v;
        v = t;
        m = n;
        n = rn;
    }
    if (m == b.n && !raw_cmp(u, b.v, m)) return mag(b);
    uint32_t *g = words(c, m);
    memcpy(g, u, m * sizeof(*g));
    return (Big){g, m, 1};
}

/* Call pair only for coprime components. Use reduce for raw literals and
   operations that introduce an arbitrary common factor. */
static Rat pair(Exact *c, Big n, Big d)
{
    if (!d.n) xerr(c, "division by zero");
    if (!n.n) return (Rat){zero, one};
    check_size(c, n.n);
    check_size(c, d.n);
    if (d.sign < 0) return (Rat){neg(n), neg(d)};
    return (Rat){n, d};
}

static Rat integer(Exact *c, Big n)
{
    return pair(c, n, one);
}

static Rat reduce(Exact *c, Big n, Big d)
{
    if (!d.n || !n.n || unit(d)) return pair(c, n, d);
    Big g = gcd_big(c, n, d);
    return pair(c, cancel(c, n, g), cancel(c, d, g));
}

static Big as_integer(Exact *c, Rat a)
{
    if (!unit(a.d))
        xerr(c, "expected an integer argument");
    return a.n;
}

static Rat inverse(Exact *c, Rat x)
{
    return pair(c, x.d, x.n);
}

static Rat rat_add(Exact *c, Rat a, Rat b)
{
    if (!a.n.n) return b;
    if (!b.n.n) return a;
    /* After scaling to the LCM, any remaining common factor must divide g. */
    Big g = gcd_big(c, a.d, b.d);
    Big left = cancel(c, a.d, g), right = cancel(c, b.d, g);
    Big n = add(c, mul(c, a.n, right), mul(c, b.n, left));
    if (!n.n) return integer(c, zero);
    Big h = gcd_big(c, n, g);
    return pair(c, cancel(c, n, h), mul(c, left, cancel(c, b.d, h)));
}

static Rat rat_mul(Exact *c, Rat a, Rat b)
{
    if (!a.n.n || !b.n.n) return integer(c, zero);
    Big g = gcd_big(c, a.n, b.d), h = gcd_big(c, b.n, a.d);
    Big n = mul(c, cancel(c, a.n, g), cancel(c, b.n, h));
    Big d = mul(c, cancel(c, a.d, h), cancel(c, b.d, g));
    return pair(c, n, d);
}

static int rat_cmp(Exact *c, Rat a, Rat b)
{
    if (a.n.sign != b.n.sign || !mag_cmp(a.d, b.d))
        return big_cmp(a.n, b.n);
    return big_cmp(mul(c, a.n, b.d), mul(c, b.n, a.d));
}

/* Decompose x = q + r / d, with 0 <= r < d even for negative x. */
static Division floor_split(Exact *c, Rat x)
{
    Division z = divide(c, x.n, x.d);
    if (x.n.sign < 0) {
        if (z.r.n) {
            z.q = add(c, z.q, one);
            z.r = add(c, x.d, neg(z.r));
        }
        z.q = neg(z.q);
    }
    return z;
}

static Rat quotient_op(Exact *c, Rat a, Rat b, int modulo)
{
    Rat x = rat_mul(c, a, inverse(c, b));
    Division z = floor_split(c, x);
    if (!modulo) return integer(c, z.q);
    return rat_mul(c, pair(c, z.r, x.d), b);
}

/* Round x * 10^places to an integer. An exact half goes to the even
   neighbor. Only this final division determines the rounding direction. */
static Big rounded(Exact *c, Rat x, int places)
{
    Big n = mag(x.n), d = x.d;
    if (places >= 0)
        n = shift10(c, n, (size_t)places);
    else
        d = shift10(c, d, (size_t)-places);
    Division z = divide(c, n, d);
    int cmp = mag_cmp(scale(c, z.r, 2), d);
    if (cmp > 0 || (!cmp && odd(z.q)))
        z.q = add(c, z.q, one);
    return x.n.sign < 0 ? neg(z.q) : z.q;
}

static Rat round_to(Exact *c, Rat a, int places)
{
    if (!a.n.n || (places >= 0 && unit(a.d))) return a;
    Big q = rounded(c, a, places);
    if (places < 0)
        return integer(c, shift10(c, q, (size_t)-places));
    return reduce(c, q, shift10(c, one, (size_t)places));
}

static unsigned degree_of(Exact *c, Big degree)
{
    if (degree.sign <= 0 || degree.n != 1 || degree.v[0] > X_MAX_DEGREE)
        xerr(c, "root degree must be an integer from 1 to %d", X_MAX_DEGREE);
    return degree.v[0];
}

/* Find the leading four root digits by exact bisection on a short prefix
   of a. Rounding that estimate up gives an upper bound for integer Newton
   iteration, even when a lies just below a perfect power. */
static Big floor_root(Exact *c, Big a, unsigned k)
{
    if (a.sign < 0) xerr(c, "integer root requires a nonnegative argument");
    if (k == 1 || !a.n || unit(a)) return a;
    size_t digits = 9 * (a.n - 1);
    for (uint32_t head = a.v[a.n - 1]; head; head /= 10)
        ++digits;
    size_t width = (digits + k - 1) / k;
    size_t shift = width > 4 ? width - 4 : 0;
    size_t skip = shift * k;
    Big prefix = {a.v + skip / 9, a.n - skip / 9, 1};
    prefix = div_small(c, prefix, powers10[skip % 9]);
    uint32_t lo = 0, hi = powers10[width - shift];
    while (hi - lo > 1) {
        uint32_t mid = (lo + hi) / 2;
        Big t = power(c, small(c, mid), k);
        if (mag_cmp(t, prefix) <= 0)
            lo = mid;
        else
            hi = mid;
    }
    if (!shift) return small(c, lo);
    Big x = shift10(c, small(c, hi), shift);
    for (;;) {
        Big d = power(c, x, k - 1);
        Big q = divide(c, a, d).q;
        if (mag_cmp(q, x) >= 0) return x;
        x = div_small(c, add(c, scale(c, x, k - 1), q), k);
    }
}

static Big exact_root(Exact *c, Big a, unsigned k)
{
    if (a.sign < 0 && !(k & 1u))
        xerr(c, "even root of a negative number");
    Big root = floor_root(c, mag(a), k);
    if (mag_cmp(power(c, root, k), a))
        xerr(c, "root is irrational in exact mode");
    return a.sign < 0 ? neg(root) : root;
}

static Rat rat_root(Exact *c, Rat x, unsigned k)
{
    Big n = exact_root(c, x.n, k);
    Big d = exact_root(c, x.d, k);
    return pair(c, n, d);
}

static Rat rat_power(Exact *c, Rat x, Rat exponent)
{
    if (!exponent.n.n) return integer(c, one);
    if (!x.n.n) {
        if (exponent.n.sign < 0)
            xerr(c, "zero cannot have a negative exponent");
        return x;
    }
    if (x.n.sign < 0 && !odd(exponent.d))
        xerr(c, "even root of a negative number");
    if (unit(x.n) && unit(x.d))
        return integer(c, x.n.sign < 0 && odd(exponent.n) ? neg(one) : one);
    uint32_t p = bounded(c, mag(exponent.n), X_MAX_INDEX, "exponent magnitude");
    if (!unit(exponent.d))
        x = rat_root(c, x, degree_of(c, exponent.d));
    if (exponent.n.sign < 0)
        x = inverse(c, x);
    Big n = power(c, x.n, p);
    check_size(c, n.n);
    return pair(c, n, power(c, x.d, p));
}

/* A descending product covers factorials and permutations. In the
   binomial case, dividing each partial product by the next index keeps
   it integral and avoids the huge factorials in the closed formula. */
static Big descending(Exact *c, Big top, uint32_t count, uint32_t step,
                      int binomial)
{
    if (!count) return one;
    size_t cap = top.n * count + 1;
    if (cap > X_MAX_WORDS + 2) cap = X_MAX_WORDS + 2;
    uint32_t *r = words(c, cap);
    uint32_t *other = top.n > 1 ? words(c, cap) : NULL;
    uint32_t *factor = words(c, top.n);
    memcpy(factor, top.v, top.n * sizeof(*factor));
    size_t n = 1, m = top.n;
    r[0] = 1;
    for (uint32_t i = 1; i <= count; ++i) {
        if (n + m > cap)
            xerr(c, "combinatorial result exceeds %d digits", X_MAX_DIGITS);
        if (m == 1) {
            spend(c, n);
            r[n] = raw_scale(r, r, n, factor[0], 0);
        } else {
            memset(other, 0, (n + m) * sizeof(*other));
            raw_mul(c, other, r, n, factor, m);
            uint32_t *swap = r;
            r = other;
            other = swap;
        }
        n = trimmed(r, n + m);
        if (binomial && i > 1) {
            spend(c, n);
            raw_div_small(r, r, n, i);
            n = trimmed(r, n);
        }
        check_size(c, n);
        if (i < count) {
            raw_sub(factor, factor, m, &step, 1);
            m = trimmed(factor, m);
        }
    }
    return (Big){r, n, 1};
}

static Rat factorial(Exact *c, Rat x, unsigned step)
{
    Big a = as_integer(c, x);
    uint32_t n = bounded(c, a, X_MAX_INDEX, "factorial argument");
    return integer(c, descending(c, a, (n + step - 1) / step, step, 0));
}

static Rat selections(Exact *c, Rat x, Rat y, int binomial)
{
    Big n = as_integer(c, x), k = as_integer(c, y);
    if (k.sign < 0 || big_cmp(n, k) < 0)
        xerr(c, "expected integers with 0 <= k <= n");
    if (binomial) {
        Big left = add(c, n, neg(k));
        if (mag_cmp(left, k) < 0) k = left;
    }
    uint32_t count = bounded(c, k, X_MAX_INDEX, "selection count");
    return integer(c, descending(c, n, count, 1, binomial));
}

/* Fast doubling maintains a = F(i), b = F(i+1) for the index prefix i. */
static Rat fibonacci(Exact *c, Big index, int lucas)
{
    uint32_t n = bounded(c, mag(index), X_MAX_INDEX, "index magnitude");
    uint32_t mask = 1;
    while (mask <= n / 2)
        mask <<= 1;
    Big a = zero, b = one;
    for (; mask; mask >>= 1) {
        Big even = mul(c, a, add(c, scale(c, b, 2), neg(a)));
        Big next = add(c, mul(c, a, a), mul(c, b, b));
        if (n & mask) {
            a = next;
            b = add(c, even, next);
        } else {
            a = even;
            b = next;
        }
    }
    Big r = lucas ? add(c, scale(c, b, 2), neg(a)) : a;
    if (index.sign < 0 && (lucas ? (n & 1u) : !(n & 1u)))
        r = neg(r);
    return integer(c, r);
}

/* Closest rational with denominator <= limit. Consecutive convergents
   have determinant +/-1, so both boundary candidates are already reduced.
   Compare their errors using the unexpanded tail n/d of the fraction. */
static Rat best(Exact *c, Rat x, Big limit)
{
    if (limit.sign <= 0) xerr(c, "denominator bound must be positive");
    if (mag_cmp(x.d, limit) <= 0) return x;
    Big n = mag(x.n), d = x.d;
    Big p0 = zero, q0 = one, p1 = one, q1 = zero;
    for (unsigned i = 0; i < X_MAX_STEPS; ++i) {
        Division z = divide(c, n, d);
        Big q2 = add(c, q0, mul(c, z.q, q1));
        if (mag_cmp(q2, limit) > 0) {
            Big t = divide(c, add(c, limit, neg(q0)), q1).q;
            Big qa = add(c, q0, mul(c, t, q1));
            Big pa = add(c, p0, mul(c, t, p1));
            Big ea = mul(c, add(c, n, neg(mul(c, t, d))), q1);
            Big eb = mul(c, d, qa);
            int cmp = mag_cmp(ea, eb);
            if (!cmp) cmp = mag_cmp(qa, q1);
            if (!cmp) cmp = mag_cmp(pa, p1);
            if (cmp > 0) {
                pa = p1;
                qa = q1;
            }
            return pair(c, x.n.sign < 0 ? neg(pa) : pa, qa);
        }
        if (!z.r.n) return x;
        Big p2 = add(c, p0, mul(c, z.q, p1));
        p0 = p1;
        p1 = p2;
        q0 = q1;
        q1 = q2;
        n = d;
        d = z.r;
    }
    xerr(c, "continued fraction search exceeds %d steps", X_MAX_STEPS);
}

/* Literal syntax is deliberately ASCII and independent of the locale. */
static int white(char ch)
{
    return ch == ' ' || (ch >= '\t' && ch <= '\r');
}

static void skip_space(Exact *c)
{
    while (white(*c->p)) ++c->p;
    c->at = c->p;
}

static char lower_ascii(char ch)
{
    return ch >= 'A' && ch <= 'Z' ? (char)(ch - 'A' + 'a') : ch;
}

static int decimal_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static unsigned digit_value(char ch)
{
    if (decimal_digit(ch)) return (unsigned)(ch - '0');
    ch = lower_ascii(ch);
    if (ch >= 'a' && ch <= 'z') return (unsigned)(ch - 'a') + 10;
    return 36;
}

/* Largest complete block of base-B digits that fits one internal limb. */
static unsigned group_width(unsigned base, uint32_t *factor)
{
    unsigned width = 0;
    *factor = 1;
    while (*factor <= X_RADIX / base) {
        *factor *= base;
        ++width;
    }
    return width;
}

static Big read_digits(Exact *c, unsigned base, size_t *count)
{
    const char *start = c->p;
    size_t len = 0;
    for (;;) {
        if (digit_value(*c->p) < base) {
            ++len;
        } else if (*c->p == '_') {
            if (!len || digit_value(c->p[1]) >= base) {
                c->at = c->p;
                xerr(c, "use underscores only between digits");
            }
        } else {
            break;
        }
        ++c->p;
    }
    *count = len;
    if (!len) return zero;
    uint32_t factor;
    unsigned width = group_width(base, &factor);
    size_t cap = (len + width - 1) / width;
    check_wide(c, cap);
    uint32_t *v = words(c, cap);
    if (base == 10) {
        size_t pos = 0;
        for (const char *s = c->p; s > start;) {
            char ch = *--s;
            if (ch == '_') continue;
            v[pos / 9] += (uint32_t)(ch - '0') * powers10[pos % 9];
            ++pos;
        }
        return view(v, cap, 1);
    }
    unsigned block = (unsigned)(len % width);
    if (block == 0) block = width;
    uint32_t part = 0;
    size_t used = 0;
    for (const char *s = start; s < c->p; ++s) {
        if (*s == '_') continue;
        part = part * base + digit_value(*s);
        if (--block == 0) {
            spend(c, used + 1);
            uint32_t carry = raw_scale(v, v, used, factor, part);
            if (carry) v[used++] = carry;
            part = 0;
            block = width;
        }
    }
    return view(v, used, 1);
}

static unsigned literal_base(Exact *c)
{
    if (c->p[0] == '0') {
        char ch = lower_ascii(c->p[1]);
        if (ch == 'x' || ch == 'b' || ch == 'o') {
            c->p += 2;
            return ch == 'x' ? 16 : ch == 'b' ? 2 : 8;
        }
    }
    const char *s = c->p;
    unsigned radix = 0;
    while (decimal_digit(*s)) {
        if (radix <= 36)
            radix = radix * 10 + (unsigned)(*s - '0');
        ++s;
    }
    if (*s != '#') return 10;
    if (radix < 2 || radix > 36)
        xerr(c, "literal base must be between 2 and 36");
    c->p = s + 1;
    return radix;
}

static Rat read_number(Exact *c)
{
    const char *start = c->p;
    unsigned base = literal_base(c);
    int prefixed = c->p != start;
    size_t whole_len, places = 0, cycle = 0;
    Big whole = read_digits(c, base, &whole_len);
    Big fraction = zero, repeating = zero;
    if (*c->p == '.') {
        ++c->p;
        fraction = read_digits(c, base, &places);
        if (*c->p == '(') {
            ++c->p;
            repeating = read_digits(c, base, &cycle);
            if (!cycle || *c->p != ')') {
                c->at = c->p;
                xerr(c, "expected a nonempty repeating block of base %u digits in parentheses", base);
            }
            ++c->p;
        }
    }
    if (!whole_len && !places && !cycle) {
        c->at = c->p;
        xerr(c, "expected base %u digits", base);
    }
    int exponent = 0;
    if (!prefixed && lower_ascii(*c->p) == 'e') {
        ++c->p;
        int negative = *c->p == '-';
        if (negative || *c->p == '+') ++c->p;
        c->at = c->p;
        size_t len;
        Big magnitude = read_digits(c, 10, &len);
        if (!len) xerr(c, "expected decimal exponent digits");
        exponent = (int)bounded(c, magnitude, X_MAX_DIGITS, "decimal exponent magnitude");
        if (negative) exponent = -exponent;
    }
    if (prefixed && digit_value(*c->p) < 36) {
        c->at = c->p;
        xerr(c, "invalid digit for base %u", base);
    }
    c->at = start;
    if (!whole.n && !fraction.n && !repeating.n) return integer(c, zero);

    /* Append the finite digits. A block of length k that repeats forever
       contributes its value divided by base^k - 1 at the last place. */
    Big n = whole, d = one;
    if (places) {
        if (base == 10) {
            n = shift10(c, n, places);
        } else {
            d = power(c, small(c, base), (uint32_t)places);
            n = mul(c, n, d);
        }
        n = add(c, n, fraction);
    }
    if (cycle && repeating.n) {
        Big t = base == 10 ? shift10(c, one, cycle)
                           : power(c, small(c, base), (uint32_t)cycle);
        Big block = add(c, t, neg(one));
        n = add(c, mul(c, n, block), repeating);
        d = mul(c, d, block);
    }
    if (base == 10) {
        int shift = exponent - (int)places;
        if (shift >= 0)
            n = shift10(c, n, (size_t)shift);
        else
            d = shift10(c, d, (size_t)-shift);
    }
    return reduce(c, n, d);
}

typedef enum {
    XF_ABS, XF_SIGN, XF_NUM, XF_DEN, XF_INV, XF_FLOOR, XF_CEIL, XF_TRUNC,
    XF_FRAC, XF_ROUND, XF_CMP, XF_MOD, XF_MIN, XF_MAX, XF_SUM, XF_MEAN,
    XF_PROD, XF_GCD, XF_LCM, XF_FACT, XF_DFACT, XF_CHOOSE, XF_PERM,
    XF_CATALAN, XF_FIB, XF_LUCAS, XF_POW, XF_SQRT, XF_CBRT, XF_ROOT,
    XF_ISQRT, XF_IROOT, XF_BEST, XF_CF
} XFunction;

typedef struct {
    const char *name;
    XFunction id;
    unsigned min_args, max_args;
} XSpec;

static const XSpec exact_functions[] = {
    {"abs",     XF_ABS,     1, 1},
    {"sign",    XF_SIGN,    1, 1},
    {"num",     XF_NUM,     1, 1},
    {"den",     XF_DEN,     1, 1},
    {"inv",     XF_INV,     1, 1},
    {"floor",   XF_FLOOR,   1, 1},
    {"ceil",    XF_CEIL,    1, 1},
    {"trunc",   XF_TRUNC,   1, 1},
    {"frac",    XF_FRAC,    1, 1},
    {"round",   XF_ROUND,   1, 2},
    {"cmp",     XF_CMP,     2, 2},
    {"mod",     XF_MOD,     2, 2},
    {"min",     XF_MIN,     1, X_MAX_ARGS},
    {"max",     XF_MAX,     1, X_MAX_ARGS},
    {"sum",     XF_SUM,     1, X_MAX_ARGS},
    {"prod",    XF_PROD,    1, X_MAX_ARGS},
    {"mean",    XF_MEAN,    1, X_MAX_ARGS},
    {"gcd",     XF_GCD,     2, X_MAX_ARGS},
    {"lcm",     XF_LCM,     2, X_MAX_ARGS},
    {"fact",    XF_FACT,    1, 1},
    {"dfact",   XF_DFACT,   1, 1},
    {"choose",  XF_CHOOSE,  2, 2},
    {"binom",   XF_CHOOSE,  2, 2},
    {"perm",    XF_PERM,    2, 2},
    {"catalan", XF_CATALAN, 1, 1},
    {"fib",     XF_FIB,     1, 1},
    {"lucas",   XF_LUCAS,   1, 1},
    {"pow",     XF_POW,     2, 2},
    {"sqrt",    XF_SQRT,    1, 1},
    {"cbrt",    XF_CBRT,    1, 1},
    {"root",    XF_ROOT,    2, 2},
    {"isqrt",   XF_ISQRT,   1, 1},
    {"iroot",   XF_IROOT,   2, 2},
    {"best",    XF_BEST,    2, 2},
    {"cf",      XF_CF,      1, X_MAX_ARGS}
};

static Rat apply_function(Exact *c, XFunction fn, Rat x, Rat y)
{
    switch (fn) {
    case XF_ABS:
        x.n = mag(x.n);
        return x;
    case XF_SIGN:
        return integer(c, x.n.sign ? (x.n.sign > 0 ? one : neg(one)) : zero);
    case XF_NUM: return integer(c, x.n);
    case XF_DEN: return integer(c, x.d);
    case XF_INV: return inverse(c, x);
    case XF_FLOOR: return integer(c, floor_split(c, x).q);
    case XF_CEIL:
        x.n = neg(x.n);
        return integer(c, neg(floor_split(c, x).q));
    case XF_TRUNC: {
        Big q = divide(c, x.n, x.d).q;
        return integer(c, x.n.sign < 0 ? neg(q) : q);
    }
    case XF_FRAC: return pair(c, floor_split(c, x).r, x.d);
    case XF_ROUND: {
        Big p = as_integer(c, y);
        int count = (int)bounded(c, mag(p), X_MAX_PLACES, "place count magnitude");
        return round_to(c, x, p.sign < 0 ? -count : count);
    }
    case XF_CMP: {
        int cmp = rat_cmp(c, x, y);
        return integer(c, cmp ? (cmp > 0 ? one : neg(one)) : zero);
    }
    case XF_MOD: return quotient_op(c, x, y, 1);
    case XF_FACT: return factorial(c, x, 1);
    case XF_DFACT: return factorial(c, x, 2);
    case XF_CHOOSE: return selections(c, x, y, 1);
    case XF_PERM: return selections(c, x, y, 0);
    case XF_CATALAN: {
        uint32_t n = bounded(c, as_integer(c, x), X_MAX_INDEX, "Catalan index");
        Big central = descending(c, small(c, 2 * n), n, 1, 1);
        return integer(c, div_small(c, central, n + 1));
    }
    case XF_FIB:
    case XF_LUCAS:
        return fibonacci(c, as_integer(c, x), fn == XF_LUCAS);
    case XF_POW: return rat_power(c, x, y);
    case XF_SQRT: return rat_root(c, x, 2);
    case XF_CBRT: return rat_root(c, x, 3);
    case XF_ROOT: return rat_root(c, x, degree_of(c, as_integer(c, y)));
    case XF_ISQRT:
    case XF_IROOT: {
        unsigned k = fn == XF_ISQRT ? 2 : degree_of(c, as_integer(c, y));
        return integer(c, floor_root(c, as_integer(c, x), k));
    }
    case XF_BEST: return best(c, x, as_integer(c, y));
    default: xerr(c, "invalid exact function");
    }
}

/* Fold variadic calls while parsing. Only a continued fraction needs an
   extra pair of values, the preceding convergent (initially 1/0). */
static Rat fold_arg(Exact *c, XFunction fn, Rat x, Rat y, Big *prev_n, Big *prev_d)
{
    switch (fn) {
    case XF_SUM:
    case XF_MEAN: return rat_add(c, x, y);
    case XF_PROD: return rat_mul(c, x, y);
    case XF_MIN: return rat_cmp(c, x, y) <= 0 ? x : y;
    case XF_MAX: return rat_cmp(c, x, y) >= 0 ? x : y;
    case XF_GCD:
    case XF_LCM: {
        Big a = mag(as_integer(c, x)), b = mag(as_integer(c, y));
        Big g = gcd_big(c, a, b);
        if (fn == XF_GCD) return integer(c, g);
        if (!a.n || !b.n) return integer(c, zero);
        return integer(c, mul(c, cancel(c, a, g), b));
    }
    case XF_CF: {
        Big ai = as_integer(c, y);
        if (ai.sign <= 0)
            xerr(c, "continued fraction terms after the first must be positive");
        Big n = add(c, mul(c, ai, x.n), *prev_n);
        Big d = add(c, mul(c, ai, x.d), *prev_d);
        *prev_n = x.n;
        *prev_d = x.d;
        return pair(c, n, d);
    }
    default: xerr(c, "invalid variadic function");
    }
}

static _Noreturn void arity_error(Exact *c, const XSpec *spec)
{
    if (spec->min_args == spec->max_args)
        xerr(c, "%s() takes %u argument%s", spec->name, spec->min_args,
             spec->min_args == 1 ? "" : "s");
    xerr(c, "%s() takes %u to %u arguments", spec->name,
         spec->min_args, spec->max_args);
}

static Rat expression(Exact *c, int min_prec);

static Rat read_call(Exact *c)
{
    const char *start = c->p;
    char name[32];
    size_t len = 0;
    while (digit_value(*c->p) < 36 || *c->p == '_') {
        if (len == sizeof(name) - 1)
            xerr(c, "exact function name is too long");
        name[len++] = lower_ascii(*c->p++);
    }
    name[len] = '\0';
    const XSpec *spec = NULL;
    for (size_t i = 0; i < sizeof(exact_functions) / sizeof(*exact_functions); ++i) {
        if (!strcmp(name, exact_functions[i].name)) {
            spec = &exact_functions[i];
            break;
        }
    }
    if (!spec) xerr(c, "unknown exact function '%s'", name);
    skip_space(c);
    if (*c->p != '(') xerr(c, "expected '(' after %s", name);
    ++c->p;
    skip_space(c);
    int variadic = spec->max_args == X_MAX_ARGS;
    Rat x = {zero, one}, y = {zero, one};
    Big prev_n = one, prev_d = zero;
    unsigned count = 0;
    if (*c->p != ')') {
        for (;;) {
            if (count == spec->max_args) arity_error(c, spec);
            Rat value = expression(c, 1);
            c->at = start;
            if (!count) {
                x = value;
                if (spec->id == XF_CF) (void)as_integer(c, x);
            } else if (variadic) {
                x = fold_arg(c, spec->id, x, value, &prev_n, &prev_d);
            } else {
                y = value;
            }
            ++count;
            skip_space(c);
            if (*c->p != ',') break;
            ++c->p;
            skip_space(c);
            if (*c->p == ')' || !*c->p) xerr(c, "missing argument after ','");
        }
    }
    if (*c->p != ')') xerr(c, "expected ',' or ')' in %s()", name);
    ++c->p;
    c->at = start;
    if (count < spec->min_args) arity_error(c, spec);
    if (spec->id == XF_MEAN)
        return rat_mul(c, x, pair(c, one, small(c, count)));
    if (variadic) return x;
    return apply_function(c, spec->id, x, y);
}

enum { XP_SUM = 10, XP_PRODUCT = 20, XP_SIGN = 30, XP_POWER = 40, XP_FACT = 50 };

static int precedence(char op)
{
    switch (op) {
    case '+': case '-': return XP_SUM;
    case '*': case '/': case '%': return XP_PRODUCT;
    case '^': return XP_POWER;
    case '!': return XP_FACT;
    default: return 0;
    }
}

/* Precedence climbing. Unary signs bind below exponentiation. Parsing a
   power's right side at equal precedence makes powers associate right. */
static Rat expression(Exact *c, int min_prec)
{
    skip_space(c);
    if (++c->depth > X_MAX_DEPTH)
        xerr(c, "exact expression nesting exceeds %d levels", X_MAX_DEPTH);
    Rat result;
    char first = *c->p;
    if (first == '+' || first == '-') {
        ++c->p;
        result = expression(c, XP_SIGN);
        if (first == '-') result.n = neg(result.n);
    } else if (first == '(') {
        ++c->p;
        result = expression(c, 1);
        skip_space(c);
        if (*c->p != ')') xerr(c, "expected ')'");
        ++c->p;
    } else if (decimal_digit(first) || first == '.') {
        result = read_number(c);
    } else if (digit_value(first) < 36) {
        result = read_call(c);
    } else {
        xerr(c, "expected a number, function or parenthesized expression");
    }
    for (;;) {
        skip_space(c);
        const char *at = c->p;
        char op = *c->p;
        int prec = precedence(op);
        if (prec < min_prec) break;
        ++c->p;
        if (op == '!') {
            unsigned step = 1;
            if (*c->p == '!') {
                ++c->p;
                step = 2;
            }
            skip_space(c);
            if (*c->p == '!')
                xerr(c, "use ! or !! once, or parenthesize nested factorials");
            c->at = at;
            result = factorial(c, result, step);
            continue;
        }
        int floor_div = op == '/' && *c->p == '/';
        if (floor_div) ++c->p;
        Rat right = expression(c, prec + (op != '^'));
        c->at = at;
        switch (op) {
        case '+': result = rat_add(c, result, right); break;
        case '-':
            right.n = neg(right.n);
            result = rat_add(c, result, right);
            break;
        case '*': result = rat_mul(c, result, right); break;
        case '/':
            result = floor_div ? quotient_op(c, result, right, 0)
                               : rat_mul(c, result, inverse(c, right));
            break;
        case '%': result = quotient_op(c, result, right, 1); break;
        case '^': result = rat_power(c, result, right); break;
        default: xerr(c, "unknown operator");
        }
    }
    --c->depth;
    return result;
}

/* Render the magnitude backwards, then add a base prefix and a sign.
   A base-10^9 limb needs at most 30 binary digits. */
static char *integer_text(Exact *c, Big a, unsigned base)
{
    static const char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    size_t capacity = a.n * (base == 10 ? 9 : 30) + 8;
    char *p = chars(c, capacity) + capacity;
    *--p = '\0';
    if (!a.n) {
        *--p = '0';
    } else if (base == 10) {
        for (size_t i = 0; i < a.n; ++i) {
            uint32_t part = a.v[i];
            for (unsigned j = 0; j < 9; ++j) {
                *--p = digits[part % 10];
                part /= 10;
                if (i + 1 == a.n && !part) break;
            }
        }
    } else {
        uint32_t factor;
        unsigned width = group_width(base, &factor);
        size_t n = a.n;
        uint32_t *v = words(c, n);
        memcpy(v, a.v, n * sizeof(*v));
        while (n) {
            spend(c, n);
            uint32_t part = raw_div_small(v, v, n, factor);
            n = trimmed(v, n);
            for (unsigned i = 0; i < width; ++i) {
                *--p = digits[part % base];
                part /= base;
                if (!n && !part) break;
            }
        }
    }
    if (base == 2 || base == 8 || base == 16) {
        *--p = base == 2 ? 'b' : base == 8 ? 'o' : 'x';
        *--p = '0';
    } else if (base != 10) {
        *--p = '#';
        *--p = digits[base % 10];
        if (base >= 10) *--p = digits[base / 10];
    }
    if (a.sign < 0) *--p = '-';
    return p;
}

static void write_fraction(Exact *c, MdBuf *out, Rat x, unsigned base)
{
    const char *n = integer_text(c, x.n, base);
    const char *d = unit(x.d) ? NULL : integer_text(c, x.d, base);
    md_puts(out, n);
    if (d) {
        md_putc(out, '/');
        md_puts(out, d);
    }
}

static void write_fixed(Exact *c, MdBuf *out, Rat x, unsigned places)
{
    Big q = rounded(c, x, (int)places);
    const char *s = integer_text(c, mag(q), 10);
    size_t len = strlen(s);
    if (q.sign < 0) md_putc(out, '-');
    if (!places) {
        md_puts(out, s);
    } else if (len > places) {
        size_t split = len - places;
        md_putn(out, s, split);
        md_putc(out, '.');
        md_puts(out, s + split);
    } else {
        md_puts(out, "0.");
        for (size_t i = len; i < places; ++i) md_putc(out, '0');
        md_puts(out, s);
    }
}

/* r starts below d. The two leading words of d are at least 10^9.
   Discarding the lower words of both 10*r and d can overestimate the
   next digit by at most one. The three-word dividend is below 10^19. */
static char next_digit(Exact *c, uint32_t *r, Big d)
{
    spend(c, d.n);
    if (d.n == 1) {
        uint64_t value = (uint64_t)r[0] * 10;
        r[0] = (uint32_t)(value % d.v[0]);
        return (char)('0' + value / d.v[0]);
    }
    size_t i = d.n - 1;
    uint64_t high = raw_scale(r, r, d.n, 10, 0);
    uint64_t dividend = (high * X_RADIX + r[i]) * X_RADIX + r[i - 1];
    uint64_t divisor = (uint64_t)d.v[i] * X_RADIX + d.v[i - 1];
    uint32_t digit = (uint32_t)(dividend / divisor);
    if (!digit) return '0';
    spend(c, d.n);
    return (char)('0' + subtract_digit(r, (uint32_t)high, d.v, d.n, digit));
}

static _Noreturn void cycle_limit(Exact *c)
{
    xerr(c, "decimal expansion exceeds %d places, try -p N", X_MAX_PLACES);
}

/* The prefix length is max(v2(d), v5(d)) in lowest terms. One low word
   determines up to nine powers of each prime, since the radix is 10^9. */
static size_t prefix_length(Exact *c, uint32_t *d, size_t n)
{
    size_t places = 0;
    while (d[0] % 2 == 0 || d[0] % 5 == 0) {
        if (d[0] == 0) {
            ++d;
            --n;
            places += 9;
        } else {
            uint32_t low = d[0], factor = 1;
            unsigned twos = 0, fives = 0;
            while (twos < 9 && low % 2 == 0) {
                low /= 2;
                factor *= 2;
                ++twos;
            }
            while (fives < 9 && low % 5 == 0) {
                low /= 5;
                factor *= 5;
                ++fives;
            }
            places += twos > fives ? twos : fives;
            spend(c, n);
            raw_div_small(d, d, n, factor);
            n = trimmed(d, n);
        }
        if (places > X_MAX_PLACES) cycle_limit(c);
    }
    return places;
}

/* Produce the entire finite prefix in one division. From that point on,
   only the first remainder needs to be saved to detect the shortest cycle. */
static void write_repeating(Exact *c, MdBuf *out, Rat x)
{
    if (unit(x.d)) {
        write_fraction(c, out, x, 10);
        return;
    }
    Division z = divide(c, x.n, x.d);
    const char *whole = integer_text(c, z.q, 10);
    char *fraction = chars(c, X_MAX_PLACES + 3);
    uint32_t *saved = words(c, x.d.n);
    memcpy(saved, x.d.v, x.d.n * sizeof(*saved));
    size_t places = prefix_length(c, saved, x.d.n);
    if (places) {
        z = divide(c, shift10(c, z.r, places), x.d);
        const char *prefix = integer_text(c, z.q, 10);
        size_t len = strlen(prefix);
        /* The scaled proper fraction is strictly less than 10^places. */
        memset(fraction, '0', places - len);
        memcpy(fraction + places - len, prefix, len);
    }
    size_t used = places;
    if (z.r.n) {
        size_t bytes = x.d.n * sizeof(*saved);
        uint32_t *r = words(c, x.d.n);
        memcpy(r, z.r.v, z.r.n * sizeof(*r));
        memcpy(saved, r, bytes);
        fraction[used++] = '(';
        do {
            if (places == X_MAX_PLACES) cycle_limit(c);
            fraction[used++] = next_digit(c, r, x.d);
            ++places;
        } while (memcmp(saved, r, bytes) != 0);
        fraction[used++] = ')';
    }
    fraction[used] = '\0';
    if (x.n.sign < 0) md_putc(out, '-');
    md_puts(out, whole);
    md_putc(out, '.');
    md_puts(out, fraction);
}

static void write_cf(Exact *c, MdBuf *out, Rat x)
{
    const char *terms[X_MAX_ARGS];
    size_t count = 0;
    for (;;) {
        if (count == X_MAX_ARGS)
            xerr(c, "continued fraction exceeds %d terms", X_MAX_ARGS);
        Division z = floor_split(c, x);
        terms[count++] = integer_text(c, z.q, 10);
        if (!z.r.n) break;
        x = (Rat){x.d, z.r};
    }
    md_puts(out, "cf(");
    for (size_t i = 0; i < count; ++i) {
        if (i) md_putc(out, ',');
        md_puts(out, terms[i]);
    }
    md_putc(out, ')');
}

static void exact_help(MdBuf *out)
{
    md_puts(out,
        ":exact [-p N | -r | -b B | -c] expression\n"
        "  Default     Integer or reduced fraction\n"
        "  -p N        Fixed decimal, 0 to 10000 places, ties to even\n"
        "  -r          Decimal with repeating digits in parentheses\n"
        "  -b B        Numerator and denominator in base 2 to 36\n"
        "  -c          Continued fraction in cf(...) form\n"
        "  Operators   + - * / // % ^ ! !!\n"
        "  Fractions   num den inv abs sign floor ceil trunc frac round cmp mod\n"
        "  Aggregates  min max sum mean prod gcd lcm\n"
        "  Sequences   fact dfact choose binom perm catalan fib lucas\n"
        "  Powers      pow sqrt cbrt root isqrt iroot\n"
        "  Approximation and continued fractions   best cf\n"
        "  :exact 0.1(6) + 1/3\n"
        "  :exact -p 80 1/7\n"
        "  :exact best(3.141592653589793, 1000)");
}

static int is_option(const char *s, const char *name)
{
    size_t n = strlen(name);
    return !strncmp(s, name, n) && (!s[n] || white(s[n]));
}

static int format_option(const char *s)
{
    return is_option(s, "-p") || is_option(s, "-b") ||
           is_option(s, "-r") || is_option(s, "-c");
}

static unsigned option_value(Exact *c, char mode)
{
    unsigned min = mode == 'b' ? 2 : 0;
    unsigned max = mode == 'b' ? 36 : X_MAX_PLACES;
    unsigned value = 0;
    skip_space(c);
    const char *start = c->p;
    while (decimal_digit(*c->p)) {
        if (value <= max) value = 10 * value + (unsigned)(*c->p - '0');
        ++c->p;
    }
    if (start == c->p || value < min || value > max || (*c->p && !white(*c->p)))
        xerr(c, "-%c expects an integer from %u to %u", mode, min, max);
    return value;
}

static int run_exact(Exact *c, MdBuf *out)
{
    if (setjmp(c->stop) != 0) return 0;
    for (size_t i = 0; c->input[i]; ++i) {
        if (i == MD_LINE_MAX) {
            c->at = c->input + i;
            xerr(c, "exact input exceeds %d bytes", MD_LINE_MAX);
        }
    }
    skip_space(c);
    if (!*c->p || is_option(c->p, "-h") || is_option(c->p, "--help")) {
        exact_help(out);
        return 1;
    }
    char mode = 0;
    unsigned arg = 10;
    if (format_option(c->p)) {
        mode = c->p[1];
        c->p += 2;
        if (mode == 'p' || mode == 'b')
            arg = option_value(c, mode);
        skip_space(c);
        if (!*c->p) xerr(c, "expected an expression after the format option");
        if (format_option(c->p))
            xerr(c, "choose a single exact output format");
    }
    const char *start = c->p;
    Rat result = expression(c, 1);
    skip_space(c);
    if (*c->p == ')') xerr(c, "unmatched ')'");
    if (*c->p) xerr(c, "unexpected input, use an explicit operator between terms");
    c->at = start;
    switch (mode) {
    case 'p': write_fixed(c, out, result, arg); break;
    case 'r': write_repeating(c, out, result); break;
    case 'c': write_cf(c, out, result); break;
    default: write_fraction(c, out, result, arg); break;
    }
    return 1;
}

int md_exact_at(const char *input, MdBuf *out, char *err, size_t errcap, size_t *column)
{
    Exact c = {0};
    c.input = c.p = c.at = input ? input : "";
    c.err = err;
    c.errcap = errcap;
    c.space = X_POOL_WORDS;
    c.work = X_WORK;
    if (err && errcap) err[0] = '\0';
    size_t start = out ? out->len : 0;
    int ok = out && !out->failed && run_exact(&c, out);
    if (!out || out->failed) {
        if (out) {
            out->len = start;
            if (out->data) out->data[start] = '\0';
        }
        if (err && errcap) snprintf(err, errcap, "unable to store the exact result");
        ok = 0;
    }
    if (column) {
        /* md_run reports a byte offset in the complete original line. */
        *column = c.column;
    } else if (!ok && c.column && err && errcap) {
        /* Preserve the argument-relative position for md_exact callers
           that have no separate diagnostic position. */
        size_t used = strlen(err);
        snprintf(err + used, errcap - used, " (column %zu)", c.column);
    }
    while (c.head) {
        XBlock *b = c.head;
        c.head = b->prev;
        free(b);
    }
    return ok;
}

int md_exact(const char *input, MdBuf *out, char *err, size_t errcap)
{
    return md_exact_at(input, out, err, errcap, NULL);
}
