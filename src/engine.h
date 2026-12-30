#ifndef MERIDIAN_ENGINE_H
#define MERIDIAN_ENGINE_H

#include "md.h"
#include <stdio.h>

#define MD_ERR_MAX 384
#define MD_MAX_DEPTH 128
#define MD_MAX_NODES 8192
#define MD_MAX_ENTRIES 160
#define MD_MAX_PARAMS 32
#define MD_VERSIONS 33
#define MD_HISTORY 256
#define MD_RESULT_LIMIT (8u * 1024 * 1024)

typedef struct MdBlock MdBlock;
typedef struct { MdBlock *head, *spare; size_t total; } MdArena;
typedef struct { MdBlock *head; size_t used, total; } MdMark;

typedef enum { MD_RAD, MD_DEG, MD_GRAD, MD_TURN } MdAngle;
typedef enum { MD_AUTO, MD_FIXED, MD_SCI, MD_ENG } MdFormat;

typedef struct {
    MdArena arena;
    const char *source;
    MdNode *body;
    const char **params;
    size_t argc;
} MdUserFn;

typedef struct {
    unsigned refs;
    char name[MD_NAME_MAX + 1];
    int is_function;
    union {
        MdValue value;
        MdUserFn fn;
    } as;
} MdEntry;

/* A snapshot shares immutable entries. This also makes edits transactional. */
typedef struct {
    MdEntry *entries[MD_MAX_ENTRIES];
    size_t count;
    MdEntry *ans;
    MdAngle angle;
    MdFormat format;
    int precision;
    uint64_t rng;
} MdState;

struct MdSession {
    MdState states[MD_VERSIONS];
    size_t current, past, future, revision;
    char *history[MD_HISTORY];
    size_t history_start, history_len;
};

typedef struct MdBinding {
    const char *name;
    MdValue value;
    const struct MdBinding *next;
} MdBinding;

struct MdCtx {
    MdState state;
    MdArena arena;
    const MdBinding *locals;
    size_t budget, pos, column, source_offset;
    unsigned depth, call_depth, sampling;
    int fatal, changed;
    char error[MD_ERR_MAX];
};

typedef struct {
    const char *group;
    const MdFn *list;
} MdGroup;

extern const MdConstant md_constants[];
extern const MdGroup md_groups[];
extern const char *const md_angles[];
extern const char *const md_formats[];

void md_buf_free(MdBuf *buf);
void md_putn(MdBuf *buf, const char *s, size_t n);
char *md_dup(const char *s);
char *md_strndup(MdCtx *ctx, const char *s, size_t n);
size_t md_utf8_prefix(const char *text, size_t bytes);
char *md_trim(char *s);
int md_identifier(const char *s);
int md_contains(const char *s, const char *term);
int md_split(MdCtx *ctx, char *s, char sep, char **parts, size_t max, size_t *count);
int md_split_from(MdCtx *ctx, const char *origin, char *s, char sep,
                  char **parts, size_t max, size_t *count);
int md_error_at(MdCtx *ctx, size_t pos, const char *fmt, ...);
MdMark md_mark(const MdCtx *ctx);
void md_rewind(MdCtx *ctx, MdMark mark);
void md_keep_matrix(MdCtx *ctx, MdMark mark, const MdValue *value);
void md_arena_free(MdArena *arena);

void md_begin(MdCtx *ctx, const MdSession *session);
void md_end(MdCtx *ctx);
int md_execute(MdCtx *ctx, MdSession *session, char *line, MdBuf *out, MdKind *kind);
void md_commit(MdSession *session, MdCtx *ctx);
int md_move_version(MdSession *session, int redo);
void md_record(MdSession *session, char *line);
void md_reset_state(MdCtx *ctx);
MdEntry *md_find(const MdState *state, const char *name);
int md_store(MdCtx *ctx, const char *name, const MdValue *value);
int md_assign(MdCtx *ctx, const char *name, const MdValue *value);
int md_define(MdCtx *ctx, const char *source);
int md_delete(MdCtx *ctx, const char *name);
int md_reserved(const char *name);
int md_save(MdCtx *ctx, const char *path, int overwrite);
int md_load(MdCtx *ctx, const char *path);
FILE *md_open(const char *path, const char *mode);
int md_write_file(MdCtx *ctx, const char *path, const char *kind, int overwrite,
                  int (*write)(FILE *, const void *), const void *data);
int md_write_buffer(FILE *fp, const void *data);

const MdConstant *md_constant(const char *name);
const MdFn *md_builtin(const char *name, const MdGroup **which);
int md_references(const MdNode *node, const char *name);
int md_scalar_call(MdCtx *ctx, const char *name, const MdValue *args,
                   size_t argc, MdValue *out);
int md_scalar_apply(MdCtx *ctx, const MdFn *fn, const MdValue *args,
                    size_t argc, MdValue *out);
MdNum md_unit_display(MdNum z, const MdUnit *unit);
int md_binary(MdCtx *ctx, const char *op, const MdValue *a, const MdValue *b,
              MdValue *out);
int md_valid(MdCtx *ctx, const MdValue *v);
int md_truth(MdCtx *ctx, const MdValue *v, int *out);
int md_is_angle(const MdUnit *unit);
int md_power(MdCtx *ctx, MdNum a, MdNum b, MdNum *out);
extern const MdFn md_programmer_fns[];
int md_programmer_call(MdCtx *ctx, const char *name, const MdValue *args,
                       size_t argc, MdValue *out);
int md_programmer_apply(MdCtx *ctx, const MdFn *fn, const MdValue *args,
                        size_t argc, MdValue *out);
int md_bits(MdCtx *ctx, const char *input, MdBuf *out);
int md_exact_at(const char *input, MdBuf *out, char *err, size_t errcap,
                size_t *column);
void md_format_real(MdBuf *out, const MdState *s, double x);
void md_format_value(MdBuf *out, const MdState *s, const MdValue *v, int full);
void md_suggest(MdCtx *ctx, const char *name, int function);

int md_graph(MdCtx *ctx, const char *command, char *args, MdBuf *out);
int md_uncertainty(MdCtx *ctx, char *input, MdBuf *out);
int md_domain(MdCtx *ctx, char *input, MdBuf *out);
int md_csv(MdCtx *ctx, const char *command, char *input, MdBuf *out);
int md_help(MdCtx *ctx, const char *topic, MdBuf *out);
void md_list_functions(const char *filter, MdBuf *out);
void md_show_constant(const MdConstant *c, MdBuf *out);
void md_list_constants(const char *filter, MdBuf *out);
void md_examples(MdBuf *out);

#endif
