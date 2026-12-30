# Numerical calculus and solvers

Meridian can use a formula directly as the first argument of a numerical
function. For example, this expression finds the point where the area under
the curve `exp(-t^2)` from zero reaches one half.

```text
solve(integrate(exp(-t^2), t, 0, x) - 0.5, x, 0, 2)
```

The outer solver supplies `x` to the integral's upper bound. The integral
supplies `t` to its own formula. Both names are local to those evaluations.
You can reuse a name from the session without changing its stored value.
Pass a bare variable name in each binding position. Names are case-sensitive.
Bounds, counts and other settings are evaluated once per call in the
surrounding scope.

Use finite, real, dimensionless inputs and formulas that return finite,
real, dimensionless scalars at the sampled points. Trigonometric functions
follow the session's angle mode. The examples below assume radians. All
calls in a nested calculation share the expression's work budget.
Sampling requires a deterministic formula. Store a random draw in a
workspace variable first if the formula needs to use it as a constant.
For a single local variable, a formula that never mentions that variable
needs only one evaluation per nonempty call. An outer binding can still
change the value on the next call. For example, the inner sum in
`sigma(sigma(k, j, 1, 100), k, 1, 10)` uses a different constant for each k.

## Definite integrals

```text
integrate(sin(x), x, 0, pi)
integrate(1 / sqrt(x), x, 0, 1, 1e-11)
integrate(integrate(x + y, y, 0, 1 - x), x, 0, 1)
```

`integrate(expr, x, a, b [,tol])` returns the signed area from `a` to `b`.
Swapping the endpoints negates the result. Equal endpoints give zero without
sampling the formula. The last example integrates over the triangle bounded
by the coordinate axes and the line `x + y = 1`.

Meridian uses a 15-point Gauss–Kronrod rule with an embedded 7-point Gauss
estimate. A cubic change of variable concentrates samples near the endpoints
and smooths common square-root singularities. Meridian scales extreme
sample values before combining them with the interval width. It repeatedly
subdivides the interval with the largest estimated error. It compares the
area estimates before and after subdivision and tracks sharp peaks that
the finer grid may have missed. It stops if roundoff prevents progress or
refinement reaches 4,095 active subintervals.

Use finite bounds. Split an integral at known singularities, jumps or sharp
peaks. An isolated narrow peak between all sampled points can escape
detection. An undefined interior sample stops the calculation. For a
removable singularity, supply its continuous extension explicitly.

```text
integrate(if(x == 0, 1, sin(x) / x), x, -pi, pi)
```

## Roots and extrema

```text
solve(cos(x) - x, x, 0, 1)
solve(x^3 - 2, x, 1, 2, 1e-13)
argmin((x - 2)^2 + 3, x, -4, 5)
argmax(x * exp(-x), x, 0, 8)
```

`solve(expr, x, a, b [,tol])` seeks a zero of a continuous function. To
solve an equation, subtract the right side from the left. Supply endpoints
with opposite function signs or an endpoint that evaluates to zero. An
even-multiplicity root can touch zero without a sign change. Narrow the
interval to isolate the root you want when there are several.

The solver combines inverse quadratic interpolation, secant steps and
bisection. Near the target width it checks whether the absolute function
values continue to fall. A bracket that keeps shrinking around a jump
can trigger a convergence error. If the solver cannot distinguish the
root from a discontinuity at the available precision, check the formula
and bounds. These checks can still miss some poles and jumps.

`argmin(expr, x, a, b)` and `argmax(expr, x, a, b)` return an **x coordinate**.
They scan 65 equally spaced points on the closed interval and refine
candidate extrema with Brent's bounded method in the original x coordinates.
Both endpoints participate. Among sampled ties, the smaller x wins.
The scan can miss a narrow extremum between grid points. A tighter
interval also improves the accuracy of a location when the curve looks
flat at machine precision.

## Derivatives and limits

```text
deriv(x * exp(x), x, 1)
deriv2(cos(x), x, 0)
limit(sin(x) / x, x, 0)
limit(abs(x) / x, x, 0, -1)
limit(sqrt(x), x, 0, 1)
```

`deriv(expr, x, at)` and `deriv2(expr, x, at)` estimate first and second
derivatives. A finite constant independent of x has derivative zero.
For formulas involving x, both methods need a value at the center and
samples on both sides.
They shrink the spacing, use Richardson extrapolation and compare one-sided
estimates. Persistent differences between the two sides can reveal corners
such as `abs(x)` at zero, even after scaling the formula by a small factor.
Large offsets, noisy formulas and points near domain boundaries can hide
small differences.

