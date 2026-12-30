# Measurement uncertainty

Use `:uncertainty` to see how uncertainty in measured inputs affects a
calculated quantity. Start with the model, then give each input a nominal
value and a standard uncertainty. Each line below is a complete command.

```text
:uncertainty pi*r^2*h ; r=2,0.01 ; h=5,0.02
:uncertainty pi*r^2*h -> cm^3 ; r=2[cm],0.1[mm] ; h=5[cm],0.02
```

For a cylinder with radius 2 cm and height 5 cm, the nominal volume is
20π cm³. The radius contributes about 86% of the first-order variance
when the two measurements are independent. Halving the standard uncertainty
of the radius would reduce the combined uncertainty from about 0.677 cm³
to 0.402 cm³.

## Setting up a model

| Field | Meaning |
| --- | --- |
| First expression | A finite real scalar at the nominal inputs. An optional `->` chooses the output unit. |
| `name=nominal,sigma` | One measurement. Supply a nonnegative standard deviation. Zero fixes this input. |
| `corr(x,y)=rho` | Correlation of two previously declared measurements. Omitted pairs have zero correlation. |
| `samples=N` | Also simulate the model with 256 to 65,536 jointly Gaussian draws. |

Supply 1 to 16 distinct input names. The names `and`, `or`, `not`, `ans` and
`samples` are reserved here. Measurement names are local to the model and
can shadow workspace values. The nominal values, standard uncertainties,
correlation coefficients and sample count are expressions evaluated in the
existing workspace. Put dependencies between measurements in the model.
Pass local measurements as arguments to user-defined functions.

Specify an **absolute standard uncertainty** in a compatible unit. A bare
number uses the nominal value's display unit. For instance, `r=2[cm],0.01`
and `r=2[cm],0.1[mm]` both give a standard uncertainty of 0.01 cm. A
manufacturer's tolerance may need conversion to a standard uncertainty.
For a uniform error between −a and a, the standard deviation is a/√3.

```text
:uncertainty voltage/current -> ohm ; voltage=12[V],0.02[V] ; current=0.4[A],5[mA]
:uncertainty temperature -> degF ; temperature=21[degC],0.2[deltaC]
:uncertainty length*width -> m^2 ; length=3[m],0.01/sqrt(3) ; width=2[m],0.005
```

For temperatures use `deltaC`, `deltaF` or `K` for a spread. A bare spread
on a Celsius or Fahrenheit reading uses the corresponding interval. The
report converts readings with the temperature offset and applies only the
scale to differences. See [Quantities and conversions](units.md) for the
unit conventions.

## Reading the budget

The nominal result is the model at the stated measurements. The
**sensitivity** of input *i* is its partial derivative at that point, in
displayed output units per displayed input unit. The **+1 sigma effect**
is the signed first-order change when this input increases by its standard
uncertainty and the others stay fixed.

Write these effects as a column vector **c** and the input correlation
matrix as **R**. The propagated standard uncertainty is
**u = √(cᵀ R c)**. With independent inputs this becomes the square root
of the sum of the squared effects. The expanded uncertainty uses a
coverage factor of 2. Its actual coverage depends on the distributions
and the model. Relative uncertainty is 100u divided by the absolute nominal
result. It is omitted at zero and for temperature scales with an offset.

### Correlated inputs

Two readings from the same instrument may share a calibration error.
Positive correlation reduces the uncertainty of their difference.

```text
:uncertainty after-before -> mm ; before=10[mm],0.03 ; after=11[mm],0.03 ; corr(before,after)=0.8
```

Here the combined standard uncertainty is about 0.019 mm. Ignoring the
correlation would give about 0.042 mm. The report includes both figures
when you specify a correlation.

Use one coefficient from −1 to 1 per distinct pair of inputs with positive
uncertainty. The full matrix must be positive semidefinite. Meridian uses
pivoted Cholesky factorization, so perfectly correlated inputs are supported
when the complete set of correlations is consistent. If two measurements
have correlation 1, their correlations with every other measurement must
match. For correlation −1, each correlation with a third measurement
must be the negative of the other. Omitted pairs default to zero.

The reported variance share of input *i* is **cᵢ (R c)ᵢ / u²**. Each
pair allocates half its covariance term to each measurement. An input
that offsets another's error can have a negative share, and a different
input can exceed 100%. The shares sum to 100% up to rounding. They are
omitted when the propagated variance is zero or cancellation makes the
percentages numerically unreliable.

For multiple inputs, Meridian also compares halving each standard uncertainty
in turn while holding other inputs and all correlations fixed. If any such
change helps, the report shows one giving the largest first-order reduction.
With correlated inputs, improving the precision of just one measurement
can weaken cancellation and increase the total uncertainty.

## Comparing with a simulation

Use `samples=N` to see how curvature and interactions affect the distribution.

```text
:uncertainty x^2 ; x=0,1 ; samples=8192
:uncertainty pi*r^2*h -> cm^3 ; r=2[cm],0.01 ; h=5[cm],0.02 ; corr(r,h)=0.3 ; samples=4096
```

At zero the derivative of x² vanishes, so the first-order uncertainty is
zero. Squaring a standard normal variable gives a distribution with mean
1 and standard deviation √2. The simulation can reveal that spread and
the displacement of the mean from the nominal value.

Meridian draws jointly normal inputs with the stated correlations, evaluates
the full expression, then reports the mean, mean shift, sample standard
deviation, median and central 95% of the simulated outputs. The interval
uses linearly interpolated 2.5th and 97.5th percentiles. It describes the
modeled outputs. It is distinct from a confidence interval for their mean.
The SD-to-u ratio compares the simulated spread with first-order propagation.

The simulation assumes Gaussian input errors even if a supplied standard
uncertainty came from a different distribution. The generator starts
from a fixed local seed for reproducible comparisons. It leaves the
session's random stream alone. Fixed inputs consume no random draws.
When all inputs are fixed, every sample equals the nominal result.
Keep the order of uncertain inputs the same to reproduce a simulation.
Estimates have finite-sample error, and rounding can differ across math
libraries. A small mean shift can be visible even when the displayed
mean rounds to the displayed nominal value.

## Numerical limits

- Sensitivities use up to 20 shrinking, two-sided steps per uncertain
  input. Meridian extrapolates successive slopes and compares the two
  sides. If the uncertainty is much larger than a nonzero nominal value,
  it also checks steps close to that value. If no stable derivative is
  available, requesting samples allows a simulation-only estimate for a
  model such as `abs(x)` at zero.
- A separate comparison at plus and minus one standard uncertainty flags
  discrepancies above about 5% of the largest predicted or observed change,
  allowing for rounding. The prediction uses the actual representable
  input coordinates. A step that rounds away or changes size by more
  than 5% triggers a precision warning. This comparison varies one input
  at a time. Interactions, discontinuities and very small effects can
  escape detection.
- Every evaluation must produce a real scalar with consistent dimensions.
  A simulation stops at the first invalid draw. For functions with restricted
  domains, consider whether Gaussian input errors are physically appropriate.
- The model and input specifications must be deterministic. Session random
  functions are disabled during analysis. The usual computation budget
  applies to the entire command, including sensitivity calculations, all
  simulated evaluations and sorting the results for percentiles.
