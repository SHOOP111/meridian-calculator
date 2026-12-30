#include "engine.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Each command has its own table of immutable expressions. Identical trees
   have identical pointers, including commuted sums and products. Caches on
   the nodes live only as long as the command's arena. */
enum {
    SYM_BUCKETS = 8192, SYM_TERMS = 4096, SYM_VARS = 16, SYM_HESS = 8,
    SYM_ORDER = 12, SYM_DEGREE = 128, SYM_GROUP = 24
};

/* Numerators and denominators must round trip through the scalar parser.
   d == 0 denotes a floating literal outside the short decimal conversion. */
#define EXACT_LIMIT INT64_C(9007199254740991)
typedef struct { int64_t n, d; double f; } Coef;

typedef enum { NUMBER, SYMBOL, CALL, POWER, PRODUCT, SUM } Kind;
typedef struct Expr Expr;
typedef struct Poly Poly;
typedef struct Collection Collection;

struct Expr {
    Kind kind;
    unsigned deps, depth, id, rank;
    int real;                       /* Real along the selected real variables */
    const char *name;
    Coef c;                         /* Value or leading product coefficient */
    Expr *next;
    unsigned diff_bit;
    Expr *derivative, *at_center;
    Poly *poly;
    size_t n;
    Expr *a[];
};

typedef struct {
    MdCtx *ctx;
    const char *vars[SYM_VARS];
    size_t nv;
    Expr **table;
    Collection *buffers;
    unsigned serial, product_depth, degree;
    int failed, taylor;
    Expr *zero, *one, *x, *pi, *angle, *center;
} Algebra;

static int same(const char *a, const char *b) { return !strcmp(a, b); }
static int64_t magnitude(int64_t v) { return v < 0 ? -v : v; }
static int64_t gcd64(int64_t a, int64_t b)
{
    while (b) {
        int64_t r = a % b;
        a = b;
        b = r;
    }
    return a;
}

static Coef whole(int64_t n) { return (Coef){n, 1, 0}; }
static Coef rational(int64_t n, int64_t d)
{
    int64_t g = gcd64(magnitude(n), d);
    return (Coef){n / g, d / g, 0};
}

static Coef decimal(double v)
{
    for (int64_t d = 1; d <= 1000000000; d *= 10) {
        double n = round(v * (double)d);
        if (fabs(n) > (double)EXACT_LIMIT) break;
        if (n / (double)d == v) return rational((int64_t)n, d);
    }
    return (Coef){0, 0, v};
}

static int equal_coef(Coef a, Coef b) { return a.n == b.n && a.d == b.d && a.f == b.f; }
static int integer_is(Coef a, int64_t n) { return a.d == 1 && a.n == n; }
static int negative(Coef a) { return a.d ? a.n < 0 : a.f < 0; }
static Coef flip(Coef a) { a.n = -a.n; a.f = -a.f; return a; }
static double approx(Coef a) { return a.d ? (double)a.n / (double)a.d : a.f; }

static int safe_product(int64_t a, int64_t b)
{
    return !a || magnitude(b) <= EXACT_LIMIT / magnitude(a);
}

/* Exact operations never silently cross over to floating point. */
static int combine(Coef a, Coef b, int multiply, Coef *r)
{
    if (!a.d || !b.d) {
        double z = multiply ? approx(a) * approx(b) : approx(a) + approx(b);
        if (!isfinite(z) || (multiply && z == 0 && approx(a) != 0 && approx(b) != 0)) return 0;
        *r = decimal(z);
        return 1;
    }
    if (multiply) {
        int64_t g = gcd64(magnitude(a.n), b.d), h = gcd64(magnitude(b.n), a.d);
        a.n /= g; b.d /= g;
        b.n /= h; a.d /= h;
        if (!safe_product(a.n, b.n) || !safe_product(a.d, b.d)) return 0;
        *r = (Coef){a.n * b.n, a.d * b.d, 0};
    } else {
        int64_t g = gcd64(a.d, b.d), u = b.d / g, v = a.d / g;
        if (!safe_product(a.n, u) || !safe_product(b.n, v) || !safe_product(a.d, u))
            return 0;
        *r = rational(a.n * u + b.n * v, a.d * u);
        if (magnitude(r->n) > EXACT_LIMIT) return 0;
    }
    return 1;
}

static int coef_power(Coef a, int64_t n, Coef *out)
{
    if (n < 0) {
        if (integer_is(a, 0)) return 0;
        if (a.d) a = (Coef){a.n < 0 ? -a.d : a.d, magnitude(a.n), 0};
        else {
            double x = 1.0 / a.f;
            if (!isfinite(x) || x == 0) return 0;
            a = decimal(x);
        }
        n = -n;
    }
    Coef result = whole(1);
    while (n) {
        if ((n & 1) && !combine(result, a, 1, &result)) return 0;
        n >>= 1;
        if (n && !combine(a, a, 1, &a)) return 0;
    }
    *out = result;
    return 1;
}

/* On failure, return the additive identity so in-flight constructors can
   unwind safely. Nothing is printed after the failure flag has been set. */
static Expr *problem(Algebra *s, const char *message)
{
    if (!s->failed) md_fail(s->ctx, "%s", message);
    s->failed = 1;
    return s->zero;
}

static void *space(Algebra *s, size_t bytes)
{
    if (s->failed) return NULL;
    void *p = md_alloc(s->ctx, bytes);
    if (!p) s->failed = 1;
    return p;
}

static int work(Algebra *s, size_t cost)
{
    if (!s->failed && md_work(s->ctx, cost)) return 1;
    s->failed = 1;
    return 0;
}

static Coef checked(Algebra *s, Coef a, Coef b, int multiply)
{
    Coef result;
    if (combine(a, b, multiply, &result)) return result;
    problem(s, "Symbolic coefficient exceeds the arithmetic range. Reduce the order or coefficients.");
    return whole(0);
}

static int real_call(const char *f, int all_real)
{
    if (same(f, "re") || same(f, "im") || same(f, "arg") || same(f, "abs") ||
        same(f, "hypot") || same(f, "atan2")) return 1;
    if (!all_real) return 0;
    static const char *const real_maps[] = {
        "sin", "cos", "tan", "sec", "csc", "cot", "sinc", "atan", "exp",
        "sinh", "cosh", "tanh", "asinh", "sign", "conj", "cbrt", "erf", "erfc",
        "logistic", "softplus", "log1p", "expm1", "lambertw", "ellipk", "ellipe",
        "db", "undb", "mtof", "ftom"
    };
    for (size_t i = 0; i < sizeof real_maps / sizeof *real_maps; i++)
        if (same(f, real_maps[i])) return 1;
    return 0;
}

static Expr *node(Algebra *s, Kind k, const char *name, Coef c, size_t n, Expr *const *v)
{
    if (!work(s, 1 + n)) return s->zero;
    unsigned hash = (unsigned)k;
    unsigned depth = 1, deps = 0, rank = 0;
    int real = 1;
    if (name) {
        for (const char *p = name; *p; p++) hash = hash * 33u + (unsigned char)*p;
    }
    if (k == SYMBOL) {
        for (size_t i = 0; i < s->nv; i++)
            if (same(name, s->vars[i])) deps |= 1u << i;
        rank = deps != 0;
    }
    if (c.d) hash = (hash * 31u + (unsigned)c.n) * 31u + (unsigned)c.d;
    else {
        const unsigned char *p = (const unsigned char *)&c.f;
        for (size_t i = 0; i < sizeof c.f; i++) hash = hash * 31u + p[i];
    }
    for (size_t i = 0; i < n; i++) {
        hash = hash * 16777619u + v[i]->id;
        if (v[i]->depth >= depth) depth = v[i]->depth + 1;
        deps |= v[i]->deps;
        if (!v[i]->real) real = 0;
        if (k == PRODUCT) rank += v[i]->rank;
        else if (v[i]->rank > rank) rank = v[i]->rank;
    }
    if (depth > MD_MAX_DEPTH) return problem(s, "Symbolic expression is nested too deeply.");
    if (k == POWER && v[1]->kind == NUMBER && v[1]->c.d == 1) {
        int64_t p = v[1]->c.n;
        rank = p < 0 ? 0 : v[0]->rank * (unsigned)(p > 4096 ? 4096 : p);
    }
    unsigned bucket = hash % SYM_BUCKETS;
    for (Expr *e = s->table[bucket]; e; e = e->next) {
        if (!work(s, 1)) return s->zero;
        if (e->kind != k || e->n != n || !equal_coef(e->c, c)) continue;
        if (name && !same(name, e->name)) continue;
        if (n > 8 && !work(s, n)) return s->zero;
        size_t i = 0;
        while (i < n && e->a[i] == v[i]) i++;
        if (i == n) return e;
    }
    Expr *e = space(s, sizeof *e + n * sizeof *v);
    if (!e) return s->zero;
    e->kind = k; e->name = name; e->c = c; e->n = n;
    e->id = ++s->serial; e->deps = deps; e->depth = depth;
    e->rank = rank > 4096 ? 4096 : rank;
    if (k == SYMBOL) {
        const MdConstant *value = md_constant(name);
        if (!deps && !value && md_builtin(name, NULL))
            return problem(s, "A built-in function needs parentheses and arguments.");
        real = deps || (value && value->im == 0);
    } else if (k == POWER) {
        real = real && ((v[1]->kind == NUMBER && v[1]->c.d == 1) ||
                        (v[0]->kind == NUMBER && !negative(v[0]->c)));
    } else if (k == CALL) {
        int odd_root = same(name, "root") && n == 2 && v[1]->kind == NUMBER &&
                       v[1]->c.d == 1 && v[1]->c.n % 2;
        real = (real && odd_root) || real_call(name, real);
    }
    e->real = real;
    if (n) memcpy(e->a, v, n * sizeof *v);
    e->next = s->table[bucket];
    s->table[bucket] = e;
    return e;
}

static Expr *number(Algebra *s, Coef c)
{
    if (s->failed || (s->zero && integer_is(c, 0))) return s->zero;
    if (s->one && integer_is(c, 1)) return s->one;
    return node(s, NUMBER, NULL, c, 0, NULL);
}
static Expr *num(Algebra *s, int64_t n) { return number(s, whole(n)); }
static Expr *symbol(Algebra *s, const char *name) { return node(s, SYMBOL, name, whole(1), 0, NULL); }
static int is_num(Expr *u, int64_t n) { return u->kind == NUMBER && integer_is(u->c, n); }
static int named(Expr *u, const char *name) { return u->name && same(u->name, name); }

