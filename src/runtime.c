#include "engine.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define MD_ARENA_LIMIT (64u * 1024 * 1024)
#define MD_BLOCK_SIZE 8192u
#define MD_WORK_LIMIT 50000000u

struct MdBlock {
    MdBlock *prev;
    size_t used, cap;
    max_align_t align;
    unsigned char data[];
};

static int reserve(MdBuf *b, size_t extra)
{
    if (b->failed) return 0;
    if (extra > MD_RESULT_LIMIT - b->len) {
        b->failed = 1;
        return 0;
    }
    size_t need = b->len + extra + 1;
    if (b->cap < need) {
        size_t cap = b->cap ? b->cap : 128;
        while (cap < need) cap *= 2;
        if (cap > MD_RESULT_LIMIT + 1) cap = MD_RESULT_LIMIT + 1;
        char *p = realloc(b->data, cap);
        if (!p) {
            b->failed = 1;
            return 0;
        }
        b->data = p;
        b->cap = cap;
    }
    return 1;
}

void md_putn(MdBuf *b, const char *s, size_t n)
{
    if (reserve(b, n)) {
        if (n) memcpy(b->data + b->len, s, n);
        b->len += n;
        b->data[b->len] = 0;
    }
}

void md_puts(MdBuf *b, const char *s)
{
    md_putn(b, s, strlen(s));
}

void md_putc(MdBuf *b, char c)
{
    md_putn(b, &c, 1);
}

void md_printf(MdBuf *b, const char *fmt, ...)
{
    if (!reserve(b, 0)) return;
    /* Most fields fit in the current buffer. Format them only once. */
    size_t available = b->cap - b->len;
    va_list args, copy;
    va_start(args, fmt);
    va_copy(copy, args);
    int n = vsnprintf(b->data + b->len, available, fmt, copy);
    va_end(copy);
    if (n < 0 || ((size_t)n >= available &&
                  (!reserve(b, (size_t)n) ||
                   vsnprintf(b->data + b->len, (size_t)n + 1, fmt, args) != n))) {
        b->data[b->len] = 0;
        b->failed = 1;
    } else {
        b->len += (size_t)n;
    }
    va_end(args);
}

void md_buf_free(MdBuf *b)
{
    free(b->data);
    *b = (MdBuf){0};
}

char *md_dup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *copy = malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

char *md_strndup(MdCtx *ctx, const char *s, size_t n)
{
    if (n == SIZE_MAX) {
        md_hard_fail(ctx, "Text length overflow.");
        return NULL;
    }
    char *copy = md_alloc(ctx, n + 1);
    if (copy) memcpy(copy, s, n);
    return copy;
}

/* A byte limit may fall inside a character, e.g. when shortening a diagnostic.
   Reject overlong encodings, surrogate code points and values above U+10FFFF. */
size_t md_utf8_prefix(const char *text, size_t bytes)
{
    const unsigned char *s = (const unsigned char *)text;
    size_t i = 0;
    while (i < bytes) {
        unsigned lead = s[i];
        if (lead < 0x80) { ++i; continue; }
        if (lead < 0xc2 || lead > 0xf4) break;
        size_t width = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        if (bytes - i < width) break;
        if ((lead == 0xe0 && s[i+1] < 0xa0) || (lead == 0xed && s[i+1] >= 0xa0) ||
            (lead == 0xf0 && s[i+1] < 0x90) || (lead == 0xf4 && s[i+1] >= 0x90))
            break;
        for (size_t j = 1; j < width; ++j)
            if ((s[i+j] & 0xc0) != 0x80) return i;
        i += width;
    }
    return i;
}

char *md_trim(char *s)
{
    while (isspace((unsigned char)*s)) ++s;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n-1])) --n;
    s[n] = 0;
    return s;
}

int md_identifier(const char *s)
{
    if (!s || (!isalpha((unsigned char)*s) && *s != '_')) return 0;
    size_t n = 1;
    for (; s[n]; n++) {
        if (n >= MD_NAME_MAX || (!isalnum((unsigned char)s[n]) && s[n] != '_')) return 0;
    }
    return 1;
}

int md_contains(const char *s, const char *term)
{
    if (!*term) return 1;
    while (*s) {
        size_t i = 0;
        while (term[i] && s[i] && tolower((unsigned char)term[i]) ==
               tolower((unsigned char)s[i])) ++i;
        if (!term[i]) return 1;
        ++s;
    }
    return 0;
}

int md_split(MdCtx *ctx, char *s, char sep, char **parts, size_t max, size_t *count)
{
    return md_split_from(ctx, s, s, sep, parts, max, count);
}

/* A field may itself contain a list. Keep its position relative to the
   original argument even after earlier separators have been replaced by
   NUL. Preserve quoted paths and their literal backslashes for md_open. */
