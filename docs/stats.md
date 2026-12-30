# Statistics, probability and finance

Suppose a service team records the number of requests in each hour and the
median response time in seconds. Fit a line, forecast the response at two
workloads and compare the forecast with a fit that resists outliers.

```text
workload = [12,18,24,30,36,42,48]
latency = [2.1,2.7,3.1,3.9,11.2,5.0,5.4]
summary(latency)
linfit(workload,latency)
linpred(workload,latency,[26,44])
polyval(theilsen(workload,latency),[26,44])
```

Inputs must be finite, real and dimensionless. A dataset can be a scalar,
vector or matrix. Meridian reads across each row before moving to the next
row. A dataset holds up to 65,536 observations. To use a column of a
[CSV import](csv.md), call `col(data,2)` for the second column. Functions
with additional settings take one dataset per argument. Square brackets
around optional parameters in the signatures below indicate defaults.

## Describe a sample

All functions in this table accept one or more arguments, with up to 128
arguments in a call. `mean(4,[7,9],12)` treats the four numbers as one sample.

| Function | Interpretation |
| --- | --- |
| `count`, `sum`, `prod` | Number of entries, sum or product |
| `min`, `max`, `sort` | Extremes or an ascending row containing every observation |
| `mean`, `median`, `mode` | Arithmetic mean, middle value or most frequent value. An even sample uses the mean of the two middle values. The smallest tied mode wins |
| `geomean`, `harmean`, `rms` | Geometric mean of nonnegative data, harmonic mean of positive data or root mean square |
| `variance`, `stdev` | Sample variance and standard deviation, using a divisor of n − 1 |
| `varp`, `stdevp` | Population variance and standard deviation, using a divisor of n |
| `sem` | Standard error of the mean, equal to sample standard deviation divided by √n |
| `iqr`, `mad` | Upper quartile minus lower quartile, or the unscaled median of absolute deviations from the median |
| `skew`, `kurtosis` | Adjusted Fisher–Pearson sample skewness and bias-corrected sample excess kurtosis. Normal population excess kurtosis is zero |
| `summary` | Row containing count, mean, sample standard deviation, minimum, lower quartile, median, upper quartile and maximum |

Sample standard deviation, sample variance, `sem` and `summary` need at
least two observations. Skewness needs at least three and kurtosis at
least four. Both require variation. Sums and moving averages retain two
levels of rounding corrections so that small terms can survive cancellation.
Centered moments use powers of two to scale the observations. The results
are stored in double precision, so very different scales can still lose
information.

`prod` and [`product`](numerics.md) keep a separate binary exponent so
large and small factors can cancel. A zero factor gives zero. If the
final nonzero product overflows or rounds to zero, Meridian reports a
range error.

## Quantiles, weights and time series

```text
quantile(latency,[0.1,0.5,0.9])
histogram(latency,[0,3,6,9,12])
movavg(latency,3)
ewma(latency,0.35)
```

| Expression | Result |
| --- | --- |
| `quantile(data,p)` | Linear interpolation at zero-based sorted position (n − 1)p, also called type 7. A scalar or matrix of probabilities in [0,1] gives the same output shape |
| `trimmean(data,f)` | Remove floor(nf) observations from each end of the sorted data and average the center. Use 0 ≤ f < 0.5 |
| `rankdata(data)` | Ranks starting at 1, with exact ties assigned the group's average rank |
| `zscore(data)` | Subtract the mean and divide by the sample standard deviation. Constant data have no z-scores |
| `histogram(data,edges)` | One row per bin with lower edge, upper edge and count. Supply 2 to 21,846 strictly increasing edges. Each bin includes its lower edge. The last bin also includes its upper edge. Values outside the edge range are omitted |
| `wmean(data,w)`, `wvar(data,w)` | Weighted mean and weighted population variance. Weights are nonnegative, with at least one positive value. Both formulas divide by total weight |
| `movavg(data,width)` | Row of means of the n − width + 1 complete windows, for an integer width from 1 to n |
| `ewma(data,alpha)` | Exponential smoothing with 0 < alpha ≤ 1. Start at the first value, then take alpha times the new value plus (1 − alpha) times the previous estimate |

`rankdata`, `zscore` and `ewma` preserve the input shape. A window or
smoothing sequence continues across row boundaries. Use paired datasets
of equal length for weights, covariance, correlation and regression. The
two datasets can have different shapes. A zero weight excludes its paired
value from both weighted calculations. All values must still be finite.

## Relationships and fitted curves

```text
corr(workload,latency)
spearman(workload,latency)
curve = polyfit(workload,latency,2)
polyval(curve,linspace(12,48,10))
```

