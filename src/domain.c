#include "engine.h"

#include <float.h>
#include <math.h>
#include <string.h>

/* A finite nonzero sample stores log2 magnitude and phase in turns. Use
   -infinity for an exact zero, and NaN for an undefined sample. */
typedef struct { double level, turn; } Sample;

typedef struct {
    const MdNode *expr;
    double radius;
    size_t pixels, gaps;
    size_t first_column;
    char first_error[MD_ERR_MAX];
} Plane;

static MdNode *parse_field(MdCtx *ctx, const char *input, const char *field) {
    size_t saved = ctx->source_offset;
    ctx->source_offset += (size_t)(field - input);
    MdNode *node = md_parse(ctx, field);
    ctx->source_offset = saved;
    return node;
}

static int option(MdCtx *ctx, const char *input, const char *field,
                  int pixels, Plane *plane) {
    MdMark mark = md_mark(ctx);
    MdNode *node = parse_field(ctx, input, field);
    MdValue value;
    size_t saved = ctx->pos;
    if (node) ctx->pos = node->pos;
    ++ctx->sampling;
    int ok = node && md_eval(ctx, node, &value);
    --ctx->sampling;
    if (ok && pixels) {
        long long n;
        ok = md_integer(ctx, &value, 96, 1536, &n);
        if (ok) plane->pixels = (size_t)n;
    } else if (ok) ok = md_real(ctx, &value, &plane->radius);
    ctx->pos = saved;
    md_rewind(ctx, mark);
    return ok;
}

static int sample_value(MdCtx *ctx, Plane *plane, Sample *sample) {
    MdMark mark = md_mark(ctx);
    MdValue value;
    int ok = md_eval(ctx, plane->expr, &value);
    if (ok && (value.data || !md_unit_plain(&value.unit))) {
        md_rewind(ctx, mark);
        return md_error_at(ctx, plane->expr->pos,
                           "Domain coloring needs a dimensionless scalar result.");
    }
    md_rewind(ctx, mark);
    if (!ok) {
        if (ctx->fatal) return 0;
        if (!plane->gaps) {
            memcpy(plane->first_error, ctx->error, sizeof(plane->first_error));
            plane->first_column = ctx->column;
        }
        ++plane->gaps;
        ctx->error[0] = 0;
        ctx->column = 0;
        *sample = (Sample){NAN, 0};
        return 1;
    }
    double re = creal(value.z), im = cimag(value.z);
    double scale = fmax(fabs(re), fabs(im));
    if (scale == 0) {
        *sample = (Sample){-INFINITY, 0};
        return 1;
    }
    /* At the ends of the double range, direct hypot can overflow or
       round a tiny modulus to just a handful of possible values. */
    if (scale < DBL_MIN || scale > DBL_MAX / 2)
        sample->level = log2(scale) + log2(hypot(re / scale, im / scale));
    else
        sample->level = log2(hypot(re, im));
    sample->turn = atan2(im, re) / (2 * MD_PI);
    return 1;
}

static int sample_row(MdCtx *ctx, Plane *plane, MdBinding *z,
                      const double *grid, size_t row, Sample *line) {
    double y = grid[plane->pixels - 1 - row];
    for (size_t j = 0; j < plane->pixels; ++j) {
        z->value.z = grid[j] + I * y;
        if (!sample_value(ctx, plane, line + j)) return 0;
    }
    return 1;
}

/* Measure local change in each direction. Across the phase seam take the
   shorter arc, so the negative real ray has no artificial discontinuity. */
static Sample variation(Sample middle, Sample a, Sample b) {
    Sample d = {0, 0};
    Sample neighbors[] = {a, b};
    for (int i = 0; i < 2; ++i) {
        if (!isfinite(neighbors[i].level)) continue;
        double diff = fabs(neighbors[i].turn - middle.turn);
        d.turn = fmax(d.turn, fmin(diff, 1 - diff));
        d.level = fmax(d.level, fabs(neighbors[i].level - middle.level));
    }
    return d;
}

/* A soft line of approximately constant width in screen pixels. Suppress
   contours of constant fields and fade closely spaced lines before aliasing. */
static double contour(double value, double step, double width) {
    if (step < 1e-10 || step >= 0.45) return 0;
    double distance = fabs(value - round(value)) / (step * width);
    if (distance >= 1) return 0;
    double t = 1 - distance * distance;
    double fade = fmin(1, (0.45 - step) / 0.25);
    return t * t * fade * fade * (3 - 2 * fade);
}

