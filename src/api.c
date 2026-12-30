/* Public calls own a temporary evaluation context. Keep locale changes local
   to the calling thread so embedding Meridian cannot change other sessions. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE) && !defined(_GNU_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "engine.h"

#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) && defined(_ENABLE_PER_THREAD_LOCALE)
typedef struct { int previous; char *saved; } CallLocale;

static int enter_locale(CallLocale *scope)
{
    scope->previous = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    if (scope->previous == -1) return 0;
    const char *current = setlocale(LC_ALL, NULL);
    if (current && !strcmp(current, "C")) return 1;
    if (current) scope->saved = md_dup(current);
    if (scope->saved && setlocale(LC_ALL, "C")) return 1;
    free(scope->saved);
    _configthreadlocale(scope->previous);
    return 0;
}

static void leave_locale(CallLocale *scope)
{
    if (scope->saved) {
        setlocale(LC_ALL, scope->saved);
        free(scope->saved);
    }
    _configthreadlocale(scope->previous);
}
#elif defined(LC_ALL_MASK) && !defined(_WIN32)
typedef struct { locale_t previous, local; } CallLocale;

static int enter_locale(CallLocale *scope)
{
    scope->local = newlocale(LC_ALL_MASK, "C", (locale_t)0);
    if (!scope->local) return 0;
    scope->previous = uselocale(scope->local);
    if (scope->previous) return 1;
    freelocale(scope->local);
    return 0;
}

static void leave_locale(CallLocale *scope)
{
    uselocale(scope->previous);
    freelocale(scope->local);
}
#else
/* A strictly ISO C host without thread locales must supply a decimal point. */
typedef int CallLocale;
static int enter_locale(CallLocale *scope)
{
    (void)scope;
    return !strcmp(localeconv()->decimal_point, ".");
}
static void leave_locale(CallLocale *scope) { (void)scope; }
#endif

static int line_length(MdCtx *ctx, const char *line, size_t *length)
{
    size_t n = 0;
    while (n <= MD_LINE_MAX + 2 && line[n]) ++n;
    if (n && line[n-1] == '\n') --n;
    if (n && line[n-1] == '\r') --n;
    if (n > MD_LINE_MAX)
        return md_error_at(ctx, MD_LINE_MAX, "Input is limited to %d UTF-8 bytes.", MD_LINE_MAX);
    size_t valid = md_utf8_prefix(line, n);
    if (valid < n) return md_error_at(ctx, valid, "Invalid UTF-8 in input.");
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)line[i];
        if ((c < 32 && c != '\t') || c == 127)
            return md_error_at(ctx, i, "Enter one line without control characters.");
    }
    *length = n;
    return 1;
}

static MdReply error_reply(MdCtx *ctx)
{
    if (!ctx->error[0]) md_fail(ctx, "Evaluation failed.");
    ctx->error[md_utf8_prefix(ctx->error, strlen(ctx->error))] = 0;
    return (MdReply){MD_ERROR, md_dup(ctx->error), ctx->column};
}

static MdReply run_line(MdSession *session, MdCtx *ctx, const char *line)
{
    size_t length;
    if (!line_length(ctx, line, &length)) return error_reply(ctx);
    char *work = md_strndup(ctx, line, length);
    if (!work) return error_reply(ctx);
    char *start = md_trim(work);
    if (!*start) return (MdReply){.kind = MD_EMPTY};

    /* Allocate history before dispatch. The caller may be submitting the
       oldest history line, which md_record can evict. */
    char *record = malloc(length + 1);
    if (!record) {
        md_hard_fail(ctx, "Out of memory recording input.");
        return error_reply(ctx);
    }
    memcpy(record, line, length);
    record[length] = 0;
    ctx->source_offset = (size_t)(start - work);
    ctx->pos = ctx->source_offset;
    MdBuf out = {0};
    MdKind kind = MD_INFO;
    int ok = md_execute(ctx, session, start, &out, &kind);
    md_record(session, record);
    if (out.failed) md_fail(ctx, "Cannot store this reply. The output limit is 8 MiB.");
    if (!ok || ctx->fatal || ctx->error[0]) {
        md_buf_free(&out);
        return error_reply(ctx);
    }
    md_commit(session, ctx);
    return (MdReply){kind, out.data, 0};
}

