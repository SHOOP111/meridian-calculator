# Programmer tools

Use `:bits expression` to inspect the result of a regular Meridian
expression. Variables and functions work here. The result must be a finite,
real, dimensionless scalar. Enter `:bits`, `:bits -h` or `:bits --help` for
a short guide.

| Command | What to look for |
| --- | --- |
| `:bits 0x1234_ABCD` | Byte order, a labeled bit diagram and the counts of set and zero bits |
| `:bits -1` | All 32 bits set, with the unsigned value 4294967295 |
| `:bits 0x3FC00000` | The same 32 bits represent the integer 1069547520 and the binary32 value 1.5 |
| `:bits 0.1` | The exact stored value, `3602879701896397 * 2^-55` |
| `:bits bitsf64(0,1)` | The smallest positive binary64 subnormal, `2^-1074` |

For an integer in the supported word range, the first panel interprets its
32 bits as unsigned, signed and binary32 data. The counts show how many bits
are set or clear across the whole word, followed by the lengths of the leading
and trailing runs of zeros. The **As binary32** line
reads the word as an IEEE 754 encoding. For instance, `0x3FC00000` decodes
to 1.5.

The **IEEE 754 binary64** panel describes the numeric result of the whole
expression. It shows the stored value, hexadecimal encoding, sign, exponent
and 52 fraction bits. The **Exact** line gives the same value as an integer
times a power of two. Paste that line's expression into
[`:exact`](exact.md) to see the corresponding fraction. The last two rows
show how rounding the numeric value to binary32 and binary16 would affect it.
Decimal readings in this panel use up to 17 significant digits independently
of the regular display precision.

## Working with 32-bit words

Word arguments accept integers from -2147483648 through 4294967295.
Negative inputs use their two's complement bit pattern, so `-1` and
`0xFFFF_FFFF` describe the same word. Word results are unsigned unless you
request a signed interpretation with `i32` or `signext`.

Write binary, octal and hexadecimal literals with `0b`, `0o` and `0x`.
Underscores can separate digits. To see a result in several bases at once,
put `:bits` before the expression. For larger integers and bases 2 through
36, use [`:exact -b`](exact.md).

### Logic and movement

Use `a & b` for bitwise AND, `a | b` for bitwise OR and `~a` to complement
all bits. Use `bxor(a,b)` for exclusive OR. Meridian reserves `^` for powers.
The shift operators `a << n` and `a >> n` correspond to `shl` and `shr`.
Shift and rotation counts run from 0 through 31.

| Function | Operation |
| --- | --- |
| `band(a,b)`, `bor(a,b)`, `bxor(a,b)` | Pairwise AND, OR or exclusive OR |
| `bnot(x)` | Flip every bit |
| `shl(x,n)`, `shr(x,n)` | Shift left or right, discard bits leaving the word and fill with zeros |
| `sar(x,n)` | Shift right, copying bit 31 into the vacated positions |
| `rol(x,n)`, `ror(x,n)` | Rotate left or right, bringing displaced bits back at the opposite end |
| `popcnt(x)` | Count set bits |
| `clz(x)`, `ctz(x)` | Count leading or trailing zeros, returning 32 for an all-zero word |
| `bitlen(x)` | Width of the unsigned value in bits. Zero has width 0 |
| `bitrev(x)` | Reverse all 32 bits |
| `bswap(x)` | Reverse the four bytes while keeping the bit order inside each byte |
| `u32(x)`, `i32(x)` | Interpret the same word as unsigned or signed |

For example, `rol(0x80000001,1)` gives 3. To see a signed result after an
arithmetic right shift, use `i32(sar(-8,2))`, which gives -2.

### Bits and fields

Count bit positions from the right, starting at 0. A field starts at i and
extends toward the more significant bits. Its width w must be at least 1
and at most `32-i`.

| Function | Operation |
| --- | --- |
| `btest(x,i)` | Read one bit as 0 or 1 |
| `bset(x,i)`, `bclear(x,i)`, `btoggle(x,i)` | Return a word with bit i set, cleared or flipped |
| `bmask(i,w)` | Make a word with ones exactly in the selected field |
| `bfield(x,i,w)` | Extract the field as an unsigned integer aligned to bit 0 |
| `bput(x,i,w,v)` | Replace the field. The unsigned value of v must fit in w bits |
| `signext(x,w)` | Interpret the low w bits as a signed two's complement integer, for w from 1 to 32 |

A sensor might store a signed 12-bit sample below four status bits. For a
reading of `0xAFFC`, `bfield(0xAFFC,12,4)` gives status 10. The sample
`signext(0xAFFC,12)` is -4. Use `bput(0xAFFC,12,4,3)` to change the status
to 3 and preserve the sample.

### Packing bytes

`pack8` accepts one to four integer bytes in the range 0 through 255, either
as separate arguments or as one row or column vector. The first byte is
the most significant. `unpack8(x)` returns a row of four bytes in this
order. Use `unpack8(x,n)` for just the low n bytes, where n is 1 through 4.

```text
rgb = pack8(26,127,203)
:bits rgb
unpack8(bput(rgb,8,8,200),3)
```

The packed color is `0x1A7FCB`. The last expression replaces its green
component and returns the row `[26, 200, 203]`.

## Floating-point encodings

The conversion functions operate on the finite binary64 values used by
Meridian. The following encodings are written in hexadecimal to make field
boundaries easier to see.

| Format | Exponent bits | Fraction bits | Encoding of 1.5 |
| --- | --- | --- | --- |
| binary16 | 5 | 10 | `0x3E00` |
| binary32 | 8 | 23 | `0x3FC00000` |
| binary64 | 11 | 52 | `0x3FF8000000000000` |

| Function | Result |
| --- | --- |
| `f16(x)`, `f32(x)` | Value rounded directly to binary16 or binary32, with ties to even |
| `f16bits(x)`, `f32bits(x)` | Unsigned encoding of that rounded value |
| `bitsf16(bits)` | Decode an integer from 0 through 65535 as binary16 |
| `bitsf32(bits)` | Decode a 32-bit word as binary32 |
| `f64bits(x)` | Row of two unsigned 32-bit words, high word first |
| `bitsf64(hi,lo)` | Decode two words as binary64. A two-entry vector also works |
| `nextup(x)`, `nextdown(x)` | Adjacent larger or smaller finite binary64 value |
| `ulp(x)` | Value of the last significand bit at the magnitude of x |

The two-word representation preserves every binary64 bit. For example,
`bitsf64(0x3FF80000,0)` gives 1.5, and `bitsf64(f64bits(x))` recovers x.
Use `at(f64bits(x),1)` for the high word and `at(f64bits(x),2)` for the low
word. The order is independent of the machine's byte order.

The gaps above and below a power of two can differ. At 1, `nextup(1)-1`
equals `ulp(1)`, or `2^-52`, while `1-nextdown(1)` equals `2^-53`.
At zero and throughout the subnormal range, `ulp(x)` is `2^-1074`.

Decoding preserves signed zero. To inspect negative zero directly, enter
`:bits bitsf32(0x80000000)`. Patterns for infinities and NaNs appear as
labels in the word display and cause an error in numeric decoding
functions. An unavailable finite neighbor or a conversion that rounds
beyond the target format's finite range also causes an error.

The [implementation](../src/programmer.c) uses integer fields and scaling
by powers of two. It requires a binary64 `double` with subnormal support for
floating-point inspection. The narrower formats use one rounding step from
the original binary64 value.
