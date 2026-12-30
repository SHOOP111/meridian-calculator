# Exact fractions and large integers

Use `:exact` when the digits in an expression matter. Meridian reads each
literal as a rational number and keeps the fraction in lowest terms. The
denominator is always positive. Whole numbers appear without a denominator.

| Command | Result |
| --- | --- |
| `:exact 0.1 + 0.2` | `3/10` |
| `:exact 1e100 + 1 - 1e100` | `1` |
| `:exact 0.1(6) + 1/3` | `1/2` |
| `:exact choose(52,5)` | `2598960` |
| `:exact (-8/27)^(-2/3)` | `9/4` |
| `:exact best(3.141592653589793, 1000)` | `355/113` |

Each command takes a self-contained expression. Use the literals, operators
and functions below. Session variables, `ans`, units, matrices and complex
values belong to Meridian's general expression language. Enter `:exact`,
`:exact -h` or `:exact --help` for a compact reference.

To inspect a value already stored in the general evaluator, use
[`:bits expression`](programmer.md). Its **Exact** line gives the stored
binary64 value as an expression you can paste into `:exact`.

## Choose a display

```text
:exact [-p N | -r | -b B | -c] expression
```

Choose at most one option. Separate the option, its unsigned decimal argument
if any, and the expression with spaces.

| Option | Example | Result |
| --- | --- | --- |
| Default fraction | `:exact 1.25 / 3` | `5/12` |
| Fixed decimal places | `:exact -p 6 22/7` | `3.142857` |
| Repeating decimal | `:exact -r 1/28` | `0.03(571428)` |
| Numerator and denominator in base B | `:exact -b 16 255/32` | `0xFF/0x20` |
| Simple continued fraction | `:exact -c 355/113` | `cf(3,7,16)` |

`-p N` rounds the final value to exactly N decimal places, including trailing
zeros. An exact tie goes to the neighbor with an even last digit. For example,
`:exact -p 2 1/8` gives `0.12` and `:exact -p 2 3/8` gives `0.38`. Zero
has no minus sign. Try `:exact -p 80 1/7` for a longer expansion.

Use `round` inside the expression to round at a specific step. For example,
`:exact -p 2 (1/3)*3` displays `1.00`. Rounding each third first with
`:exact round(1/3,2)*3` gives `99/100`.

`-r` prints a terminating decimal when possible. Otherwise parentheses mark
the shortest repeating block. If the full expansion exceeds the limit,
Meridian reports an error. Use `-p N` to request a rounded value.

`-b B` accepts bases 2 through 36. It labels each component with its base,
using plain decimal for base 10. The fraction, repeating decimal, base and
continued fraction formats all use valid input syntax. Wrap a fraction in
parentheses when using the entire value as a power's base or as a divisor.

## Write numbers

| Form | Examples | Meaning |
| --- | --- | --- |
| Decimal | `1_000`, `.125`, `5.` | An integer or finite decimal |
| Scientific | `6.25e-2`, `1E+30` | A decimal multiplied by a power of ten |
| Repeating | `0.(3)`, `0.1(6)`, `1.2(34)e2` | Digits in parentheses repeat forever |
| Binary, octal, hexadecimal | `0b1010`, `0o77`, `0xA.8` | Values 10, 63 and 21/2 |
| Any base from 2 to 36 | `36#Z`, `2#0.(01)` | Values 35 and 1/3 |

Use a period for the radix point in every base. A recurring block must
directly follow the point or the fractional digits. For example, `0.(9)`
equals 1. Use `*` for multiplication, as in `1.2 * (3 + 4)`.

Digits A through Z have values 10 through 35. Either letter case works.
Underscores can separate adjacent digits, including exponent digits. Write
the base before `#` in plain decimal. The `e` or `E` exponent suffix applies
only to unprefixed decimals. In `0x1E`, the E is a hexadecimal digit.

## Operators

Parentheses control grouping. These rows run from strongest binding to
weakest. Binary operators group from the left except for powers.

| Operators | Meaning | Example |
| --- | --- | --- |
| `!`, `!!` | Factorial and double factorial | `7!!` is `7*5*3*1` |
| `^` | Right-associative power | `2^3^2` is `2^(3^2)` |
| Unary `+`, `-` | Sign | `-2^2` is `-4` and `2^-3` is `1/8` |
| `*`, `/`, `//`, `%` | Product, quotient, floor division and remainder | `-7//3` is `-3` and `-7%3` is `2` |
| `+`, `-` | Addition and subtraction | `1/2 - 1/3` is `1/6` |

For a nonzero divisor `b`, `a//b` equals `floor(a/b)`. The remainder
`a%b` equals `a - b*(a//b)`. A nonzero remainder has the divisor's sign.
Both operations accept fractions. Outside `:exact`, Meridian's regular
`%` operator uses a quotient truncated toward zero.

Write `(3!)!` for two successive factorials. The adjacent pair of
exclamation marks in `3!!` means double factorial.

## Functions

Function names are case-insensitive. Supply arguments in parentheses and
separate them with commas.

