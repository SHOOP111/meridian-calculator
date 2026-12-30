#include "engine.h"

#include <float.h>
#include <math.h>
#include <string.h>

const MdFn md_linear_fns[] = {
    {"eye",      1, 2, "eye(m[,n])",      "Identity matrix, optionally rectangular"},
    {"zeros",    1, 2, "zeros(m[,n])",    "Zero matrix, square with a single argument"},
    {"ones",     1, 2, "ones(m[,n])",     "Matrix of ones, square with a single argument"},
    {"linspace", 3, 3, "linspace(a,b,n)", "Row of n evenly spaced real points from a to b, or just a for n = 1"},
    {"rows",     1, 1, "rows(A)",         "Number of rows"},
    {"cols",     1, 1, "cols(A)",         "Number of columns"},
    {"at",       2, 3, "at(A,i[,j])",     "One-based entry by linear row-major index or row and column"},
    {"row",      2, 2, "row(A,i)",        "Extract row i"},
    {"col",      2, 2, "col(A,j)",        "Extract column j"},
    {"block",    5, 5, "block(A,i,j,m,n)","Extract an m by n rectangle starting at row i and column j"},
    {"reshape",  3, 3, "reshape(A,m,n)",  "Reshape in row-major order, keeping the number of entries"},
    {"hcat",     2, 2, "hcat(A,B)",       "Join matrices side by side"},
    {"vcat",     2, 2, "vcat(A,B)",       "Stack matrices vertically"},
    {"diag",     1, 1, "diag(A)",         "Build a diagonal matrix from a vector or extract a diagonal"},
    {"trace",    1, 1, "trace(A)",        "Sum the diagonal of a square matrix"},
    {"transpose",1, 1, "transpose(A)",    "Swap rows and columns"},
    {"adjoint",  1, 1, "adjoint(A)",      "Conjugate transpose"},
    {"kron",     2, 2, "kron(A,B)",       "Kronecker product"},
    {"dot",      2, 2, "dot(x,y)",        "Inner product, conjugating the first vector"},
    {"outer",    2, 2, "outer(x,y)",      "Outer product, conjugating the second vector"},
    {"cross",    2, 2, "cross(x,y)",      "Bilinear cross product of three-component vectors"},
    {"norm",     1, 1, "norm(A)",         "Euclidean vector norm or Frobenius matrix norm"},
    {"unitvec",  1, 1, "unitvec(x)",      "Normalize a nonzero vector to length one"},
    {"project",  2, 2, "project(x,y)",    "Orthogonal projection of x onto the span of y"},
    {"det",      1, 1, "det(A)",          "Determinant by pivoted elimination"},
    {"inv",      1, 1, "inv(A)",          "Inverse of a nonsingular square matrix"},
    {"linsolve", 2, 2, "linsolve(A,B)",   "Solve A X = B with a square coefficient matrix"},
    {"rref",     1, 2, "rref(A[,rtol])",  "Reduced row echelon form with relative pivot tolerance"},
    {"chol",     1, 1, "chol(A)",         "Lower Cholesky factor of a Hermitian positive definite matrix"},
    {"qrq",      1, 1, "qrq(A)",          "Thin Householder QR, factor Q with orthonormal columns"},
    {"qrr",      1, 1, "qrr(A)",          "Thin Householder QR, upper trapezoidal factor R"},
    {"eigvals",  1, 1, "eigvals(A)",      "Real eigenvalues of a Hermitian matrix in ascending order"},
    {"eigvecs",  1, 1, "eigvecs(A)",      "Orthonormal eigenvectors in columns, ordered as eigvals"},
    {"svdvals",  1, 1, "svdvals(A)",      "Singular values in descending order"},
    {"svdu",     1, 1, "svdu(A)",         "Left singular vectors in columns, thin decomposition"},
    {"svdv",     1, 1, "svdv(A)",         "Right singular vectors in columns, thin decomposition"},
    {"rank",     1, 2, "rank(A[,rtol])",  "Numerical rank from singular values"},
    {"cond",     1, 1, "cond(A)",          "Spectral condition number for full-rank matrices"},
    {"pinv",     1, 2, "pinv(A[,rtol])",  "Moore-Penrose pseudoinverse by truncated SVD"},
    {"lstsq",    2, 3, "lstsq(A,B[,rtol])","Minimum-norm least-squares solution to A X = B"},
    {"fft",      1, 1, "fft(x)",          "Unnormalized discrete Fourier transform of a vector"},
    {"ifft",     1, 1, "ifft(x)",         "Inverse discrete Fourier transform, divided by length"},
    {0}
};

/* Inputs are immutable. Reshaped views can share their storage. New arrays
   belong to the evaluation arena and only private copies change in place. */
#define ENTRY(a, i, j) ((a)->data[(i) * (a)->cols + (j)])

static size_t cells(const MdValue *a) { return a->rows * a->cols; }
static size_t smaller(size_t a, size_t b) { return a < b ? a : b; }
static size_t larger(size_t a, size_t b) { return a > b ? a : b; }
static int named(const char *a, const char *b) { return strcmp(a, b) == 0; }
static int vector(const MdValue *a) {
    return a->data && (a->rows == 1 || a->cols == 1);
}

static int square(MdCtx *ctx, const MdValue *a) {
    return (a->data && a->rows == a->cols) ||
           md_fail(ctx, "expected a square matrix");
}

static int extent(MdCtx *ctx, const MdValue *arg, size_t limit, size_t *out) {
    long long n;
    if (!md_integer(ctx, arg, 1, (long long)limit, &n)) return 0;
    *out = (size_t)n;
    return 1;
}

static int identity(MdCtx *ctx, size_t rows, size_t cols, MdValue *out) {
    if (!md_array(ctx, rows, cols, out)) return 0;
    for (size_t i = 0; i < smaller(rows, cols); ++i)
        ENTRY(out, i, i) = 1;
    return 1;
}

static int transpose(MdCtx *ctx, const MdValue *a, int conjugate, MdValue *out) {
    if (!conjugate && vector(a)) {
        size_t rows = a->rows;
        *out = *a;
        out->rows = a->cols;
        out->cols = rows;
        return 1;
    }
    if (!md_array(ctx, a->cols, a->rows, out)) return 0;
    for (size_t i = 0; i < a->rows; ++i)
        for (size_t j = 0; j < a->cols; ++j) {
            MdNum z = ENTRY(a, i, j);
            ENTRY(out, j, i) = conjugate ? conj(z) : z;
        }
    return 1;
}

static int finite_number(MdNum z) {
    return isfinite(creal(z)) && isfinite(cimag(z));
}

/* A binary scale can be extracted even when the modulus would overflow. */
static double component_max(MdNum z) {
    return fmax(fabs(creal(z)), fabs(cimag(z)));
}

static MdNum shift(MdNum z, int e) {
    if (!e) return z;
    return scalbn(creal(z), e) + I * scalbn(cimag(z), e);
}

/* Leave room for growth without scaling ordinary entries into the subnormal
   range. A common scale is especially costly for mixed-magnitude columns. */
static int working_exponent(double peak, int headroom) {
    int e = peak ? ilogb(peak) : 0;
    int limit = DBL_MAX_EXP - headroom - 1;
    if (e > limit) return e - limit;
    if (e < DBL_MIN_EXP / 2) return e;
    return 0;
}

static MdNum phase_of(MdNum z) {
    double s = component_max(z);
    if (s == 0) return 1;
    z /= s;
    return z / cabs(z);
}

/* Compensate the real and imaginary parts independently. */
typedef struct { double re, im, er, ei; } Sum;

static void add_part(double *sum, double *err, double x) {
    double next = *sum + x;
    *err += fabs(*sum) >= fabs(x) ? (*sum - next) + x : (x - next) + *sum;
    *sum = next;
}

static void add(Sum *s, MdNum x) {
    add_part(&s->re, &s->er, creal(x));
    add_part(&s->im, &s->ei, cimag(x));
}

static MdNum total(Sum s) {
    return (s.re + s.er) + I * (s.im + s.ei);
}

/* Keep intermediate products, elimination and cancellation wider than the
   stored doubles when the platform provides an extended exponent range. */
typedef long double complex Wide;
typedef struct { long double re, im, er, ei; } WideSum;

static long double wide_peak(Wide z) {
    return fmaxl(fabsl(creall(z)), fabsl(cimagl(z)));
}

static Wide wide_shift(Wide z, int e) {
    if (!e) return z;
    return scalbnl(creall(z), e) + I * scalbnl(cimagl(z), e);
}

static void wide_add_part(long double *sum, long double *err, long double x) {
    long double next = *sum + x;
    *err += fabsl(*sum) >= fabsl(x) ? (*sum - next) + x : (x - next) + *sum;
    *sum = next;
}