MdReply md_run(MdSession *session, const char *line)
{
    if (!session || !line)
        return (MdReply){MD_ERROR, md_dup("Expected a session and an input line."), 0};
    CallLocale scope = {0};
    if (!enter_locale(&scope))
        return (MdReply){MD_ERROR, md_dup("Cannot select a decimal-point locale."), 0};
    MdCtx ctx;
    md_begin(&ctx, session);
    MdReply reply = run_line(session, &ctx, line);
    md_end(&ctx);
    leave_locale(&scope);
    return reply;
}

static int sample_error(char *err, size_t capacity, const char *message)
{
    if (err && capacity) {
        size_t n = strlen(message);
        if (n >= capacity) n = capacity - 1;
        n = md_utf8_prefix(message, n);
        memcpy(err, message, n);
        err[n] = 0;
    }
    return 0;
}

static int sample(MdSession *s, const char *expr, const char *variable,
                  const double *x, double *y, size_t count, char *err, size_t errcap,
                  int allow_missing)
{
    if (err && errcap) err[0] = 0;
    if (!s || !expr || !variable || !x || !y || !count || count > MD_SAMPLE_MAX)
        return sample_error(err, errcap, "Invalid graph sampling request.");
    CallLocale scope = {0};
    if (!enter_locale(&scope))
        return sample_error(err, errcap, "Cannot select a decimal-point locale.");
    MdCtx ctx;
    md_begin(&ctx, s);
    size_t length;
    MdNode *root = NULL;
    if (!md_identifier(variable) || !strcmp(variable, "and") ||
        !strcmp(variable, "or") || !strcmp(variable, "not")) {
        md_fail(&ctx, "Invalid sampling variable.");
    } else if (line_length(&ctx, expr, &length)) {
        if (expr[length]) expr = md_strndup(&ctx, expr, length);
        if (expr) root = md_parse(&ctx, expr);
    }
    size_t valid = 0, written = 0;
    if (root) {
        /* Sampling forbids random draws. Evaluate a horizontal line once
           and avoid repeating work at coincident coordinates. */
        int constant = !md_references(root, variable);
        double last_x = NAN, last_y = NAN;
        char reason[MD_ERR_MAX] = {0};
        for (; written < count; ++written) {
            double at = x[written];
            if (!isfinite(at)) {
                y[written] = NAN;
                continue;
            }
            if (!isfinite(last_x) || (!constant &&
                (at != last_x || signbit(at) != signbit(last_x)))) {
                if (!md_eval_at(&ctx, root, variable, at, NULL, 0, &last_y)) {
                    if (ctx.fatal) break;
                    if (!valid && !reason[0]) memcpy(reason, ctx.error, sizeof(reason));
                    ctx.error[0] = 0;
                    ctx.column = 0;
                    last_y = NAN;
                }
                last_x = at;
            }
            y[written] = last_y;
            if (isfinite(last_y)) ++valid;
        }
        if (!allow_missing && !valid && !ctx.error[0])
            md_fail(&ctx, "No finite real values in the visible interval.%s%s",
                    reason[0] ? " " : "", reason);
    }
    for (size_t i = written; i < count; ++i) y[i] = NAN;
    int ok = root && !ctx.error[0] && !ctx.fatal;
    if (!ok) sample_error(err, errcap, ctx.error[0] ? ctx.error : "Sampling failed.");
    md_end(&ctx);
    leave_locale(&scope);
    return ok;
}

int md_sample(MdSession *s, const char *expr, const char *variable,
              const double *x, double *y, size_t count, char *err, size_t errcap)
{
    return sample(s, expr, variable, x, y, count, err, errcap, 0);
}

int md_sample_range(MdSession *s, const char *expr, const char *variable,
                    const double *x, double *y, size_t count, char *err, size_t errcap)
{
    return sample(s, expr, variable, x, y, count, err, errcap, 1);
}