int md_split_from(MdCtx *ctx, const char *origin, char *s, char sep,
                  char **parts, size_t max, size_t *count)
{
    unsigned depth = 0;
    char closing[MD_MAX_DEPTH];
    char *start = s;
    *count = 0;
    for (char *p = s; ; p++) {
        if (*p == '"') {
            char *end = strchr(p + 1, '"');
            if (!end) return md_error_at(ctx, ctx->source_offset + (size_t)(p - origin),
                                         "Missing closing double quote.");
            p = end;
        } else if (*p == '(' || *p == '[') {
            if (depth == MD_MAX_DEPTH)
                return md_error_at(ctx, ctx->source_offset + (size_t)(p - origin),
                                   "Too many nested brackets.");
            closing[depth++] = *p == '(' ? ')' : ']';
        } else if (*p == ')' || *p == ']') {
            if (!depth || closing[--depth] != *p)
                return md_error_at(ctx, ctx->source_offset + (size_t)(p - origin),
                                   "Unmatched '%c'.", *p);
        } else if (!*p || (!depth && *p == sep)) {
            if (depth) return md_error_at(ctx, ctx->source_offset + (size_t)(p - origin),
                                          "Missing '%c'.", closing[depth-1]);
            int last = *p == 0;
            *p = 0;
            char *field = md_trim(start);
            size_t pos = ctx->source_offset + (size_t)(field - origin);
            if (*count >= max) return md_error_at(ctx, pos, "Too many fields. Limit is %zu.", max);
            if (!*field) return md_error_at(ctx, pos, "Missing field %zu.", *count + 1);
            parts[(*count)++] = field;
            if (last) return 1;
            start = p + 1;
        }
    }
}

static int report(MdCtx *ctx, size_t pos, const char *fmt, va_list args)
{
    if (!ctx->error[0]) {
        int n = vsnprintf(ctx->error, sizeof(ctx->error), fmt, args);
        if (n < 0) strcpy(ctx->error, "Unable to format the diagnostic.");
        else if ((size_t)n >= sizeof(ctx->error))
            ctx->error[md_utf8_prefix(ctx->error, sizeof(ctx->error) - 1)] = 0;
        ctx->column = pos == SIZE_MAX ? 0 : pos + 1;
    }
    return 0;
}

int md_fail(MdCtx *ctx, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    report(ctx, ctx->pos, fmt, args);
    va_end(args);
    return 0;
}

int md_error_at(MdCtx *ctx, size_t pos, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    report(ctx, pos, fmt, args);
    va_end(args);
    return 0;
}

int md_hard_fail(MdCtx *ctx, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    report(ctx, ctx->pos, fmt, args);
    va_end(args);
    ctx->fatal = 1;
    return 0;
}

MdMark md_mark(const MdCtx *ctx)
{
    const MdArena *a = &ctx->arena;
    return (MdMark){a->head, a->head ? a->head->used : 0, a->total};
}

static void rewind_arena(MdArena *a, MdMark mark)
{
    while (a->head != mark.head) {
        MdBlock *prev = a->head->prev;
        if (!a->spare && a->head->cap == MD_BLOCK_SIZE)
            a->spare = a->head;
        else
            free(a->head);
        a->head = prev;
    }
    if (a->head) a->head->used = mark.used;
    a->total = mark.total;
}

void md_rewind(MdCtx *ctx, MdMark mark)
{
    rewind_arena(&ctx->arena, mark);
}

/* A large matrix gets its own block. Once an expression returns, its other
   argument and scratch blocks can be released, even in long matrix chains.
   A view or a borrowed matrix may refer to older storage, so only detach
   a block when the result occupies it from the very first byte. */
void md_keep_matrix(MdCtx *ctx, MdMark mark, const MdValue *value)
{
    size_t bytes = value->rows * value->cols * sizeof(MdNum);
    MdArena *a = &ctx->arena;
    if (bytes < MD_BLOCK_SIZE || a->head == mark.head) return;
    for (MdBlock **link = &a->head; *link != mark.head; link = &(*link)->prev) {
        MdBlock *b = *link;
        if ((void *)b->data != (void *)value->data) continue;
        if (b->prev == mark.head && b == a->head) return;
        *link = b->prev;
        rewind_arena(a, mark);
        b->prev = a->head;
        a->head = b;
        a->total += b->cap;
        return;
    }
}

void md_arena_free(MdArena *a)
{
    rewind_arena(a, (MdMark){0});
    free(a->spare);
    a->spare = NULL;
}