static Expr *call(Algebra *s, const char *name, size_t n, Expr **v);
static Expr *power(Algebra *s, Expr *a, Expr *b);
static Expr *product(Algebra *s, size_t n, Expr *const *v);
static Expr *sum(Algebra *s, size_t n, Expr *const *v);
static Expr *fn(Algebra *s, const char *f, Expr *x) { return call(s, f, 1, &x); }
static Expr *ipow(Algebra *s, Expr *x, int64_t n) { return power(s, x, num(s, n)); }

static Expr *pack(Algebra *s, Coef c, size_t n, Expr *const *v)
{
    if (integer_is(c, 0)) return s->zero;
    if (!n) return number(s, c);
    if (n == 1 && integer_is(c, 1)) return v[0];
    return node(s, PRODUCT, NULL, c, n, v);
}

static Expr *scale(Algebra *s, Expr *u, Coef c)
{
    if (s->failed || u == s->zero || integer_is(c, 0)) return s->zero;
    if (integer_is(c, 1)) return u;
    if (u->kind == NUMBER || u->kind == PRODUCT)
        return pack(s, checked(s, u->c, c, 1), u->n, u->a);
    return pack(s, c, 1, &u);
}

/* Scalar coefficients and additive identities occur at every step of
   differentiation and polynomial convolution. They need no sort. */
static Expr *mul(Algebra *s, Expr *a, Expr *b)
{
    if (s->failed) return s->zero;
    if (a->kind == NUMBER) return scale(s, b, a->c);
    if (b->kind == NUMBER) return scale(s, a, b->c);
    return product(s, 2, (Expr *[]){a, b});
}

static Expr *add(Algebra *s, Expr *a, Expr *b)
{
    if (s->failed) return s->zero;
    if (a == s->zero) return b;
    if (b == s->zero) return a;
    if (a->kind == NUMBER && b->kind == NUMBER)
        return number(s, checked(s, a->c, b->c, 0));
    return sum(s, 2, (Expr *[]){a, b});
}

static Expr *quot(Algebra *s, Expr *a, Expr *b) { return mul(s, a, ipow(s, b, -1)); }
static Expr *neg(Algebra *s, Expr *u) { return scale(s, u, whole(-1)); }
static Expr *sub(Algebra *s, Expr *a, Expr *b) { return add(s, a, neg(s, b)); }

static Expr *power(Algebra *s, Expr *a, Expr *b)
{
    if (s->failed) return s->zero;
    if (b == s->zero) return s->one;
    if (a == s->one || b == s->one) return a;
    if (b->kind == NUMBER) {
        Coef e = b->c;
        if (a == s->zero) {
            if (negative(e)) return problem(s, "Division by zero in the symbolic expression.");
            return s->zero;
        }
        if (e.d == 2 && magnitude(e.n) == 1) {
            Expr *root = fn(s, "sqrt", a);
            return e.n == 1 ? root : ipow(s, root, -1);
        }
        if (e.d == 1) {
            int64_t p = e.n;
            Coef c;
            if (a->kind == NUMBER && coef_power(a->c, p, &c)) return number(s, c);
            if (a->kind == SYMBOL && named(a, "i")) {
                int64_t r = (p % 4 + 4) % 4;
                Expr *v = r & 1 ? a : s->one;
                return r >= 2 ? neg(s, v) : v;
            }
            if (a->kind == CALL && named(a, "sqrt") && p % 2 == 0)
                return ipow(s, a->a[0], p / 2);
            if (a->kind == CALL && named(a, "cbrt") && p % 3 == 0)
                return ipow(s, a->a[0], p / 3);
            if (a->kind == CALL && named(a, "root") && a->n == 2 &&
                a->a[1]->kind == NUMBER && a->a[1]->c.d == 1 && a->a[1]->c.n &&
                p % a->a[1]->c.n == 0) return ipow(s, a->a[0], p / a->a[1]->c.n);
            if (a->kind == POWER && a->a[1]->kind == NUMBER &&
                combine(a->a[1]->c, e, 1, &c))
                return power(s, a->a[0], number(s, c));
            if (a->kind == PRODUCT && magnitude(p) <= SYM_DEGREE && coef_power(a->c, p, &c)) {
                Expr **v = space(s, a->n * sizeof *v);
                if (!v) return s->zero;
                for (size_t i = 0; i < a->n; i++) v[i] = power(s, a->a[i], b);
                return scale(s, product(s, a->n, v), c);
            }
        }
    }
    return node(s, POWER, NULL, whole(1), 2, (Expr *[]){a, b});
}

typedef struct {
    Expr *key, *item;
    union {
        Coef c;
        struct { size_t index; int rule; } square;
    };
} Piece;

struct Collection {
    Collection *next;
    size_t capacity;
    Piece *pieces;
    Expr **out;
};

static int compare_base(const void *l, const void *r)
{
    const Expr *a = ((const Piece *)l)->key, *b = ((const Piece *)r)->key;
    if (a == b) return 0;
    if (a->kind != b->kind) return (int)a->kind - (int)b->kind;
    if (a->name) {
        int d = strcmp(a->name, b->name);
        if (d) return d;
    }
    return a->id < b->id ? -1 : 1;
}

static int compare_term(const void *l, const void *r)
{
    const Expr *a = ((const Piece *)l)->key, *b = ((const Piece *)r)->key;
    if (a->rank != b->rank) return a->rank > b->rank ? -1 : 1;
    if ((a->kind == NUMBER) != (b->kind == NUMBER)) return a->kind == NUMBER ? 1 : -1;
    return compare_base(l, r);
}

static Expr *unscaled(Algebra *s, Expr *u)
{
    if (u->kind == NUMBER) return s->one;
    if (u->kind == PRODUCT && !integer_is(u->c, 1)) return pack(s, whole(1), u->n, u->a);
    return u;
}

static int scaled_sum(Expr *e)
{
    return e->kind == PRODUCT && e->n == 1 && e->a[0]->kind == SUM;
}

static int compare_square(const void *l, const void *r)
{
    const Piece *a = l, *b = r;
    if (a->key != b->key) return a->key->id < b->key->id ? -1 : 1;
    return a->square.rule - b->square.rule;
}

/* Reuse the collection workspace after combining like terms. Each pair
   occurs at most once per argument. Only sin^2 + cos^2 uses equal signs. */
static size_t reduce_squares(Algebra *s, Expr **out, size_t n, Piece *p)
{
    static const char *const names[] = {
        "sin", "cos", "cosh", "sinh", "sec", "tan", "csc", "cot"
    };
    size_t count = 0;
    for (size_t i = 0; i < n; ++i) {
        Expr *u = out[i];
        if (u->kind == PRODUCT && u->n == 1) u = u->a[0];
        if (u->kind != POWER || !is_num(u->a[1], 2)) continue;
        Expr *f = u->a[0];
        if (f->kind != CALL || f->n != 1) continue;
        for (size_t j = 0; j < sizeof names / sizeof *names; ++j) {
            if (!named(f, names[j])) continue;
            p[count++] = (Piece){.key = f->a[0], .square = {i, (int)j}};
            break;
        }
    }
    if (count < 2 || !work(s, 8 * count)) return n;
    qsort(p, count, sizeof *p, compare_square);
    Coef constant = whole(0);
    int changed = 0;
    for (size_t i = 1; i < count && !s->failed; ++i) {
        Piece *a = &p[i - 1], *b = &p[i];
        int rule = a->square.rule;
        if (a->key != b->key || (rule & 1) || b->square.rule != rule + 1) continue;
        Coef x = out[a->square.index]->c, y = out[b->square.index]->c;
        if (!equal_coef(x, rule ? flip(y) : y)) continue;
        constant = checked(s, constant, x, 0);
        out[a->square.index] = out[b->square.index] = s->zero;
        changed = 1;
    }
    if (!changed || s->failed) return n;
    size_t used = 0;
    for (size_t i = 0; i < n; ++i) {
        if (out[i] == s->zero) continue;
        if (out[i]->kind == NUMBER) constant = checked(s, constant, out[i]->c, 0);
        else out[used++] = out[i];
    }
    if (!integer_is(constant, 0)) out[used++] = number(s, constant);
    return used;
}

/* Sorting by the base of each part gives a common basis for collecting
   like terms and cancelling powers. Only integer powers are split here. */
static Expr *collect_into(Algebra *s, int multiply, size_t n, Expr *const *v,
                          Piece *p, Expr **out)
{
    Coef c = whole(1);
    size_t m = 0;
    for (size_t i = 0; i < n && !s->failed; i++) {
        Expr *u = v[i];
        Coef factor = whole(1);
        if (multiply) {
            c = checked(s, c, u->c, 1);
            if (u->kind == NUMBER) continue;
        } else if (scaled_sum(u)) {
            factor = u->c;
            u = u->a[0];
        }
        int split = u->kind == (multiply ? PRODUCT : SUM);
        size_t count = split ? u->n : 1;
        for (size_t j = 0; j < count && !s->failed; j++) {
            Expr *a = split ? u->a[j] : u;
            if (multiply) {
                int split_power = a->kind == POWER && a->a[1]->kind == NUMBER &&
                                  a->a[1]->c.d == 1;
                p[m++] = (Piece){.key = split_power ? a->a[0] : a, .item = a,
                                 .c = split_power ? a->a[1]->c : whole(1)};
            } else if (a != s->zero) {
                p[m++] = (Piece){.key = unscaled(s, a), .item = a,
                                 .c = checked(s, factor, a->c, 1)};
            }
        }
    }
    if (s->failed) return s->zero;
    if (m > 1) qsort(p, m, sizeof *p, multiply ? compare_base : compare_term);
    size_t count = 0;
    int regroup = 0;
    for (size_t i = 0; i < m && !s->failed;) {
        Expr *key = p[i].key;
        Coef total = p[i].c;
        size_t j = i + 1;
        while (j < m && p[j].key == key) total = checked(s, total, p[j++].c, 0);
        if (!integer_is(total, 0)) {
            Expr *part;
            if (multiply) {
                part = j == i + 1 ? p[i].item : ipow(s, key, total.n);
                if (j > i + 1 && (part->kind == NUMBER || part->kind == PRODUCT ||
                    (part != key && (part->kind != POWER || part->a[0] != key))))
                    regroup = 1;
            } else {
                part = scale(s, key, total);
            }
            out[count++] = part;
        }
        i = j;
    }
    if (s->failed) return s->zero;
    if (multiply) {
        if (regroup) return scale(s, product(s, count, out), c);
        return pack(s, c, count, out);
    }
    if (count > 1) count = reduce_squares(s, out, count, p);
    if (s->failed || !count) return s->zero;
    if (count == 1) return out[0];
    return node(s, SUM, NULL, whole(1), count, out);
}