| Expression | Result |
| --- | --- |
| `cov(x,y)`, `covp(x,y)` | Sample covariance using n − 1 or population covariance using n |
| `corr(x,y)`, `spearman(x,y)` | Pearson correlation of the values or of their average ranks. Both inputs must vary |
| `corrmat(A)` | Symmetric matrix of Pearson correlations. Each column of A is a variable, each row is an observation. Requires at least two rows and at most 256 columns. Every column must vary |
| `linfit(x,y)` | Least squares line as `[slope,intercept]` |
| `linpred(x,y,at)` | Fitted values computed around the sample means, with the shape of `at` |
| `theilsen(x,y)` | Median slope of all pairs with distinct x values and median of the residuals y − slope × x. Returns `[slope,intercept]` for 2 to 360 observations |
| `polyfit(x,y,degree)` | Least squares polynomial of integer degree 0 through 12. Returns a row of coefficients from highest power to constant term |
| `polyval(coefficients,x)` | Evaluate by Horner's rule, preserving the shape of x. For example, `polyval([2,-3,1],x)` gives 2x² − 3x + 1 |

Line fits require at least two distinct x values. A degree-zero fit returns
the mean of y in a one-cell row. A polynomial of degree d needs at least
d + 1 distinct x values and independent powers in its design matrix. Meridian
centers and scales x and applies Householder QR. The conversion back to
powers of the original x can lose precision for large offsets or high
degrees. Fit and evaluate in a coordinate such as `(x-2020)/10` if the
raw inputs are years clustered around 2020. For multiple predictors,
build a design matrix and use [`lstsq`](linear.md).

## Probability distributions

The first argument can be a number or a matrix. The result follows its
shape. All remaining parameters are scalars. Choose the suffix for the
quantity of interest.

| Suffix | Meaning |
| --- | --- |
| `pdf` | Continuous density at x |
| `pmf` | Probability of exactly k for a count |
| `cdf` | Probability that X ≤ x or X ≤ k |
| `sf` | Probability that X > x or X > k |
| `inv` | Quantile for probability q strictly between 0 and 1. For counts this is the smallest k whose double-precision CDF is at least q |

Combine each prefix with a suffix. In an inverse call, replace the first
argument with q. For example, `normsf(9)` requests a small upper tail
directly, and `binominv(0.95,120,0.03)` gives a count cutoff.

| Family | Example signature | Parameters |
| --- | --- | --- |
| Normal | `normcdf(x [,mean [,sd]])` | Mean defaults to 0 and standard deviation to 1. The standard deviation must be positive |
| Student's t | `tcdf(x,df)` | Degrees of freedom |
| Chi-square | `chi2cdf(x,df)` | Degrees of freedom |
| F | `fcdf(x,df1,df2)` | Numerator and denominator degrees of freedom |
| Beta | `betacdf(x,a,b)` | Two shapes on [0,1] |
| Gamma | `gammacdf(x,shape,scale)` | Shape and positive scale. The mean is shape × scale |
| Binomial | `binomcdf(k,n,p)` | Integer n from 0 through 1,000,000 and success probability from 0 through 1 |
| Poisson | `poissoncdf(k,lambda)` | Mean from 0 through 1,000,000 |

Shapes and degrees of freedom may be fractional from 0.01 through
1,000,000. Count arguments must be integers with magnitude at most
1,000,000,000. Densities outside the support are zero. An endpoint with
infinite density produces an error.

```text
norminv([0.05,0.5,0.95],72,8)
2*tsf(2.4,18)
chi2sf(15.8,7)
betainv([0.025,0.975],9,4)
binompmf([0,1,2],20,0.05)
poissonsf(7,3.2)
```

Use `sf` directly for a small upper tail. Subtracting a rounded CDF from
one can give zero even when the upper tail is representable. Meridian
uses the regularized incomplete beta and gamma functions, direct formulas
for special cases, and bounded searches for quantiles. The normal inverse
uses Newton's method on the central probability or the log of the smaller
tail. A probability smaller than the floating-point range may round to zero.
An extreme quantile can exceed the numeric range. Large arrays of inverse
calls may reach the expression's work limit.

### Two-sided confidence intervals

Both calls return `[lower,upper]` and default to 0.95 confidence. A supplied
confidence level must lie strictly between zero and one.

* `meanci(data [,confidence])` uses Student's t with n − 1 degrees of
  freedom. Use at least two independent observations. The usual small-sample
  model assumes a normal population.
* `propci(k,n [,confidence])` uses the Wilson score interval for k successes
  in n independent Bernoulli trials, including k = 0 and k = n. Both
  counts are integers and 1 ≤ n ≤ 1,000,000,000.

## Payments and loan schedules

