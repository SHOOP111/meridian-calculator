# Quantities and conversions

Attach a unit to a scalar in brackets and put the desired display unit after `->`.
Meridian converts the whole expression to the left of the arrow. Parentheses
let you convert one part of a longer calculation.

| Expression | Meaning |
| --- | --- |
| `5[ft] + 8[in] -> cm` | A height of 172.72 cm |
| `9.81[m/s^2] * 2[s] -> km/h` | A change in speed of 70.632 km/h |
| `500[mL] / 2[min] -> L/h` | A flow of 15 L/h |
| `2[kWh] / 30[min] -> kW` | An average power of 4 kW |
| `12[V] / 4[ohm] -> A` | A current of 3 A |
| `25[%] * 240[W]` | A quarter of the power, 60 W |
| `sqrt(9[cm^2]) -> cm` | A side length of 3 cm |
| `sin(30[deg])` | The sine of an explicit angle, 0.5 |
| `32[degF] -> degC` | A temperature of 0 °C |
| `18[deltaF] -> deltaC` | A temperature difference of 10 °C |
| `1[GiB] -> MB` | 1,073.741824 decimal megabytes |

Use `:units` for the full catalog. A filter such as `:units pressure` searches
symbols, aliases, names and quantities without regard to case. If the filter is
also a unit expression, Meridian shows its conversion formula. Try
`:units km/h`, `:units degF` or `:units MiB/s`. Use `:units prefixes`
to see the full prefix names and factors.

## Writing units

- Symbols are case-sensitive. `m` means metre, `M` means molar, `s` means
  second and `S` means siemens. Many names also have full spellings such as
  `meters`, `metres`, `kilometres` and `milliseconds`.
- Multiply units with `*`, a space, `·`, `⋅` or `×`. Write `m s` for
  metre-seconds. The single symbol `ms` means milliseconds. Thin spaces,
  nonbreaking spaces and narrow nonbreaking spaces from typeset formulas
  also work as separators.
- Products and quotients group from the left. Write `J/(mol*K)` for joules
  per mole per kelvin. Writing `J/mol*K` would multiply by kelvins. You can
  also divide units with `÷`, `∕` or `⁄`.
- Powers apply to the preceding symbol or group. `cm^2` and `cm**2` both
  square the entire centimetre. `m/s^2`, `m s^-2` and `m·s⁻²` describe
  the same acceleration.
  Use `(m/s)^2` to square both parts.
- Use integer powers inside brackets. Fractional powers of quantities are
  allowed when every resulting dimension has an integral exponent.
- The unit `1` represents a pure number. Use `1/s` for inverse seconds.
  Write numerical factors outside brackets.

## How arithmetic chooses a display

Meridian stores magnitudes in coherent units. It tracks length, mass, time,
electric current, temperature, amount of substance, luminous intensity,
angle and data separately. Their base units are `m`, `kg`, `s`, `A`, `K`,
`mol`, `cd`, `rad` and `bit`. Addition and conversion require matching
dimensions.

Scaling a quantity preserves its display, so `2 * 5[cm]` gives 10 cm.
When dimensions cancel, `1[m] / 1[cm]` gives the number 100. Other
products and powers normally use coherent units, with familiar names such
as `N`, `Pa` and `W`. An explicit conversion chooses the label you want.
For example, torque and energy have the same dimensions. Use
`12[N] * 0.5[m] -> N*m` to express the result as torque.

The symbols `%`, `permille` or `‰`, `bp`, `ppm`, `ppb` and `ppt` scale
dimensionless quantities by 10⁻², 10⁻³, 10⁻⁴, 10⁻⁶, 10⁻⁹ and 10⁻¹²,
respectively. For example, `0.125 -> %` expresses a ratio as 12.5 percent.

### Reading a value without its unit

