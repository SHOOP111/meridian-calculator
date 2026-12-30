#include "engine.h"

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CSV_MAX_BYTES (8u * 1024 * 1024)
#define CSV_MAX_NUMBER 512

typedef struct {
    const char *p, *end;
    size_t row, column;
} CsvReader;

static int field_error(MdCtx *ctx, const CsvReader *r, const char *message)
{
    return md_fail(ctx, "At CSV row %zu, column %zu, %s.", r->row, r->column, message);
}

static int separator(char c)
{
    return c == ',' || c == '\r' || c == '\n';
}

static int padding(char c)
{
    return c == ' ' || c == '\t';
}

static int decimal_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* Accept only signed decimal literals with an optional exponent. In
   particular, the expression parser never sees input from a CSV file. */
static int decimal_value(MdCtx *ctx, const CsvReader *r, const char *p, const char *end,
                         double *value)
{
    if (p == end)
        return field_error(ctx, r, "a numeric field is empty");
    if ((size_t)(end - p) > CSV_MAX_NUMBER)
        return field_error(ctx, r, "the numeric field exceeds 512 bytes");
    const char *first = p;
    if (*p == '+' || *p == '-')
        ++p;
    int digits = 0, nonzero = 0;
    while (p < end && decimal_digit(*p)) {
        digits = 1;
        nonzero |= *p++ != '0';
    }
    if (p < end && *p == '.') {
        ++p;
        while (p < end && decimal_digit(*p)) {
            digits = 1;
            nonzero |= *p++ != '0';
        }
    }
    if (!digits)
        return field_error(ctx, r, "expected a decimal number");
    if (p < end && (*p == 'e' || *p == 'E')) {
        ++p;
        if (p < end && (*p == '+' || *p == '-'))
            ++p;
        if (p == end || !decimal_digit(*p))
            return field_error(ctx, r, "the exponent needs digits");
        while (p < end && decimal_digit(*p))
            ++p;
    }
    if (p != end)
        return field_error(ctx, r, "unexpected text follows the number");

    /* The public API supplies a dot-decimal locale. The next byte is
       padding, a closing quote, a separator or the MdBuf terminator. */
    char *stop;
    errno = 0;
    double x = strtod(first, &stop);
    int range_error = errno == ERANGE;
    if (stop != end)
        return field_error(ctx, r, "the decimal number could not be read");
    if (!isfinite(x) || (range_error && fabs(x) >= DBL_MAX))
        return field_error(ctx, r, "the number is too large for a finite value");
    if (nonzero && x == 0)
        return field_error(ctx, r, "the nonzero number is too small to represent");
    *value = x;
    return 1;
}

static int read_field(MdCtx *ctx, CsvReader *r, double *value)
{
    const char *p = r->p;
    while (p < r->end && padding(*p))
        ++p;
    const char *start = p, *finish;
    if (p < r->end && *p == '"') {
        start = ++p;
        for (;;) {
            if (p == r->end)
                return field_error(ctx, r, "the quoted field has no closing quote");
            if (*p == '\0')
                return field_error(ctx, r, "a NUL byte is invalid in a text file");
            if (*p++ != '"')
                continue;
            if (p == r->end || *p != '"')
                break;
            ++p; /* Doubled quote inside the field. */
        }
        finish = p - 1;
        while (p < r->end && padding(*p))
            ++p;
        if (p < r->end && !separator(*p))
            return field_error(ctx, r, "unexpected text follows the closing quote");
    } else {
        while (p < r->end && !separator(*p)) {
            if (*p == '"')
                return field_error(ctx, r, "a quote must start a field");
            if (*p == '\0')
                return field_error(ctx, r, "a NUL byte is invalid in a text file");
            ++p;
        }
        finish = p;
    }
    r->p = p;
    size_t bytes = (size_t)(finish - start);
    if (md_utf8_prefix(start, bytes) != bytes)
        return field_error(ctx, r, "the field contains invalid UTF-8");
    if (!value)
        return 1; /* Header text has no effect on the numeric workspace. */
    while (start < finish && padding(*start))
        ++start;
    while (finish > start && padding(finish[-1]))
        --finish;
    return decimal_value(ctx, r, start, finish, value);
}

static int parse_csv(MdCtx *ctx, CsvReader *r, int header, MdValue *matrix)
{
    if (r->end - r->p >= 3 && !memcmp(r->p, "\xef\xbb\xbf", 3))
        r->p += 3;
    /* Each number after the first needs a separator and at least one digit. */
    size_t capacity = (size_t)(r->end - r->p) / 2 + 1;
    if (capacity > MD_MAX_CELLS) capacity = MD_MAX_CELLS;
    double *values = md_alloc(ctx, capacity * sizeof(*values));
    if (!values)
        return 0;
    size_t rows = 0, width = 0, count = 0;
    for (r->row = 1; r->p < r->end; ++r->row) {
        int label = header && r->row == 1;
        for (r->column = 1; ; ++r->column) {
            if (width && r->column > width)
                return field_error(ctx, r, "the record has an extra field");
            if (r->column > MD_MAX_CELLS || (!label && count >= capacity))
                return field_error(ctx, r, "the matrix exceeds 65536 entries");
            if (!read_field(ctx, r, label ? NULL : values + count))
                return 0;
            if (!label)
                ++count;
            if (r->p == r->end || *r->p != ',')
                break;
            ++r->p;
        }
        if (!width)
            width = r->column;
        if (r->column < width)
            return md_fail(ctx, "CSV row %zu is missing column %zu. Expected %zu columns.",
                           r->row, r->column + 1, width);
        if (!label)
            ++rows;
        if (r->p < r->end && *r->p == '\r')
            ++r->p;
        if (r->p < r->end && *r->p == '\n')
            ++r->p;
    }
    if (rows == 0)
        return md_fail(ctx, "The CSV file contains no data rows.");
    if (!md_array(ctx, rows, width, matrix))
        return 0;
    for (size_t i = 0; i < count; ++i)
        matrix->data[i] = values[i];
    return 1;
}

