# Complex domain coloring

`:domain` draws a complex function over a square in the complex plane
and saves a standalone PNG. Each pixel represents an input z. Its hue and
lightness show the direction and size of the output.

```text
:domain FILE.png ; EXPR [; radius [; pixels]]
```

Choose a new UTF-8 filename for each image. Spaces are allowed. Use double
quotes around paths containing semicolons or unmatched brackets. The
brackets above indicate optional fields.

```text
:domain wheel.png ; z
:domain roots.png ; (z^3-1)/(z^3+1) ; 2 ; 600
:domain "branch cut.png" ; sqrt(z) ; 3 ; 801
:domain periodic.png ; exp(z) ; 2*pi ; 960
```

The first image gives a reference color wheel. In the second, the three
zeros and three poles alternate around the unit circle. The third shows
the change in color across the principal square root's branch cut. In
the last image, moving vertically by 2π repeats the colors.

## Choose a view

- **Expression** — Use `z` as the complex input. The expression must return
  one dimensionless real or complex number. It may reference session values
  or call user functions such as `f(z)`. A saved variable named `z` is
  temporarily hidden during sampling and remains unchanged.
- **Radius** — The default is 2. Each axis covers −radius to +radius,
  centered on zero. Positive real values lie to the right and positive
  imaginary values above the center. Enter a positive finite real value
  or an expression such as `pi/2`. At extremely small radii, adjacent
  pixel centers must still be distinguishable in double precision.
- **Pixels** — The image defaults to 640 by 640 pixels. Choose an integer
  from 96 through 1536 for the length of each side. Supply the radius
  first when specifying a resolution.

To inspect a feature near a particular point, shift the input and choose
a smaller radius. For instance, `:domain detail.png ; (z+1)^3-1 ; 0.25`
places the root at 1 of the original cubic in the center of the view.

## Read the image

The hue follows the argument of the **output** around a continuous wheel.
These directions describe the value of the expression at a pixel.

| Direction | Hue |
| --- | --- |
| Positive real | Red |
| Positive imaginary | Lime |
| Negative real | Cyan |
| Negative imaginary | Violet |

Small magnitudes are dark and large magnitudes approach white. Dark contour
lines follow powers of two in magnitude. A bright rim marks magnitude one.
Finer lines trace 30-degree phase intervals. The renderer adjusts line width
to local changes and fades contours where they would be too dense to read.
An exactly constant field gives a solid color.

For a meromorphic function, colors wind around an isolated zero in one
direction and around a pole in the opposite direction. A double zero takes
the wheel through two full turns as you circle it once. A dark center with
multiple turns can make a repeated root easier to spot.

Gray hatching indicates samples where evaluation failed, such as division
by zero. The command reports the gap count and a short color legend.
The PNG description records the view radius, angle mode, gap count and
color conventions.

## Sampling and limits

Meridian samples each pixel at its center. An odd side length places one
sample exactly at zero. With an even side length the origin lies between
four samples. A pole at an exact sample can produce a gray point surrounded
by light colors. Very fine details can fall between samples.

The phase wheel stays fixed across angle modes. Trigonometric expressions
still follow the session's angle mode. Random functions are unavailable
in the expression, radius and pixel count. Normal expression and computation
limits apply to the whole render. Halving the side length cuts the number
of pixels by a factor of four. An expression with no reference to `z` is
evaluated once for the whole image.

The renderer evaluates the image before opening the file. A fatal error,
an invalid result type or a view with no valid samples prevents creation.
Existing files are preserved. A storage failure during writing can leave
an incomplete new file. The output uses 8-bit sRGB with uncompressed
DEFLATE blocks, about three bytes per pixel plus a small header and
scanline overhead.
