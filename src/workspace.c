#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "engine.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <io.h>
#include <wchar.h>
typedef wchar_t PathChar;
#else
#include <unistd.h>
typedef char PathChar;
#endif

/* Strip one pair of command quotes. Backslashes are literal in all paths. */
static PathChar *native_path(const char *path)
{
    size_t length = path ? strlen(path) : 0;
    if (length >= 2 && path[0] == '"' && path[length-1] == '"') {
        ++path;
        length -= 2;
    }
    if (!length || length > MD_LINE_MAX || md_utf8_prefix(path, length) != length) {
        errno = EINVAL;
        return NULL;
    }
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)path[i];
        if (c == '"' || c < 0x20 || c == 0x7f) { errno = EINVAL; return NULL; }
    }
    PathChar *name = malloc((length + 1) * sizeof(*name));
    if (!name) { errno = ENOMEM; return NULL; }
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, (int)length, name, (int)length);
    if (!n) { free(name); errno = EINVAL; return NULL; }
    name[n] = 0;
#else
    memcpy(name, path, length);
    name[length] = 0;
#endif
    return name;
}

/* Request exclusive creation from the operating system on both platforms. */
static FILE *open_native(const PathChar *name, const char *mode)
{
    if (!mode || (strcmp(mode, "rb") && strcmp(mode, "wb") && strcmp(mode, "wbx"))) {
        errno = EINVAL;
        return NULL;
    }
#ifdef _WIN32
    if (!strcmp(mode, "rb")) return _wfopen(name, L"rb");
    if (!strcmp(mode, "wb")) return _wfopen(name, L"wb");
    int fd = _wopen(name, _O_WRONLY | _O_BINARY | _O_CREAT | _O_EXCL | _O_NOINHERIT,
                    _S_IWRITE | _S_IREAD);
    if (fd < 0) return NULL;
    FILE *file = _wfdopen(fd, L"wb");
    if (!file) {
        int saved = errno;
        _close(fd);
        _wremove(name);
        errno = saved;
    }
    return file;
#else
    if (strcmp(mode, "wbx")) return fopen(name, mode);
    int fd = open(name, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) return NULL;
    FILE *file = fdopen(fd, "wb");
    if (!file) {
        int saved = errno;
        close(fd);
        unlink(name);
        errno = saved;
    }
    return file;
#endif
}

FILE *md_open(const char *path, const char *mode)
{
    PathChar *name = native_path(path);
    if (!name) return NULL;
    FILE *file = open_native(name, mode);
    int saved = errno;
    free(name);
    errno = saved;
    return file;
}

/* A rename replaces a link itself. Reject known redirects and special
   destinations while allowing ordinary compressed and cloud files. */
#ifdef _WIN32
static int redirected(const PathChar *name)
{
    DWORD attr = GetFileAttributesW(name);
    if (attr == INVALID_FILE_ATTRIBUTES) return 0;
    if (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) return 1;
    if (!(attr & FILE_ATTRIBUTE_REPARSE_POINT)) return 0;
    WIN32_FIND_DATAW info;
    HANDLE scan = FindFirstFileW(name, &info);
    if (scan == INVALID_HANDLE_VALUE) return 0;
    FindClose(scan);
    /* The name-surrogate bit marks symbolic links and mount points. */
    return (info.dwReserved0 & 0x20000000u) != 0;
}
#endif

/* A replacement is written to an exclusively created sibling so it can be
   installed with one rename after both the write and close have succeeded. */