static void wide_add(WideSum *s, Wide x) {
    wide_add_part(&s->re, &s->er, creall(x));
    wide_add_part(&s->im, &s->ei, cimagl(x));
}

static Wide wide_total(WideSum s) {
    return (s.re + s.er) + I * (s.im + s.ei);
}

static int narrow(MdCtx *ctx, Wide z, MdNum *out) {
    if (!isfinite(creall(z)) || !isfinite(cimagl(z)) || wide_peak(z) > DBL_MAX)
        return md_fail(ctx, "linear algebra result exceeds the finite numeric range");
    *out = (MdNum)z;
    return 1;
}

typedef struct { double scale, length; } ScaledNorm;

/* The norm is scale * length. Keep the factors separate while normalizing
   so that both subnormal vectors and vectors near DBL_MAX work. */
static ScaledNorm scaled_norm(const MdNum *x, size_t n, size_t step) {
    ScaledNorm result = {0, 0};
    for (size_t i = 0; i < n; ++i)
        result.scale = fmax(result.scale, component_max(x[i * step]));
    if (result.scale == 0) return result;
    double squares = 0, err = 0;
    for (size_t i = 0; i < n; ++i) {
        MdNum z = x[i * step] / result.scale;
        double re = creal(z), im = cimag(z);
        add_part(&squares, &err, re * re + im * im);
    }
    result.length = sqrt(squares + err);
    return result;
}

static MdNum normalized(MdNum z, ScaledNorm norm) {
    return (z / norm.scale) / norm.length;
}

static int constructors(MdCtx *ctx, const char *name, const MdValue *args,
                        size_t argc, MdValue *out) {
    size_t m, n;
    if (named(name, "linspace")) {
        double a, b;
        if (!md_real(ctx, args, &a) || !md_real(ctx, args + 1, &b) ||
            !extent(ctx, args + 2, MD_MAX_CELLS, &n) ||
            !md_array(ctx, 1, n, out)) return 0;
        out->data[0] = a;
        if (n > 1) out->data[n - 1] = b;
        for (size_t i = 1; i + 1 < n; ++i) {
            /* Interpolate from the nearer endpoint. This avoids subtracting
               nearly equal large values at the end of a descending range. */
            size_t other = n - 1 - i;
            double start = i <= other ? a : b, end = i <= other ? b : a;
            double t = (double)smaller(i, other) / (double)(n - 1);
            out->data[i] = (start < 0) == (end < 0) ? fma(t, end - start, start)
                                                     : (1 - t) * start + t * end;
        }
        return 1;
    }
    if (!extent(ctx, args, MD_MAX_CELLS, &m)) return 0;
    n = m;
    if (argc == 2 && !extent(ctx, args + 1, MD_MAX_CELLS, &n)) return 0;
    if (named(name, "eye")) return identity(ctx, m, n, out);
    if (!md_array(ctx, m, n, out)) return 0;
    if (named(name, "ones"))
        for (size_t i = 0; i < cells(out); ++i) out->data[i] = 1;
    return 1;
}

static int extract(MdCtx *ctx, const char *name, const MdValue *a,
                   size_t argc, MdValue *out) {
    size_t i = 1, j = 1, m = 1, n = 1;
    if (named(name, "at") && argc == 2) {
        if (!extent(ctx, a + 1, cells(a), &i)) return 0;
        *out = md_scalar(a->data[i - 1]);
        return 1;
    }
    if (named(name, "row")) {
        if (!extent(ctx, a + 1, a->rows, &i)) return 0;
        n = a->cols;
    } else if (named(name, "col")) {
        if (!extent(ctx, a + 1, a->cols, &j)) return 0;
        m = a->rows;
    } else {
        if (!extent(ctx, a + 1, a->rows, &i) ||
            !extent(ctx, a + 2, a->cols, &j)) return 0;
        if (named(name, "at")) {
            *out = md_scalar(ENTRY(a, i - 1, j - 1));
            return 1;
        }
        if (!extent(ctx, a + 3, a->rows - i + 1, &m) ||
            !extent(ctx, a + 4, a->cols - j + 1, &n)) return 0;
    }
    if (!md_array(ctx, m, n, out)) return 0;
    for (size_t r = 0; r < m; ++r)
        memcpy(&ENTRY(out, r, 0), &ENTRY(a, i - 1 + r, j - 1), n * sizeof(MdNum));
    return 1;
}

static int reshape(MdCtx *ctx, const MdValue *a, MdValue *out) {
    size_t m, n;
    if (!extent(ctx, a + 1, cells(a), &m) ||
        !extent(ctx, a + 2, cells(a), &n)) return 0;
    if (cells(a) / m != n || cells(a) % m)
        return md_fail(ctx, "reshape must preserve the number of entries");
    /* Values are immutable. Reshaping changes only their row-major view. */
    *out = *a;
    out->rows = m;
    out->cols = n;
    return 1;
}

static int join(MdCtx *ctx, const MdValue *a, const MdValue *b,
                int horizontal, MdValue *out) {
    if (horizontal) {
        if (a->rows != b->rows)
            return md_fail(ctx, "hcat needs equal row counts");
        if (!md_array(ctx, a->rows, a->cols + b->cols, out)) return 0;
        for (size_t i = 0; i < a->rows; ++i) {
            memcpy(&ENTRY(out, i, 0), &ENTRY(a, i, 0), a->cols * sizeof(MdNum));
            memcpy(&ENTRY(out, i, a->cols), &ENTRY(b, i, 0), b->cols * sizeof(MdNum));
        }
    } else {
        if (a->cols != b->cols)
            return md_fail(ctx, "vcat needs equal column counts");
        if (!md_array(ctx, a->rows + b->rows, a->cols, out)) return 0;
        memcpy(out->data, a->data, cells(a) * sizeof(MdNum));
        memcpy(out->data + cells(a), b->data, cells(b) * sizeof(MdNum));
    }
    return 1;
}

static int diagonal(MdCtx *ctx, const MdValue *a, MdValue *out) {
    if (vector(a)) {
        size_t n = cells(a);
        if (!md_array(ctx, n, n, out)) return 0;
        for (size_t i = 0; i < n; ++i) ENTRY(out, i, i) = a->data[i];
    } else {
        size_t n = smaller(a->rows, a->cols);
        if (!md_array(ctx, n, 1, out)) return 0;
        for (size_t i = 0; i < n; ++i) out->data[i] = ENTRY(a, i, i);
    }
    return 1;
}

static int kronecker(MdCtx *ctx, const MdValue *a, const MdValue *b, MdValue *out) {
    if (cells(a) > MD_MAX_CELLS / cells(b))
        return md_fail(ctx, "Kronecker product exceeds the matrix size limit");
    if (!md_array(ctx, a->rows * b->rows, a->cols * b->cols, out)) return 0;
    for (size_t i = 0; i < a->rows; ++i)
        for (size_t j = 0; j < a->cols; ++j)
            for (size_t u = 0; u < b->rows; ++u)
                for (size_t v = 0; v < b->cols; ++v)
                    ENTRY(out, i * b->rows + u, j * b->cols + v) =
                        ENTRY(a, i, j) * ENTRY(b, u, v);
    return 1;
}

static double matrix_peak(const MdValue *a) {
    double m = 0;
    for (size_t i = 0; i < cells(a); ++i)
        m = fmax(m, component_max(a->data[i]));
    return m;
}

static int projection(MdCtx *ctx, const MdValue *x, const MdValue *y, MdValue *out) {
    size_t n = cells(x);
    double peak = matrix_peak(y);
    if (!peak) return md_fail(ctx, "cannot project onto the zero vector");
    if (!md_work(ctx, 2 * n) || !md_array(ctx, x->rows, x->cols, out)) return 0;
    /* Use y * (y* x) / (y* y). A power-of-two scale cancels out of y.
       Avoid normalizing x by its maximum, which can erase a small component
       when a very large component is perpendicular to the direction. */
    int ey = ilogb(peak);
    int ex = LDBL_MAX_EXP > DBL_MAX_EXP + 32 ? 0 : working_exponent(matrix_peak(x), 32);
    long double squares = 0, err = 0;
    WideSum sum = {0};
    for (size_t i = 0; i < n; ++i) {
        Wide z = wide_shift(y->data[i], -ey);
        long double re = creall(z), im = cimagl(z);
        wide_add_part(&squares, &err, re * re + im * im);
        wide_add(&sum, conjl(z) * wide_shift(x->data[i], -ex));
    }
    Wide coeff = wide_total(sum) / (squares + err);
    for (size_t i = 0; i < n; ++i) {
        Wide z = wide_shift(y->data[i], -ey) * coeff;
        if (!narrow(ctx, wide_shift(z, ex), out->data + i)) return 0;
    }
    return 1;
}