/* Nodes copy their children. Reuse the sort buffers once each collection
   returns, keeping separate buffers for any nested power reductions. */
static Expr *collect(Algebra *s, int multiply, size_t n, Expr *const *v)
{
    if (s->failed) return s->zero;
    if (!n) return multiply ? s->one : s->zero;
    if (n == 1) return v[0];
    size_t m = 0;
    for (size_t i = 0; i < n; i++) {
        Expr *u = v[i];
        if (multiply && u == s->zero) return s->zero;
        if (!multiply && scaled_sum(u)) u = u->a[0];
        m += u->kind == (multiply ? PRODUCT : SUM) ? u->n : 1;
        if (m > SYM_TERMS) return problem(s, "Too many terms in a symbolic operation.");
    }
    if (!work(s, 8 * m)) return s->zero;
    if (m <= 6) {
        Piece local[6];
        Expr *small[6];
        return collect_into(s, multiply, n, v, local, small);
    }
    Collection *b = s->buffers;
    if (b) s->buffers = b->next;
    else b = space(s, sizeof *b);
    if (!b) return s->zero;
    if (m > b->capacity) {
        size_t cap = 8;
        while (cap < m) cap *= 2;
        b->pieces = space(s, cap * sizeof *b->pieces);
        b->out = space(s, cap * sizeof *b->out);
        if (!b->pieces || !b->out) return s->zero;
        b->capacity = cap;
    }
    Expr *result = collect_into(s, multiply, n, v, b->pieces, b->out);
    b->next = s->buffers;
    s->buffers = b;
    return result;
}

static Expr *product(Algebra *s, size_t n, Expr *const *v)
{
    if (s->product_depth >= MD_MAX_DEPTH)
        return problem(s, "Too many successive power reductions in a symbolic product.");
    s->product_depth++;
    Expr *result = collect(s, 1, n, v);
    s->product_depth--;
    return result;
}
static Expr *sum(Algebra *s, size_t n, Expr *const *v) { return collect(s, 0, n, v); }

static int square_or_cube(int64_t n, int cube, int64_t *root)
{
    if (n < 0 && !cube) return 0;
    double x = cube ? cbrt((double)n) : sqrt((double)n);
    int64_t r = (int64_t)round(x);
    if (r * r * (cube ? r : 1) != n) return 0;
    *root = r;
    return 1;
}

/* Sine on a 24-point circle, with indices in steps of pi/12. */
static Expr *sine_at(Algebra *s, int step)
{
    step = (step % 24 + 24) % 24;
    int sign = step >= 12 ? -1 : 1;
    step %= 12;
    if (step > 6) step = 12 - step;
    if (step == 0) return s->zero;
    if (step == 6) return num(s, sign);
    if (step == 2) return number(s, rational(sign, 2));
    if (step == 3 || step == 4)
        return scale(s, fn(s, "sqrt", num(s, step - 1)), rational(sign, 2));
    Expr *a = fn(s, "sqrt", num(s, 6)), *b = fn(s, "sqrt", num(s, 2));
    return scale(s, step == 1 ? sub(s, a, b) : add(s, a, b), rational(sign, 4));
}

static int angle_step(Algebra *s, Expr *x, int *step)
{
    Coef q = x->c;
    if (x == s->zero) { *step = 0; return 1; }
    if (s->angle == s->one) {
        Expr *base = unscaled(s, x);
        if (base->kind == SYMBOL && named(base, "tau")) {
            if (!combine(q, whole(2), 1, &q)) return 0;
        } else if (base != s->pi) return 0;
    } else if (x->kind != NUMBER || !combine(q, s->angle->c, 1, &q)) return 0;
    if (!q.d || 12 % q.d) return 0;
    *step = (int)((q.n % 24) * (12 / q.d));
    return 1;
}

static int parity(const char *f)
{
    /* Keep principal inverse functions intact on their branch cuts. */
    static const char *const odd[] = {
        "sin", "tan", "cot", "csc", "sinh", "tanh", "sign", "erf"
    };
    for (size_t i = 0; i < sizeof odd / sizeof *odd; i++)
        if (same(f, odd[i])) return -1;
    if (same(f, "cos") || same(f, "sec") || same(f, "cosh") || same(f, "abs") ||
        same(f, "sinc"))
        return 1;
    return 0;
}