| Function | Result |
| --- | --- |
| `num(x)`, `den(x)` | Signed numerator and positive denominator after reduction |
| `inv(x)` | Reciprocal of a nonzero number |
| `abs(x)`, `sign(x)` | Magnitude and sign. The sign is -1, 0 or 1 |
| `cmp(a,b)` | -1 when a is smaller, 0 for equal values and 1 when a is larger |
| `floor(x)`, `ceil(x)`, `trunc(x)` | Round down, up or toward zero to an integer |
| `frac(x)` | `x - floor(x)`, from 0 inclusive to 1 exclusive |
| `round(x)`, `round(x,p)` | Round to an integer or p decimal places, ties to even. Negative p rounds to tens, hundreds and so on |
| `mod(a,b)` | Same as `a%b` |
| `min(x,...)`, `max(x,...)` | Smallest or largest of one or more values |
| `sum(x,...)`, `prod(x,...)`, `mean(x,...)` | Sum, product or arithmetic mean of one or more values |
| `gcd(a,b,...)`, `lcm(a,b,...)` | Nonnegative greatest common divisor or least common multiple of two or more integers |

The GCD of all zeros is zero. An LCM with any zero argument is zero.

### Powers and roots

| Function | Result |
| --- | --- |
| `pow(x,y)` | Same as `x^y` |
| `sqrt(x)`, `cbrt(x)`, `root(x,k)` | Exact square, cube or k-th root |
| `isqrt(n)`, `iroot(n,k)` | Floor of the square or k-th root of a nonnegative integer |

For a reduced exponent `p/q`, Meridian takes the exact q-th root first and
then raises it to the signed integer power p. Negative inputs allow odd
root degrees. An even root returns the nonnegative value for a nonnegative
input. The convention is `0^0 = 1`. A negative power of zero is undefined.

For example, `sqrt(81/121)` gives `9/11` and `isqrt(99)` gives `9`.
`sqrt(2)` reports an irrational root even with `-p`. Use Meridian's regular
expression evaluator for an approximate square root.

### Counting and sequences

| Function | Result |
| --- | --- |
| `fact(n)`, `dfact(n)` | Factorial and double factorial for nonnegative integers. Both give 1 at zero |
| `choose(n,k)`, `binom(n,k)` | Number of unordered selections of k objects from n |
| `perm(n,k)` | Number of ordered selections of k objects from n |
| `catalan(n)` | `choose(2*n,n)/(n+1)` for nonnegative integers |
| `fib(n)`, `lucas(n)` | Fibonacci and Lucas numbers at a signed integer index |

Selections use distinct objects without replacement and require integer
arguments with `0 <= k <= n`. Fibonacci numbers start with 0 and 1. Lucas
numbers start with 2 and 1. Both sequences use the same sum recurrence
forward and the corresponding subtraction recurrence backward.

### Continued fractions and approximation

`cf(a,b,c)` evaluates `a + 1/(b + 1/c)`. This pattern extends to any
supported number of terms. The first term can be any integer and subsequent
terms must be positive integers. The `-c` format uses floor division, so
`:exact -c -3/2` gives `cf(-2,2)`.

`best(x,d)` finds the closest rational to x with a positive denominator at
most d. Supply a positive integer for d. Equal absolute errors favor the
smaller denominator, then the smaller magnitude. For example, limiting the
denominator of `3.141592653589793` to 10 gives `22/7`. Raising it to 1000
gives `355/113`.

## Limits and diagnostics

Limits apply to each command, including intermediate calculations. A short
answer can still require large intermediate values.

| Resource | Limit |
| --- | --- |
| Input line | 16,384 bytes |
| Reduced numerator or denominator | 18,432 decimal digits each |
| Decimal literal exponent | Absolute value up to 18,432 |
| `-p` and magnitude of the `round` place count | 10,000 places |
| `-r` | 10,000 fractional digits including one full repeating block |
| Expression parser | 64 active levels including signs, nested calls and right operands |
| Arguments per function or terms in `-c` | 256 |
| Continued fraction search in `best` | 4,096 steps |
| Root degree | 1 through 64 |
| Reduced exponent p/q for bases other than 0 and ±1 | Magnitude of p up to 100,000 and q up to 64 |
| Factorial arguments, absolute sequence indices and Catalan index | 100,000 |
| Selection count | 100,000 for `perm`. For `choose` the limit applies to `min(k,n-k)` |

Meridian also budgets 32 MiB of temporary storage and 64 million units of
estimated arithmetic work per exact command. These bounds can take effect
before a digit or index limit. Very large results can exceed the length of
a new input line. Error positions in Studio and the terminal count UTF-8
bytes from 1 at the start of the complete input, including leading spaces,
`:exact` and any display option.

## Implementation

The C17 module in [src/exact.c](../src/exact.c) stores a sign and groups
of nine decimal digits. Products use 64-bit accumulators and skip low
groups of zeros from decimal shifts. Long division normalizes the leading
divisor digit and corrects trial quotients. Division and GCD calculations
reuse scratch buffers throughout a command. Multiplication cancels common
factors across fractions before multiplying. Addition uses the least common
denominator and reduces the remaining shared factor.

All arithmetic, root decisions and rounding use integers. Large integer
roots start with an upper bound from the leading digits and converge by
Newton iteration. Exact roots are raised back to their original power to
confirm equality. For decimal expansions, the powers of 2 and 5 in the
reduced denominator determine the length of the nonrepeating prefix.
Meridian computes that prefix in a single division, then saves one
remainder to detect the shortest repeating block. Each command owns its
temporary memory and releases it together on success or error.