Use `value(x)` to read a measurement in its display unit. Use `si(x)` to
read the magnitude in coherent units. Both return an unlabelled scalar.
For example, `value(250[m] -> cm)` returns 25,000 and `si(250[m] -> cm)`
returns 250. Similarly, `value(25[%])` returns 25 and `si(25[%])` returns
0.25. Neither function rounds to the session's display precision.

Only scalars can carry units. When building a matrix from measurements,
convert every entry to the same unit before calling `value`, or use `si`
on each entry.

### Functions and operators

Compatible inputs may use different scales. Meridian converts them to
coherent magnitudes for calculation. When the result carries dimensions,
`hypot`, `clamp`, `lerp` and `mod` keep the display unit of the first input.

| Expression | Result | Meaning |
| --- | --- | --- |
| `hypot(3[m], 400[cm])` | `5[m]` | Length of a vector with real coordinates |
| `clamp(135[cm], 0[m], 1[m])` | `100[cm]` | Nearest value within the bounds |
| `lerp(2[m], 350[cm], 0.5)` | `2.75[m]` | Midpoint of two lengths |
| `fma(3[m/s], 4[s], 25[cm])` | `12.25[m]` | Multiply and add with a single rounding of the coherent result |
| `-25[cm] % 1[m]` | `-25[cm]` | Remainder with the sign of the dividend |
| `mod(-25[cm], 1[m])` | `75[cm]` | Modulo with the sign of the divisor |
| `near(1[m], 100[cm])` | `1` | Two measurements agree within tolerance |
| `ftom(0.44[kHz])` | `69` | MIDI note number for A4 |

For `fma(x, y, z)`, the dimensions of `x*y` must match those of `z`.
For `near(a, b, tol)`, the tolerance is dimensionless and defaults to
`1e-12`. Meridian compares the magnitude of the difference with
`tol * max(1, abs(a), abs(b))` using coherent magnitudes. For a fixed
absolute tolerance, write an explicit comparison such as
`abs(1[m] - 99.9[cm]) <= 2[mm]`.

### Temperature

Use `degC` or `°C` and `degF` or `°F` for real-valued readings. Their zero points
differ from absolute zero. Meridian applies the scale and then the offset
when converting to kelvins. Use `K` for kelvins and `degR` for degrees Rankine.

For differences, `deltaC` and `deltaF` also accept `Δ°C` and `Δ°F`.
One `deltaC` equals 1 K and one `deltaF` equals 5/9 K. An offset unit cannot
enter a product, quotient or nontrivial power. Convert the reading to kelvins
first, as in `(20[degC] -> K) * 2`. For a rate of change, write
`18[deltaF/h] -> K/h`. The electrical symbols `C` and `F` mean coulomb and
farad. Their prefixed forms `dC` and `dF` retain those electrical meanings.

Subtracting two offset readings gives an interval in the first reading's
scale, so `68[degF] - 10[degC]` gives `18[deltaF]`. Add an interval to
a reading with `20[degC] + 18[deltaF]` to get `30[degC]`. Adding two
offset readings is undefined. To find their midpoint, use
`lerp(10[degC], 68[degF], 0.5)`.

### Angles and rotations

Explicit angles use their own unit regardless of the session's angle mode.
One `turn` or `rev` equals 360 `deg`, 400 `grad` or 2π `rad`. Each degree
contains 60 `arcmin` or 3,600 `arcsec`. A steradian (`sr`) is a square
radian, and `cd*sr` gives lumens.

The circular functions accept either a number in the session's angle mode
or an explicit angle. The unnormalized `sinc(x)` uses radians for bare
numbers and converts explicit angles to radians. Thus `sinc(180[deg])`
is zero in every mode.

Angular speed carries an angle dimension. `60[rpm] -> rad/s` expresses
one revolution per second as 2π radians per second. Divide by one turn
to get a frequency, as in `60[rpm] / 1[turn] -> Hz`.

## Prefixes

