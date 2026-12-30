# Symbolic calculus

Meridian treats names in a symbolic command as mathematical symbols. A stored
value for `x` has no effect on `:diff x^3`. The result is a formula you can
paste into an expression or use as the body of a function. Reuse the same
angle mode when evaluating a formula that involves angles.

| Command | Result |
| --- | --- |
| `:simplify expression` | Collect like terms, cancel factors and apply elementary identities. |
| `:diff expression [, variable [, order]]` | Differentiate with respect to one variable. The defaults are `x` and order 1. |
| `:grad expression, v1 [, v2, ...]` | Return a row of first partial derivatives in the given order. |
| `:hessian expression, v1 [, v2, ...]` | Return the symmetric matrix of second partial derivatives. |
| `:expand expression [, variable]` | Collect a polynomial in powers of the selected variable, default `x`. |
| `:taylor expression [, variable [, center [, degree]]]` | Build a Taylor polynomial. The defaults are `x`, 0 and degree 5. |
| `:integrate expression [, variable]` | Find one local antiderivative, default variable `x`. |

Brackets in the command table mark optional fields. Supply a variable before
an order or center. Variable names are case-sensitive, distinct and subject
to the usual naming rules. Built-in functions, constants and `ans` are
reserved. A gradient accepts 1 to 16 variables and a Hessian accepts 1 to 8.
Orders and degrees for `:diff` and `:taylor` are decimal integers from
0 through 12. A derivative of order zero returns the simplified input.

## From a formula to its derivatives

The examples here use radians.

| Input | Formula |
| --- | --- |
| `:simplify 2*x + x/3 - x/2` | `11*x/6` |
| `:simplify exp(i*pi) + 1` | `0` |
| `:simplify sin(t)^2 + cos(t)^2` | `1` |
| `:simplify y + 2*sin(t)^2 + 2*cos(t)^2` | `y + 2` |
| `:diff sin(x)*x^2` | `x^2*cos(x) + 2*x*sin(x)` |
| `:diff t^3, t, 2` | `6*t` |
| `:diff x^x` | `x^x*(ln(x) + 1)` |
| `:grad x^2*y + sin(y), x, y` | `[2*x*y, x^2 + cos(y)]` |
| `:hessian x^2*y + sin(y), x, y` | `[2*y, 2*x; 2*x, -sin(y)]` |

In the Hessian, entry `[row, column]` differentiates first with respect to
the row variable and then the column variable. Symmetry assumes continuous
second partials. A single `:diff` treats all other names as constants.

The product, chain and power rules also cover variable bases and exponents.
For `log(x, b)`, Meridian differentiates `ln(x)/ln(b)`, so either argument
can vary. A `root` index used in differentiation must simplify to a nonzero
integer. An odd root of a real input follows the real branch. Use `cbrt(x)`
or `root(x, 3)` when a negative real input should give a real cube root.

| Family | Functions with symbolic derivative rules |
| --- | --- |
| Circular | `sin`, `cos`, `tan`, `cot`, `sec`, `csc`, `asin`, `acos`, `atan`, `atan2`, `cis`, `sinc` |
| Hyperbolic | `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh` |
| Powers and logarithms | `pow`, `root`, `sqrt`, `cbrt`, `exp`, `expm1`, `ln`, `log`, `log2`, `log10`, `log1p` |
| Components and geometry | `abs`, `sign`, `arg`, `re`, `im`, `conj`, `complex`, `polar`, `hypot` |
| Special functions | `erf`, `erfc`, `logistic`, `softplus`, `lambertw`, `ellipk`, `ellipe` |
| Conversions and arithmetic | `radians`, `degrees`, `pct`, `db`, `undb`, `mtof`, `ftom`, `lerp`, `fma` |

The circular functions use the active angle scale. For example,
`:diff sin(x)` in degree mode gives `pi*cos(x)/180`. Inverse circular
functions use the reciprocal scale. Hyperbolic functions ignore the angle
mode. Meridian's unnormalized `sinc(x)` always uses radians.

## Polynomial expansion and local series

```text
:expand (x + y)^3, x
:expand (t - a)*(t + a)*(t - b), t
:taylor sin(x)
:taylor ln(t), t, 1, 4
:taylor exp(t), t, a, 3
:taylor sinc(x), x, 0, 8
```

The first expansion gives `x^3 + 3*x^2*y + 3*x*y^2 + y^3`. Coefficients may
contain other symbols and functions. For example, `sin(y)` is a constant
coefficient when expanding in `x`. Products and nonnegative integer powers
expand up to degree 128, subject to the arithmetic limits below. A remaining
denominator involving the chosen variable prevents polynomial expansion.

