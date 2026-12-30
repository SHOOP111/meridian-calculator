# Terminal plots and SVG graphs

Compare a decaying oscillation with its upper and lower envelopes in a
single plot. The second command saves the same formulas as a vector graphic.
These examples assume radians.

```text
:plot exp(-x/4)*cos(4*x), exp(-x/4), -exp(-x/4) ; 0 ; 12
:svg decay.svg ; exp(-x/4)*cos(4*x), exp(-x/4), -exp(-x/4) ; 0 ; 12
```

## Command syntax

```text
:plot EXPR[, EXPR...] [; xmin ; xmax [; ymin ; ymax]]
:param X(t), Y(t) [; tmin ; tmax]
:polar R(t) [; tmin ; tmax]
:svg FILE.svg ; [plot | param | polar] FORMULAS [; BOUNDS...]
```

Brackets mark optional fields. Commas separate formulas and semicolons
separate bounds. Commas inside a call such as `if(x < 0, -1, 1)` stay
inside that call. The formula positions take expressions directly.
Bounds can also be expressions, such as `-2*pi` and `2*pi`. Supply each
pair in increasing order with a finite span.

| Command | Local input | Default interval | Curves |
| --- | --- | --- | --- |
| `:plot` | `x` | −10 to 10 | One to six formulas for y |
| `:param` | `t` | Zero to one full turn | One pair of coordinate formulas |
| `:polar` | `t` | Zero to one full turn | One formula for the radius |

The input name temporarily hides a stored value of the same name. The
formula can use session variables and user-defined functions. Each
coordinate or radius must yield a real, dimensionless scalar. A full turn
is `2*pi` radians, 360 degrees, 400 gradians or 1 turn, according to the
active angle mode.

## Cartesian plots

```text
:plot sin(x), cos(x) ; -2*pi ; 2*pi
:plot 1/x ; -5 ; 5 ; -4 ; 4
:plot sqrt(1-x^2), -sqrt(1-x^2) ; -1 ; 1
:plot exp(-x^2), integrate(exp(-t^2), t, 0, x) ; -2 ; 2
```

By default Meridian estimates a shared vertical range from the finite
samples of each curve. It adds a margin around the data. A sample near a
pole can be much larger than the rest of the curve, so the automatic range
can clip extreme values near a gap, abrupt sign change or isolated endpoint.
A note below the plot indicates this adjustment. Supply both y bounds
after the x bounds for a fixed window, as in the second example.

The final example compares a bell curve and its signed area from zero.
See [Numerical calculus and solvers](numerics.md) for more ways to use
formulas inside formulas.

## Parametric and polar curves

```text
:param cos(t), sin(t)
:param sin(3*t + pi/2), sin(2*t) ; 0 ; 2*pi
:param t - sin(t), 1 - cos(t) ; 0 ; 4*pi
:polar 1 + cos(t)
:polar cos(5*t)
:polar t/6 ; 0 ; 6*pi
```

Parametric curves plot the pair `(X(t), Y(t))`. Polar curves plot
`(R(t)*cos(t), R(t)*sin(t))` and include the origin in the window. A
negative radius places the point in the opposite direction. Both modes
use equal horizontal and vertical coordinate scales. For a round circle,
use the first parametric example. Terminal font proportions can affect
the apparent shape.

## Read a terminal graph

Use a monospaced terminal with UTF-8, Unicode Braille patterns and box
drawing characters. An 80-column window accommodates the graph. Each
character cell holds up to eight dots, giving a 124 by 72 dot plot.
The key repeats the dash pattern used for each formula. Overlapping curves
can share dots. A formula labeled `[outside]` lies outside the visible
window at the sampled points.

When a small interval is far from zero, a note gives an offset to add to
the tick labels. For example, if the offset is 1,000,000, a label of 0.25
represents 1,000,000.25. This keeps adjacent labels readable.

## Export a graph

```text
:svg "sine and cosine.svg" ; plot sin(x), cos(x) ; 0 ; 2*pi
:svg reciprocal.svg ; 1/x ; -4 ; 4 ; -3 ; 3
:svg cycloid.svg ; param t - sin(t), 1 - cos(t) ; 0 ; 4*pi
:svg rose.svg ; polar cos(5*t)
```

Place the optional mode word and a space immediately before the formulas.
Omitting it selects `plot`. The remaining fields follow the corresponding
terminal command. Use a new UTF-8 filename. Spaces are allowed. Enclose
paths containing semicolons or unmatched brackets in double quotes, as in
`:svg "April; draft.svg" ; x^2`. Existing files are preserved.

The SVG is self-contained and uses a 1,200-unit-wide view box. Curves have
distinct colors and line patterns. The image description records the
formula list and coordinate ranges. Long formulas may be shortened in the
visible key. Their full expressions remain in the description. A drawing
error stops the export before the file opens. A storage failure during
writing may leave an incomplete new file.

## Sampling limits

The sampler starts with slightly staggered points across the interval,
then probes between them. If nearby positions round to the same number,
Meridian samples that input once. It refines bends and domain boundaries and
leaves gaps at undefined samples or unresolved jumps. Extremely narrow
features, rapid oscillation or a discontinuity between samples can still
produce a misleading line. Narrow the interval around a feature to see
more detail. The SVG renderer uses a denser starting grid, so the fitted
range and fine details may differ from the terminal view.

Each curve needs at least one finite real sample on the initial grid.
If every sample fails, the diagnostic includes the first evaluation error.
At least one curve must enter the chosen window. Each curve permits up to
32,768 sample positions. A coordinate expression that never references
the local input is evaluated once per curve.

All formulas and bounds share Meridian's computation budget. Random
functions are unavailable in both formulas and bounds. To use a random
parameter, assign the draw to a variable before plotting.

For interactive panning and tracing, see [Meridian Studio](studio.md).
For functions of a complex input, see [Complex domain coloring](domain.md).
