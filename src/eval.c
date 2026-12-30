#include "engine.h"

#include <math.h>
#include <string.h>

static const MdFn control_fns[] = {
    {"if", 3, 3, "if(test, yes, no)", "Evaluate only the chosen branch."},
    {0}
};

const MdGroup md_groups[] = {
    {"Control", control_fns},
    {"Scientific", md_scalar_fns},
    {"Programmer", md_programmer_fns},
    {"Calculus and solvers", md_numeric_fns},
    {"Linear algebra and signals", md_linear_fns},
    {"Statistics, probability and finance", md_stats_fns},
    {NULL, NULL}
};

const MdFn *md_builtin(const char *name, const MdGroup **which)
{
    for (const MdGroup *g = md_groups; g->list; ++g)
        for (const MdFn *f = g->list; f->name; ++f)
            if (!strcmp(name, f->name)) {
                if (which) *which = g;
                return f;
            }
    if (which) *which = NULL;
    return NULL;
}

const char *md_function(size_t index, const char **usage, const char **description,
                        const char **group)
{
    for (const MdGroup *g = md_groups; g->list; ++g)
        for (const MdFn *f = g->list; f->name; ++f)
            if (index-- == 0) {
                if (usage) *usage = f->usage;
                if (description) *description = f->help;
                if (group) *group = g->group;
                return f->name;
            }
    if (usage) *usage = NULL;
    if (description) *description = NULL;
    if (group) *group = NULL;
    return NULL;
}

/* A function body sees only its own parameters and globals. A sample can
   therefore affect it only through a reference in one of its arguments.
   Counting a locally rebound name as a dependency is conservative. */
int md_references(const MdNode *node, const char *name)
{
    if (node->kind == MD_NAME && !strcmp(node->name, name)) return 1;
    for (size_t i = 0; i < node->argc; ++i)
        if (md_references(node->args[i], name)) return 1;
    return 0;
}

static int resolve(MdCtx *ctx, const MdNode *node, MdValue *out)
{
    const char *name = node->name;
    for (const MdBinding *b = ctx->locals; b; b = b->next) {
        if (!strcmp(b->name, name)) {
            *out = b->value;
            return 1;
        }
    }
    const MdConstant *c = node->constant;
    if (c) {
        *out = md_scalar(c->re + I * c->im);
        if (node->unit) out->unit = *node->unit;
        return 1;
    }
    MdEntry *entry = md_find(&ctx->state, name);
    if (entry) {
        if (entry->is_function) return md_hard_fail(ctx, "Call %s with parentheses.", name);
        *out = entry->as.value;
        return 1;
    }
    if (!strcmp(name, "ans")) return md_hard_fail(ctx, "No previous result yet.");
    if (md_builtin(name, NULL)) return md_hard_fail(ctx, "Call %s with parentheses.", name);
    md_suggest(ctx, name, 0);
    return 0;
}

static int unary(MdCtx *ctx, const MdNode *n, MdValue *out)
{
    MdValue v;
    if (!md_eval(ctx, n->args[0], &v)) return 0;
    const char *op = n->name;
    if (*op == '+') { *out = v; return 1; }
    if (*op == '-') {
        if (!v.data) {
            *out = v;
            /* Negate the displayed reading, including an affine scale. */
            if (v.unit.offset) out->z = 2*v.unit.offset - creal(v.z);
            else if (cimag(v.z) == 0) out->z = -creal(v.z);
            else out->z = -v.z;
            return 1;
        }
        if (!md_array(ctx, v.rows, v.cols, out)) return 0;
        for (size_t i = 0; i < v.rows * v.cols; ++i) out->data[i] = -v.data[i];
        return 1;
    }
    if (!strcmp(op, "not")) {
        int t;
        if (!md_truth(ctx, &v, &t)) return 0;
        *out = md_scalar(!t);
        return 1;
    }
    if (*op == '~') return md_programmer_call(ctx, "bnot", &v, 1, out);
    const char *fn = op[1] ? "dfact" : "fact";
    return md_scalar_call(ctx, fn, &v, 1, out);
}

static int binary_node(MdCtx *ctx, const MdNode *n, MdValue *out)
{
    MdValue a, b;
    if (!md_eval(ctx, n->args[0], &a)) return 0;
    int is_and = !strcmp(n->name, "&&");
    if (is_and || !strcmp(n->name, "||")) {
        int test;
        if (!md_truth(ctx, &a, &test)) return 0;
        if (test == is_and) {
            if (!md_eval(ctx, n->args[1], &b) || !md_truth(ctx, &b, &test)) return 0;
        }
        *out = md_scalar(test);
        return 1;
    }
    if (!md_eval(ctx, n->args[1], &b)) return 0;
    return md_binary(ctx, n->name, &a, &b, out);
}

