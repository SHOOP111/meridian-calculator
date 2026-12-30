# Matrices, vectors and Fourier transforms

Enclose the whole matrix in brackets. Use a comma between entries and
a semicolon between rows. All rows must have the same width.
Entries can be real or complex scalar expressions. Matrix operations use
dimensionless values.

```text
A = [4,1;1,3]
b = [9;7]
x = linsolve(A,b)
at(x,1)
```

Here `b` and `x` are column vectors. A row vector looks like `[9,7]`.
Even `[9]` is a matrix, with one row and one column. Use `at` to get a
scalar out of a matrix. Brackets after a value are reserved for units.

## Build and rearrange

All sizes and indices are positive integers. Indices start at **1**.
Linear indexing and reshaping both read across each row before moving down.

| Expression | Result |
| --- | --- |
| `eye(n)`, `eye(m,n)` | Square or rectangular matrix with ones on the main diagonal and zeros elsewhere |
| `zeros(n)`, `ones(n)` | Square matrix filled with zeros or ones |
| `zeros(m,n)`, `ones(m,n)` | Matrix with m rows and n columns |
| `linspace(a,b,n)` | Row of n evenly spaced real points from a to b, including both endpoints for n ≥ 2. With n = 1 the row contains a |
| `rows(A)`, `cols(A)` | Row count or column count |
| `at(A,k)`, `at(A,i,j)` | Entry k in row-major order, or the entry at row i and column j |
| `row(A,i)`, `col(A,j)` | A single row or column in its original orientation |
| `block(A,i,j,m,n)` | An m by n rectangle with its top left entry at row i and column j |
| `reshape(A,m,n)` | A new shape with exactly the same number of entries |
| `hcat(A,B)`, `vcat(A,B)` | Join side by side with equal row counts, or stack vertically with equal column counts |
| `diag(x)` | Square diagonal matrix made from a row or column vector |
| `diag(A)` | Main diagonal as a column vector when both dimensions exceed one |
| `trace(A)` | Sum of the main diagonal of a square matrix |
| `transpose(A)` | Swap rows and columns |
| `adjoint(A)` | Swap rows and columns and conjugate every entry |
| `kron(A,B)` | Kronecker product. Each entry of A scales one copy of B |

For example, `grid = reshape(linspace(1,12,12),3,4)` fills three rows with
four successive numbers each. `block(grid,2,1,2,3)` selects rows 2 and 3
and the first three columns.

## Operators

An entrywise operation pairs entries of identically shaped matrices. If one
operand is a scalar, it pairs with every entry of the matrix. A one-entry
matrix keeps its shape under these rules.

| Expression | Meaning |
| --- | --- |
| `A+B`, `A-B` | Entrywise addition or subtraction |
| `s*A`, `A*s`, `A/s` | Scale by a scalar s, or divide by a nonzero scalar |
| `A*B` | Matrix product, requiring as many columns in A as rows in B |
| `A/B` | Solve for X in `X*B = A`. B must be square and nonsingular, and A and B must have equal column counts |
| `s/B` | Multiply the inverse of B by the scalar s |
| `A^k` | Integer power of a square matrix by repeated squaring |
| `A.*B`, `A./B`, `A.^B` | Entrywise multiplication, division or power |

The product of a row and a column is a one-entry matrix. For a scalar inner
product use `dot`. For complex data, multiplication uses the entries as
written. Use `adjoint(x)*y` for the Hermitian product of two column vectors.
Right division solves the transposed system and preserves the shape of A,
including when A has several rows.

A zero exponent gives the identity in `A^0`. A negative
matrix exponent requires a nonsingular A. The supported integer range is
−2,147,483,647 through 2,147,483,647.

Entrywise powers use the principal complex value for fractional powers of
negative numbers. A zero base allows a positive real exponent or zero,
with `0^0` defined as 1. Division by any zero denominator is an error.

## Vector geometry

These functions accept either orientation. Two vectors may have different
orientations. `dot`, `cross` and `project` require matching lengths.

| Expression | Result |
| --- | --- |
| `norm(x)` | Euclidean length, computed with scaling to protect small and large values |
| `norm(A)` | Frobenius norm, the square root of the sum of squared entry magnitudes |
| `unitvec(x)` | Vector in the direction of nonzero x with length one |
| `dot(x,y)` | Sum of the conjugate of each x entry times the corresponding y entry |
| `outer(x,y)` | Matrix whose entry at row i and column j is xᵢ times the conjugate of yⱼ |
| `cross(x,y)` | Bilinear three-component cross product without conjugation |
| `project(x,y)` | Orthogonal projection of x onto the line spanned by nonzero y |

`unitvec`, `cross` and `project` preserve the orientation of x. For complex
vectors, `dot` conjugates the first vector and `outer` conjugates the second.
For example, `outer(unitvec(x),unitvec(x))` builds the orthogonal projector
onto the span of x.

## Linear systems and fitting

Use `linsolve(A,B)` for a nonsingular square system and `lstsq(A,B)` for
a rectangular or rank-deficient system. Each column of B is a right-hand
side. For an m by n matrix A and an m by p matrix B the solution has n rows
and p columns. When m exceeds one, a row of m entries also works as shorthand
for one column. For m = 1 each entry of a row is a separate right-hand side.

To fit an intercept and a slope to four observations, put a column of ones
beside the sample positions. The two rows of the solution hold the intercept
and slope in that order.

```text
t = transpose(linspace(0,3,4))
design = hcat(ones(4,1),t)
observed = [2;3;5;6]
coeff = lstsq(design,observed)
fitted = design * coeff
```