static Expr *call(Algebra *s, const char *f, size_t n, Expr **v)
{
    if (s->failed) return s->zero;
    if (same(f, "lambertw")) {
        if (n == 2 && v[1] == s->zero) return fn(s, f, v[0]);
        if (n == 2 && !is_num(v[1], -1))
            return problem(s, "Choose the literal Lambert W branch 0 or -1.");
        if (v[0]->kind == NUMBER) {
            double a = approx(v[0]->c);
            if (a < -1.0 / exp(1.0) || (n == 2 && a >= 0))
                return problem(s, "Argument outside the chosen real Lambert W branch.");
            if (a == -1.0 / exp(1.0)) return num(s, -1);
        }
        if (v[0]->kind == PRODUCT && v[0] == neg(s, ipow(s, symbol(s, "e"), -1)))
            return num(s, -1);
        if (n == 1 && v[0]->kind == SYMBOL && named(v[0], "e")) return s->one;
    }
    if (n == 3 && same(f, "lerp")) return add(s, v[0], mul(s, sub(s, v[1], v[0]), v[2]));
    if (n == 3 && same(f, "fma")) return add(s, mul(s, v[0], v[1]), v[2]);
    if (same(f, "hypot")) {
        Expr *single = NULL;
        size_t count = 0;
        for (size_t i = 0; i < n; i++) {
            if (v[i] == s->zero) continue;
            single = v[i];
            count++;
        }
        if (!count) return s->zero;
        if (count == 1) return fn(s, "abs", single);
    }
    if (n == 2) {
        if (same(f, "pow")) return power(s, v[0], v[1]);
        if (same(f, "log")) return quot(s, fn(s, "ln", v[0]), fn(s, "ln", v[1]));
        if (same(f, "complex")) return add(s, v[0], mul(s, symbol(s, "i"), v[1]));
        if (same(f, "polar")) {
            if (v[0]->kind == NUMBER && negative(v[0]->c))
                return problem(s, "A polar modulus must be nonnegative.");
            return mul(s, v[0], fn(s, "cis", v[1]));
        }
        if (same(f, "root")) {
            if (v[1]->kind == NUMBER) {
                Coef k = v[1]->c;
                if (k.d != 1 || !k.n || magnitude(k.n) > 1000000)
                    return problem(s, "A root needs a nonzero integer index from -1000000 to 1000000.");
                if (v[0] == s->zero && k.n < 0) return problem(s, "Zero has no reciprocal root.");
                if (v[0] == s->zero || v[0] == s->one) return v[0];
            }
            if (v[1] == s->one) return v[0];
            if (is_num(v[1], -1)) return ipow(s, v[0], -1);
            if (is_num(v[1], 2)) return fn(s, "sqrt", v[0]);
            if (is_num(v[1], 3)) return fn(s, "cbrt", v[0]);
        }
        if (same(f, "atan2") && v[0]->kind == NUMBER && v[1]->kind == NUMBER) {
            if (v[0] == s->zero && v[1] == s->zero)
                return problem(s, "atan2 has no direction at the origin.");
            if (v[0] == s->zero)
                return negative(v[1]->c) ? quot(s, s->pi, s->angle) : s->zero;
            if (v[1] == s->zero)
                return scale(s, quot(s, s->pi, s->angle), rational(negative(v[0]->c) ? -1 : 1, 2));
        }
    }
    if (n != 1) return node(s, CALL, f, whole(1), n, v);
    Expr *x = v[0];
    if (same(f, "pct")) return scale(s, x, rational(1, 100));
    if (same(f, "degrees")) return scale(s, quot(s, x, s->pi), whole(180));
    if (same(f, "radians")) return scale(s, mul(s, x, s->pi), rational(1, 180));
    if (same(f, "fact")) f = "!";
    if (same(f, "dfact")) f = "!!";
    if (same(f, "log")) f = "ln";
    if (same(f, "!") || same(f, "!!")) {
        int twice = same(f, "!!");
        if (x->kind == NUMBER && (x->c.d != 1 || x->c.n < (twice ? -1 : 0) ||
                                  x->c.n > (twice ? 300 : 170)))
            return problem(s, "Factorial argument outside the supported integer range.");
        if (x->kind == NUMBER && x->c.n <= 18) {
            int64_t a = 1;
            for (int64_t j = x->c.n; j > 1; j -= twice ? 2 : 1) a *= j;
            return num(s, a);
        }
    }
    if (same(f, "ln") || same(f, "log2") || same(f, "log10")) {
        if (x == s->zero) return problem(s, "Logarithm of zero in the symbolic expression.");
        if (x == s->one) return s->zero;
        if ((same(f, "ln") && x->kind == SYMBOL && named(x, "e")) ||
            (same(f, "log2") && is_num(x, 2)) || (same(f, "log10") && is_num(x, 10)))
            return s->one;
    }
    if (same(f, "sqrt") || same(f, "cbrt")) {
        int64_t a, b;
        int cube = same(f, "cbrt");
        if (x->kind == NUMBER && x->c.d &&
            square_or_cube(cube ? x->c.n : magnitude(x->c.n), cube, &a) &&
            square_or_cube(x->c.d, cube, &b)) {
            Coef root = rational(a, b);
            if (!cube && x->c.n < 0) return scale(s, symbol(s, "i"), root);
            return number(s, root);
        }
    }
    if (same(f, "exp") && x->kind == PRODUCT && x->n == 2 && x->c.d &&
        x->a[0]->kind == SYMBOL && named(x->a[0], "i") && x->a[1]->kind == SYMBOL) {
        int units = x->a[1] == s->pi ? 12 : named(x->a[1], "tau") ? 24 : 0;
        if (units && units % x->c.d == 0) {
            int step = (int)((x->c.n % 24) * (units / x->c.d));
            return add(s, sine_at(s, step + 6), mul(s, x->a[0], sine_at(s, step)));
        }
    }
    if (same(f, "abs") || same(f, "sign")) {
        if (x->kind == NUMBER) {
            if (same(f, "abs")) return negative(x->c) ? neg(s, x) : x;
            return x == s->zero ? s->zero : num(s, negative(x->c) ? -1 : 1);
        }
        if (s->taylor && x->deps)
            return problem(s, "Taylor series require a smooth expression. Remove abs or sign.");
    }
    if (same(f, "arg") && s->taylor && x->deps)
        return problem(s, "Taylor series of a variable phase require a branch choice.");
    if (same(f, "arg") && x->kind == NUMBER) {
        if (x == s->zero) return problem(s, "Zero has no phase.");
        return negative(x->c) ? quot(s, s->pi, s->angle) : s->zero;
    }
    if (x->kind == SYMBOL && named(x, "i")) {
        if (same(f, "abs") || same(f, "im")) return s->one;
        if (same(f, "re")) return s->zero;
        if (same(f, "sign")) return x;
        if (same(f, "conj")) return neg(s, x);
    }
    if (!x->deps && x->real) {
        if (same(f, "re") || same(f, "conj")) return x;
        if (same(f, "im")) return s->zero;
    }
    if (same(f, "log1p") && x->kind == NUMBER && approx(x->c) <= -1)
        return problem(s, "log1p requires a real argument greater than -1.");
    if ((same(f, "db") || same(f, "ftom")) && x->kind == NUMBER && approx(x->c) <= 0)
        return problem(s, "The amplitude or frequency must be positive.");
    if (same(f, "mtof") && is_num(x, 69)) return num(s, 440);
    if (same(f, "ftom") && is_num(x, 440)) return num(s, 69);
    if ((same(f, "ellipk") || same(f, "ellipe")) && x->kind == NUMBER &&
        (approx(x->c) < 0 || approx(x->c) > 1))
        return problem(s, "The elliptic parameter must be in [0, 1].");
    if (same(f, "ellipk") && x == s->one)
        return problem(s, "The complete elliptic integral K is singular at 1.");
    if (same(f, "atanh") && (x == s->one || is_num(x, -1)))
        return problem(s, "atanh is singular at 1 and -1.");
    int p = parity(f);
    if (p && negative(x->c)) {
        Expr *y = fn(s, f, neg(s, x));
        return p < 0 ? neg(s, y) : y;
    }
    if (same(f, "sin") || same(f, "cos") || same(f, "tan") || same(f, "cis") ||
        same(f, "cot") || same(f, "sec") || same(f, "csc")) {
        int step;
        if (angle_step(s, x, &step)) {
            Expr *sn = sine_at(s, step), *cs = sine_at(s, step + 6);
            if (same(f, "sin")) return sn;
            if (same(f, "cos")) return cs;
            if (same(f, "cis")) return add(s, cs, mul(s, symbol(s, "i"), sn));
            if (same(f, "tan")) return quot(s, sn, cs);
            if (same(f, "cot")) return quot(s, cs, sn);
            return quot(s, s->one, same(f, "sec") ? cs : sn);
        }
    }
    if (x == s->zero) {
        if (p < 0 || same(f, "log1p") || same(f, "expm1") || same(f, "lambertw") ||
            same(f, "asin") || same(f, "atan") || same(f, "asinh") || same(f, "atanh"))
            return s->zero;
        if (same(f, "exp") || same(f, "cosh") || same(f, "erfc") || same(f, "sinc") ||
            same(f, "undb")) return s->one;
        if (same(f, "ellipk") || same(f, "ellipe")) return scale(s, s->pi, rational(1, 2));
        if (same(f, "logistic")) return number(s, rational(1, 2));
        if (same(f, "softplus")) return fn(s, "ln", num(s, 2));
        if (same(f, "acos")) return scale(s, quot(s, s->pi, s->angle), rational(1, 2));
    }
    if (is_num(x, -1)) {
        if (same(f, "acos")) return quot(s, s->pi, s->angle);
        if (same(f, "asin") || same(f, "atan")) return neg(s, fn(s, f, s->one));
    }
    if (x == s->one) {
        if (same(f, "exp")) return symbol(s, "e");
        if (same(f, "acos") || same(f, "acosh") || same(f, "db")) return s->zero;
        if (same(f, "ellipe")) return s->one;
        if (same(f, "asin") || same(f, "atan"))
            return scale(s, quot(s, s->pi, s->angle), rational(1, same(f, "asin") ? 2 : 4));
    }
    if (x->kind == CALL && x->n == 1) {
        if (same(f, "exp") && named(x, "ln")) return x->a[0];
        if ((same(f, "expm1") && named(x, "log1p")) ||
            (same(f, "log1p") && named(x, "expm1")) ||
            (same(f, "db") && named(x, "undb")) || (same(f, "undb") && named(x, "db")) ||
            (same(f, "ftom") && named(x, "mtof")) || (same(f, "mtof") && named(x, "ftom")))
            return x->a[0];
        if ((same(f, "sin") || same(f, "cos") || same(f, "tan") ||
             same(f, "sinh") || same(f, "cosh") || same(f, "tanh")) &&
            x->name[0] == 'a' && same(x->name + 1, f)) return x->a[0];
    }
    return node(s, CALL, f, whole(1), 1, &x);
}

static Expr *import_node(Algebra *s, const MdNode *u);

static Expr *import_expr(Algebra *s, const MdNode *u)
{
    if (s->failed) return s->zero;
    size_t saved = s->ctx->pos;
    s->ctx->pos = u->pos;
    Expr *result = import_node(s, u);
    s->ctx->pos = saved;
    return result;
}

static Expr *import_node(Algebra *s, const MdNode *u)
{
    if (u->kind == MD_NUMBER) return number(s, decimal(creal(u->number)));
    if (u->kind == MD_NAME) {
        const MdConstant *value = u->constant;
        if (value && value->unit)
            return problem(s, "Use dimensionless symbols in symbolic commands.");
        if (same(u->name, "ans"))
            return problem(s, "Use a symbol or literal instead of ans in symbolic commands.");
        if (same(u->name, "true")) return s->one;
        if (same(u->name, "false")) return s->zero;
        return symbol(s, u->name);
    }
    if (u->kind == MD_CALL) {
        const MdFn *f = u->builtin;
        if (!f && (md_constant(u->name) || same(u->name, "ans")))
            return problem(s, "This name cannot be called. Use * for multiplication.");
        if (f && (u->family != md_scalar_fns || same(f->name, "range") ||
                  !strncmp(f->name, "rand", 4)))
            return problem(s, "Symbolic commands accept deterministic scalar functions only.");
        if (f && ((int)u->argc < f->min_args || (f->max_args >= 0 && (int)u->argc > f->max_args))) {
            md_error_at(s->ctx, u->pos, "Check the arguments to %s.", f->name);
            s->failed = 1;
            return s->zero;
        }
        if (!u->argc)
            return problem(s, "Symbolic functions need at least one argument.");
        Expr *local[3], **v = u->argc <= 3 ? local : space(s, u->argc * sizeof *v);
        if (!v) return s->zero;
        for (size_t i = 0; i < u->argc && !s->failed; i++)
            v[i] = import_expr(s, u->args[i]);
        return call(s, u->name, u->argc, v);
    }
    if (u->kind == MD_UNARY) {
        Expr *a = import_expr(s, u->args[0]);
        if (same(u->name, "+")) return a;
        if (same(u->name, "-")) return neg(s, a);
        if (same(u->name, "!") || same(u->name, "!!")) return fn(s, u->name, a);
    }
    if (u->kind == MD_BINARY) {
        Expr *a = import_expr(s, u->args[0]), *b = import_expr(s, u->args[1]);
        if (same(u->name, "+")) return add(s, a, b);
        if (same(u->name, "-")) return sub(s, a, b);
        if (same(u->name, "*") || same(u->name, ".*")) return mul(s, a, b);
        if (same(u->name, "/") || same(u->name, "./")) return quot(s, a, b);
        if (same(u->name, "^") || same(u->name, ".^")) return power(s, a, b);
    }
    md_error_at(s->ctx, u->pos, "Expected scalar arithmetic, powers or function calls.");
    s->failed = 1;
    return s->zero;
}

static Expr *differentiate(Algebra *s, Expr *u, unsigned bit);
static Expr *substitute(Algebra *s, Expr *u, Expr *center);
static Expr *zero_series(Algebra *s, Expr *f, unsigned degree);

static int affine(Algebra *s, Expr *u)
{
    if (!u->deps || u == s->x) return 1;
    if (u->kind != SUM && u->kind != PRODUCT) return 0;
    if (!work(s, u->n)) return 0;
    int dependent = 0;
    for (size_t i = 0; i < u->n; ++i) {
        if (!u->a[i]->deps) continue;
        if (dependent && u->kind == PRODUCT) return 0;
        if (!affine(s, u->a[i])) return 0;
        dependent = 1;
    }
    return 1;
}

/* An affine argument vanishing at the center is proportional to x-center.
   Retaining its powers through the requested degree also preserves every
   derivative needed when this function is part of a larger formula. */
static int use_zero_series(Algebra *s, Expr *u)
{
    return s->taylor && s->degree && u->kind == CALL && u->n == 1 &&
           (named(u, "sinc") || named(u, "ellipk") || named(u, "ellipe")) &&
           affine(s, u->a[0]) && substitute(s, u->a[0], s->center) == s->zero &&
           !s->failed;
}

static Expr *no_derivative(Algebra *s, Expr *u)
{
    if (!s->failed)
        md_fail(s->ctx, "No symbolic derivative rule for %s with %zu argument(s).", u->name, u->n);
    s->failed = 1;
    return s->zero;
}