static int unit_node(MdCtx *ctx, const MdNode *n, MdValue *out)
{
    MdValue v;
    if (!md_eval(ctx, n->args[0], &v)) return 0;
    if (v.data) return md_fail(ctx, "Only scalar values can carry units.");
    if (n->unit->offset && cimag(v.z) != 0)
        return md_fail(ctx, "Offset temperatures require a real number.");
    if (n->kind == MD_CONVERT) {
        if (!md_unit_same(&v.unit, n->unit))
            return md_fail(ctx, "Cannot convert [%s] to [%s]. Dimensions differ.",
                           v.unit.label[0] ? v.unit.label : "1",
                           n->unit->label[0] ? n->unit->label : "1");
    } else {
        if (!md_unit_plain(&v.unit))
            return md_fail(ctx, "Use -> to convert a quantity that already has units.");
        MdNum scaled = v.z * n->unit->scale;
        if ((creal(v.z) && !creal(scaled)) || (cimag(v.z) && !cimag(scaled)))
            return md_fail(ctx, "Magnitude is too small to represent in coherent units.");
        v.z = scaled;
        if (n->unit->offset) {
            v.z = creal(scaled) + n->unit->offset;
            if (creal(scaled) && creal(v.z) == n->unit->offset)
                return md_fail(ctx, "Temperature reading is below the precision of this offset scale.");
        }
    }
    *out = v;
    out->unit = *n->unit;
    return 1;
}

static int matrix_node(MdCtx *ctx, const MdNode *n, MdValue *out)
{
    if (!md_array(ctx, n->rows, n->cols, out)) return 0;
    for (size_t i = 0; i < n->argc; ++i) {
        MdMark mark = md_mark(ctx);
        MdValue item;
        if (!md_eval(ctx, n->args[i], &item)) return 0;
        if (item.data || !md_unit_plain(&item.unit))
            return md_fail(ctx, "Matrix entry %zu must be a dimensionless scalar.", i + 1);
        out->data[i] = item.z;
        md_rewind(ctx, mark);
    }
    return 1;
}

static int call_user(MdCtx *ctx, const MdNode *n, const MdUserFn *fn, MdValue *out)
{
    if (n->argc != fn->argc)
        return md_hard_fail(ctx, "%s expects %zu arguments, received %zu.",
                            n->name, fn->argc, n->argc);
    if (ctx->call_depth >= 64)
        return md_hard_fail(ctx, "Function recursion exceeded 64 calls in %s.", n->name);
    MdBinding *bindings = fn->argc ? md_alloc(ctx, fn->argc * sizeof(*bindings)) : NULL;
    if (fn->argc && !bindings) return 0;
    const MdBinding *locals = NULL;
    for (size_t i = 0; i < fn->argc; ++i) {
        MdBinding *b = bindings + i;
        if (!md_eval(ctx, n->args[i], &b->value)) return 0;
        b->name = fn->params[i];
        b->next = locals;
        locals = b;
    }
    /* Function bodies see their parameters and globals, never caller locals. */
    const MdBinding *saved = ctx->locals;
    ctx->locals = locals;
    ++ctx->call_depth;
    int ok = md_eval(ctx, fn->body, out);
    --ctx->call_depth;
    ctx->locals = saved;
    return ok;
}

