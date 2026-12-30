#include "engine.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

const char *const md_angles[] = {"rad","deg","grad","turn",NULL};
const char *const md_formats[] = {"auto","fixed","sci","eng",NULL};

static MdState initial_state(void)
{
    return (MdState){.precision=12, .angle=MD_RAD, .format=MD_AUTO,
                     .rng=UINT64_C(0x8c963bef24519e1d)};
}

static void release(MdEntry *entry)
{
    if (!entry || --entry->refs) return;
    if (entry->is_function) md_arena_free(&entry->as.fn.arena);
    else free(entry->as.value.data);
    free(entry);
}

static void discard(MdState *state)
{
    for (size_t i = 0; i < state->count; ++i) release(state->entries[i]);
    release(state->ans);
    *state = (MdState){0};
}

void md_end(MdCtx *ctx)
{
    discard(&ctx->state);
    md_arena_free(&ctx->arena);
}

void md_reset_state(MdCtx *ctx)
{
    discard(&ctx->state);
    ctx->state = initial_state();
    ctx->changed = 1;
}

void md_commit(MdSession *s, MdCtx *ctx)
{
    if (!ctx->changed) return;
    /* The ring holds past snapshots, the current one, and the redo branch.
       A new edit replaces only that branch or the oldest full-ring slot. */
    while (s->future) {
        discard(&s->states[(s->current + s->future) % MD_VERSIONS]);
        --s->future;
    }
    s->current = (s->current + 1) % MD_VERSIONS;
    if (s->past == MD_VERSIONS - 1) discard(&s->states[s->current]);
    else ++s->past;
    s->states[s->current] = ctx->state;
    ctx->state = (MdState){0};
    ++s->revision;
}

int md_move_version(MdSession *s, int redo)
{
    if (redo) {
        if (!s->future) return 0;
        s->current = (s->current + 1) % MD_VERSIONS;
        --s->future;
        ++s->past;
    } else {
        if (!s->past) return 0;
        s->current = (s->current + MD_VERSIONS - 1) % MD_VERSIONS;
        --s->past;
        ++s->future;
    }
    ++s->revision;
    return 1;
}

MdSession *md_create(void)
{
    MdSession *s = calloc(1, sizeof(*s));
    if (s) s->states[0] = initial_state();
    return s;
}

void md_destroy(MdSession *s)
{
    if (!s) return;
    for (size_t i = 0; i < MD_VERSIONS; ++i) discard(&s->states[i]);
    for (size_t i = 0; i < MD_HISTORY; ++i) free(s->history[i]);
    free(s);
}

void md_reply_free(MdReply *reply)
{
    if (reply) {
        free(reply->text);
        *reply = (MdReply){0};
    }
}

const char *md_angle(const MdSession *s)
{
    return s ? md_angles[s->states[s->current].angle] : NULL;
}

const char *md_format(const MdSession *s)
{
    return s ? md_formats[s->states[s->current].format] : NULL;
}

int md_precision(const MdSession *s)
{
    return s ? s->states[s->current].precision : 0;
}

size_t md_revision(const MdSession *s)
{
    return s ? s->revision : 0;
}

void md_record(MdSession *s, char *line)
{
    size_t i = (s->history_start + s->history_len) % MD_HISTORY;
    if (s->history_len == MD_HISTORY) {
        free(s->history[i]);
        s->history_start = (s->history_start + 1) % MD_HISTORY;
    } else {
        ++s->history_len;
    }
    s->history[i] = line;
}

size_t md_history_count(const MdSession *s)
{
    return s ? s->history_len : 0;
}

const char *md_history_line(const MdSession *s, size_t index)
{
    if (!s || index >= s->history_len) return NULL;
    return s->history[(s->history_start + index) % MD_HISTORY];
}

static size_t locate(const MdState *s, const char *name)
{
    size_t i = 0;
    while (i < s->count && strcmp(s->entries[i]->name, name)) ++i;
    return i;
}