void *md_alloc(MdCtx *ctx, size_t bytes)
{
    const size_t alignment = _Alignof(max_align_t);
    if (bytes > MD_ARENA_LIMIT) {
        md_hard_fail(ctx, "Requested allocation exceeds the 64 MiB workspace.");
        return NULL;
    }
    size_t size = bytes ? ((bytes + alignment - 1) / alignment) * alignment : alignment;
    MdArena *a = &ctx->arena;
    if (!a->head || a->head->cap - a->head->used < size) {
        size_t cap = size > MD_BLOCK_SIZE ? size : MD_BLOCK_SIZE;
        if (cap > MD_ARENA_LIMIT - a->total) {
            md_hard_fail(ctx, "This expression needs more than 64 MiB of scratch space.");
            return NULL;
        }
        MdBlock *block;
        if (cap == MD_BLOCK_SIZE && a->spare) {
            block = a->spare;
            a->spare = NULL;
        } else {
            if (a->spare && MD_ARENA_LIMIT - a->total - cap < MD_BLOCK_SIZE) {
                free(a->spare);
                a->spare = NULL;
            }
            block = malloc(sizeof(*block) + cap);
        }
        if (!block) {
            md_hard_fail(ctx, "Out of memory.");
            return NULL;
        }
        block->prev = a->head;
        block->used = 0;
        block->cap = cap;
        a->head = block;
        a->total += cap;
    }
    unsigned char *p = a->head->data + a->head->used;
    a->head->used += size;
    memset(p, 0, size);
    return p;
}

int md_work(MdCtx *ctx, size_t cost)
{
    if (cost > ctx->budget)
        return md_hard_fail(ctx, "Computation budget reached. Reduce the range or problem size.");
    ctx->budget -= cost;
    return 1;
}

MdValue md_scalar(MdNum z)
{
    return (MdValue){.z=z, .rows=1, .cols=1, .unit=md_unit_one()};
}

int md_array(MdCtx *ctx, size_t rows, size_t cols, MdValue *out)
{
    if (!rows || !cols || rows > MD_MAX_CELLS / cols)
        return md_fail(ctx, "Matrices need 1 to %d cells.", MD_MAX_CELLS);
    if (!md_work(ctx, rows * cols)) return 0;
    MdNum *data = md_alloc(ctx, rows * cols * sizeof(MdNum));
    if (!data) return 0;
    *out = (MdValue){.data=data, .rows=rows, .cols=cols, .unit=md_unit_one()};
    return 1;
}

int md_real(MdCtx *ctx, const MdValue *v, double *out)
{
    if (v->data || !md_unit_plain(&v->unit) || cimag(v->z) != 0.0 ||
        !isfinite(creal(v->z)))
        return md_fail(ctx, "Expected a finite real, dimensionless scalar.");
    *out = creal(v->z);
    return 1;
}

int md_integer(MdCtx *ctx, const MdValue *v, long long lo, long long hi, long long *out)
{
    double x;
    if (!md_real(ctx, v, &x)) return 0;
    if (trunc(x) != x || x < -0x1p63 || x >= 0x1p63 ||
        (long long)x < lo || (long long)x > hi)
        return md_fail(ctx, "Expected an integer from %lld through %lld.", lo, hi);
    *out = (long long)x;
    return 1;
}

int md_truth(MdCtx *ctx, const MdValue *v, int *out)
{
    double x;
    if (!md_real(ctx, v, &x)) return 0;
    *out = x != 0.0;
    return 1;
}

int md_valid(MdCtx *ctx, const MdValue *v)
{
    if (!v->data) {
        if (!isfinite(creal(v->z)) || !isfinite(cimag(v->z)))
            return md_fail(ctx, "Non-finite result. Check the domain and magnitude.");
        if (v->unit.label[0]) {
            double x = creal(v->z) - v->unit.offset, y = cimag(v->z);
            double rx = x / v->unit.scale, ry = y / v->unit.scale;
            if (!isfinite(rx) || !isfinite(ry) || (x && !rx) || (y && !ry))
                return md_fail(ctx, "Value outside display range in [%s].", v->unit.label);
        }
        return 1;
    }
    if (!v->rows || !v->cols || v->rows > MD_MAX_CELLS / v->cols)
        return md_hard_fail(ctx, "Invalid matrix dimensions.");
    size_t count = v->rows * v->cols;
    if (!md_work(ctx, count)) return 0;
    for (size_t i = 0; i < count; ++i) {
        if (!isfinite(creal(v->data[i])) || !isfinite(cimag(v->data[i])))
            return md_fail(ctx, "Non-finite value at row %zu, column %zu.",
                           i / v->cols + 1, i % v->cols + 1);
    }
    return 1;
}

double md_angle_scale(MdCtx *ctx)
{
    static const double scales[] = {1.0, MD_PI / 180, MD_PI / 200, 2 * MD_PI};
    return scales[ctx->state.angle];
}

int md_is_angle(const MdUnit *unit)
{
    if (unit->dim[7] != 1) return 0;
    for (int k = 0; k < 9; ++k)
        if (k != 7 && unit->dim[k]) return 0;
    return 1;
}

/* A new evaluation borrows a snapshot. md_commit transfers its references. */
void md_begin(MdCtx *ctx, const MdSession *session)
{
    *ctx = (MdCtx){.pos=SIZE_MAX, .budget=MD_WORK_LIMIT};
    ctx->state = session->states[session->current];
    for (size_t i = 0; i < ctx->state.count; ++i) ++ctx->state.entries[i]->refs;
    if (ctx->state.ans) ++ctx->state.ans->refs;
}