static unsigned char srgb(double linear) {
    if (!(linear > 0)) return 0;
    if (linear >= 1) return 255;
    double encoded = linear <= 0.0031308 ? 12.92 * linear
                                         : 1.055 * pow(linear, 1.0 / 2.4) - 0.055;
    return (unsigned char)(255 * encoded + 0.5);
}

/* A cyclic hue in Oklab keeps perceived brightness tied to magnitude.
   Convert through the D65 linear sRGB transform before encoding the PNG. */
static void color_wheel(double turn, double light, double chroma, unsigned char *rgb) {
    double angle = 2 * MD_PI * (turn + 1.0 / 15);
    double a = chroma * cos(angle), b = chroma * sin(angle);
    double l = light + 0.3963377774 * a + 0.2158037573 * b;
    double m = light - 0.1055613458 * a - 0.0638541728 * b;
    double s = light - 0.0894841775 * a - 1.2914855480 * b;
    l = l * l * l;
    m = m * m * m;
    s = s * s * s;
    rgb[0] = srgb( 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s);
    rgb[1] = srgb(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s);
    rgb[2] = srgb(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s);
}

static void paint(const Sample *prev, const Sample *line, const Sample *next,
                  size_t x, size_t y, size_t n, unsigned char *rgb) {
    Sample p = line[x];
    if (isnan(p.level)) {
        /* A neutral hatch distinguishes missing data from actual zeros. */
        unsigned char gray = (x + y) % 10 < 3 ? 74 : 56;
        rgb[0] = gray;
        rgb[1] = gray;
        rgb[2] = (unsigned char)(gray + 5);
        return;
    }
    if (!isfinite(p.level)) {
        rgb[0] = 4;
        rgb[1] = 5;
        rgb[2] = 8;
        return;
    }
    Sample dx = variation(p, x ? line[x - 1] : p, x + 1 < n ? line[x + 1] : p);
    Sample dy = variation(p, prev[x], next[x]);
    double level_step = hypot(dx.level, dy.level);
    double turn_step = hypot(dx.turn, dy.turn);
    int near_unit = fabs(p.level) < 0.5;
    double ring = contour(p.level, level_step, near_unit ? 2.1 : 1.25);
    double unit = near_unit ? contour(p.level, level_step, 1.25) : 0;
    double spoke = contour(12 * p.turn, 12 * turn_step, 0.95);
    double axis = contour(4 * p.turn, 4 * turn_step, 1.2);

    double level = p.level + 1.25;
    double tone = level / hypot(level, 4);
    double saturation = 1 - tone * tone;
    double ripple = sin(2 * MD_PI * p.level) * fmax(0, 1 - 3 * level_step);
    double light = 0.54 + 0.435 * tone + 0.022 * saturation * ripple;
    double chroma = 0.17 * saturation * (1 - fmin(0.45, turn_step));
    double ink = (0.19 * ring + 0.10 * spoke + 0.075 * axis) *
                 (0.2 + 0.8 * saturation);
    light *= 1 - ink;
    light += (0.97 - light) * (0.85 * unit);
    chroma *= (1 - 0.45 * ink) * (1 - 0.8 * unit);
    color_wheel(p.turn, light, chroma, rgb);
}

static int no_samples(MdCtx *ctx, const Plane *plane) {
    size_t pos = plane->first_column ? plane->first_column - 1 : SIZE_MAX;
    return md_error_at(ctx, pos, "No valid samples in this view. %s", plane->first_error);
}

static int render_constant(MdCtx *ctx, Plane *plane, unsigned char *raw) {
    Sample sample;
    ++ctx->sampling;
    int ok = sample_value(ctx, plane, &sample);
    --ctx->sampling;
    if (!ok) return 0;
    if (plane->gaps) return no_samples(ctx, plane);
    size_t n = plane->pixels, stride = 3 * n + 1;
    raw[0] = 0;
    paint(&sample, &sample, &sample, 0, 0, 1, raw + 1);
    for (size_t x = 1; x < n; ++x) memcpy(raw + 1 + 3 * x, raw + 1, 3);
    for (size_t y = 1; y < n; ++y) memcpy(raw + y * stride, raw, stride);
    return 1;
}

/* Keep three sample rows for adaptive contours. Store the finished RGB
   scanlines so evaluation can finish before any file is created. */