The default Taylor polynomial for `sin(x)` is `x - x^3/6 + x^5/120`.
For a center `a`, the coefficient of `(x - a)^k` comes from the derivative
of order `k` at `a`, divided by `k!`. The center can contain parameters
independent of the chosen variable. The result contains terms through the
requested degree, with zero coefficients omitted. Use the polynomial near
the center. The command gives no estimate of the approximation error.

The ordinary derivatives of `sinc`, `ellipk` and `ellipe` have formulas
with a removable division by zero. When the argument is affine and
vanishes at the center, Meridian uses the coefficients of the function's
series, even inside a larger expression. For example,
`:taylor 2*sinc(x), x, 0, 4` gives `2 - x^2/3 + x^4/60`. The elliptic
functions take the parameter `m`. For other compositions a removable
singularity can still require rewriting the formula. Variable-dependent
`abs`, `sign` and `arg` require a local branch choice and are excluded from
Taylor commands.

## Antiderivatives

| Input | One primitive in radians |
| --- | --- |
| `:integrate 2*x*cos(x^2)` | `sin(x^2)` |
| `:integrate x*exp(x)` | `x*exp(x) - exp(x)` |
| `:integrate 1/(1+x^2)` | `atan(x)` |
| `:integrate 1/(4+x^2)` | `atan(x/2)/2` |
| `:integrate logistic(t), t` | `softplus(t)` |
| `:integrate 1/x` | `ln(x)` |

Meridian omits the arbitrary additive constant. A logarithmic primitive
uses a local branch of `ln`. For a real primitive of `1/x` on either side
of zero, `ln(abs(x))` is also suitable.

The integrator handles sums, constants, polynomials and recognized
substitutions. For a factor `F(g(x))` with a known primitive, it divides the
remaining factors by `g'(x)` and looks for a multiplier independent of
`x`. This covers many powers, roots, exponentials, logarithms, circular
and hyperbolic functions, their inverses, the error functions, logistic
and Lambert W. It also recognizes some squared trigonometric functions
and reciprocal quadratics of the form `1/(A + B*u^2)` with nonzero
rational coefficients. The corresponding rule for `1/sqrt(A + B*u^2)`
requires positive `A`.

For a polynomial of degree at most 12 times `sin`, `cos`, `cis`, `sinh`,
`cosh`, `exp`, `undb`, `mtof` or a constant-base exponential with an
affine argument, Meridian can repeatedly integrate by parts. Substitution
search examines products of up to 64 factors. An unsupported form produces
a diagnostic and leaves open whether another symbolic method could work.
For definite integrals and derivatives at a point, see
[numerical calculus](numerics.md).

## Assumptions and limits

- Input uses dimensionless, commuting scalars. Matrix inputs, explicit units,
  unit-bearing constants, random draws, comparisons and bitwise operators
  are outside this language. Use literals or symbols in place of `ans`.
  Built-in functions require parentheses. A deterministic function call
  without a known rule may remain symbolic. Session function bodies are
  never expanded.
  Differentiating an unsupported call that depends on the variable gives
  a diagnostic.
- Identities apply where the original and resulting expressions are defined.
  Cancellation can hide a hole, as in `x/x` at zero. A zero exponent gives
  1 under Meridian's power convention. Parameterized expressions require
  any denominators introduced by a formula to be nonzero. For example,
  integrating `x^a` by the power rule assumes `a` differs from -1.
- Derivatives of components, magnitude, sign and phase follow a real
  parameter, including when a path takes complex values. Use a smooth
  interval away from zeros, jumps, poles and branch cuts. In particular
  the derivative of real `sign(x)` is zero away from the origin.
  `lambertw` takes a fixed real branch of 0 or -1. Symbolic manipulation
  does not establish that every point is in the function's domain.
- Fractions use reduced integer coefficients. Numerators, denominators
  and intermediate products must fit within 9,007,199,254,740,991 in
  magnitude. Short decimal literals become fractions when they round trip
  with up to nine decimal places. Other literals use the scalar parser's
  floating-point precision. Large powers may stay unevaluated. Excessive
  coefficient growth can stop expansion or higher differentiation.
- A single collection step accepts up to 4,096 terms or factors. Meridian
  groups long sums and products with parentheses to limit nesting. Results
  must fit the parser's 16,384-byte, 8,192-node and 128-level limits.
  The symbolic commands share the calculator's work and memory budgets.