static int call(MdCtx *ctx, const MdNode *n, MdValue *out)
{
    const MdFn *fn = n->builtin;
    if (!fn) {
        MdEntry *entry = md_find(&ctx->state, n->name);
        if (!entry) {
            md_suggest(ctx, n->name, 1);
            return 0;
        }
        if (!entry->is_function)
            return md_hard_fail(ctx, "'%s' is a value. Use * for multiplication.", n->name);
        return call_user(ctx, n, &entry->as.fn, out);
    }
    if (n->argc < (size_t)fn->min_args || n->argc > (size_t)fn->max_args)
        return md_hard_fail(ctx, "Wrong argument count. Use %s.", fn->usage);
    if (n->family == control_fns) {
        MdValue v;
        int test;
        if (!md_eval(ctx, n->args[0], &v) || !md_truth(ctx, &v, &test)) return 0;
        return md_eval(ctx, n->args[test ? 1 : 2], out);
    }
    if (n->family == md_numeric_fns) return md_numeric_call(ctx, n, out);

    /* Small calls dominate sampled expressions. Larger argument lists use
       the bounded arena so deep calls cannot reserve a full list per frame. */
    MdValue local[2], *args = n->argc ? local : NULL;
    if (n->argc > 2) {
        args = md_alloc(ctx, n->argc * sizeof(*args));
        if (!args) return 0;
    }
    for (size_t i = 0; i < n->argc; ++i)
        if (!md_eval(ctx, n->args[i], &args[i])) return 0;
    if (n->family == md_linear_fns)
        return md_linear_call(ctx, n->name, args, n->argc, out);
    if (n->family == md_stats_fns)
        return md_stats_apply(ctx, fn, args, n->argc, out);
    if (n->family == md_programmer_fns)
        return md_programmer_apply(ctx, fn, args, n->argc, out);
    if (n->family == md_scalar_fns)
        return md_scalar_apply(ctx, fn, args, n->argc, out);
    return md_hard_fail(ctx, "Unknown function group for '%s'.", fn->name);
}

int md_eval(MdCtx *ctx, const MdNode *n, MdValue *out)
{
    if (!n || ctx->error[0]) return 0;
    if (ctx->depth >= 192) return md_hard_fail(ctx, "Evaluation nesting limit reached.");
    if (!md_work(ctx, 1)) return 0;
    size_t saved_pos = ctx->pos;
    if (!ctx->call_depth) ctx->pos = n->pos;
    MdMark mark = md_mark(ctx);
    ++ctx->depth;
    int ok = 0;
    switch (n->kind) {
        case MD_NUMBER: *out = md_scalar(n->number); ok = 1; break;
        case MD_NAME: ok = resolve(ctx, n, out); break;
        case MD_UNARY: ok = unary(ctx, n, out); break;
        case MD_BINARY: ok = binary_node(ctx, n, out); break;
        case MD_CALL: ok = call(ctx, n, out); break;
        case MD_MATRIX: ok = matrix_node(ctx, n, out); break;
        case MD_ATTACH: case MD_CONVERT: ok = unit_node(ctx, n, out); break;
    }
    /* Matrix literals validate each cell. Stored values, evaluated parameters
       and the branch returned by if have already been validated too. */
    int checked = n->kind == MD_NAME || n->kind == MD_MATRIX ||
                  (n->kind == MD_CALL && (!n->builtin || n->family == control_fns));
    if (ok && (!checked || !out->data)) ok = md_valid(ctx, out);
    if (!ok && !ctx->error[0]) md_fail(ctx, "Evaluation failed.");
    /* A scalar owns no pointers. All of its temporary arguments can go now. */
    if (!ok || !out->data) md_rewind(ctx, mark);
    else md_keep_matrix(ctx, mark, out);
    --ctx->depth;
    ctx->pos = saved_pos;
    return ok;
}

int md_eval_at(MdCtx *ctx, const MdNode *node, const char *var, double x,
               const char *var2, double y, double *out)
{
    if (!isfinite(x) || (var2 && !isfinite(y)))
        return md_fail(ctx, "Expected a finite sample coordinate.");
    if (!node || ctx->error[0]) return 0;
    /* A constant or an identity function needs no temporary bindings.
       Charge it just like one ordinary leaf evaluation. */
    if (ctx->depth < 192 && node->kind == MD_NUMBER) {
        *out = creal(node->number);
        return md_work(ctx, 1);
    }
    if (ctx->depth < 192 && node->kind == MD_NAME) {
        int second = var2 && !strcmp(node->name, var2);
        if (second || !strcmp(node->name, var)) {
            *out = second ? y : x;
            return md_work(ctx, 1);
        }
    }
    MdMark mark = md_mark(ctx);
    MdBinding first = {var, md_scalar(x), ctx->locals};
    MdBinding second = {var2, md_scalar(y), &first};
    ctx->locals = var2 ? &second : &first;
    ++ctx->sampling;
    MdValue v;
    int ok = md_eval(ctx, node, &v) && md_real(ctx, &v, out);
    --ctx->sampling;
    ctx->locals = first.next;
    md_rewind(ctx, mark);
    return ok;
}

int md_probe(MdCtx *ctx, const MdNode *node, const char *var, double x,
             const char *var2, double y, double *out)
{
    if (md_eval_at(ctx, node, var, x, var2, y, out)) return 1;
    if (ctx->fatal) return -1;
    ctx->error[0] = 0;
    ctx->column = 0;
    *out = NAN;
    return 0;
}