static Expr *audio_log_scale(Algebra *s, const char *f)
{
    int db = same(f, "db") || same(f, "undb");
    return quot(s, num(s, db ? 20 : 12), fn(s, "ln", num(s, db ? 10 : 2)));
}

/* Derivatives with respect to the argument. The chain rule is applied once
   by the caller. Circular and inverse circular functions use reciprocal
   scale factors, while hyperbolic functions always use natural units. */
static Expr *outer_derivative(Algebra *s, Expr *u)
{
    Expr *x = u->a[0], *k = s->angle;
    const char *f = u->name;
    if (same(f, "sin")) return mul(s, k, fn(s, "cos", x));
    if (same(f, "cos")) return neg(s, mul(s, k, fn(s, "sin", x)));
    if (same(f, "tan")) return mul(s, k, ipow(s, fn(s, "sec", x), 2));
    if (same(f, "cot")) return neg(s, mul(s, k, ipow(s, fn(s, "csc", x), 2)));
    if (same(f, "sec")) return mul(s, k, mul(s, u, fn(s, "tan", x)));
    if (same(f, "csc")) return neg(s, mul(s, k, mul(s, u, fn(s, "cot", x))));
    if (same(f, "cis")) return mul(s, symbol(s, "i"), mul(s, k, u));
    if (same(f, "sinc")) return quot(s, sub(s, fn(s, "cos", quot(s, x, k)), u), x);
    if (same(f, "asin") || same(f, "acos")) {
        Expr *den = mul(s, k, fn(s, "sqrt", sub(s, s->one, ipow(s, x, 2))));
        return quot(s, num(s, same(f, "asin") ? 1 : -1), den);
    }
    if (same(f, "atan")) return ipow(s, mul(s, k, add(s, s->one, ipow(s, x, 2))), -1);
    if (same(f, "sinh")) return fn(s, "cosh", x);
    if (same(f, "cosh")) return fn(s, "sinh", x);
    if (same(f, "tanh")) return ipow(s, fn(s, "cosh", x), -2);
    if (same(f, "asinh")) return ipow(s, fn(s, "sqrt", add(s, ipow(s, x, 2), s->one)), -1);
    if (same(f, "acosh")) {
        Expr *a = fn(s, "sqrt", sub(s, x, s->one)), *b = fn(s, "sqrt", add(s, x, s->one));
        return ipow(s, mul(s, a, b), -1);
    }
    if (same(f, "atanh")) return ipow(s, sub(s, s->one, ipow(s, x, 2)), -1);
    if (same(f, "sqrt")) return scale(s, ipow(s, u, -1), rational(1, 2));
    if (same(f, "cbrt")) return scale(s, ipow(s, u, -2), rational(1, 3));
    if (same(f, "exp")) return u;
    if (same(f, "expm1")) return fn(s, "exp", x);
    if (same(f, "log1p")) return ipow(s, add(s, x, s->one), -1);
    if (same(f, "logistic")) return mul(s, u, sub(s, s->one, u));
    if (same(f, "softplus")) return fn(s, "logistic", x);
    if (same(f, "db") || same(f, "ftom")) return quot(s, audio_log_scale(s, f), x);
    if (same(f, "undb") || same(f, "mtof")) return quot(s, u, audio_log_scale(s, f));
    if (same(f, "ln")) return ipow(s, x, -1);
    if (same(f, "log10") || same(f, "log2"))
        return ipow(s, mul(s, x, fn(s, "ln", num(s, same(f, "log10") ? 10 : 2))), -1);
    if (same(f, "abs")) return fn(s, "sign", x);
    if (same(f, "sign")) return s->zero;
    if (same(f, "erf") || same(f, "erfc")) {
        Expr *a = quot(s, fn(s, "exp", neg(s, ipow(s, x, 2))), fn(s, "sqrt", s->pi));
        return scale(s, a, whole(same(f, "erf") ? 2 : -2));
    }
    if (same(f, "ellipk") || same(f, "ellipe")) {
        Expr *e = fn(s, "ellipe", x);
        if (same(f, "ellipk")) e = quot(s, e, sub(s, s->one, x));
        return quot(s, sub(s, e, fn(s, "ellipk", x)), scale(s, x, whole(2)));
    }
    return no_derivative(s, u);
}

static Expr *derive_call(Algebra *s, Expr *u, unsigned bit)
{
    if (use_zero_series(s, u))
        return differentiate(s, zero_series(s, u, s->degree), bit);
    if (named(u, "lambertw")) {
        Expr *dx = differentiate(s, u->a[0], bit);
        return quot(s, mul(s, dx, fn(s, "exp", neg(s, u))), add(s, u, s->one));
    }
    if (u->n == 2 && named(u, "root") && u->a[1]->kind == NUMBER && u->a[1]->c.d == 1) {
        Expr *dx = differentiate(s, u->a[0], bit), *index = u->a[1];
        return quot(s, dx, mul(s, index, power(s, u, sub(s, index, s->one))));
    }
    if (u->n == 1) {
        Expr *x = u->a[0], *dx = differentiate(s, x, bit);
        /* These derivatives use a real parameter even for a complex path. */
        if (named(u, "re") || named(u, "im") || named(u, "conj")) {
            if (dx->real) return named(u, "im") ? s->zero : dx;
            return fn(s, u->name, dx);
        }
        if (named(u, "arg"))
            return x->real ? s->zero : quot(s, fn(s, "im", quot(s, dx, x)), s->angle);
        if (!x->real && named(u, "abs"))
            return quot(s, fn(s, "re", mul(s, fn(s, "conj", x), dx)), u);
        if (!x->real && named(u, "sign"))
            return mul(s, mul(s, symbol(s, "i"), u), fn(s, "im", quot(s, dx, x)));
        return mul(s, outer_derivative(s, u), dx);
    }
    if (u->n == 2 && named(u, "atan2")) {
        Expr *y = u->a[0], *x = u->a[1];
        Expr *a = mul(s, x, differentiate(s, y, bit)), *b = mul(s, y, differentiate(s, x, bit));
        Expr *r2 = add(s, ipow(s, x, 2), ipow(s, y, 2));
        return quot(s, sub(s, a, b), mul(s, s->angle, r2));
    }
    if (named(u, "hypot")) {
        Expr **terms = space(s, u->n * sizeof *terms);
        if (!terms) return s->zero;
        size_t count = 0;
        for (size_t i = 0; i < u->n && !s->failed; i++) {
            Expr *d = differentiate(s, u->a[i], bit);
            if (d != s->zero) terms[count++] = mul(s, u->a[i], d);
        }
        return quot(s, sum(s, count, terms), u);
    }
    return no_derivative(s, u);
}

static Expr *derive_power(Algebra *s, Expr *u, unsigned bit)
{
    Expr *x = u->a[0], *y = u->a[1];
    Expr *dx = differentiate(s, x, bit), *dy = differentiate(s, y, bit);
    if (dy == s->zero)
        return mul(s, mul(s, y, dx), power(s, x, sub(s, y, s->one)));
    Expr *a = mul(s, dy, fn(s, "ln", x));
    Expr *b = dx == s->zero ? s->zero : quot(s, mul(s, y, dx), x);
    return mul(s, u, add(s, a, b));
}

static Expr *derive_list(Algebra *s, Expr *u, unsigned bit)
{
    Expr **terms = space(s, u->n * sizeof *terms);
    if (!terms) return s->zero;
    Expr **factors = NULL;
    if (u->kind == PRODUCT && u->n > 1) {
        factors = space(s, u->n * sizeof *factors);
        if (!factors) return s->zero;
        memcpy(factors, u->a, u->n * sizeof *factors);
    }
    size_t count = 0;
    for (size_t i = 0; i < u->n && !s->failed; i++) {
        Expr *d = differentiate(s, u->a[i], bit);
        if (d == s->zero) continue;
        if (factors) {
            factors[i] = d;
            terms[count++] = product(s, u->n, factors);
            factors[i] = u->a[i];
        } else terms[count++] = d;
    }
    return scale(s, sum(s, count, terms), u->c);
}

static Expr *differentiate(Algebra *s, Expr *u, unsigned bit)
{
    if (s->failed || !(u->deps & bit)) return s->zero;
    if (u->diff_bit == bit) return u->derivative;
    if (!work(s, 1 + u->n)) return s->zero;
    Expr *result;
    switch (u->kind) {
        case NUMBER: return s->zero;
        case SYMBOL: return s->one;
        case CALL: result = derive_call(s, u, bit); break;
        case POWER: result = derive_power(s, u, bit); break;
        default: result = derive_list(s, u, bit); break;
    }
    u->diff_bit = bit;
    u->derivative = result;
    return result;
}

/* A Taylor command has exactly one center. Reuse the value of each shared
   subexpression there, including branches shared by higher derivatives. */
static Expr *substitute(Algebra *s, Expr *u, Expr *center)
{
    if (s->failed || !u->deps) return u;
    if (u == s->x) return center;
    if (u->at_center) return u->at_center;
    Expr **v = space(s, u->n * sizeof *v);
    if (!v) return s->zero;
    for (size_t i = 0; i < u->n; i++) v[i] = substitute(s, u->a[i], center);
    switch (u->kind) {
        case POWER: u->at_center = power(s, v[0], v[1]); break;
        case CALL: u->at_center = call(s, u->name, u->n, v); break;
        case PRODUCT: u->at_center = scale(s, product(s, u->n, v), u->c); break;
        default: u->at_center = sum(s, u->n, v); break;
    }
    return u->at_center;
}

/* The ordinary derivative formulas for sinc, K and E divide by their
   argument. At zero the convergent series give the removable values. */
static Expr *zero_series(Algebra *s, Expr *f, unsigned degree)
{
    Expr *terms[SYM_ORDER + 1];
    size_t count = 0;
    Coef c = whole(1);
    for (int64_t n = 0; n <= (int64_t)degree && !s->failed; n++) {
        Expr *value;
        if (named(f, "sinc")) {
            if (n % 2) continue;
            if (n) c = checked(s, c, rational(-1, n * (n + 1)), 1);
            value = number(s, c);
        } else {
            int64_t p = 2 * n - 1;
            if (n) c = checked(s, c, rational(p * p, 4 * n * n), 1);
            Coef factor = n && named(f, "ellipe") ? rational(-1, 2 * p) : rational(1, 2);
            value = scale(s, s->pi, checked(s, c, factor, 1));
        }
        terms[count++] = mul(s, value, ipow(s, f->a[0], n));
    }
    return sum(s, count, terms);
}