static FILE *open_sibling(const PathChar *name, PathChar **temporary)
{
#ifdef _WIN32
    if (redirected(name)) { errno = EINVAL; return NULL; }
    size_t dir = name[1] == L':' ? 2 : 0;
    for (size_t i = 0; name[i]; ++i)
        if (name[i] == L'/' || name[i] == L'\\') dir = i + 1;
    PathChar *tmp = malloc((dir + 48) * sizeof(*tmp));
    if (!tmp) { errno = ENOMEM; return NULL; }
    memcpy(tmp, name, dir * sizeof(*tmp));
    unsigned long seed = GetTickCount();
    for (unsigned i = 0; i < 128; ++i) {
        if (swprintf(tmp + dir, 48, L".meridian-%08lx-%08lx.tmp",
                     (unsigned long)GetCurrentProcessId(), seed + i) < 0) {
            errno = EINVAL;
            break;
        }
        if (!_wcsicmp(tmp, name)) continue;
        FILE *fp = open_native(tmp, "wbx");
        if (fp) { *temporary = tmp; return fp; }
        if (errno != EEXIST) break;
    }
#else
    struct stat current;
    int exists = lstat(name, &current) == 0;
    if (exists && !S_ISREG(current.st_mode)) { errno = EINVAL; return NULL; }
    if (!exists && errno != ENOENT) return NULL;
    const char *last = strrchr(name, '/');
    size_t dir = last ? (size_t)(last + 1 - name) : 0;
    static const char suffix[] = ".meridian-XXXXXX";
    PathChar *tmp = malloc(dir + sizeof(suffix));
    if (!tmp) { errno = ENOMEM; return NULL; }
    memcpy(tmp, name, dir);
    memcpy(tmp + dir, suffix, sizeof(suffix));
    int fd = mkstemp(tmp);
    if (fd >= 0) {
        FILE *fp = NULL;
        if (!exists || fchmod(fd, current.st_mode & 0777) == 0)
            fp = fdopen(fd, "wb");
        if (fp) { *temporary = tmp; return fp; }
        int saved = errno;
        close(fd);
        unlink(tmp);
        errno = saved;
    }
#endif
    int error = errno;
    free(tmp);
    errno = error;
    return NULL;
}

int md_write_buffer(FILE *fp, const void *data)
{
    const MdBuf *bytes = data;
    return !bytes->failed && (!bytes->len || fwrite(bytes->data, 1, bytes->len, fp) == bytes->len);
}