| Expression | Method and result |
| --- | --- |
| `det(A)` | Determinant of a square matrix by pivoted elimination, accumulating pivot exponents separately |
| `inv(A)` | Inverse of a nonsingular square matrix |
| `linsolve(A,B)` | Solve `A*X = B` by elimination with partial pivoting |
| `rref(A)`, `rref(A,rtol)` | Reduced row echelon form with row pivoting |
| `rank(A)`, `rank(A,rtol)` | Number of retained singular values |
| `cond(A)` | Largest singular value divided by the smallest. Reports an error for numerical rank deficiency at the default tolerance |
| `pinv(A)`, `pinv(A,rtol)` | Moore–Penrose pseudoinverse with small singular directions discarded |
| `lstsq(A,B)`, `lstsq(A,B,rtol)` | Minimum-norm least-squares solution using the retained singular directions |

Square solves scale each equation by a power of two before pivoting. A pivot
whose largest real or imaginary component is at most n times machine epsilon
after scaling is treated as numerically singular. Determinants retain every
nonzero pivot. A tiny determinant alone gives little information about how
sensitive a solution is to input errors. Use `cond(A)` to assess sensitivity.

### Relative tolerance

The optional `rtol` is a finite nonnegative real number. Its default is
the larger matrix dimension times double-precision machine epsilon
(about 2.22 × 10⁻¹⁶). `rank`, `pinv` and `lstsq` keep singular values
strictly greater than `rtol` times the largest singular value. For example,
`lstsq(A,B,1e-6)` discards directions at or below one millionth of the
largest singular value. A zero matrix has rank zero and a zero pseudoinverse.
With `rtol` at least 1, every direction is discarded. The rank is zero and
both `pinv` and `lstsq` return zero matrices of the usual output shapes.

`rref` compares candidate pivot magnitudes with `rtol` times the largest
original entry magnitude. Its pivot count may differ from the singular-value
rank for a nearly dependent matrix. A zero tolerance retains any positive
computed magnitude, including roundoff.

## Factorizations

For an m by n matrix, let r be the smaller of m and n. These expressions
give matching factors, each computed independently.

| Function | Shape and convention |
| --- | --- |
| `qrq(A)` | m by r matrix Q with orthonormal columns |
| `qrr(A)` | r by n upper trapezoidal matrix R |
| `chol(A)` | Lower triangular L with a positive real diagonal |
| `eigvals(A)` | Column of real eigenvalues in ascending order |
| `eigvecs(A)` | Orthonormal eigenvectors in columns, ordered as in `eigvals` |
| `svdvals(A)` | Column of r nonnegative singular values in descending order |
| `svdu(A)` | m by r matrix U of left singular vectors |
| `svdv(A)` | n by r matrix V of right singular vectors |

The thin QR factorization uses Householder reflections in the original
column order and gives `A = Q*R`. The diagonal of R may be negative or
complex. The thin singular value decomposition uses one-sided Jacobi
rotations and gives `A = U*diag(svdvals(A))*adjoint(V)`. Both support
rectangular complex matrices. Vector phases and the choice of basis for
repeated values can vary between numerical libraries.

`eigvals` and `eigvecs` require Hermitian input, which includes real
symmetric matrices. Each column of `eigvecs(A)` corresponds to the entry
in the same position in `eigvals(A)`. `chol` additionally requires numerical
positive definiteness and gives `A = L*adjoint(L)`. To allow for rounding,
these functions accept a difference between mirrored conjugate entries
of up to 8 times the matrix order times machine epsilon times the largest
absolute real or imaginary component. They use the Hermitian average.
Cholesky scales the diagonal to one and requires each resulting pivot to
exceed the matrix order times machine epsilon.

## Fourier transforms

`fft(x)` computes the discrete Fourier transform of a real or complex
vector. `ifft(x)` computes its inverse. Both preserve the input length and
orientation and work independently of the angle mode.

The first entry is the zero-frequency bin. With samples and bins numbered
from 0 in the formula, bin k is the sum over j of the sample at j times
exp(−2πijk/n), where i is the imaginary unit and n is the vector length.
The inverse uses a positive sign and divides by n. Use `at(fft(x),k+1)`
to read bin k with the calculator's one-based indexing.

Power-of-two lengths use a radix-2 transform. Other lengths, including
primes, use Bluestein's algorithm with internal zero padding. The zero
frequency and, for even lengths, the Nyquist frequency at bin n/2 are
computed with compensated sums.

For real samples, the spectrum has exactly conjugate pairs at bins k and
n−k. The zero-frequency and Nyquist entries are real. An exactly
conjugate-symmetric spectrum gives real samples under `ifft`, so the result
of `ifft(fft(x))` for real x can go directly into functions that require
real data. Roundoff can still affect the sample values. Editing only one
member of a conjugate pair can produce complex samples.

## Size and accuracy limits

Each input and result matrix must contain 1 to 65,536 entries. Large
expressions can reach the evaluator's work or memory limit before a
matrix reaches its size limit. Dense decompositions are especially
expensive. A product must fit the size limit even if both factors fit
individually. Matrix multiplication skips zero multipliers in its left
operand, which can reduce the work for sparse powers. Each Jacobi
algorithm stops with an error if it has not converged after 64 sweeps.

Entries and results use double-precision complex numbers. Elimination,
Cholesky factorization, least-squares solves and some sums use extended
precision where the platform provides it. Scaling and compensated sums
reduce rounding error. Extreme ratios of magnitudes can still cause
underflow or overflow. Singular directions too small to resolve during
a rotation can disappear even at zero relative tolerance.