static Expr *taylor(Algebra *s, Expr *f, Expr *center, unsigned degree)
{
    s->center = center;
    s->degree = degree;
    if (use_zero_series(s, f)) return zero_series(s, f, degree);
    Expr *delta = sub(s, s->x, center), *terms[SYM_ORDER + 1];
    int64_t factorial = 1;
    size_t count = 0;
    for (unsigned k = 0; k <= degree && !s->failed; k++) {
        if (k) {
            f = differentiate(s, f, 1);
            factorial *= k;
        }
        if (f == s->zero) break;
        Expr *value = substitute(s, f, center);
        if (value != s->zero)
            terms[count++] = mul(s, scale(s, value, rational(1, factorial)), ipow(s, delta, k));
    }
    return sum(s, count, terms);
}

/* Dense univariate polynomials with symbolic coefficients. Conversion can
   return NULL without an error when an integrand needs a different rule. */
struct Poly {
    size_t degree;
    Expr *coef[];
};

static Poly *new_poly(Algebra *s, size_t degree)
{
    if (degree > SYM_DEGREE) return NULL;
    Poly *p = space(s, sizeof *p + (degree + 1) * sizeof *p->coef);
    if (!p) return NULL;
    p->degree = degree;
    for (size_t i = 0; i <= degree; i++) p->coef[i] = s->zero;
    return p;
}

static Poly *constant_poly(Algebra *s, Expr *c)
{
    Poly *p = new_poly(s, 0);
    if (p) p->coef[0] = c;
    return p;
}

static Poly *poly_op(Algebra *s, Poly *a, Poly *b, int multiply)
{
    if (s->failed || !a || !b) return NULL;
    size_t m = a->degree, n = b->degree;
    if (!m && a->coef[0] == s->zero) return multiply ? a : b;
    if (!n && b->coef[0] == s->zero) return multiply ? b : a;
    if (multiply && !m && a->coef[0] == s->one) return b;
    if (multiply && !n && b->coef[0] == s->one) return a;
    Poly *p = new_poly(s, multiply ? m + n : m > n ? m : n);
    if (!p) return NULL;
    if (multiply) {
        if (!work(s, (m + 1) * (n + 1))) return NULL;
        for (size_t i = 0; i <= m && !s->failed; i++) {
            if (a->coef[i] == s->zero) continue;
            for (size_t j = 0; j <= n && !s->failed; j++) {
                if (b->coef[j] == s->zero) continue;
                Expr *term = mul(s, a->coef[i], b->coef[j]);
                p->coef[i+j] = add(s, p->coef[i+j], term);
            }
        }
    } else {
        for (size_t i = 0; i <= p->degree; i++)
            p->coef[i] = i > m ? b->coef[i] : i > n ? a->coef[i] : add(s, a->coef[i], b->coef[i]);
    }
    while (p->degree && p->coef[p->degree] == s->zero) p->degree--;
    return s->failed ? NULL : p;
}

static Poly *polynomial(Algebra *s, Expr *u)
{
    if (s->failed) return NULL;
    if (u->poly) return u->poly;
    if (!u->deps) return u->poly = constant_poly(s, u);
    Poly *p = NULL;
    if (u == s->x) {
        p = new_poly(s, 1);
        if (p) p->coef[1] = s->one;
    } else if (u->kind == SUM || u->kind == PRODUCT) {
        int multiply = u->kind == PRODUCT;
        p = constant_poly(s, multiply ? number(s, u->c) : s->zero);
        for (size_t i = 0; i < u->n && p; i++)
            p = poly_op(s, p, polynomial(s, u->a[i]), multiply);
    } else if (u->kind == POWER && u->a[1]->kind == NUMBER) {
        Coef c = u->a[1]->c;
        if (c.d != 1 || c.n < 0 || c.n > SYM_DEGREE) return NULL;
        if (u->a[0] == s->x) {
            p = new_poly(s, (size_t)c.n);
            if (p) p->coef[p->degree] = s->one;
            return u->poly = p;
        }
        Poly *base = polynomial(s, u->a[0]);
        if (!base || base->degree * (size_t)c.n > SYM_DEGREE) return NULL;
        p = constant_poly(s, s->one);
        for (int64_t e = c.n; e && p; e >>= 1) {
            if (e & 1) p = poly_op(s, p, base, 1);
            if (e > 1) base = poly_op(s, base, base, 1);
        }
    }
    u->poly = p;
    return p;
}

static Expr *from_poly(Algebra *s, Poly *p, int integrate)
{
    Expr *terms[SYM_DEGREE + 1];
    size_t n = 0;
    for (size_t i = 0; i <= p->degree && !s->failed; i++) {
        Expr *c = p->coef[i];
        if (c == s->zero) continue;
        int64_t k = (int64_t)i + integrate;
        if (integrate) c = scale(s, c, rational(1, k));
        terms[n++] = mul(s, c, ipow(s, s->x, k));
    }
    return sum(s, n, terms);
}

/* Each primitive below is with respect to the indicated inner argument.
   The caller checks that all remaining factors equal its derivative up to
   a multiplier independent of the integration variable. */
static Expr *primitive_function(Algebra *s, Expr *u)
{
    Expr *x = u->a[0], *k = s->angle;
    const char *f = u->name;
    if (same(f, "sin")) return neg(s, quot(s, fn(s, "cos", x), k));
    if (same(f, "cos")) return quot(s, fn(s, "sin", x), k);
    if (same(f, "tan")) return neg(s, quot(s, fn(s, "ln", fn(s, "cos", x)), k));
    if (same(f, "cot")) return quot(s, fn(s, "ln", fn(s, "sin", x)), k);
    if (same(f, "sec")) return quot(s, fn(s, "ln", add(s, u, fn(s, "tan", x))), k);
    if (same(f, "csc")) return quot(s, fn(s, "ln", sub(s, u, fn(s, "cot", x))), k);
    if (same(f, "cis")) return quot(s, u, mul(s, symbol(s, "i"), k));
    if (same(f, "sinh")) return fn(s, "cosh", x);
    if (same(f, "cosh")) return fn(s, "sinh", x);
    if (same(f, "tanh")) return fn(s, "ln", fn(s, "cosh", x));
    if (same(f, "exp")) return u;
    if (same(f, "expm1")) return sub(s, u, x);
    if (same(f, "log1p")) return sub(s, mul(s, add(s, x, s->one), u), x);
    if (same(f, "logistic")) return fn(s, "softplus", x);
    if (same(f, "db") || same(f, "ftom")) return mul(s, x, sub(s, u, audio_log_scale(s, f)));
    if (same(f, "undb") || same(f, "mtof")) return mul(s, u, audio_log_scale(s, f));
    if (same(f, "lambertw")) {
        Expr *p = add(s, sub(s, ipow(s, u, 2), u), s->one);
        return mul(s, p, fn(s, "exp", u));
    }
    if (same(f, "root") && u->n == 2 && u->a[1]->kind == NUMBER && u->a[1]->c.d == 1) {
        Expr *index = u->a[1];
        if (is_num(index, -1)) return fn(s, "ln", x);
        return mul(s, quot(s, index, add(s, index, s->one)), mul(s, x, u));
    }
    if (same(f, "ln")) return mul(s, x, sub(s, u, s->one));
    if (same(f, "log10") || same(f, "log2")) {
        Expr *base = num(s, same(f, "log10") ? 10 : 2);
        return mul(s, x, sub(s, u, ipow(s, fn(s, "ln", base), -1)));
    }
    if (same(f, "sqrt")) return scale(s, mul(s, x, u), rational(2, 3));
    if (same(f, "cbrt")) return scale(s, mul(s, x, u), rational(3, 4));
    if (x->real && same(f, "abs")) return scale(s, mul(s, x, u), rational(1, 2));
    if (x->real && same(f, "sign")) return fn(s, "abs", x);
    if (same(f, "erf") || same(f, "erfc")) {
        Expr *g = quot(s, fn(s, "exp", neg(s, ipow(s, x, 2))), fn(s, "sqrt", s->pi));
        return add(s, mul(s, x, u), same(f, "erf") ? g : neg(s, g));
    }
    if (same(f, "asin") || same(f, "acos")) {
        Expr *g = quot(s, fn(s, "sqrt", sub(s, s->one, ipow(s, x, 2))), k);
        return add(s, mul(s, x, u), same(f, "asin") ? g : neg(s, g));
    }
    if (same(f, "atan") || same(f, "atanh")) {
        Expr *x2 = ipow(s, x, 2);
        Expr *a = same(f, "atan") ? add(s, s->one, x2) : sub(s, s->one, x2);
        Expr *g = scale(s, fn(s, "ln", a), rational(1, 2));
        return add(s, mul(s, x, u), same(f, "atan") ? neg(s, quot(s, g, k)) : g);
    }
    if (same(f, "asinh")) return sub(s, mul(s, x, u), fn(s, "sqrt", add(s, ipow(s, x, 2), s->one)));
    if (same(f, "acosh")) {
        Expr *g = mul(s, fn(s, "sqrt", sub(s, x, s->one)), fn(s, "sqrt", add(s, x, s->one)));
        return sub(s, mul(s, x, u), g);
    }
    return NULL;
}

static Expr *match(Algebra *s, Expr *rest, Expr *inner, Expr *primitive)
{
    if (!primitive || s->failed) return NULL;
    Expr *d = differentiate(s, inner, 1);
    if (d == s->zero) return NULL;
    Expr *ratio = quot(s, rest, d);
    return ratio->deps ? NULL : mul(s, ratio, primitive);
}