static int render(MdCtx *ctx, Plane *plane, unsigned char *raw) {
    size_t n = plane->pixels;
    if (!md_references(plane->expr, "z")) return render_constant(ctx, plane, raw);
    double *grid = md_alloc(ctx, n * sizeof(*grid));
    if (!grid) return 0;
    for (size_t j = 0; j < n; ++j) {
        grid[j] = plane->radius * ((2 * (double)j + 1 - (double)n) / (double)n);
        if (j && grid[j] <= grid[j - 1])
            return md_fail(ctx, "The radius is too small to distinguish adjacent pixels.");
    }
    Sample *prev = md_alloc(ctx, 3 * n * sizeof(*prev));
    if (!prev) return 0;
    Sample *line = prev + n, *next = line + n;
    MdBinding z = {"z", md_scalar(0), ctx->locals};
    ctx->locals = &z;
    ++ctx->sampling;
    int ok = sample_row(ctx, plane, &z, grid, 0, line);
    for (size_t y = 0; ok && y < n; ++y) {
        if (y + 1 < n && !sample_row(ctx, plane, &z, grid, y + 1, next)) {
            ok = 0;
            break;
        }
        *raw++ = 0; /* PNG filter type None */
        for (size_t x = 0; x < n; ++x) {
            paint(y ? prev : line, line, y + 1 < n ? next : line, x, y, n, raw);
            raw += 3;
        }
        Sample *old = prev;
        prev = line;
        line = next;
        next = old;
    }
    --ctx->sampling;
    ctx->locals = z.next;
    if (!ok) return 0;
    if (plane->gaps == n * n) return no_samples(ctx, plane);
    return 1;
}

/* The PNG encoder emits 8-bit truecolor scanlines. Each IDAT holds one
   stored DEFLATE block within a single zlib stream. */
typedef struct {
    FILE *fp;
    uint32_t crc[256];
} Png;

static void big_endian(unsigned char *bytes, uint32_t value) {
    bytes[0] = (unsigned char)(value >> 24);
    bytes[1] = (unsigned char)(value >> 16);
    bytes[2] = (unsigned char)(value >> 8);
    bytes[3] = (unsigned char)value;
}

static void crc_table(Png *png) {
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k)
            c = (c >> 1) ^ ((c & 1) ? UINT32_C(0xedb88320) : 0);
        png->crc[i] = c;
    }
}

static uint32_t update_crc(const Png *png, uint32_t state,
                           const void *data, size_t len) {
    const unsigned char *bytes = data;
    for (size_t i = 0; i < len; ++i)
        state = (state >> 8) ^ png->crc[(state ^ bytes[i]) & 255];
    return state;
}

static int chunk(Png *png, const char *type, const void *data, size_t len) {
    unsigned char header[8], trailer[4];
    big_endian(header, (uint32_t)len);
    memcpy(header + 4, type, 4);
    uint32_t crc = update_crc(png, UINT32_MAX, type, 4);
    crc = update_crc(png, crc, data, len);
    big_endian(trailer, crc ^ UINT32_MAX);
    return fwrite(header, 1, 8, png->fp) == 8 &&
           (!len || fwrite(data, 1, len, png->fp) == len) &&
           fwrite(trailer, 1, 4, png->fp) == 4;
}

static int image_data(Png *png, const unsigned char *raw, size_t bytes,
                      unsigned char *block) {
    uint32_t a = 1, b = 0;
    size_t pos = 0;
    while (pos < bytes) {
        unsigned char *p = block;
        if (!pos) {
            *p++ = 0x78;
            *p++ = 0x01;
        }
        size_t remaining = bytes - pos;
        size_t take = remaining > 65535 ? 65535 : remaining;
        /* BFINAL plus two zero BTYPE bits, then padding to a byte boundary.
           Stored block lengths and their complements are little-endian. */
        *p++ = (unsigned char)(take == remaining);
        *p++ = (unsigned char)take;
        *p++ = (unsigned char)(take >> 8);
        *p++ = (unsigned char)~take;
        *p++ = (unsigned char)(~take >> 8);
        memcpy(p, raw + pos, take);
        p += take;
        /* The Adler sums fit in 32 bits over 5552 bytes even when every
           byte is 255. Reduce once per batch instead of twice per byte. */
        for (size_t i = 0; i < take; ) {
            size_t end = take - i > 5552 ? i + 5552 : take;
            while (i < end) {
                a += raw[pos + i++];
                b += a;
            }
            a %= 65521;
            b %= 65521;
        }
        pos += take;
        if (pos == bytes) {
            big_endian(p, (b << 16) | a);
            p += 4;
        }
        if (!chunk(png, "IDAT", block, (size_t)(p - block))) return 0;
    }
    return 1;
}