static int vector_op(MdCtx *ctx, const char *name, const MdValue *x,
                     const MdValue *y, MdValue *out) {
    if (!vector(x) || (y && !vector(y))) return md_fail(ctx, "%s expects vectors", name);
    size_t n = cells(x);
    if (named(name, "unitvec")) {
        ScaledNorm nx = scaled_norm(x->data, n, 1);
        if (!nx.scale) return md_fail(ctx, "the zero vector has no direction");
        if (!md_array(ctx, x->rows, x->cols, out)) return 0;
        for (size_t i = 0; i < n; ++i) out->data[i] = normalized(x->data[i], nx);
        return 1;
    }
    if (named(name, "outer")) {
        if (!md_array(ctx, n, cells(y), out)) return 0;
        for (size_t i = 0; i < n; ++i)
            for (size_t j = 0; j < cells(y); ++j)
                ENTRY(out, i, j) = x->data[i] * conj(y->data[j]);
        return 1;
    }
    if (cells(y) != n) return md_fail(ctx, "%s needs vectors of equal length", name);
    if (named(name, "dot")) {
        WideSum sum = {0};
        for (size_t i = 0; i < n; ++i)
            wide_add(&sum, (Wide)conj(x->data[i]) * y->data[i]);
        *out = md_scalar(0);
        return narrow(ctx, wide_total(sum), &out->z);
    }
    if (named(name, "cross")) {
        if (n != 3) return md_fail(ctx, "cross needs three-component vectors");
        if (!md_array(ctx, x->rows, x->cols, out)) return 0;
        for (size_t i = 0; i < 3; ++i) {
            size_t j = (i + 1) % 3, k = (i + 2) % 3;
            Wide z = (Wide)x->data[j] * y->data[k] - (Wide)x->data[k] * y->data[j];
            if (!narrow(ctx, z, out->data + i)) return 0;
        }
        return 1;
    }
    return projection(ctx, x, y, out);
}

static int wide_product_entry(MdCtx *ctx, const MdValue *a, const MdValue *b,
                              size_t i, size_t j, MdNum *out) {
    WideSum sum = {0};
    for (size_t k = 0; k < a->cols; ++k) {
        MdNum x = ENTRY(a, i, k);
        if (x != 0) wide_add(&sum, (Wide)x * ENTRY(b, k, j));
    }
    return narrow(ctx, wide_total(sum), out);
}

/* Sum a block of adjacent output entries together, reading contiguous parts
   of B. In particular, diagonal and sparse powers can skip zero multipliers. */
static int product(MdCtx *ctx, const MdValue *a, const MdValue *b, MdValue *out) {
    enum { width = 32 };
    if (b->cols == 1) {
        if (!md_work(ctx, cells(a))) return 0;
        for (size_t i = 0; i < a->rows; ++i)
            if (!wide_product_entry(ctx, a, b, i, 0, out->data + i)) return 0;
        return 1;
    }
    if (a->cols == 1) {
        if (!md_work(ctx, cells(out))) return 0;
        for (size_t i = 0; i < a->rows; ++i)
            for (size_t j = 0; j < b->cols; ++j)
                if (!narrow(ctx, (Wide)a->data[i] * b->data[j], &ENTRY(out, i, j))) return 0;
        return 1;
    }
    size_t blocks = (b->cols + width - 1) / width;
    if (!md_work(ctx, cells(a) + cells(out))) return 0;
    size_t nonzero = 0;
    for (size_t i = 0; i < cells(a); ++i)
        if (a->data[i] != 0) ++nonzero;
    if (!nonzero) {
        memset(out->data, 0, cells(out) * sizeof(MdNum));
        return 1;
    }
    if (!md_work(ctx, cells(a) * blocks + nonzero * b->cols)) return 0;
    for (size_t i = 0; i < a->rows; ++i) {
        for (size_t j = 0; j < b->cols; j += width) {
            size_t count = smaller(width, b->cols - j);
            Sum sums[width] = {0};
            for (size_t k = 0; k < a->cols; ++k) {
                MdNum x = ENTRY(a, i, k);
                if (x == 0) continue;
                const MdNum *row = &ENTRY(b, k, j);
                for (size_t u = 0; u < count; ++u) add(&sums[u], x * row[u]);
            }
            for (size_t u = 0; u < count; ++u) {
                MdNum *z = &ENTRY(out, i, j + u);
                *z = total(sums[u]);
                /* A partial sum may have overflowed before cancellation. */
                if (!finite_number(*z) &&
                    (!md_work(ctx, a->cols) || !wide_product_entry(ctx, a, b, i, j + u, z)))
                    return 0;
            }
        }
    }
    return 1;
}

typedef struct {
    Wide *data;
    size_t rows, cols;
} WorkMatrix;

/* Inputs already satisfy the cell limit. Copying a transpose directly lets
   a right solve use the same elimination without conjugating either side. */
static int work_copy(MdCtx *ctx, const MdValue *a, int transposed, WorkMatrix *w) {
    if (!md_work(ctx, cells(a))) return 0;
    w->data = md_alloc(ctx, cells(a) * sizeof(*w->data));
    if (!w->data) return 0;
    w->rows = transposed ? a->cols : a->rows;
    w->cols = transposed ? a->rows : a->cols;
    for (size_t i = 0; i < w->rows; ++i)
        for (size_t j = 0; j < w->cols; ++j)
            ENTRY(w, i, j) = transposed ? ENTRY(a, j, i) : ENTRY(a, i, j);
    return 1;
}

static int save_work(MdCtx *ctx, const WorkMatrix *w, int transposed, MdValue *out) {
    for (size_t i = 0; i < out->rows; ++i)
        for (size_t j = 0; j < out->cols; ++j) {
            Wide z = transposed ? ENTRY(w, j, i) : ENTRY(w, i, j);
            if (!narrow(ctx, z, &ENTRY(out, i, j))) return 0;
        }
    return 1;
}

static void swap_rows(WorkMatrix *a, size_t i, size_t j) {
    if (i == j) return;
    for (size_t k = 0; k < a->cols; ++k) {
        Wide z = ENTRY(a, i, k);
        ENTRY(a, i, k) = ENTRY(a, j, k);
        ENTRY(a, j, k) = z;
    }
}

static void swap_cols(MdValue *a, size_t i, size_t j) {
    if (i == j) return;
    for (size_t k = 0; k < a->rows; ++k) {
        MdNum z = ENTRY(a, k, i);
        ENTRY(a, k, i) = ENTRY(a, k, j);
        ENTRY(a, k, j) = z;
    }
}

/* A single row of m numbers may stand in for one m-by-1 right-hand side. */
static int rhs_view(MdCtx *ctx, size_t m, const MdValue *b, MdValue *view) {
    if (!b->data) return md_fail(ctx, "expected a vector or matrix right-hand side");
    *view = *b;
    if (b->rows == m) return 1;
    if (b->rows != 1 || b->cols != m)
        return md_fail(ctx, "right-hand side must have %zu rows", m);
    view->rows = m;
    view->cols = 1;
    return 1;
}

/* Gaussian elimination with partial pivoting. For solves, equilibrate the
   equations by powers of two and apply every row operation to the RHS.
   For a determinant keep all nonzero pivots and track a binary exponent. */