static Expr *quadratic_primitive(Algebra *s, Expr *rest, Expr *a, int root)
{
    if (a->kind != SUM || a->n != 2 || a->a[1]->kind != NUMBER) return NULL;
    Expr *constant = a->a[1];
    Expr *term = a->a[0], *p = unscaled(s, term);
    if (p->kind != POWER || !is_num(p->a[1], 2)) return NULL;
    /* A + B*u^2 = A*(1 +/- x^2), x = sqrt(|B/A|)*u. Pulling A
       through a principal square root requires a positive A. */
    if (!constant->c.d || !term->c.d || (root && negative(constant->c))) return NULL;
    Coef inverse, ratio;
    if (!coef_power(constant->c, -1, &inverse) || !combine(term->c, inverse, 1, &ratio))
        return NULL;
    Expr *k = fn(s, "sqrt", number(s, negative(ratio) ? flip(ratio) : ratio));
    Expr *x = mul(s, k, p->a[0]), *f;
    if (!negative(ratio))
        f = root ? fn(s, "asinh", x) : mul(s, s->angle, fn(s, "atan", x));
    else
        f = root ? mul(s, s->angle, fn(s, "asin", x)) : fn(s, "atanh", x);
    Expr *matched = match(s, rest, p->a[0], f);
    if (!matched) return NULL;
    Expr *divisor = root ? fn(s, "sqrt", constant) : constant;
    return quot(s, matched, mul(s, divisor, k));
}

static Expr *primitive_power(Algebra *s, Expr *rest, Expr *u)
{
    Expr *a = u->a[0], *b = u->a[1];
    if (!a->deps)
        return match(s, rest, b, quot(s, u, fn(s, "ln", a)));
    if (b->deps) return NULL;
    if (is_num(b, -1)) {
        int root = a->kind == CALL && named(a, "sqrt");
        Expr *arg = root ? a->a[0] : a;
        Expr *special = quadratic_primitive(s, rest, arg, root);
        if (special) return special;
        if (root) {
            special = match(s, rest, arg, scale(s, a, whole(2)));
            if (special) return special;
        }
        return match(s, rest, a, fn(s, "ln", a));
    }
    if (is_num(b, -2) && a->kind == CALL && a->n == 1) {
        Expr *x = a->a[0], *f = NULL;
        if (named(a, "cos")) f = quot(s, fn(s, "tan", x), s->angle);
        if (named(a, "sin")) f = neg(s, quot(s, fn(s, "cot", x), s->angle));
        if (named(a, "cosh")) f = fn(s, "tanh", x);
        Expr *special = match(s, rest, x, f);
        if (special) return special;
    }
    if (is_num(b, 2) && a->kind == CALL && a->n == 1) {
        Expr *x = a->a[0], *f = NULL;
        if (named(a, "sin") || named(a, "cos")) {
            Expr *wave = quot(s, fn(s, "sin", scale(s, x, whole(2))), s->angle);
            f = add(s, scale(s, x, rational(1, 2)),
                    scale(s, wave, rational(named(a, "sin") ? -1 : 1, 4)));
        } else if (named(a, "sec") || named(a, "tan")) {
            f = quot(s, fn(s, "tan", x), s->angle);
            if (named(a, "tan")) f = sub(s, f, x);
        } else if (named(a, "csc") || named(a, "cot")) {
            f = neg(s, quot(s, fn(s, "cot", x), s->angle));
            if (named(a, "cot")) f = sub(s, f, x);
        }
        Expr *special = match(s, rest, x, f);
        if (special) return special;
    }
    Expr *n = add(s, b, s->one);
    return match(s, rest, a, quot(s, power(s, a, n), n));
}

/* Repeated integration by parts terminates after degree + 1 terms for a
   polynomial times a circular, hyperbolic or exponential wave. */
static Expr *by_parts(Algebra *s, Expr *p, Expr *u)
{
    if (!p->deps || p->rank > SYM_ORDER) return NULL;
    int base_power = u->kind == POWER && !u->a[0]->deps;
    const char *f = base_power ? "exp" : u->name;
    if (!base_power && (u->kind != CALL || u->n != 1)) return NULL;
    int circular = same(f, "sin") || same(f, "cos");
    int audio = same(f, "undb") || same(f, "mtof");
    if (!circular && !audio && !same(f, "sinh") && !same(f, "cosh") &&
        !same(f, "exp") && !same(f, "cis"))
        return NULL;
    Expr *x = u->a[base_power ? 1 : 0];
    Expr *slope = differentiate(s, x, 1);
    if (slope->deps || slope == s->zero) return NULL;
    Poly *poly = polynomial(s, p);
    if (!poly || poly->degree > SYM_ORDER) return NULL;
    if (circular) slope = mul(s, slope, s->angle);
    if (same(f, "cis")) slope = mul(s, slope, mul(s, symbol(s, "i"), s->angle));
    if (audio) slope = quot(s, slope, audio_log_scale(s, f));
    if (base_power) slope = mul(s, slope, fn(s, "ln", u->a[0]));
    Expr *factor = s->one, *terms[SYM_ORDER + 1];
    size_t count = 0;
    for (size_t i = 0; i <= poly->degree && p != s->zero && !s->failed; i++) {
        factor = quot(s, factor, slope);
        if (same(f, "sin")) { f = "cos"; factor = neg(s, factor); }
        else if (same(f, "cos")) f = "sin";
        else if (same(f, "sinh")) f = "cosh";
        else if (same(f, "cosh")) f = "sinh";
        Expr *wave = base_power ? u : fn(s, f, x);
        terms[count++] = mul(s, factor, mul(s, p, wave));
        if (i != poly->degree) p = differentiate(s, p, 1);
        factor = neg(s, factor);
    }
    return sum(s, count, terms);
}

static Expr *integral(Algebra *s, Expr *u)
{
    if (!work(s, 1 + u->n)) return s->zero;
    if (!u->deps) return mul(s, u, s->x);
    if (u->kind == SUM) {
        Expr **parts = space(s, u->n * sizeof *parts);
        if (!parts) return s->zero;
        for (size_t i = 0; i < u->n && !s->failed; i++)
            parts[i] = integral(s, u->a[i]);
        return sum(s, u->n, parts);
    }
    size_t n = u->kind == PRODUCT ? u->n : 1;
    if (n <= 64) {
        Expr *others[64];
        for (size_t i = 0; i < n && !s->failed; i++) {
            Expr *f = u->kind == PRODUCT ? u->a[i] : u;
            if (!f->deps || (f->kind != CALL && f->kind != POWER && f->kind != SUM)) continue;
            size_t m = 0;
            for (size_t j = 0; j < n; j++)
                if (j != i) others[m++] = u->a[j];
            Expr *rest = scale(s, product(s, m, others), u->c);
            if (f->kind == SUM && !rest->deps) return mul(s, rest, integral(s, f));
            Expr *answer = NULL;
            if (f->kind == CALL && (f->n == 1 || named(f, "lambertw") || named(f, "root")))
                answer = match(s, rest, f->a[0], primitive_function(s, f));
            else if (f->kind == POWER)
                answer = primitive_power(s, rest, f);
            if (!answer) answer = by_parts(s, rest, f);
            if (answer) return answer;
        }
    }
    Poly *p = polynomial(s, u);
    if (p) return from_poly(s, p, 1);
    return problem(s, "No supported antiderivative found. Try a polynomial or a substitution.");
}

/* Count the printed tree, including repeated occurrences of shared nodes.
   Returned heights conservatively include grouping parentheses as well as
   operations, covering both depth limits in the expression parser. */
enum { PREC_SUM, PREC_PRODUCT, PREC_SIGN, PREC_POWER, PREC_ATOM };
typedef struct {
    Algebra *s;
    MdBuf text;
    size_t nodes;
    Expr *ascending;
} Writer;

static unsigned emit(Writer *w, Expr *u, int required, int absolute);

static unsigned printed(Writer *w, unsigned height)
{
    if (w->text.failed) problem(w->s, "Unable to format the symbolic expression.");
    if (++w->nodes > MD_MAX_NODES || height > MD_MAX_DEPTH || w->text.len > MD_LINE_MAX)
        problem(w->s, "Symbolic output exceeds the parser limits. Reduce the expression or order.");
    return height;
}

static unsigned join(Writer *w, unsigned a, unsigned b)
{
    return a ? printed(w, (a > b ? a : b) + 1) : b;
}

static unsigned emit_integer(Writer *w, int64_t n)
{
    md_printf(&w->text, "%lld", (long long)n);
    return printed(w, 1);
}

static int reciprocal(Expr *u)
{
    return u->kind == POWER && u->a[1]->kind == NUMBER &&
           u->a[1]->c.d == 1 && u->a[1]->c.n < 0;
}

static int precedence(Expr *u, int absolute)
{
    if (u->kind == SUM) return PREC_SUM;
    if (u->kind == PRODUCT || reciprocal(u) || u->c.d > 1) return PREC_PRODUCT;
    if (!absolute && negative(u->c)) return PREC_SIGN;
    return u->kind == POWER ? PREC_POWER : PREC_ATOM;
}

/* Group both sides of a fraction separately. A reciprocal contributes
   only to the denominator, where its exponent is printed as positive. */
static unsigned emit_factors(Writer *w, Expr *const *v, size_t n, size_t count,
                             int denominator, unsigned h)
{
    if (!count || w->s->failed) return h;
    if (count > SYM_GROUP) {
        size_t half = count / 2, cut = 0, found = 0;
        while (cut < n && found < half) {
            if (reciprocal(v[cut]) == denominator) ++found;
            ++cut;
        }
        if (h) md_putc(&w->text, '*');
        md_putc(&w->text, '(');
        unsigned a = emit_factors(w, v, cut, half, denominator, 0);
        md_puts(&w->text, ")*(");
        unsigned b = emit_factors(w, v + cut, n - cut, count - half, denominator, 0);
        md_putc(&w->text, ')');
        return join(w, join(w, h, a + 1), b + 1);
    }
    for (size_t i = 0; i < n && !w->s->failed; i++) {
        if (reciprocal(v[i]) != denominator) continue;
        if (h) md_putc(&w->text, '*');
        if (!denominator) {
            h = join(w, h, emit(w, v[i], PREC_POWER, 0));
            continue;
        }
        int64_t p = -v[i]->a[1]->c.n;
        unsigned base = emit(w, v[i]->a[0], p == 1 ? PREC_POWER : PREC_ATOM, 0);
        if (p != 1) {
            md_putc(&w->text, '^');
            base = join(w, base, emit_integer(w, p));
        }
        h = join(w, h, base);
    }
    return h;
}