Use signed cash flows from one point of view. A borrower receives positive
principal and pays negative installments. Enter rates as decimals for the
same period as the payments. For a nominal annual rate of 6% paid monthly,
use `0.06/12`. Rates must be greater than −1.

```text
monthly = 0.06/12
pmt(monthly,60,24000)
ipmt(monthly,1,60,24000)
ppmt(monthly,1,60,24000)
block(amort(monthly,60,24000),1,1,6,5)
```

| Expression | Unknown or output |
| --- | --- |
| `fv(rate,n,pmt [,pv,due])` | Signed future value |
| `pv(rate,n,pmt [,fv,due])` | Signed present value |
| `pmt(rate,n,pv [,fv,due])` | Level payment each period |
| `nper(rate,pmt,pv [,fv,due])` | Term in periods, possibly fractional |
| `rate(n,pmt,pv [,fv,due,guess])` | Periodic rate for a whole number of periods |
| `ipmt(rate,i,n,pv [,fv,due])`, `ppmt(rate,i,n,pv [,fv,due])` | Interest or principal component of payment i, starting at 1 |
| `amort(rate,n,pv [,fv,due])` | Rows of payment number, total payment, interest component, principal component and closing balance |

Omitted present and future values are zero. `due=0` means payment at the
end of each period and is the default. `due=1` moves each payment to the
start. For nonzero rate r the functions use the equation

```text
pv*(1+r)^n + pmt*(1+r*due)*((1+r)^n-1)/r + fv = 0
```

At zero rate the equation becomes `pv + n*pmt + fv = 0`. Terms supplied
as n must be positive and at most 1,000,000,000. Schedules and individual
payment components require whole periods. A full schedule holds up to
13,107 payments. Balances use unrounded payments. The closing balance
is measured just after each payment. With payments in advance, the first
interest component is zero and the final closing balance accrues for one
more period before reaching `-fv`. For an interest-only loan paid at
period end, set `fv` to `-pv`. Each principal component is zero and the
closing balance stays at `pv`.

## Cash flows and returns

**The first cash flow is at time zero.** To discount receipts starting
one period from now, include a leading zero. Include the initial cost
as a negative first value when calculating project returns.

```text
cashflows = [-10000,3000,4100,5200]
npv(0.08,cashflows)
irr(cashflows)
mirr(cashflows,0.07,0.05)
xirr(cashflows,[0,292,705,1100])
```

| Expression | Interpretation |
| --- | --- |
| `npv(rate,flows,...)` | Sum of cash flow t divided by (1 + rate)^t, starting at t = 0. Additional arguments extend the series |
| `irr(flows [,guess])` | Periodic rate where net present value is zero |
| `xnpv(rate,flows,days)`, `xirr(flows,days [,guess])` | Dated equivalents with an annual rate. Use strictly increasing day numbers. Time is elapsed days from the first date divided by 365, up to 1,000,000,000 years |
| `mirr(flows,finance,reinvest)` | Discount outflows at the finance rate and grow inflows at the reinvestment rate. Return the compound rate connecting the two amounts over n − 1 periods |
| `duration(rate,flows)` | Present-value-weighted mean payment time for nonnegative flows with at least one inflow |
| `cagr(start,end,periods)` | Compound growth per period. Start and periods must be positive. A zero ending value gives −1 |
| `effect(nominal,frequency)`, `nominal(effective,frequency)` | Convert annual rates for the given number of compounding periods per year |
| `realrate(rate,inflation)` | Inflation-adjusted return, (rate − inflation)/(1 + inflation) |
| `drawdown(values)` | Largest fractional decline from a previous peak. Start with a positive portfolio value and use nonnegative values throughout |
| `sharpe(returns [,riskfree,frequency])` | Mean period return less the constant period risk-free rate, divided by sample standard deviation and multiplied by √frequency. Defaults are 0 and 1 |

Frequencies are integers from 1 through 1,000,000,000. In `effect`, the
nominal rate divided by frequency must exceed −1. In `nominal`, the
effective annual rate must exceed −1. For daily returns,
`sharpe(returns,0.0001,252)` assumes 252 trading days per year. The
sample must contain at least two distinct returns.

`irr`, `xirr`, `mirr` and `rate` require both positive and negative net
flows. With exactly two nonzero flows, `irr` and `xirr` compute the
compound rate directly from their magnitudes and the elapsed time between
them. Intermediate zeros still count toward the elapsed time.

The iterative rate functions start at a guess of 0.1 unless supplied.
Guesses must exceed −1. The search expands around the guess in log(1 + rate)
and narrows an interval containing a sign change. Cash flows that change
sign several times can admit several rates. Changing the guess can select
a different root. Close roots and roots that only touch zero can be missed.
When a nonzero ending value implies a rate so close to −1 that it rounds
to −1, Meridian reports a range error.