typedef struct {
    const unsigned char *raw;
    unsigned char *block;
    size_t pixels, bytes, description_bytes;
    char description[512];
} Image;

static int write_png(FILE *fp, const void *data) {
    const Image *image = data;
    static const unsigned char signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    unsigned char header[13] = {0};
    big_endian(header, (uint32_t)image->pixels);
    big_endian(header + 4, (uint32_t)image->pixels);
    header[8] = 8;
    header[9] = 2;
    unsigned char intent = 0;
    Png png = {.fp = fp};
    crc_table(&png);
    return fwrite(signature, 1, sizeof(signature), fp) == sizeof(signature) &&
           chunk(&png, "IHDR", header, sizeof(header)) &&
           chunk(&png, "sRGB", &intent, 1) &&
           chunk(&png, "tEXt", image->description, image->description_bytes) &&
           image_data(&png, image->raw, image->bytes, image->block) &&
           chunk(&png, "IEND", NULL, 0);
}

static int export_png(MdCtx *ctx, const char *path, const Plane *plane,
                      const unsigned char *raw, size_t bytes) {
    Image image = {.raw = raw, .pixels = plane->pixels, .bytes = bytes,
                   .description = "Description"};
    size_t start = sizeof("Description"); /* tEXt keyword plus its NUL */
    int length = snprintf(image.description + start, sizeof(image.description) - start,
                          "Meridian domain coloring. Center 0, half-width %.17g. "
                          "Angle mode %s. Undefined samples %zu. "
                          "Re increases right, Im up. Phase red at +1, lime at +i, "
                          "cyan at -1, violet at -i. Dark near zero, light at large "
                          "magnitudes. Rings at powers of two. Gray gaps indicate undefined samples.",
                          plane->radius, md_angles[ctx->state.angle], plane->gaps);
    if (length < 0 || (size_t)length >= sizeof(image.description) - start)
        return md_fail(ctx, "Could not format the PNG description.");
    image.description_bytes = start + (size_t)length;

    /* At most two zlib header bytes, five stored-block header bytes, 65535
       data bytes and four Adler-32 bytes can appear in any one chunk. */
    image.block = md_alloc(ctx, 2 + 5 + 65535 + 4);
    if (!image.block) return 0;
    return md_write_file(ctx, path, "PNG file", 0, write_png, &image);
}

int md_domain(MdCtx *ctx, char *input, MdBuf *out) {
    char *fields[4];
    size_t count;
    if (!md_split(ctx, input, ';', fields, 4, &count)) return 0;
    if (count < 2)
        return md_fail(ctx, "Use :domain FILE.png ; EXPR [; radius [; pixels]].");
    Plane plane = {.radius = 2, .pixels = 640};
    plane.expr = parse_field(ctx, input, fields[1]);
    if (!plane.expr) return 0;
    if (count > 2 && !option(ctx, input, fields[2], 0, &plane)) return 0;
    if (count > 3 && !option(ctx, input, fields[3], 1, &plane)) return 0;
    size_t n = plane.pixels;
    if (!isfinite(plane.radius) || plane.radius <= 0 || plane.radius / (double)n == 0) {
        size_t pos = count > 2 ? ctx->source_offset + (size_t)(fields[2] - input) : ctx->pos;
        return md_error_at(ctx, pos, "Choose a positive radius large enough to resolve the pixels.");
    }
    if (!md_work(ctx, 6 * n * n)) return 0;
    size_t bytes = (3 * n + 1) * n;
    unsigned char *raw = md_alloc(ctx, bytes);
    if (!raw || !render(ctx, &plane, raw)) return 0;
    md_printf(out, "Saved %s  |  %zu x %zu pixels  |  radius %.10g  |  %zu gaps\n",
              fields[0], n, n, plane.radius, plane.gaps);
    md_puts(out, "Real increases right, imaginary up. Phase runs from red (+1) through "
                 "lime (+i), cyan (-1) and violet (-i).\n"
                 "Dark near zeros, light near poles. Rings mark powers of two, "
                 "with a bright rim at magnitude 1. Rays mark 30-degree steps.");
    if (plane.gaps) md_puts(out, " Gray hatching marks undefined samples.");
    if (out->failed) return md_hard_fail(ctx, "Could not prepare the domain coloring report.");
    return export_png(ctx, fields[0], &plane, raw, bytes);
}
