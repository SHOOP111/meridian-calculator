#ifndef MERIDIAN_H
#define MERIDIAN_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MD_VERSION "1.0.0"
#define MD_LINE_MAX 16384
#define MD_SAMPLE_MAX 65536

typedef struct MdSession MdSession;
typedef enum {
    MD_EMPTY, MD_RESULT, MD_INFO, MD_ERROR, MD_QUIT, MD_CLEAR
} MdKind;

typedef struct {
    MdKind kind;
    char *text;          /* Owned UTF-8 string, possibly NULL */
    size_t column;       /* 1-based byte location, or 0 if not applicable */
} MdReply;

/* Use a session sequentially. Separate sessions own independent state. */
MdSession *md_create(void);
void md_destroy(MdSession *session);

/* Evaluate one UTF-8 line. Numeric results update ans. An error leaves the
   session snapshot unchanged. Release each reply with md_reply_free. */
MdReply md_run(MdSession *session, const char *line);
void md_reply_free(MdReply *reply);
const char *md_angle(const MdSession *session);
const char *md_format(const MdSession *session);
int md_precision(const MdSession *session);
/* Compare before and after md_run to invalidate cached calculations.
   A commit, undo or redo advances this counter. History alone does not. */
size_t md_revision(const MdSession *session);

/* History is oldest first. Borrowed lines may expire at the next md_run. */
size_t md_history_count(const MdSession *session);
const char *md_history_line(const MdSession *session, size_t index);
/* Query the static catalog from index 0 through the first NULL return. */
const char *md_function(size_t index, const char **usage, const char **description,
                        const char **group);

/* Sample a real expression without changing variables, ans, or history.
   Use 1..MD_SAMPLE_MAX coordinates. x and y may be identical. Missing
   values become NAN. Returns 0 with a diagnostic on failure, including
   when the entire sample is missing. */
int md_sample(MdSession *session, const char *expr, const char *variable,
              const double *x, double *y, size_t count, char *err, size_t errcap);

/* For refining part of a plot. An entirely missing interval is allowed.
   Syntax, structural and resource errors still fail the request. */
int md_sample_range(MdSession *session, const char *expr, const char *variable,
                    const double *x, double *y, size_t count, char *err, size_t errcap);

#ifdef __cplusplus
}
#endif
#endif