static int eliminate(MdCtx *ctx, const MdValue *a, const MdValue *b,
                     int right, MdValue *out) {
    if (!square(ctx, a)) return 0;
    size_t n = a->rows;
    size_t nrhs = b ? (right ? b->rows : b->cols) : 0;
    if (!md_work(ctx, n * n * n / 3 + n * n * (nrhs + 1))) return 0;
    if (b && b != out && !md_array(ctx, b->rows, b->cols, out)) return 0;
    MdMark scratch = md_mark(ctx);
    WorkMatrix t, rhs = {0};
    if (!work_copy(ctx, a, right, &t)) return 0;
    if (b) {
        if (!work_copy(ctx, b, right, &rhs)) return 0;
        for (size_t i = 0; i < n; ++i) {
            long double largest = 0;
            for (size_t j = 0; j < n; ++j)
                largest = fmaxl(largest, wide_peak(ENTRY(&t, i, j)));
            if (!largest) return md_fail(ctx, "singular matrix with a zero row");
            int e = -ilogbl(largest);
            for (size_t j = 0; j < n; ++j)
                ENTRY(&t, i, j) = wide_shift(ENTRY(&t, i, j), e);
            for (size_t j = 0; j < nrhs; ++j)
                ENTRY(&rhs, i, j) = wide_shift(ENTRY(&rhs, i, j), e);
        }
    }

    Wide mantissa = 1;
    int exponent = 0;
    for (size_t k = 0; k < n; ++k) {
        size_t pivot = k;
        long double best = 0;
        for (size_t i = k; i < n; ++i) {
            Wide z = ENTRY(&t, i, k);
            if (!isfinite(creall(z)) || !isfinite(cimagl(z)))
                return md_fail(ctx, "overflow during elimination");
            long double m = wide_peak(z);
            if (m > best) {
                best = m;
                pivot = i;
            }
        }
        if (b && best <= (double)n * DBL_EPSILON)
            return md_fail(ctx, "singular or numerically singular matrix, try lstsq or pinv");
        if (best == 0) {
            *out = md_scalar(0);
            md_rewind(ctx, scratch);
            return 1;
        }
        if (pivot != k) {
            swap_rows(&t, k, pivot);
            if (b) swap_rows(&rhs, k, pivot);
            mantissa = -mantissa;
        }
        Wide diag = ENTRY(&t, k, k);
        if (!b) {
            int e = ilogbl(best);
            mantissa *= wide_shift(diag, -e);
            int adjust = ilogbl(wide_peak(mantissa));
            mantissa = wide_shift(mantissa, -adjust);
            exponent += e + adjust;
        }
        for (size_t i = k + 1; i < n; ++i) {
            Wide entry = ENTRY(&t, i, k);
            if (entry == 0) continue;
            Wide f = entry / diag;
            if (!b && wide_peak(f) < LDBL_MIN / LDBL_EPSILON) {
                /* A tiny multiplier can underflow even when the trailing
                   product is representable. Carry its exponent separately. */
                int u = ilogbl(wide_peak(entry)), v = ilogbl(best);
                Wide ratio = wide_shift(entry, -u) / wide_shift(diag, -v);
                for (size_t j = k + 1; j < n; ++j) {
                    Wide z = ENTRY(&t, k, j);
                    if (z == 0) continue;
                    if (!isfinite(creall(z)) || !isfinite(cimagl(z)))
                        return md_fail(ctx, "overflow during elimination");
                    int w = ilogbl(wide_peak(z));
                    ENTRY(&t, i, j) -= wide_shift(ratio * wide_shift(z, -w), u - v + w);
                }
                continue;
            }
            for (size_t j = k + 1; j < n; ++j)
                ENTRY(&t, i, j) -= f * ENTRY(&t, k, j);
            for (size_t j = 0; j < nrhs; ++j)
                ENTRY(&rhs, i, j) -= f * ENTRY(&rhs, k, j);
        }
    }
    if (!b) {
        *out = md_scalar(0);
        md_rewind(ctx, scratch);
        return narrow(ctx, wide_shift(mantissa, exponent), &out->z);
    }
    for (size_t i = n; i-- > 0;)
        for (size_t j = 0; j < nrhs; ++j) {
            WideSum s = {0};
            wide_add(&s, ENTRY(&rhs, i, j));
            for (size_t k = i + 1; k < n; ++k)
                wide_add(&s, -ENTRY(&t, i, k) * ENTRY(&rhs, k, j));
            ENTRY(&rhs, i, j) = wide_total(s) / ENTRY(&t, i, i);
        }
    int ok = save_work(ctx, &rhs, right, out);
    md_rewind(ctx, scratch);
    return ok;
}

static int inverse(MdCtx *ctx, const MdValue *a, MdNum factor, MdValue *out) {
    if (!square(ctx, a) || !md_array(ctx, a->rows, a->cols, out)) return 0;
    for (size_t i = 0; i < a->rows; ++i) ENTRY(out, i, i) = factor;
    return eliminate(ctx, a, out, 0, out);
}

static int right_solve(MdCtx *ctx, const MdValue *a, const MdValue *b, MdValue *out) {
    if (!a->data) return inverse(ctx, b, a->z, out);
    if (!square(ctx, b)) return 0;
    if (a->cols != b->cols) return md_fail(ctx, "A/B requires equal column counts");
    return eliminate(ctx, b, a, 1, out);
}

static int matrix_power(MdCtx *ctx, const MdValue *a, const MdValue *b, MdValue *out) {
    long long e;
    if (!a->data || b->data)
        return md_fail(ctx, "matrix power requires a matrix and an integer, use .^ entrywise");
    if (!square(ctx, a) || !md_integer(ctx, b, -2147483647LL, 2147483647LL, &e))
        return 0;
    size_t n = a->rows;
    if (e == 0) return identity(ctx, n, n, out);
    if (e == 1) {
        *out = *a;
        return 1;
    }
    if (e == -1) return inverse(ctx, a, 1, out);
    if (!md_array(ctx, n, n, out)) return 0;
    MdMark scratch = md_mark(ctx);
    MdValue reciprocal, tmp;
    const MdValue *base = a;
    if (e < 0) {
        if (!inverse(ctx, a, 1, &reciprocal)) return 0;
        base = &reciprocal;
        e = -e;
    }
    if (e > 2 && !md_array(ctx, n, n, &tmp)) return 0;
    /* Read bits from the most significant down. The base stays immutable
       and every product alternates between the output and one scratch array. */
    long long bit = 1;
    while (bit <= e / 2) bit *= 2;
    const MdValue *acc = base;
    MdValue *dst = out;
    for (bit /= 2; bit; bit /= 2) {
        if (!product(ctx, acc, acc, dst)) return 0;
        acc = dst;
        dst = dst == out ? &tmp : out;
        if (e & bit) {
            if (!product(ctx, acc, base, dst)) return 0;
            acc = dst;
            dst = dst == out ? &tmp : out;
        }
    }
    if (acc != out) memcpy(out->data, acc->data, cells(out) * sizeof(MdNum));
    md_rewind(ctx, scratch);
    return 1;
}

int md_linear_binary(MdCtx *ctx, const char *op, const MdValue *a,
                     const MdValue *b, MdValue *out) {
    if (!md_unit_plain(&a->unit) || !md_unit_plain(&b->unit))
        return md_fail(ctx, "matrix operations require dimensionless values");
    if (named(op, "^")) return matrix_power(ctx, a, b, out);
    if (named(op, "/") && b->data) return right_solve(ctx, a, b, out);
    if (named(op, "*") && a->data && b->data) {
        if (a->cols != b->rows)
            return md_fail(ctx, "matrix product needs matching inner dimensions, use .* entrywise");
        return md_array(ctx, a->rows, b->cols, out) && product(ctx, a, b, out);
    }

    char kind;
    if (named(op, "+") || named(op, "-") || named(op, "*") || named(op, "/"))
        kind = op[0];
    else if (named(op, ".*") || named(op, "./") || named(op, ".^"))
        kind = op[1];
    else return md_fail(ctx, "unsupported matrix operator '%s'", op);
    if (a->data && b->data && (a->rows != b->rows || a->cols != b->cols))
        return md_fail(ctx, "entrywise operations require equal matrix shapes");
    const MdValue *shape = a->data ? a : b;
    if (!md_work(ctx, cells(shape) * (kind == '^' ? 8u : 1u)) ||
        !md_array(ctx, shape->rows, shape->cols, out)) return 0;
    for (size_t i = 0; i < cells(shape); ++i) {
        MdNum x = a->data ? a->data[i] : a->z;
        MdNum y = b->data ? b->data[i] : b->z;
        switch (kind) {
        case '+': out->data[i] = x + y; break;
        case '-': out->data[i] = x - y; break;
        case '*': out->data[i] = x * y; break;
        case '/':
            if (y == 0) return md_fail(ctx, "division by zero in matrix operation");
            if (!cimag(y)) out->data[i] = x / creal(y);
            else if (!narrow(ctx, (Wide)x / y, out->data + i)) return 0;
            break;
        case '^':
            if (!md_power(ctx, x, y, out->data + i)) return 0;
            break;
        }
    }
    return 1;
}

static int tolerance(MdCtx *ctx, const MdValue *a, const MdValue *arg, double *out) {
    *out = (double)larger(a->rows, a->cols) * DBL_EPSILON;
    if (arg && !md_real(ctx, arg, out)) return 0;
    return *out >= 0 || md_fail(ctx, "relative tolerance must be nonnegative");
}