static unsigned emit_product(Writer *w, Expr *u)
{
    Coef c = negative(u->c) ? flip(u->c) : u->c;
    size_t n = u->kind == PRODUCT ? u->n : u->kind == NUMBER ? 0 : 1;
    Expr *const *v = u->kind == PRODUCT ? u->a : &u;
    size_t divisors = 0;
    for (size_t i = 0; i < n; i++) divisors += (size_t)reciprocal(v[i]);
    unsigned top = 0;
    if (!c.d) {
        char buf[64];
        snprintf(buf, sizeof buf, "%.15g", c.f);
        if (strtod(buf, NULL) != c.f) snprintf(buf, sizeof buf, "%.17g", c.f);
        md_puts(&w->text, buf);
        top = printed(w, 1);
    } else if (c.n != 1 || divisors == n) top = emit_integer(w, c.n);
    top = emit_factors(w, v, n, n - divisors, 0, top);
    size_t bottom = divisors + (c.d > 1);
    if (!bottom) return top;
    md_putc(&w->text, '/');
    if (bottom > 1) md_putc(&w->text, '(');
    unsigned den = c.d > 1 ? emit_integer(w, c.d) : 0;
    den = emit_factors(w, v, n, divisors, 1, den);
    if (bottom > 1) { md_putc(&w->text, ')'); den++; }
    return join(w, top, den);
}

static unsigned emit_sum(Writer *w, Expr *u, size_t start, size_t end)
{
    if (w->s->failed) return 0;
    /* Balance wide polynomials so a high degree alone cannot exhaust the
       parser's left-associative nesting budget. */
    if (end - start > SYM_GROUP) {
        size_t mid = start + (end - start) / 2;
        md_putc(&w->text, '(');
        unsigned a = emit_sum(w, u, start, mid);
        md_puts(&w->text, ") + (");
        unsigned b = emit_sum(w, u, mid, end);
        md_putc(&w->text, ')');
        return join(w, a + 1, b + 1);
    }
    unsigned h = 0;
    int reverse = u == w->ascending ||
                  (u->n == 2 && negative(u->a[0]->c) && u->a[1] == w->s->one);
    for (size_t i = start; i < end && !w->s->failed; i++) {
        Expr *term = u->a[reverse ? u->n - 1 - i : i];
        if (i != start) md_puts(&w->text, negative(term->c) ? " - " : " + ");
        h = join(w, h, emit(w, term, PREC_PRODUCT, i != start));
    }
    return h;
}

static unsigned emit(Writer *w, Expr *u, int required, int absolute)
{
    if (w->s->failed) return 0;
    int wrap = precedence(u, absolute) < required;
    int sign = !absolute && negative(u->c);
    if (wrap) md_putc(&w->text, '(');
    if (sign) md_putc(&w->text, '-');
    unsigned h = 0;
    if (u->kind == SUM) {
        h = emit_sum(w, u, 0, u->n);
    } else if (u->kind == PRODUCT || u->kind == NUMBER || reciprocal(u)) {
        h = emit_product(w, u);
    } else if (u->kind == POWER) {
        h = emit(w, u->a[0], PREC_ATOM, 0);
        md_putc(&w->text, '^');
        h = join(w, h, emit(w, u->a[1], PREC_POWER, 0));
    } else if (u->kind == SYMBOL) {
        md_puts(&w->text, u->name);
        h = printed(w, 1);
    } else {
        int postfix = named(u, "!") || named(u, "!!");
        if (!postfix) md_puts(&w->text, u->name);
        md_putc(&w->text, '(');
        for (size_t i = 0; i < u->n && !w->s->failed; i++) {
            if (i) md_puts(&w->text, ", ");
            unsigned arg = emit(w, u->a[i], PREC_SUM, 0);
            if (arg > h) h = arg;
        }
        md_putc(&w->text, ')');
        if (postfix) md_puts(&w->text, u->name);
        h = printed(w, h + 1);
    }
    if (sign) h = printed(w, h + 1);
    if (wrap) { md_putc(&w->text, ')'); h++; }
    return h;
}

static int output(Algebra *s, Expr *const *cells, size_t rows, size_t cols, int matrix, MdBuf *out)
{
    if (s->failed) return 0;
    Writer w = {.s = s, .ascending = s->taylor ? cells[0] : NULL};
    if (matrix) md_putc(&w.text, '[');
    unsigned height = 0;
    for (size_t i = 0; i < rows * cols && !s->failed; i++) {
        if (i) md_puts(&w.text, i % cols ? ", " : "; ");
        unsigned h = emit(&w, cells[i], PREC_SUM, 0);
        if (h > height) height = h;
    }
    if (matrix) {
        md_putc(&w.text, ']');
        printed(&w, height + 1);
    }
    if (!s->failed && w.text.data) md_puts(out, w.text.data);
    md_buf_free(&w.text);
    if (out->failed) return md_fail(s->ctx, "Unable to store the symbolic result.");
    return !s->failed;
}

static int parse_order(MdCtx *ctx, const char *start, const char *text, unsigned *order)
{
    unsigned n = 0;
    for (const char *p = text; *p; p++) {
        if (*p < '0' || *p > '9' || (n = n * 10u + (unsigned)(*p - '0')) > SYM_ORDER)
            return md_error_at(ctx, ctx->source_offset + (size_t)(p - start),
                               "Use a whole order or degree from 0 through %d.", SYM_ORDER);
    }
    *order = n;
    return 1;
}

static Expr *parse_part(Algebra *s, const char *start, const char *text)
{
    if (s->failed) return s->zero;
    size_t offset = s->ctx->source_offset;
    s->ctx->source_offset += (size_t)(text - start);
    MdNode *root = md_parse(s->ctx, text);
    s->ctx->source_offset = offset;
    if (!root) { s->failed = 1; return s->zero; }
    return import_expr(s, root);
}

static int partials(Algebra *s, Expr *f, int hessian, MdBuf *out)
{
    Expr *gradient[SYM_VARS];
    for (size_t i = 0; i < s->nv; i++)
        gradient[i] = differentiate(s, f, 1u << i);
    if (!hessian) return output(s, gradient, 1, s->nv, 1, out);
    Expr *cells[SYM_HESS * SYM_HESS];
    for (size_t j = 0; j < s->nv; j++) {
        for (size_t i = 0; i <= j; i++) {
            Expr *d = differentiate(s, gradient[i], 1u << j);
            cells[i * s->nv + j] = d;
            cells[j * s->nv + i] = d;
        }
    }
    return output(s, cells, s->nv, s->nv, 1, out);
}

int md_symbolic(MdCtx *ctx, const char *command, const char *input, MdBuf *out)
{
    int hessian = same(command, "hessian"), vector = hessian || same(command, "grad");
    int diff = same(command, "diff"), series = same(command, "taylor");
    int expand = same(command, "expand"), integrate = same(command, "integrate");
    if (!vector && !diff && !series && !expand && !integrate && !same(command, "simplify"))
        return md_fail(ctx, "Unknown symbolic command '%s'.", command);
    if (!input) input = "";
    size_t length = strlen(input);
    if (length > MD_LINE_MAX)
        return md_fail(ctx, "Symbolic input exceeds %d bytes.", MD_LINE_MAX);
    char *copy = md_strndup(ctx, input, length), *parts[SYM_VARS + 1];
    size_t count = 0;
    size_t limit = vector ? (hessian ? SYM_HESS : SYM_VARS) + 1 :
                   series ? 4 : diff ? 3 : (expand || integrate) ? 2 : 1;
    if (!copy || !md_split(ctx, copy, ',', parts, limit, &count)) return 0;
    if (vector && count < 2)
        return md_fail(ctx, "Give the variables after the expression, separated by commas.");
    Algebra s = {.ctx = ctx, .nv = vector ? count - 1 : 1, .taylor = series};
    for (size_t i = 0; i < s.nv; i++) {
        const char *v = count == 1 ? "x" : parts[i + 1];
        size_t pos = ctx->source_offset + (count == 1 ? 0 : (size_t)(v - copy));
        if (!md_identifier(v) || md_reserved(v))
            return md_error_at(ctx, pos, "'%s' is not an available symbolic variable name.", v);
        for (size_t j = 0; j < i; j++)
            if (same(v, s.vars[j])) return md_error_at(ctx, pos, "Repeated variable '%s'.", v);
        s.vars[i] = v;
    }
    unsigned order = series ? 5 : 1;
    if ((series || diff) && count == limit && !parse_order(ctx, copy, parts[limit - 1], &order))
        return 0;
    s.table = space(&s, SYM_BUCKETS * sizeof *s.table);
    if (!s.table) return 0;
    s.zero = num(&s, 0);
    if (!s.zero) return 0;
    s.one = num(&s, 1);
    s.pi = symbol(&s, "pi");
    s.x = symbol(&s, s.vars[0]);
    switch (ctx->state.angle) {
        case MD_DEG: s.angle = scale(&s, s.pi, rational(1, 180)); break;
        case MD_GRAD: s.angle = scale(&s, s.pi, rational(1, 200)); break;
        case MD_TURN: s.angle = scale(&s, s.pi, whole(2)); break;
        default: s.angle = s.one; break;
    }
    Expr *f = parse_part(&s, copy, parts[0]);
    if (s.failed) return 0;
    if (vector) return partials(&s, f, hessian, out);
    if (diff) {
        for (unsigned i = 0; i < order && !s.failed; i++) f = differentiate(&s, f, 1);
    } else if (series) {
        Expr *center = count >= 3 ? parse_part(&s, copy, parts[2]) : s.zero;
        if (s.failed) return 0;
        if (count >= 3 && center->deps)
            return md_error_at(ctx, ctx->source_offset + (size_t)(parts[2] - copy),
                               "The Taylor center must be independent of the variable.");
        f = taylor(&s, f, center, order);
    } else if (expand) {
        Poly *p = polynomial(&s, f);
        if (!p)
            return md_fail(ctx, "Expected a polynomial in %s with degree at most %d.",
                           s.vars[0], SYM_DEGREE);
        f = from_poly(&s, p, 0);
    } else if (integrate) {
        f = integral(&s, f);
    }
    return output(&s, &f, 1, 1, 0, out);
}