The catalog marks units that accept SI prefixes. Apply one prefix to
the symbol or spell out both parts. For mass, attach prefixes to `g`,
as in `mg` or `micrograms`. The micro prefix accepts `u`, `µ` and `μ`.
Exact symbols take priority over prefix splits.

| SI symbols, in order | Powers of ten |
| --- | --- |
| `q r y z a f p n u m` | −30, −27, −24, −21, −18, −15, −12, −9, −6, −3 |
| `c d da h` | −2, −1, 1, 2 |
| `k M G T P E Z Y R Q` | 3, 6, 9, 12, 15, 18, 21, 24, 27, 30 |

Data uses `bit` or `b` for bits and `B` for eight-bit bytes. Decimal `kB`
and `KB` both mean 1,000 bytes. The binary prefixes `Ki Mi Gi Ti Pi Ei Zi Yi`
represent 2¹⁰ through 2⁸⁰ in steps of ten powers. They work with bits,
bytes and their rates. Thus `1[MiB]` is 1,048,576 bytes and
`1[MBps] -> Mbps` gives 8 megabits per second.

## Reference conventions

| Family | Symbols and definitions |
| --- | --- |
| Length | `in` is 25.4 mm. `ft`, `yd` and `mi` use the international foot of 0.3048 m. The historical US survey foot is `ftUS`. A nautical mile (`nmi`) is 1,852 m. |
| Area | `ha` is 10,000 m². An `acre` contains 43,560 square international feet. |
| Volume | `L` and `l` both mean litre. `gal`, `qt`, `pt`, `cup`, `floz`, `tbsp` and `tsp` use US liquid measures. A US gallon is 3.785411784 L. An imperial gallon (`galUK`) is 4.54609 L. Use `ptUK` and `flozUK` for imperial pints and fluid ounces. |
| Cooking | `cupMetric`, `tbspMetric` and `tspMetric` represent 250, 15 and 5 mL. |
| Mass | `lb` is 0.45359237 kg. `oz` is an avoirdupois ounce and `ozt` is a troy ounce. `ton` is 2,000 lb, `longton` is 2,240 lb and `t` is 1,000 kg. |
| Time and astronomy | `d` is 86,400 s. A Julian year (`yr`) is 365.25 days. `ly` uses this year and the speed of light in vacuum. `au` is 149,597,870,700 m and `pc` is 648,000/π au. |
| Motion and force | `kn` is one nautical mile per hour. `g0` is standard gravity, 9.80665 m/s². `lbf` and `kgf` are forces under standard gravity. `g` is the gram. |
| Pressure | `atm` is 101,325 Pa. `Torr` is 1/760 atm. Conventional `mmHg` is 133.322387415 Pa. Water-column units use 1,000 kg/m³ and standard gravity. |
| Energy | `cal` is the thermochemical calorie, 4.184 J. `Cal` is one `kcal`. `BTU` uses the International Table value. `Wh` is 3,600 J. |
| Power | `hp` is mechanical horsepower, 550 ft·lbf/s. `PS` is metric horsepower, 75 kgf·m/s. |
| Electrical | `ohm` and `Ω` mean resistance. `S` is conductance. `Ah` measures charge and `Wh` measures energy. |
| Science | `M` means mol/L. `a0` (Bohr radius), `Da` (dalton) and `Eh` (hartree) use CODATA 2022 values. |

## Limits

Unit expressions support up to 95 UTF-8 bytes and 16 nested groups. Each
written power has magnitude at most 128. Every intermediate dimension
exponent must stay between −128 and 127. Unit scales must stay positive
and within the normal range of a C `double`. Floating-point rounding applies
to conversions. Meridian reports a range error when attaching a scale
would turn a nonzero component into zero. At the zero of an offset
temperature scale, display and `value` suppress tiny round-off residuals.

The conversion model uses a fixed scale and optional temperature offset.
Calendar months, exchange rates and logarithmic levels need additional
context. Dimensional compatibility alone cannot establish the physical
meaning of a quantity, such as whether a value in J/kg is a radiation dose.