static int reduced_form(MdCtx *ctx, const MdValue *a, double rtol, MdValue *out) {
    size_t m = a->rows, n = a->cols;
    if (!md_array(ctx, m, n, out)) return 0;
    if (rtol >= 1) return 1;
    double largest = matrix_peak(a);
    if (!largest) return 1;
    MdMark scratch = md_mark(ctx);
    WorkMatrix w;
    if (!md_work(ctx, cells(a) * smaller(m, n)) || !work_copy(ctx, a, 0, &w))
        return 0;
    int e = working_exponent(largest, 32);
    long double peak = 0;
    for (size_t i = 0; i < cells(a); ++i) {
        w.data[i] = wide_shift(w.data[i], -e);
        peak = fmaxl(peak, cabsl(w.data[i]));
    }
    size_t lead = 0;
    for (size_t j = 0; j < n && lead < m; ++j) {
        size_t pivot = lead;
        long double best = 0;
        for (size_t i = lead; i < m; ++i) {
            long double v = cabsl(ENTRY(&w, i, j));
            if (!isfinite(v)) return md_fail(ctx, "overflow during row reduction");
            if (v > best) {
                best = v;
                pivot = i;
            }
        }
        if (best == 0 || (rtol > 0 && best / peak <= rtol)) {
            for (size_t i = lead; i < m; ++i) ENTRY(&w, i, j) = 0;
            continue;
        }
        swap_rows(&w, lead, pivot);
        Wide d = ENTRY(&w, lead, j);
        ENTRY(&w, lead, j) = 1;
        for (size_t k = j + 1; k < n; ++k) ENTRY(&w, lead, k) /= d;
        for (size_t i = 0; i < m; ++i) {
            if (i == lead) continue;
            Wide f = ENTRY(&w, i, j);
            if (f == 0) continue;
            ENTRY(&w, i, j) = 0;
            for (size_t k = j + 1; k < n; ++k)
                ENTRY(&w, i, k) -= f * ENTRY(&w, lead, k);
        }
        ++lead;
    }
    int ok = save_work(ctx, &w, 0, out);
    md_rewind(ctx, scratch);
    return ok;
}

/* Allow roundoff in Hermitian input and work on the Hermitian part. */
static int hermitian_copy(MdCtx *ctx, const MdValue *a, MdValue *out) {
    if (!square(ctx, a) || !md_array(ctx, a->rows, a->cols, out)) return 0;
    double scale = matrix_peak(a);
    if (!scale) return 1;
    double tol = 8 * DBL_EPSILON * (double)a->rows;
    for (size_t i = 0; i < a->rows; ++i)
        for (size_t j = 0; j <= i; ++j) {
            MdNum x = ENTRY(a, i, j), y = conj(ENTRY(a, j, i));
            if (cabs(x / scale - y / scale) > tol)
                return md_fail(ctx, "expected a Hermitian matrix (real symmetric or complex)");
            MdNum z = x;
            if (x != y) {
                double peak = fmax(component_max(x), component_max(y));
                z = peak > DBL_MAX / 2 ? x / 2 + y / 2 : (x + y) / 2;
            }
            ENTRY(out, i, j) = z;
            ENTRY(out, j, i) = conj(z);
        }
    return 1;
}

static int cholesky(MdCtx *ctx, const MdValue *a, MdValue *out) {
    size_t n = a->rows;
    if (!hermitian_copy(ctx, a, out) || !md_work(ctx, n * n * n / 6)) return 0;
    MdMark scratch = md_mark(ctx);
    long double *scale = md_alloc(ctx, n * sizeof(*scale));
    WorkMatrix l;
    if (!scale || !work_copy(ctx, out, 0, &l)) return 0;
    /* Factor the congruent matrix with unit diagonal, then rescale L by row. */
    for (size_t i = 0; i < n; ++i) {
        double d = creal(ENTRY(out, i, i));
        if (!(d > 0)) return md_fail(ctx, "chol requires a positive definite matrix");
        scale[i] = sqrtl(d);
    }
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j <= i; ++j) {
            WideSum s = {0};
            if (i == j) wide_add(&s, 1);
            else {
                /* For positive definite input the first quotient is bounded
                   by the larger root. Dividing by it first risks underflow. */
                Wide z = ENTRY(&l, i, j) / fminl(scale[i], scale[j]);
                wide_add(&s, z / fmaxl(scale[i], scale[j]));
            }
            for (size_t k = 0; k < j; ++k)
                wide_add(&s, -ENTRY(&l, i, k) * conjl(ENTRY(&l, j, k)));
            if (i == j) {
                long double pivot = creall(wide_total(s));
                if (!(pivot > (double)n * DBL_EPSILON))
                    return md_fail(ctx, "matrix is not numerically positive definite");
                ENTRY(&l, i, i) = sqrtl(pivot);
            } else ENTRY(&l, i, j) = wide_total(s) / creall(ENTRY(&l, j, j));
        }
        for (size_t j = 0; j <= i; ++j)
            if (!narrow(ctx, ENTRY(&l, i, j) * scale[i], &ENTRY(out, i, j))) return 0;
        for (size_t j = i + 1; j < n; ++j) ENTRY(out, i, j) = 0;
    }
    md_rewind(ctx, scratch);
    return 1;
}

/* Compact Householder storage. Column k holds the tail of v, whose first
   active element is 1. Apply H = I - tau v v* to selected target columns. */
static void reflect(const MdValue *packed, size_t k, double tau,
                    MdValue *target, size_t first) {
    if (!tau) return;
    for (size_t j = first; j < target->cols; ++j) {
        Sum s = {0};
        add(&s, ENTRY(target, k, j));
        for (size_t i = k + 1; i < target->rows; ++i)
            add(&s, conj(ENTRY(packed, i, k)) * ENTRY(target, i, j));
        MdNum f = tau * total(s);
        ENTRY(target, k, j) -= f;
        for (size_t i = k + 1; i < target->rows; ++i)
            ENTRY(target, i, j) -= ENTRY(packed, i, k) * f;
    }
}

static int qr(MdCtx *ctx, const MdValue *a, int want_q, MdValue *out) {
    size_t m = a->rows, r = smaller(m, a->cols);
    /* Later columns affect R only. A wide Q needs just the first r columns. */
    size_t n = want_q ? r : a->cols;
    if (!md_work(ctx, m * n * r + (want_q ? m * r * r : 0))) return 0;
    if (want_q ? !identity(ctx, m, r, out) : !md_array(ctx, r, n, out)) return 0;
    MdMark scratch = md_mark(ctx);
    MdValue packed;
    if (!md_array(ctx, m, n, &packed)) return 0;
    double *tau = md_alloc(ctx, r * sizeof(*tau));
    int *exponents = md_alloc(ctx, n * sizeof(*exponents));
    if (!tau || !exponents) return 0;
    /* Column scaling leaves the reflectors unchanged. Undo it only in R. */
    for (size_t j = 0; j < n; ++j) {
        double largest = 0;
        for (size_t i = 0; i < m; ++i)
            largest = fmax(largest, component_max(ENTRY(a, i, j)));
        exponents[j] = working_exponent(largest, 16);
        for (size_t i = 0; i < m; ++i)
            ENTRY(&packed, i, j) = shift(ENTRY(a, i, j), -exponents[j]);
    }
    for (size_t k = 0; k < r; ++k) {
        ScaledNorm v = scaled_norm(&ENTRY(&packed, k, k), m - k, n);
        if (!v.scale) {
            tau[k] = 0;
            continue;
        }
        MdNum x0 = ENTRY(&packed, k, k) / v.scale;
        MdNum beta = -phase_of(x0) * v.length;
        tau[k] = 1 + cabs(x0) / v.length;
        for (size_t i = k + 1; i < m; ++i)
            ENTRY(&packed, i, k) = (ENTRY(&packed, i, k) / v.scale) / (x0 - beta);
        ENTRY(&packed, k, k) = beta * v.scale;
        reflect(&packed, k, tau[k], &packed, k + 1);
    }
    if (want_q) {
        for (size_t k = r; k-- > 0;) reflect(&packed, k, tau[k], out, k);
    } else {
        for (size_t i = 0; i < r; ++i)
            for (size_t j = i; j < n; ++j)
                ENTRY(out, i, j) = shift(ENTRY(&packed, i, j), exponents[j]);
    }
    md_rewind(ctx, scratch);
    return 1;
}

/* Jacobi rotations for a Hermitian two-by-two block [a b; conj(b) d].
   J = [c s; -conj(s) c] diagonalizes the block by J* H J. The smaller
   root of the tangent equation avoids cancellation and keeps |t| <= 1. */
typedef struct { double c, t; MdNum s; } Rotation;

static Rotation jacobi(double half_difference, double off, MdNum direction) {
    double t = off / (fabs(half_difference) + hypot(half_difference, off));
    if (half_difference < 0) t = -t;
    double c = 1 / sqrt(1 + t * t);
    return (Rotation){c, t, (c * t) * direction};
}

static void rotate_pair(MdNum *x, MdNum *y, Rotation rot) {
    MdNum xp = rot.c * *x - conj(rot.s) * *y;
    *y = rot.s * *x + rot.c * *y;
    *x = xp;
}

