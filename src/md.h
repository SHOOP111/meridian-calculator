#ifndef MERIDIAN_MD_H
#define MERIDIAN_MD_H

#include "meridian.h"
#include <complex.h>
#include <stdint.h>

#define MD_MAX_ARGS 128
#define MD_MAX_CELLS 65536
#define MD_UNIT_LABEL 96
#define MD_NAME_MAX 63
#define MD_PI 3.14159265358979323846264338327950288

typedef double complex MdNum;
typedef struct {
    int8_t dim[9];
    double scale, offset;
    char label[MD_UNIT_LABEL];
} MdUnit;

/* Scalars use z and coherent units. Matrices use row-major data. */
typedef struct {
    MdNum z;
    MdNum *data;
    size_t rows, cols;
    MdUnit unit;
} MdValue;

typedef struct MdCtx MdCtx;
typedef struct {
    char *data;
    size_t len, cap;
    int failed;
} MdBuf;

typedef struct {
    const char *name;
    int min_args, max_args;
    const char *usage, *help;
} MdFn;

typedef struct {
    const char *name;
    double re, im;
    const char *unit;
    const char *description;
} MdConstant;

typedef enum {
    MD_NUMBER, MD_NAME, MD_UNARY, MD_BINARY, MD_CALL,
    MD_MATRIX, MD_ATTACH, MD_CONVERT
} MdNodeKind;

typedef struct MdNode {
    MdNodeKind kind;
    int independent_x; /* Numerical call's body omits its first local name. */
    const char *name;
    MdNum number;
    struct MdNode **args;
    size_t argc, rows, cols, pos;
    size_t depth;
    MdUnit *unit;
    const MdFn *builtin, *family;
    const MdConstant *constant;
} MdNode;

void md_puts(MdBuf *b, const char *s);
void md_putc(MdBuf *b, char c);
void md_printf(MdBuf *b, const char *fmt, ...);
int md_fail(MdCtx *ctx, const char *fmt, ...);
int md_hard_fail(MdCtx *ctx, const char *fmt, ...);
void *md_alloc(MdCtx *ctx, size_t bytes);
int md_work(MdCtx *ctx, size_t cost);
MdValue md_scalar(MdNum z);
int md_array(MdCtx *ctx, size_t rows, size_t cols, MdValue *out);
int md_real(MdCtx *ctx, const MdValue *v, double *out);
int md_integer(MdCtx *ctx, const MdValue *v, long long lo, long long hi, long long *out);
double md_angle_scale(MdCtx *ctx);
long double md_positive_log_gamma(long double x);
long double md_log_beta(long double a, long double b);

MdNode *md_parse(MdCtx *ctx, const char *expr);
int md_eval(MdCtx *ctx, const MdNode *node, MdValue *out);
int md_eval_at(MdCtx *ctx, const MdNode *node, const char *var, double x,
               const char *var2, double y, double *out);
int md_probe(MdCtx *ctx, const MdNode *node, const char *var, double x,
             const char *var2, double y, double *out);

MdUnit md_unit_one(void);
int md_unit_parse(const char *text, MdUnit *out, char *err, size_t errcap);
int md_unit_same(const MdUnit *a, const MdUnit *b);
int md_unit_plain(const MdUnit *a);
int md_unit_combine(const MdUnit *a, const MdUnit *b, int divide,
                    MdUnit *out, char *err, size_t errcap);
int md_unit_power(const MdUnit *a, double power, MdUnit *out, char *err, size_t errcap);
void md_units_catalog(const char *filter, MdBuf *out);

extern const MdFn md_linear_fns[], md_stats_fns[], md_numeric_fns[], md_scalar_fns[];
int md_linear_call(MdCtx *ctx, const char *name, const MdValue *args, size_t argc, MdValue *out);
int md_linear_binary(MdCtx *ctx, const char *op, const MdValue *a, const MdValue *b, MdValue *out);
int md_stats_call(MdCtx *ctx, const char *name, const MdValue *args, size_t argc, MdValue *out);
int md_stats_apply(MdCtx *ctx, const MdFn *fn, const MdValue *args, size_t argc, MdValue *out);
int md_numeric_call(MdCtx *ctx, const MdNode *call, MdValue *out);
int md_symbolic(MdCtx *ctx, const char *command, const char *input, MdBuf *out);
int md_exact(const char *input, MdBuf *out, char *err, size_t errcap);

#endif