int md_write_file(MdCtx *ctx, const char *path, const char *kind, int overwrite,
                  int (*writer)(FILE *, const void *), const void *data)
{
    PathChar *name = native_path(path), *tmp = NULL;
    if (!name) {
        if (errno == ENOMEM) return md_hard_fail(ctx, "Out of memory opening the %s.", kind);
        return md_fail(ctx, "Use a nonempty UTF-8 filename, optionally enclosed in double quotes.");
    }
    FILE *fp = overwrite ? open_sibling(name, &tmp) : open_native(name, "wbx");
    if (!fp) {
        int error = errno;
        free(name);
        if (overwrite && error == EINVAL)
            return md_fail(ctx, ":save! requires a regular destination file.");
        if (!overwrite && error == EEXIST) {
            if (!strcmp(kind, "workspace"))
                return md_fail(ctx, "File exists. Choose a new path or use :save! to overwrite.");
            return md_fail(ctx, "The %s already exists. Choose a new filename.", kind);
        }
        return md_fail(ctx, "Cannot create the %s. %s", kind, strerror(error));
    }
    int ok = writer(fp, data) && !ferror(fp);
    if (fclose(fp)) ok = 0;
    int cleanup_failed = 0;
    if (tmp) {
#ifdef _WIN32
        if (ok) ok = MoveFileExW(tmp, name, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        if (!ok) cleanup_failed = _wremove(tmp) != 0;
#else
        if (ok) ok = rename(tmp, name) == 0;
        if (!ok) cleanup_failed = unlink(tmp) != 0;
#endif
        free(tmp);
    }
    free(name);
    if (cleanup_failed)
        return md_fail(ctx, "Could not replace the %s. A temporary file may remain in its folder.", kind);
    if (!ok && overwrite)
        return md_fail(ctx, "Cannot finish saving the %s. The destination was not replaced.", kind);
    if (!ok)
        return md_fail(ctx, "Could not finish writing the %s. A partial file may remain.", kind);
    return 1;
}

static int save_entry(FILE *fp, const char *name, const MdEntry *entry)
{
    if (entry->is_function)
        return fprintf(fp, "function %s\n", entry->as.fn.source) > 0;
    const MdValue *v = &entry->as.value;
    if (!v->data)
        return fprintf(fp, "scalar %s %.17g %.17g %s\n", name,
                       creal(v->z), cimag(v->z), v->unit.label[0] ? v->unit.label : "1") > 0;
    if (fprintf(fp, "matrix %s %zu %zu\n", name, v->rows, v->cols) < 0) return 0;
    for (size_t i = 0; i < v->rows * v->cols; ++i)
        if (fprintf(fp, "%.17g %.17g\n", creal(v->data[i]), cimag(v->data[i])) < 0)
            return 0;
    return 1;
}

static int write_workspace(FILE *fp, const void *data)
{
    const MdState *s = data;
    int ok = fprintf(fp, "MERIDIAN 1\nmode %d %d %d %llu\n",
                     (int)s->angle, (int)s->format, s->precision,
                     (unsigned long long)s->rng) > 0;
    for (size_t i = 0; i < s->count && ok; ++i)
        ok = save_entry(fp, s->entries[i]->name, s->entries[i]);
    if (ok && s->ans) ok = save_entry(fp, "ans", s->ans);
    return ok && fputs("end\n", fp) >= 0;
}

int md_save(MdCtx *ctx, const char *path, int overwrite)
{
    if (!path || !*path) return md_fail(ctx, "Supply a workspace file name.");
    return md_write_file(ctx, path, "workspace", overwrite, write_workspace, &ctx->state);
}

typedef struct {
    FILE *fp;
    char line[MD_LINE_MAX + 33];
    unsigned char block[16384];
    size_t number, bytes, next, used;
} Reader;

/* Count the raw stream, including both bytes of every CRLF. */
static int next_byte(MdCtx *ctx, Reader *r)
{
    if (r->next == r->used) {
        r->next = 0;
        r->used = fread(r->block, 1, sizeof(r->block), r->fp);
        if (ferror(r->fp)) {
            md_fail(ctx, "Cannot read the complete workspace.");
            return EOF;
        }
        if (!r->used) return EOF;
        r->bytes += r->used;
        if (r->bytes > 64u * 1024 * 1024) {
            md_fail(ctx, "Workspace file exceeds 64 MiB.");
            return EOF;
        }
    }
    return r->block[r->next++];
}

static int read_record(MdCtx *ctx, Reader *r)
{
    size_t len = 0;
    int non_ascii = 0;
    ++r->number;
    for (;;) {
        int c = next_byte(ctx, r);
        if (c == EOF) {
            if (ctx->error[0]) return 0;
            if (!len) return md_fail(ctx, "Unexpected end of workspace.");
            break;
        }
        if (c == '\n') break;
        if (c == '\r') {
            if (next_byte(ctx, r) != '\n') return md_fail(ctx, "Invalid workspace line ending.");
            break;
        }
        if ((c < 32 && c != '\t') || c == 127)
            return md_fail(ctx, "Invalid control character.");
        if (len == sizeof(r->line) - 1) return md_fail(ctx, "Workspace record is too long.");
        non_ascii |= c >= 128;
        r->line[len++] = (char)c;
    }
    r->line[len] = 0;
    if (non_ascii && md_utf8_prefix(r->line, len) != len)
        return md_fail(ctx, "Invalid UTF-8 in the workspace.");
    return 1;
}

static char *field(char **cursor)
{
    char *start = *cursor;
    while (*start == ' ' || *start == '\t') ++start;
    char *end = start;
    while (*end && *end != ' ' && *end != '\t') ++end;
    if (*end) *end++ = 0;
    *cursor = end;
    return start;
}

static int read_unsigned(char **cursor, uint64_t max, uint64_t *result)
{
    char *token = field(cursor), *end;
    if (!isdigit((unsigned char)*token)) return 0;
    errno = 0;
    unsigned long long num = strtoull(token, &end, 10);
    if (errno || *end || num > max) return 0;
    *result = (uint64_t)num;
    return 1;
}

static int read_complex(char **cursor, MdNum *result)
{
    double pair[2];
    for (int i = 0; i < 2; ++i) {
        char *token = field(cursor), *end;
        errno = 0;
        pair[i] = strtod(token, &end);
        if (token == end || *end || !isfinite(pair[i]) ||
            (errno == ERANGE && (!pair[i] || fabs(pair[i]) >= DBL_MAX)))
            return 0;
    }
    memcpy(result, pair, sizeof(pair));
    return 1;
}

static int read_entry(MdCtx *ctx, Reader *r)
{
    char *p = r->line;
    char *type = field(&p);
    if (!strcmp(type, "function")) {
        size_t before = ctx->state.count;
        if (!md_define(ctx, p)) return 0;
        if (before == ctx->state.count) return md_fail(ctx, "Duplicate workspace definition.");
        return 1;
    }
    char *name = field(&p);
    if (!md_identifier(name) || md_find(&ctx->state, name) ||
        (strcmp(name, "ans") && md_reserved(name)))
        return md_fail(ctx, "Invalid or duplicate workspace name.");

    MdValue v = md_scalar(0);
    if (!strcmp(type, "scalar")) {
        if (!read_complex(&p, &v.z)) return md_fail(ctx, "Invalid scalar.");
        char reason[256] = {0};
        char *units = md_trim(p);
        if (!*units) return md_fail(ctx, "Missing unit. Use 1 for a plain scalar.");
        if (!md_unit_parse(units, &v.unit, reason, sizeof(reason)))
            return md_fail(ctx, "Bad unit. %s", reason);
        if (v.unit.offset && cimag(v.z))
            return md_fail(ctx, "Complex offset temperature.");
        if (!md_valid(ctx, &v)) return 0;
    } else if (!strcmp(type, "matrix")) {
        uint64_t rows, cols;
        if (!read_unsigned(&p, MD_MAX_CELLS, &rows) ||
            !read_unsigned(&p, MD_MAX_CELLS, &cols) || *md_trim(p))
            return md_fail(ctx, "Invalid matrix dimensions.");
        if (!md_array(ctx, (size_t)rows, (size_t)cols, &v)) return 0;
        char copy[MD_NAME_MAX + 1];
        strcpy(copy, name);
        for (size_t i = 0; i < v.rows*v.cols; ++i) {
            if (!read_record(ctx, r)) return 0;
            char *pair = r->line;
            if (!read_complex(&pair, v.data+i) || *md_trim(pair))
                return md_fail(ctx, "Invalid matrix value at row %zu, column %zu.",
                               i / v.cols + 1, i % v.cols + 1);
        }
        return md_store(ctx, copy, &v);
    } else return md_fail(ctx, "Unknown workspace record.");
    return md_store(ctx, name, &v);
}

static int read_workspace(MdCtx *ctx, Reader *r)
{
    if (!read_record(ctx, r)) return 0;
    const char *header = r->line;
    if (!strncmp(header, "\xef\xbb\xbf", 3)) header += 3;
    if (strcmp(header, "MERIDIAN 1")) return md_fail(ctx, "Expected a Meridian version 1 workspace.");
    if (!read_record(ctx, r)) return 0;
    char *p = r->line;
    uint64_t angle, format, precision, rng;
    if (strcmp(field(&p), "mode") || !read_unsigned(&p, MD_TURN, &angle) ||
        !read_unsigned(&p, MD_ENG, &format) || !read_unsigned(&p, 17, &precision) ||
        !precision || !read_unsigned(&p, UINT64_MAX, &rng) || *md_trim(p))
        return md_fail(ctx, "Invalid workspace settings.");

    md_reset_state(ctx);
    ctx->state.angle = (MdAngle)angle;
    ctx->state.format = (MdFormat)format;
    ctx->state.precision = (int)precision;
    ctx->state.rng = rng;
    for (;;) {
        if (!read_record(ctx, r)) return 0;
        if (!strcmp(r->line, "end")) break;
        MdMark mark = md_mark(ctx);
        if (!read_entry(ctx, r)) return 0;
        md_rewind(ctx, mark);
    }
    if (next_byte(ctx, r) != EOF)
        return md_fail(ctx, "Unexpected data after the final workspace record.");
    return !ctx->error[0];
}

int md_load(MdCtx *ctx, const char *path)
{
    if (!path || !*path) return md_fail(ctx, "Supply a workspace file name.");
    Reader *r = md_alloc(ctx, sizeof(*r));
    if (!r) return 0;
    r->fp = md_open(path, "rb");
    if (!r->fp) return md_fail(ctx, "Cannot read workspace. %s", strerror(errno));

    /* No entry becomes visible until the complete file and its closing
       record have been accepted. The caller's computation budget is shared. */
    MdCtx pending = {.pos = SIZE_MAX, .budget = ctx->budget};
    int ok = read_workspace(&pending, r);
    if (fclose(r->fp)) ok = md_fail(&pending, "Could not finish reading the workspace.");
    ctx->budget = pending.budget;
    if (ok) {
        md_reset_state(ctx);
        ctx->state = pending.state;
        pending.state = (MdState){0};
    } else {
        ctx->fatal |= pending.fatal;
        md_error_at(ctx, SIZE_MAX, "Workspace line %zu. %s", r->number, pending.error);
    }
    md_end(&pending);
    return ok;
}