static void rotate_columns(MdValue *a, size_t p, size_t q, Rotation rot) {
    for (size_t i = 0; i < a->rows; ++i)
        rotate_pair(&ENTRY(a, i, p), &ENTRY(a, i, q), rot);
}

static void order_spectrum(double *values, size_t n, int ascending,
                           MdValue *a, MdValue *b) {
    for (size_t i = 0; i < n; ++i) {
        size_t best = i;
        for (size_t j = i + 1; j < n; ++j)
            if (ascending ? values[j] < values[best] : values[j] > values[best])
                best = j;
        if (best != i) {
            double t = values[best];
            values[best] = values[i];
            values[i] = t;
            if (a) swap_cols(a, i, best);
            if (b) swap_cols(b, i, best);
        }
    }
}

static void spectrum(const double *v, size_t n, int exponent, MdValue *out) {
    for (size_t i = 0; i < n; ++i) out->data[i] = scalbn(v[i], exponent);
}

static int eigen(MdCtx *ctx, const MdValue *a, int vectors, MdValue *out) {
    size_t n = a->rows;
    if (!square(ctx, a)) return 0;
    if (vectors ? !identity(ctx, n, n, out) : !md_array(ctx, n, 1, out)) return 0;
    MdMark scratch = md_mark(ctx);
    MdValue h;
    if (!hermitian_copy(ctx, a, &h)) return 0;
    int e = working_exponent(matrix_peak(&h), 16);
    if (e)
        for (size_t k = 0; k < cells(&h); ++k) h.data[k] = shift(h.data[k], -e);
    int done = 0;
    for (int sweep = 0; sweep < 64 && !done; ++sweep) {
        done = 1;
        if (!md_work(ctx, n * n)) return 0;
        for (size_t p = 0; p < n; ++p)
            for (size_t q = p + 1; q < n; ++q) {
                double d1 = creal(ENTRY(&h, p, p)), d2 = creal(ENTRY(&h, q, q));
                MdNum z = ENTRY(&h, p, q);
                double off = cabs(z);
                /* A coupling tiny relative to the larger diagonal can still
                   determine the other eigenvalue, particularly at d2 = 0. */
                if (off <= 4 * DBL_EPSILON * sqrt(fabs(d1)) * sqrt(fabs(d2))) continue;
                if (!md_work(ctx, n * (vectors ? 2u : 1u))) return 0;
                done = 0;
                Rotation rot = jacobi((d2 - d1) / 2, off, phase_of(z));
                ENTRY(&h, p, p) = d1 - rot.t * off;
                ENTRY(&h, q, q) = d2 + rot.t * off;
                ENTRY(&h, p, q) = ENTRY(&h, q, p) = 0;
                for (size_t i = 0; i < n; ++i) {
                    if (i == p || i == q) continue;
                    rotate_pair(&ENTRY(&h, i, p), &ENTRY(&h, i, q), rot);
                    ENTRY(&h, p, i) = conj(ENTRY(&h, i, p));
                    ENTRY(&h, q, i) = conj(ENTRY(&h, i, q));
                }
                if (vectors) rotate_columns(out, p, q, rot);
            }
    }
    if (!done) return md_fail(ctx, "Hermitian eigenvalue iteration did not converge");
    double *values = md_alloc(ctx, n * sizeof(*values));
    if (!values) return 0;
    for (size_t i = 0; i < n; ++i) values[i] = creal(ENTRY(&h, i, i));
    order_spectrum(values, n, 1, vectors ? out : NULL, NULL);
    if (!vectors) spectrum(values, n, e, out);
    md_rewind(ctx, scratch);
    return 1;
}

/* Complete zero singular directions with a deterministic orthonormal basis.
   The least occupied coordinate has the largest remaining projection.
   Reorthogonalize once to recover precision after subtracting projections. */
static int complete_columns(MdCtx *ctx, MdValue *u, size_t first) {
    size_t m = u->rows, r = u->cols;
    if (first == r) return 1;
    if (!first) {
        memset(u->data, 0, cells(u) * sizeof(MdNum));
        for (size_t i = 0; i < r; ++i) ENTRY(u, i, i) = 1;
        return 1;
    }
    if (!md_work(ctx, cells(u) * (2 * (r - first) + 1))) return 0;
    double *weights = md_alloc(ctx, m * sizeof(*weights));
    if (!weights) return 0;
    for (size_t j = 0; j < r; ++j) {
        if (j >= first) {
            size_t anchor = 0;
            for (size_t i = 0; i < m; ++i) {
                ENTRY(u, i, j) = 0;
                if (weights[i] < weights[anchor]) anchor = i;
            }
            ENTRY(u, anchor, j) = 1;
            for (int pass = 0; pass < 2; ++pass)
                for (size_t k = 0; k < j; ++k) {
                    Sum s = {0};
                    for (size_t i = 0; i < m; ++i)
                        add(&s, conj(ENTRY(u, i, k)) * ENTRY(u, i, j));
                    MdNum f = total(s);
                    for (size_t i = 0; i < m; ++i)
                        ENTRY(u, i, j) -= ENTRY(u, i, k) * f;
                }
            ScaledNorm norm = scaled_norm(&ENTRY(u, 0, j), m, r);
            if (!norm.scale) return md_fail(ctx, "singular vector completion failed");
            for (size_t i = 0; i < m; ++i)
                ENTRY(u, i, j) = normalized(ENTRY(u, i, j), norm);
        }
        for (size_t i = 0; i < m; ++i) {
            MdNum z = ENTRY(u, i, j);
            weights[i] += creal(z) * creal(z) + cimag(z) * cimag(z);
        }
    }
    return 1;
}

static double col_length(const MdValue *a, size_t j) {
    ScaledNorm norm = scaled_norm(&ENTRY(a, 0, j), a->rows, a->cols);
    return norm.scale * norm.length;
}

/* One-sided Jacobi SVD. Orthogonalize columns directly, using only a scaled
   pairwise inner product. Recompute the lengths after each rotation so a
   small singular value is never obtained by subtracting squared norms. */
static int orthogonalize(MdCtx *ctx, MdValue *b, MdValue *v, double *s) {
    size_t m = b->rows, n = b->cols;
    for (size_t j = 0; j < n; ++j) s[j] = col_length(b, j);
    for (int sweep = 0; sweep < 64; ++sweep) {
        int changed = 0;
        if (!md_work(ctx, n * (n - 1) / 2)) return 0;
        for (size_t p = 0; p < n; ++p)
            for (size_t q = p + 1; q < n; ++q) {
                if (!s[p] || !s[q]) continue;
                if (!md_work(ctx, m)) return 0;
                Sum sxy = {0};
                for (size_t i = 0; i < m; ++i) {
                    MdNum x = ENTRY(b, i, p) / s[p], y = ENTRY(b, i, q) / s[q];
                    add(&sxy, conj(x) * y);
                }
                MdNum corr = total(sxy);
                double mag = cabs(corr);
                if (mag <= 8 * DBL_EPSILON) continue;
                double scale = fmax(s[p], s[q]);
                double x = s[p] / scale, y = s[q] / scale;
                double off = x * y * mag;
                /* A subnormal column may have too few bits left to rotate.
                   A tiny angle alone does not imply a zero singular value. */
                if (fmin(s[p], s[q]) < DBL_MIN) {
                    s[s[p] < s[q] ? p : q] = 0;
                    continue;
                }
                if (!md_work(ctx, 3 * m + (v ? n : 0))) return 0;
                changed = 1;
                Rotation rot = jacobi((y - x) * (y + x) / 2, off, corr / mag);
                if (off < DBL_MIN) {
                    /* For extreme norm ratios the sine may round to zero.
                       The smaller column still needs its projection removed.
                       The change to the larger column is below roundoff. */
                    size_t small = s[p] < s[q] ? p : q;
                    size_t big = small == p ? q : p;
                    MdNum coeff = small == p ? conj(corr) : corr;
                    for (size_t i = 0; i < m; ++i) {
                        MdNum u = ENTRY(b, i, big) / s[big];
                        MdNum w = ENTRY(b, i, small) / s[small];
                        ENTRY(b, i, small) = (w - u * coeff) * s[small];
                    }
                } else rotate_columns(b, p, q, rot);
                if (v) rotate_columns(v, p, q, rot);
                s[p] = col_length(b, p);
                s[q] = col_length(b, q);
            }
        if (!changed) return 1;
    }
    return md_fail(ctx, "singular value iteration did not converge");
}

typedef struct {
    MdValue u, v;
    double *s;
    int exponent;
    size_t count;
} Svd;