`limit(expr, x, at [,side])` returns the value of a finite constant.
For formulas involving x, it approaches a finite point without evaluating
the formula there.

| Side | Direction |
| --- | --- |
| `0` or omitted | Approach from both sides and require agreement |
| `-1` | Approach from smaller x |
| `1` | Approach from larger x |

Two sequences of shrinking offsets provide independent estimates.
Polynomial extrapolation handles smooth functions. Aitken acceleration
helps with geometric convergence, including fractional powers. The
agreement check uses the magnitudes and estimated errors of the two
results. A path that initially looks constant is sampled closer to the
requested point. Oscillation, cancellation or changes on a scale smaller
than the sampled offsets can still lead to an error or a misleading
result. Only finite limits are supported.

## Sums, products and sample tables

```text
sigma(1 / k^2, k, 1, 1000)
sigma(k, k, 9, 1, -2)
product(1 + 0.01 * k, k, 1, 6)
tabulate(exp(-t) * cos(2 * t), t, 0, 4, 9)
```

`sigma(expr, k, lo, hi [,step])` and `product(expr, k, lo, hi [,step])`
start at `lo` and stop before stepping past `hi`. The endpoint participates
if the progression lands on it. The default step is 1. Use a negative step
for a descending range. A step pointing away from the endpoint gives an
empty range, with sum 0 and product 1.

Bounds and step must be integers with magnitude at most `2^53 - 1`. The
step must be nonzero. Each call accepts up to 1,000,000 terms. Compensated
summation preserves small contributions during cancellation. The product
keeps a separate binary exponent so intermediate factors can grow or shrink
before they cancel. A formula that uses the index is evaluated at every
term, including those after a zero. An index-independent product uses
an integer power of the repeated term.
An unrepresentably large or small nonzero final product raises an error.

`tabulate(expr, x, a, b [,count])` returns a matrix with one row per
sample. Column 1 holds x and column 2 holds the corresponding value.
The default is 101 rows. Both `tabulate` and `trajectory` accept integer
counts from 2 through 32,768, include both endpoints and follow the requested
direction. Very close sample coordinates can round to the same number.

## Initial-value problems

For the scalar equation `dy/dx = rhs` with `y(x0) = y0`, use
`ode(rhs, x, y, x0, y0, x1 [,tol])` for the final value and
`trajectory(rhs, x, y, x0, y0, x1, count [,tol])` for a two-column matrix
of x and y. Choose distinct variable names. You can integrate forward or
backward. A zero-length interval returns the initial state.

For example, a population with growth rate 0.8 and carrying capacity 100
starts at 5. The first formula estimates its size at time 10. The second
samples the trajectory every half unit of time. The third finds the time
at which the population reaches half its carrying capacity.

```text
ode(0.8 * p * (1 - p / 100), t, p, 0, 5, 10)
trajectory(0.8 * p * (1 - p / 100), t, p, 0, 5, 10, 21)
solve(ode(0.8 * p * (1 - p / 100), t, p, 0, 5, endtime) - 50, endtime, 0, 10, 1e-7)
```

The adaptive Dormand–Prince 5(4) method reuses the last slope of each
accepted step and carries forward the rounding remainder of the state
update. A quartic interpolant supplies the requested trajectory rows
inside each step. Increasing `count` changes the reporting grid while the
integrator chooses its steps from the tolerance. This method is intended for
smooth, nonstiff equations. Break the interval at known changes in the
equation. Stiff dynamics, singularities or a loss of floating-point
resolution may prevent progress. A call allows 100,000 attempted steps.

## Accuracy controls

The optional tolerance is a number between `16 * DBL_EPSILON` (about
`3.55e-15` in binary64) and `0.1`, inclusive. Each method uses a mixed
absolute and relative target.

| Function | Default | Target |
| --- | --- | --- |
| `integrate` | `1e-10` | Estimated total absolute error within `tol * max(1, abs(area))` |
| `solve` | `1e-12` | Bracket width within `tol * max(1, abs(x))`, or an exact sampled zero |
| `ode`, `trajectory` | `1e-9` | Estimated local step error within `tol * max(1, abs(y_old), abs(y_new))` |

Local error can accumulate along an ODE trajectory. When nesting methods,
give the inner calculation enough accuracy for the outer one. For example,
an integral accurate to about `1e-10` may be too noisy for an outer solver
seeking a root to `1e-12`. The first example illustrates the composition.
For a tighter inner tolerance and a coarser outer target, use
`solve(integrate(exp(-t^2), t, 0, x, 1e-12) - 0.5, x, 0, 2, 1e-9)`.