MdEntry *md_find(const MdState *s, const char *name)
{
    if (!strcmp(name, "ans")) return s->ans;
    size_t i = locate(s, name);
    return i < s->count ? s->entries[i] : NULL;
}

int md_reserved(const char *name)
{
    return !strcmp(name, "ans") || !strcmp(name, "and") || !strcmp(name, "or") ||
           !strcmp(name, "not") || md_constant(name) || md_builtin(name, NULL);
}

static MdEntry *new_entry(MdCtx *ctx, const char *name)
{
    if (!md_identifier(name)) {
        md_fail(ctx, "Use a name of up to 63 letters, digits and underscores, starting with a letter or _.");
        return NULL;
    }
    MdEntry *entry = calloc(1, sizeof(*entry));
    if (!entry) {
        md_hard_fail(ctx, "Out of memory storing '%s'.", name);
        return NULL;
    }
    strcpy(entry->name, name);
    entry->refs = 1;
    return entry;
}

static size_t payload(const MdEntry *entry)
{
    if (!entry) return 0;
    if (entry->is_function) return entry->as.fn.arena.total;
    const MdValue *v = &entry->as.value;
    return v->data ? v->rows * v->cols * sizeof(MdNum) : 0;
}

typedef enum { NAMED, ANSWER, ASSIGNMENT } Destination;

/* Takes ownership of one reference, including on failure. A named entry
   can also serve as ans, so its spelling does not determine the destination. */
static int install(MdCtx *ctx, MdEntry *entry, Destination destination)
{
    MdState *s = &ctx->state;
    size_t index = destination == ANSWER ? s->count : locate(s, entry->name);
    if (destination != ANSWER && index == MD_MAX_ENTRIES) {
        release(entry);
        return md_fail(ctx, "Workspace is full. Remove an entry with :del name.");
    }
    /* Count both logical values to keep every saved workspace reloadable,
       even though an assignment and its answer share one immutable entry. */
    size_t total = payload(entry);
    if (destination != ANSWER) total += payload(destination == ASSIGNMENT ? entry : s->ans);
    for (size_t i = 0; i < s->count; ++i)
        if (i != index) total += payload(s->entries[i]);
    if (total > 16u * 1024 * 1024) {
        release(entry);
        return md_fail(ctx, "Workspace values and definitions exceed 16 MiB.");
    }
    if (destination != NAMED) {
        release(s->ans);
        s->ans = entry;
        if (destination == ASSIGNMENT) ++entry->refs;
    }
    if (destination != ANSWER) {
        if (index == s->count) ++s->count;
        else release(s->entries[index]);
        s->entries[index] = entry;
    }
    ctx->changed = 1;
    return 1;
}

static int store_value(MdCtx *ctx, const char *name, const MdValue *value, Destination destination)
{
    if (destination != ANSWER && md_reserved(name))
        return md_fail(ctx, "'%s' is a built-in name.", name);
    if (destination == ANSWER && value->data) {
        /* A lookup, identity function or chosen branch may return a stored
           matrix verbatim. Retain it instead of copying up to a MiB into
           each undo snapshot. A reshape can share data but needs its own shape. */
        const MdState *s = &ctx->state;
        for (size_t i = 0; i <= s->count; ++i) {
            MdEntry *owner = i == s->count ? s->ans : s->entries[i];
            if (!owner || owner->is_function) continue;
            const MdValue *original = &owner->as.value;
            if (value->data == original->data && value->rows == original->rows &&
                value->cols == original->cols) {
                ++owner->refs;
                return install(ctx, owner, ANSWER);
            }
        }
    }
    MdEntry *entry = new_entry(ctx, name);
    if (!entry) return 0;
    entry->as.value = *value;
    if (value->data) {
        size_t bytes = value->rows * value->cols * sizeof(MdNum);
        entry->as.value.data = malloc(bytes);
        if (!entry->as.value.data) {
            release(entry);
            return md_hard_fail(ctx, "Out of memory storing matrix.");
        }
        memcpy(entry->as.value.data, value->data, bytes);
    }
    return install(ctx, entry, destination);
}