static int decompose(MdCtx *ctx, const MdValue *a, int left, int right,
                     int complete, Svd *svd) {
    /* For wide matrices decompose A* and exchange the two vector families. */
    int wide = a->rows < a->cols;
    MdValue *b = wide ? &svd->v : &svd->u;
    MdValue *v = wide ? &svd->u : &svd->v;
    size_t m = larger(a->rows, a->cols), n = smaller(a->rows, a->cols);
    if (!b->data && !md_array(ctx, m, n, b)) return 0;
    svd->count = n;
    svd->exponent = working_exponent(matrix_peak(a), 16);
    for (size_t i = 0; i < m; ++i)
        for (size_t j = 0; j < n; ++j) {
            MdNum z = wide ? conj(ENTRY(a, j, i)) : ENTRY(a, i, j);
            ENTRY(b, i, j) = shift(z, -svd->exponent);
        }
    if (wide ? left : right) {
        if (!v->data && !md_array(ctx, n, n, v)) return 0;
        for (size_t i = 0; i < n; ++i) ENTRY(v, i, i) = 1;
    } else v = NULL;
    svd->s = md_alloc(ctx, n * sizeof(*svd->s));
    if (!svd->s || !orthogonalize(ctx, b, v, svd->s)) return 0;
    int normalize = wide ? right : left;
    order_spectrum(svd->s, n, 0, normalize ? b : NULL, v);
    if (normalize) {
        size_t j = 0;
        for (; j < n && svd->s[j] > 0; ++j) {
            ScaledNorm norm = scaled_norm(&ENTRY(b, 0, j), b->rows, n);
            for (size_t i = 0; i < b->rows; ++i)
                ENTRY(b, i, j) = normalized(ENTRY(b, i, j), norm);
        }
        if (complete && !complete_columns(ctx, b, j)) return 0;
    }
    return 1;
}

/* Divide z by s * 2^exponent without forming a potentially huge reciprocal. */
static Wide divide_scaled(Wide z, double s, int exponent) {
    int e = ilogb(s);
    return wide_shift(z / scalbn(s, -e), -exponent - e);
}

static int pseudoinverse(MdCtx *ctx, const Svd *d, size_t rank, MdValue *out) {
    size_t n = d->v.rows, m = d->u.rows;
    if (!rank) return 1;
    if (!md_work(ctx, n * (m + 1) * rank)) return 0;
    Wide *row = md_alloc(ctx, rank * sizeof(*row));
    if (!row) return 0;
    for (size_t i = 0; i < n; ++i) {
        /* Each row of V S^+ is shared by all output columns. */
        for (size_t k = 0; k < rank; ++k)
            row[k] = divide_scaled(ENTRY(&d->v, i, k), d->s[k], d->exponent);
        for (size_t j = 0; j < m; ++j) {
            WideSum sum = {0};
            for (size_t k = 0; k < rank; ++k)
                wide_add(&sum, row[k] * conj(ENTRY(&d->u, j, k)));
            if (!narrow(ctx, wide_total(sum), &ENTRY(out, i, j))) return 0;
        }
    }
    return 1;
}

/* Apply V S^+ U* directly, one independently scaled right-hand side at a time. */
static int least_squares(MdCtx *ctx, const Svd *d, size_t rank,
                         const MdValue *b, MdValue *out) {
    if (!rank) return 1;
    if (!md_work(ctx, rank * (cells(b) + cells(out)))) return 0;
    Wide *coeff = md_alloc(ctx, rank * sizeof(*coeff));
    if (!coeff) return 0;
    for (size_t j = 0; j < b->cols; ++j) {
        double peak = 0;
        for (size_t i = 0; i < b->rows; ++i)
            peak = fmax(peak, component_max(ENTRY(b, i, j)));
        if (peak == 0) continue;
        int e = LDBL_MAX_EXP > DBL_MAX_EXP + 32 ? 0 : working_exponent(peak, 32);
        for (size_t k = 0; k < rank; ++k) {
            WideSum s = {0};
            for (size_t i = 0; i < b->rows; ++i)
                wide_add(&s, conj(ENTRY(&d->u, i, k)) * wide_shift(ENTRY(b, i, j), -e));
            coeff[k] = divide_scaled(wide_total(s), d->s[k], d->exponent - e);
        }
        for (size_t i = 0; i < out->rows; ++i) {
            WideSum s = {0};
            for (size_t k = 0; k < rank; ++k)
                wide_add(&s, ENTRY(&d->v, i, k) * coeff[k]);
            if (!narrow(ctx, wide_total(s), &ENTRY(out, i, j))) return 0;
        }
    }
    return 1;
}

static int singular(MdCtx *ctx, const char *name, const MdValue *a,
                    size_t argc, MdValue *out) {
    int want_u = named(name, "svdu"), want_v = named(name, "svdv");
    int least = named(name, "lstsq"), solve = least || named(name, "pinv");
    size_t required = least ? 2 : 1;
    double rtol;
    if (!tolerance(ctx, a, argc > required ? a + required : NULL, &rtol)) return 0;
    int values = named(name, "svdvals");
    size_t r = smaller(a->rows, a->cols);
    MdValue b = {0};
    if (least && !rhs_view(ctx, a->rows, a + 1, &b)) return 0;
    /* Reserve just the requested result before the scratch mark. A requested
       vector family doubles as its own work array during decomposition. */
    Svd d = {0};
    if (want_u && !md_array(ctx, a->rows, r, &d.u)) return 0;
    if (want_v && !md_array(ctx, a->cols, r, &d.v)) return 0;
    if (values && !md_array(ctx, r, 1, out)) return 0;
    if (solve && !md_array(ctx, a->cols, least ? b.cols : a->rows, out)) return 0;
    if (rtol >= 1) {
        if (!solve) *out = md_scalar(0);
        return 1;
    }
    MdMark scratch = md_mark(ctx);
    if (!decompose(ctx, a, want_u || solve, want_v || solve, want_u || want_v, &d))
        return 0;
    int ok = 1;
    if (want_u || want_v) *out = want_u ? d.u : d.v;
    else if (values) spectrum(d.s, d.count, d.exponent, out);
    else {
        size_t rank = 0;
        while (rank < d.count && d.s[rank] > 0 &&
               (rtol == 0 || (long double)d.s[rank] / d.s[0] > rtol)) ++rank;
        if (named(name, "rank")) *out = md_scalar((double)rank);
        else if (named(name, "cond")) {
            if (rank != d.count)
                ok = md_fail(ctx, "matrix is rank deficient at the default tolerance");
            else *out = md_scalar(d.s[0] / d.s[rank - 1]);
        } else if (least) ok = least_squares(ctx, &d, rank, &b, out);
        else ok = pseudoinverse(ctx, &d, rank, out);
    }
    md_rewind(ctx, scratch);
    return ok;
}

/* Reduce around the nearest quarter turn before converting to radians.
   This keeps small real or imaginary components accurate near each axis. */
static MdNum root_of_unity(size_t k, size_t n, int inverse) {
    size_t q = (4 * k + n / 2) / n;
    double d = ((double)(4 * k) - (double)(q * n)) / (double)n;
    double angle = (MD_PI / 2) * d;
    double c = cos(angle), s = sin(angle);
    if (fabs(d) == 0.5) {
        c = sqrt(0.5);
        s = copysign(c, d);
    }
    MdNum z;
    switch (q % 4) {
    case 0: z = c + I * s; break;
    case 1: z = -s + I * c; break;
    case 2: z = -c - I * s; break;
    default: z = s - I * c; break;
    }
    return inverse ? z : conj(z);
}

static void radix_two(MdNum *z, size_t n, const MdNum *roots, int inverse) {
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n / 2;
        while (j & bit) {
            j ^= bit;
            bit /= 2;
        }
        j ^= bit;
        if (i < j) {
            MdNum t = z[i];
            z[i] = z[j];
            z[j] = t;
        }
    }
    for (size_t len = 2; len <= n; len *= 2) {
        size_t half = len / 2, stride = n / len;
        for (size_t block = 0; block < n; block += len) {
            /* The first butterfly in every block has twiddle factor one. */
            MdNum first = z[block], second = z[block + half];
            z[block] = first + second;
            z[block + half] = first - second;
            for (size_t k = 1; k < half; ++k) {
                MdNum w = roots[k * stride];
                MdNum x = z[block + k];
                MdNum y = (inverse ? conj(w) : w) * z[block + k + half];
                z[block + k] = x + y;
                z[block + k + half] = x - y;
            }
        }
    }
    if (inverse)
        for (size_t i = 0; i < n; ++i) z[i] /= (double)n;
}

/* These two bins need only addition and subtraction. Direct compensation
   avoids convolution error at DC and, for even lengths, Nyquist. */