static int read_csv(MdCtx *ctx, FILE *file, MdBuf *bytes)
{
    char chunk[8192];
    for (;;) {
        size_t n = fread(chunk, 1, sizeof(chunk), file);
        if (ferror(file))
            return md_fail(ctx, "Could not read the complete CSV file.");
        if (n > CSV_MAX_BYTES - bytes->len)
            return md_fail(ctx, "CSV files may contain at most 8 MiB.");
        if (!n) break;
        if (!md_work(ctx, n)) return 0;
        md_putn(bytes, chunk, n);
        if (bytes->failed)
            return md_hard_fail(ctx, "Could not buffer the CSV file.");
        if (feof(file)) break;
    }
    return bytes->len || md_fail(ctx, "The CSV file contains no data rows.");
}

static int import_csv(MdCtx *ctx, const char *name, const char *path, int header, MdBuf *out)
{
    if (!md_identifier(name) || md_reserved(name))
        return md_fail(ctx, "Choose a valid variable name that is available for assignment.");
    FILE *file = md_open(path, "rb");
    if (!file)
        return md_fail(ctx, "Could not open the CSV file for reading. %s", strerror(errno));
    MdBuf bytes = {0};
    int ok = read_csv(ctx, file, &bytes);
    if (fclose(file)) ok = md_fail(ctx, "Could not finish reading the CSV file.");
    MdValue matrix;
    if (ok) {
        CsvReader reader = {bytes.data, bytes.data + bytes.len, 1, 1};
        ok = parse_csv(ctx, &reader, header, &matrix);
    }
    md_buf_free(&bytes);
    if (!ok) return 0;
    md_printf(out, "Imported a %zu by %zu matrix into %s.", matrix.rows, matrix.cols, name);
    if (out->failed) return md_hard_fail(ctx, "Could not prepare the CSV import report.");
    return md_store(ctx, name, &matrix);
}

static int encode_csv(MdCtx *ctx, const MdValue *v, MdBuf *bytes)
{
    if (!v->data || !md_unit_plain(&v->unit))
        return md_fail(ctx, "Export requires a real, dimensionless matrix or vector.");
    if (!md_work(ctx, v->rows * v->cols * 4))
        return 0;
    for (size_t i = 0; i < v->rows; ++i) {
        for (size_t j = 0; j < v->cols; ++j) {
            MdNum z = v->data[i * v->cols + j];
            if (cimag(z) != 0 || !isfinite(creal(z)))
                return md_fail(ctx, "CSV row %zu, column %zu requires a finite real value.",
                               i + 1, j + 1);
            char field[64];
            int n = snprintf(field, sizeof(field), "%.*g", DBL_DECIMAL_DIG, creal(z));
            if (n < 1 || (size_t)n >= sizeof(field))
                return md_fail(ctx, "Could not format CSV row %zu, column %zu.", i + 1, j + 1);
            if (j)
                md_putc(bytes, ',');
            md_putn(bytes, field, (size_t)n);
        }
        md_puts(bytes, "\r\n");
        if (bytes->failed)
            return md_fail(ctx, "Could not buffer the CSV data for export.");
    }
    return 1;
}

static int export_csv(MdCtx *ctx, const char *path, const char *expr, MdBuf *out)
{
    MdNode *root = md_parse(ctx, expr);
    MdValue v;
    if (!root || !md_eval(ctx, root, &v))
        return 0;
    MdBuf bytes = {0};
    if (!encode_csv(ctx, &v, &bytes)) {
        md_buf_free(&bytes);
        return 0;
    }
    md_printf(out, "Exported a %zu by %zu matrix.", v.rows, v.cols);
    int ok = out->failed ? md_hard_fail(ctx, "Could not prepare the CSV export report.")
                         : md_write_file(ctx, path, "CSV file", 0, md_write_buffer, &bytes);
    md_buf_free(&bytes);
    return ok;
}

int md_csv(MdCtx *ctx, const char *command, char *input, MdBuf *out)
{
    char *parts[3];
    size_t count;
    int importing = !strcmp(command, "import");
    if (!importing && strcmp(command, "export"))
        return md_fail(ctx, "Unknown CSV command.");
    if (!md_split(ctx, input, ';', parts, 3, &count))
        return 0;
    if (importing && (count < 2 || (count == 3 && strcmp(parts[2], "header"))))
        return md_fail(ctx, "Use :import name ; FILE.csv [; header].");
    if (!importing && count != 2)
        return md_fail(ctx, "Use :export FILE.csv ; MATRIX_EXPRESSION.");
    if (importing)
        return import_csv(ctx, parts[0], parts[1], count == 3, out);
    size_t saved = ctx->source_offset;
    ctx->source_offset += (size_t)(parts[1] - input);
    int ok = export_csv(ctx, parts[0], parts[1], out);
    ctx->source_offset = saved;
    return ok;
}