int md_store(MdCtx *ctx, const char *name, const MdValue *value)
{
    return store_value(ctx, name, value, !strcmp(name, "ans") ? ANSWER : NAMED);
}

int md_assign(MdCtx *ctx, const char *name, const MdValue *value)
{
    return store_value(ctx, name, value, ASSIGNMENT);
}

int md_delete(MdCtx *ctx, const char *name)
{
    MdState *s = &ctx->state;
    size_t i = locate(s, name);
    if (i == s->count) return md_fail(ctx, "No variable or function named '%s'.", name);
    release(s->entries[i]);
    --s->count;
    memmove(s->entries + i, s->entries + i + 1,
            (s->count - i) * sizeof(*s->entries));
    s->entries[s->count] = NULL;
    ctx->changed = 1;
    return 1;
}

/* Parameters and syntax live as long as the immutable definition. A named
   expression is evaluated later using the then-current global workspace. */
static int parse_definition(MdCtx *ctx, const char *source, MdUserFn *fn, char **name)
{
    size_t n = strlen(source);
    if (n > MD_LINE_MAX) return md_fail(ctx, "Function definition is too long.");
    fn->source = md_strndup(ctx, source, n);
    char *work = md_strndup(ctx, source, n);
    if (!fn->source || !work) return 0;
    char *open = strchr(work, '(');
    char *close = open ? strchr(open + 1, ')') : NULL;
    if (!close) return md_fail(ctx, "Use f(x, y) = expression to define a function.");
    *open = *close = 0;
    *name = md_trim(work);
    if (!md_identifier(*name) || md_reserved(*name))
        return md_fail(ctx, "'%.64s' cannot be used as a function name.", *name);

    char *args = md_trim(open + 1);
    char *parts[MD_MAX_PARAMS];
    if (*args && !md_split_from(ctx, work, args, ',', parts, MD_MAX_PARAMS, &fn->argc)) return 0;
    if (fn->argc) {
        fn->params = md_alloc(ctx, fn->argc * sizeof(*fn->params));
        if (!fn->params) return 0;
    }
    for (size_t i = 0; i < fn->argc; ++i) {
        size_t pos = ctx->source_offset + (size_t)(parts[i] - work);
        if (!md_identifier(parts[i]) || !strcmp(parts[i], "and") ||
            !strcmp(parts[i], "or") || !strcmp(parts[i], "not"))
            return md_error_at(ctx, pos, "Invalid parameter '%s'.", parts[i]);
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(parts[i], parts[j]))
                return md_error_at(ctx, pos, "Duplicate parameter '%s'.", parts[i]);
        fn->params[i] = parts[i];
    }
    char *body = md_trim(close + 1);
    if (*body != '=') return md_error_at(ctx, ctx->source_offset + (size_t)(body - work),
                                         "Expected '=' after the parameter list.");
    ++body;
    size_t old_offset = ctx->source_offset;
    ctx->source_offset += (size_t)(body - work);
    fn->body = md_parse(ctx, body);
    ctx->source_offset = old_offset;
    return fn->body != NULL;
}

int md_define(MdCtx *ctx, const char *source)
{
    MdArena scratch = ctx->arena;
    ctx->arena = (MdArena){0};
    MdUserFn fn = {0};
    char *name = NULL;
    MdEntry *entry = NULL;
    if (parse_definition(ctx, source, &fn, &name)) entry = new_entry(ctx, name);
    fn.arena = ctx->arena;
    ctx->arena = scratch;
    if (!entry) {
        md_arena_free(&fn.arena);
        return 0;
    }
    entry->is_function = 1;
    entry->as.fn = fn;
    return install(ctx, entry, NAMED);
}