static int edge_bins(MdCtx *ctx, const MdValue *a, int inverse, int real_bins,
                     int e, MdValue *out) {
    size_t n = cells(a);
    WideSum dc = {0}, nyquist = {0};
    if (LDBL_MAX_EXP > DBL_MAX_EXP + 32) e = 0;
    for (size_t k = 0; k < n; ++k) {
        Wide z = wide_shift(a->data[k], -e);
        wide_add(&dc, z);
        if (n % 2 == 0) wide_add(&nyquist, k % 2 ? -z : z);
    }
    long double divisor = inverse ? (long double)n : 1;
    Wide first = wide_total(dc) / divisor;
    if (real_bins) first = creall(first);
    if (!narrow(ctx, wide_shift(first, e), out->data)) return 0;
    if (n % 2 == 0) {
        Wide mid = wide_total(nyquist) / divisor;
        if (real_bins) mid = creall(mid);
        if (!narrow(ctx, wide_shift(mid, e), out->data + n / 2)) return 0;
    }
    return 1;
}

static int fourier(MdCtx *ctx, const MdValue *a, int inverse, MdValue *out) {
    if (!vector(a)) return md_fail(ctx, "Fourier transform requires a vector");
    size_t n = cells(a);
    if (n == 1) {
        *out = *a;
        return 1;
    }
    if (!md_array(ctx, a->rows, a->cols, out)) return 0;
    int real = 1, symmetric = 1, constant = 1, impulse = 1;
    double peak = 0;
    for (size_t k = 0; k < n; ++k) {
        MdNum z = a->data[k];
        if (cimag(z)) real = 0;
        if (k <= n / 2 && z != conj(a->data[k ? n - k : 0])) symmetric = 0;
        if (z != a->data[0]) constant = 0;
        if (k && z != 0) impulse = 0;
        peak = fmax(peak, component_max(z));
    }
    if (constant) {
        out->data[0] = inverse ? a->data[0] : (double)n * a->data[0];
        return 1;
    }
    if (impulse) {
        MdNum z = inverse ? a->data[0] / (double)n : a->data[0];
        for (size_t k = 0; k < n; ++k) out->data[k] = z;
        return 1;
    }
    if (n == 2) return edge_bins(ctx, a, inverse, real, working_exponent(peak, 2), out);
    int power_two = (n & (n - 1)) == 0;
    size_t m = 1, stages = 0;
    while (m < (power_two ? n : 2 * n - 1)) {
        m *= 2;
        ++stages;
    }
    if (!md_work(ctx, m * stages * (power_two ? 1u : 3u) + 3 * n)) return 0;
    MdMark scratch = md_mark(ctx);
    MdNum *roots = md_alloc(ctx, m / 2 * sizeof(*roots));
    if (!roots) return 0;
    roots[0] = 1;
    if (m >= 4) roots[m / 4] = -I;
    for (size_t k = 1; k < m / 4; ++k) {
        roots[k] = root_of_unity(k, m, 0);
        roots[m / 2 - k] = -conj(roots[k]);
    }
    /* A radix-2 transform grows by at most n. The convolution also needs
       room for the product of two transforms and an unscaled inverse. */
    int e = working_exponent(peak, power_two ? 20 : 56);
    if (power_two) {
        for (size_t i = 0; i < n; ++i) out->data[i] = shift(a->data[i], -e);
        radix_two(out->data, n, roots, inverse);
    } else {
        /* Bluestein's identity converts an arbitrary length DFT to a single
           convolution with a two-sided chirp. The arena zero-pads both. */
        MdNum *x = md_alloc(ctx, m * sizeof(*x));
        MdNum *h = md_alloc(ctx, m * sizeof(*h));
        if (!x || !h) return 0;
        for (size_t k = 0; k < n; ++k) {
            MdNum chirp;
            if (k <= n / 2) {
                size_t phase = (size_t)((uint64_t)k * k % (2 * n));
                chirp = root_of_unity(phase, 2 * n, inverse);
            } else {
                /* (n-k)^2 and k^2 differ by a multiple of n. */
                chirp = out->data[n - k];
                if (n % 2) chirp = -chirp;
            }
            out->data[k] = chirp;
            x[k] = shift(a->data[k], -e) * chirp;
            h[k] = conj(chirp);
            if (k) h[m - k] = h[k];
        }
        radix_two(x, m, roots, 0);
        radix_two(h, m, roots, 0);
        for (size_t i = 0; i < m; ++i) x[i] *= h[i];
        radix_two(x, m, roots, 1);
        for (size_t i = 0; i < n; ++i) {
            out->data[i] *= x[i];
            if (inverse) out->data[i] /= (double)n;
        }
    }
    md_rewind(ctx, scratch);
    /* Enforce only identities implied by exact input symmetry. Keep every
       imaginary component for general complex data, however small. */
    for (size_t k = 1; k <= (n - 1) / 2; ++k) {
        MdNum x = out->data[k], y = out->data[n - k];
        if (real) {
            x = (x + conj(y)) / 2;
            y = conj(x);
        }
        if (symmetric) {
            x = creal(x);
            y = creal(y);
        }
        out->data[k] = shift(x, e);
        out->data[n - k] = shift(y, e);
    }
    return edge_bins(ctx, a, inverse, real || symmetric, e, out);
}

int md_linear_call(MdCtx *ctx, const char *name, const MdValue *args,
                   size_t argc, MdValue *out) {
    if (named(name, "eye") || named(name, "zeros") || named(name, "ones") ||
        named(name, "linspace")) return constructors(ctx, name, args, argc, out);

    const MdValue *a = args;
    if (!a->data) return md_fail(ctx, "%s expects a matrix or vector", name);
    for (size_t i = 0; i < argc; ++i)
        if (args[i].data && !md_unit_plain(&args[i].unit))
            return md_fail(ctx, "matrix operations require dimensionless entries");
    if (named(name, "rows") || named(name, "cols")) {
        *out = md_scalar((double)(named(name, "rows") ? a->rows : a->cols));
        return 1;
    }
    if (named(name, "at") || named(name, "row") || named(name, "col") ||
        named(name, "block")) return extract(ctx, name, args, argc, out);
    if (named(name, "reshape")) return reshape(ctx, args, out);
    if (named(name, "hcat") || named(name, "vcat") || named(name, "kron")) {
        if (!args[1].data) return md_fail(ctx, "%s requires two matrices", name);
        if (named(name, "kron")) return kronecker(ctx, a, args + 1, out);
        return join(ctx, a, args + 1, named(name, "hcat"), out);
    }
    if (named(name, "diag")) return diagonal(ctx, a, out);
    if (named(name, "transpose") || named(name, "adjoint"))
        return transpose(ctx, a, named(name, "adjoint"), out);
    if (named(name, "trace")) {
        if (!square(ctx, a) || !md_work(ctx, a->rows)) return 0;
        WideSum sum = {0};
        for (size_t i = 0; i < a->rows; ++i) wide_add(&sum, ENTRY(a, i, i));
        *out = md_scalar(0);
        return narrow(ctx, wide_total(sum), &out->z);
    }
    if (!md_work(ctx, cells(a))) return 0;
    if (named(name, "norm")) {
        ScaledNorm n = scaled_norm(a->data, cells(a), 1);
        *out = md_scalar(n.scale * n.length);
        return 1;
    }
    if (named(name, "unitvec") || named(name, "project") || named(name, "cross") ||
        named(name, "dot") || named(name, "outer"))
        return vector_op(ctx, name, a, argc == 2 ? args + 1 : NULL, out);
    if (named(name, "det")) return eliminate(ctx, a, NULL, 0, out);
    if (named(name, "inv")) return inverse(ctx, a, 1, out);
    if (named(name, "linsolve")) {
        MdValue b;
        return square(ctx, a) && rhs_view(ctx, a->rows, args + 1, &b) &&
               eliminate(ctx, a, &b, 0, out);
    }
    if (named(name, "rref")) {
        double rtol;
        return tolerance(ctx, a, argc == 2 ? args + 1 : NULL, &rtol) &&
               reduced_form(ctx, a, rtol, out);
    }
    if (named(name, "chol")) return cholesky(ctx, a, out);
    if (named(name, "qrq") || named(name, "qrr"))
        return qr(ctx, a, named(name, "qrq"), out);
    if (named(name, "eigvals") || named(name, "eigvecs"))
        return eigen(ctx, a, named(name, "eigvecs"), out);
    if (named(name, "svdvals") || named(name, "svdu") || named(name, "svdv") ||
        named(name, "rank") || named(name, "cond") || named(name, "lstsq") ||
        named(name, "pinv")) return singular(ctx, name, args, argc, out);
    if (named(name, "fft") || named(name, "ifft"))
        return fourier(ctx, a, named(name, "ifft"), out);
    return md_fail(ctx, "unknown matrix function '%s'", name);
}
