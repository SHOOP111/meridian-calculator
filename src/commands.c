#include "engine.h"

#include <ctype.h>
#include <string.h>

/* Help and dispatch use the same catalog. A NULL argument specification
   means that even an accidental trailing token must be rejected. */
typedef enum {
    CMD_GUIDE, CMD_EXAMPLES, CMD_FUNCTIONS, CMD_CONSTANTS, CMD_UNITS, CMD_VARS, CMD_FULL, CMD_DELETE_ENTRY,
    CMD_UNDO, CMD_REDO, CMD_HISTORY, CMD_RESET, CMD_SETTINGS, CMD_ANGLE, CMD_FORMAT, CMD_PRECISION, CMD_SEED,
    CMD_EXACT, CMD_BITS, CMD_SYMBOLIC, CMD_UNCERTAINTY, CMD_GRAPH, CMD_DOMAIN, CMD_CSV, CMD_SAVE, CMD_REPLACE,
    CMD_LOAD, CMD_CLEAR, CMD_QUIT
} Action;

typedef struct {
    const char *name;
    Action action;
    const char *args, *description;
} Command;

static const Command commands[] = {
    {"help", CMD_GUIDE, "[topic]", "Look up a command, function, constant or workspace name."},
    {"examples", CMD_EXAMPLES, NULL, "Show sample expressions and commands."},
    {"functions", CMD_FUNCTIONS, "[filter]", "Search signatures, groups and descriptions."},
    {"constants", CMD_CONSTANTS, "[filter]", "List mathematical and physical constants."},
    {"units", CMD_UNITS, "[filter]", "Find units, prefixes and conversion formulas."},
    {"vars", CMD_VARS, "[filter]", "List variables, functions and ans."},
    {"full", CMD_FULL, "[expression]", "Show all matrix entries. Defaults to ans."},
    {"del", CMD_DELETE_ENTRY, "name", "Delete one variable or user function."},
    {"undo", CMD_UNDO, NULL, "Restore the previous workspace snapshot."},
    {"redo", CMD_REDO, NULL, "Reapply an undone change."},
    {"history", CMD_HISTORY, "[count]", "Show recent inputs, oldest first."},
    {"reset", CMD_RESET, NULL, "Restore the initial workspace and settings. Undo is available."},
    {"settings", CMD_SETTINGS, NULL, "Show the active number and angle settings."},
    {"angle", CMD_ANGLE, "[rad | deg | grad | turn]", "Query or change the angle mode."},
    {"format", CMD_FORMAT, "[auto | fixed | sci | eng]", "Query or change number formatting."},
    {"precision", CMD_PRECISION, "[1..17]", "Set significant digits, or decimal places in fixed mode."},
    {"seed", CMD_SEED, "[unsigned integer]", "Query or set the 64-bit simulation stream state."},
    {"exact", CMD_EXACT, "[options] expression", "Compute an exact fraction. Enter :exact for options."},
    {"bits", CMD_BITS, "expression", "Inspect 32-bit words and floating-point encodings."},
    {"simplify", CMD_SYMBOLIC, "expression", "Simplify a symbolic expression."},
    {"diff", CMD_SYMBOLIC, "expression [, variable [, order]]", "Differentiate, by default once in x."},
    {"grad", CMD_SYMBOLIC, "expression, variable [, ...]", "Compute a symbolic gradient."},
    {"hessian", CMD_SYMBOLIC, "expression, variable [, ...]", "Compute second partial derivatives."},
    {"expand", CMD_SYMBOLIC, "expression [, variable]", "Collect powers of one variable."},
    {"taylor", CMD_SYMBOLIC, "expression [, variable [, center [, degree]]]", "Build a Taylor polynomial."},
    {"integrate", CMD_SYMBOLIC, "expression [, variable]", "Find a symbolic antiderivative."},
    {"uncertainty", CMD_UNCERTAINTY, "model ; name=value,sd [; ...]", "Propagate measurement uncertainty."},
    {"plot", CMD_GRAPH, "expressions [; xmin ; xmax [; ymin ; ymax]]", "Plot up to six functions of x."},
    {"param", CMD_GRAPH, "X(t), Y(t) [; tmin ; tmax]", "Plot a parametric curve."},
    {"polar", CMD_GRAPH, "R(t) [; tmin ; tmax]", "Plot a polar curve."},
    {"svg", CMD_GRAPH, "FILE ; [plot | param | polar] formulas [; bounds]", "Write a new SVG graph."},
    {"domain", CMD_DOMAIN, "FILE ; expression [; radius [; pixels]]", "Color a complex function of z in a new PNG."},
    {"import", CMD_CSV, "name ; FILE [; header]", "Read a numeric CSV as a matrix."},
    {"export", CMD_CSV, "FILE ; expression", "Write a real matrix to a new CSV file."},
    {"save", CMD_SAVE, "FILE", "Save the workspace to a new file."},
    {"save!", CMD_REPLACE, "FILE", "Save the workspace, replacing an existing file."},
    {"load", CMD_LOAD, "FILE", "Load a saved workspace. Undo is available."},
    {"clear", CMD_CLEAR, NULL, "Clear the display and keep the workspace."},
    {"quit", CMD_QUIT, NULL, "Close the calculator."},
    {0}
};

static const Command *lookup(const char *name)
{
    for (const Command *c = commands; c->name; ++c)
        if (!strcmp(name, c->name)) return c;
    return NULL;
}

static void usage(MdBuf *out, const Command *c)
{
    md_printf(out, ":%s", c->name);
    if (c->args) md_printf(out, " %s", c->args);
}

static void show_entry(MdBuf *out, const MdState *state, const char *name, const MdEntry *entry)
{
    if (entry->is_function) md_puts(out, entry->as.fn.source);
    else {
        md_printf(out, "%s = ", name);
        md_format_value(out, state, &entry->as.value, 0);
    }
}

int md_help(MdCtx *ctx, const char *topic, MdBuf *out)
{
    if (!topic || !*topic) {
        md_puts(out, "Meridian " MD_VERSION "\n"
                "  Evaluate  2^8 + sqrt(9)     Store  radius = 4[cm]\n"
                "  Define    area(r) = pi*r^2  Call   area(radius) -> mm^2\n"
                "  Reuse     ans / 2           Matrix [1,2;3,4]\n"
                "  Compare   == != < <= > >=   Logic  and or not if(test,yes,no)\n"
                "  Powers use ^ or **. Implicit multiplication has the same priority as * and /.\n"
                "\nCommands");
        for (const Command *c = commands; c->name; ++c) {
            md_puts(out, "\n  ");
            usage(out, c);
        }
        md_puts(out, "\n\nTry :help sin, :help :plot, :functions probability or :units km/h.");
        return 1;
    }
    if (*topic != ':') {
        const MdGroup *group;
        const MdFn *f = md_builtin(topic, &group);
        if (f) {
            md_printf(out, "%s\n%s\n%s", f->usage, f->help, group->group);
            return 1;
        }
        const MdEntry *entry = md_find(&ctx->state, topic);
        if (entry) {
            show_entry(out, &ctx->state, topic, entry);
            return 1;
        }
        const MdConstant *constant = md_constant(topic);
        if (constant) {
            md_show_constant(constant, out);
            return 1;
        }
    }
    const Command *c = lookup(topic + (*topic == ':'));
    if (!c) return md_fail(ctx, "Unknown help topic '%s'. Try :functions or :help.", topic);
    usage(out, c);
    md_printf(out, "\n%s", c->description);
    return 1;
}

static int read_count(MdCtx *ctx, const char *text, uint64_t min, uint64_t max, uint64_t *out)
{
    uint64_t value = 0;
    for (const char *p = text; *p; ++p) {
        unsigned digit = (unsigned)(*p - '0');
        if (digit > 9 || value > max / 10 || (value == max / 10 && digit > max % 10))
            return md_error_at(ctx, ctx->source_offset + (size_t)(p - text),
                               "Expected a decimal integer from %llu through %llu.",
                               (unsigned long long)min, (unsigned long long)max);
        value = 10 * value + digit;
    }
    if (!*text || value < min)
        return md_fail(ctx, "Expected an integer of at least %llu.", (unsigned long long)min);
    *out = value;
    return 1;
}

static int setting(MdCtx *ctx, const Command *c, const char *arg, MdBuf *out)
{
    MdState *s = &ctx->state;
    if (c->action == CMD_SETTINGS) {
        md_printf(out, "Angle  %s\nFormat  %s\nPrecision  %d",
                  md_angles[s->angle], md_formats[s->format], s->precision);
    } else if (c->action == CMD_ANGLE || c->action == CMD_FORMAT) {
        int angle = c->action == CMD_ANGLE;
        const char *const *names = angle ? md_angles : md_formats;
        int index = angle ? (int)s->angle : (int)s->format;
        if (*arg) {
            int i = 0;
            while (names[i] && strcmp(names[i], arg)) ++i;
            if (!names[i]) return md_fail(ctx, "Use :%s %s.", c->name, c->args);
            if (index != i) {
                index = i;
                if (angle) s->angle = (MdAngle)i;
                else s->format = (MdFormat)i;
                ctx->changed = 1;
            }
        }
        md_printf(out, "%s = %s", c->name, names[index]);
    } else {
        int seed = c->action == CMD_SEED;
        uint64_t value = seed ? s->rng : (uint64_t)s->precision;
        if (*arg) {
            uint64_t n;
            if (!read_count(ctx, arg, seed ? 0 : 1, seed ? UINT64_MAX : 17, &n)) return 0;
            if (value != n) {
                value = n;
                if (seed) s->rng = n;
                else s->precision = (int)n;
                ctx->changed = 1;
            }
        }
        md_printf(out, "%s = %llu", c->name, (unsigned long long)value);
    }
    return 1;
}

static void variables(MdBuf *out, const MdState *state, const char *filter)
{
    for (size_t i = 0; i <= state->count && !out->failed; ++i) {
        const MdEntry *entry = i == state->count ? state->ans : state->entries[i];
        if (!entry) continue;
        const char *name = i == state->count ? "ans" : entry->name;
        if (!md_contains(name, filter)) continue;
        if (out->len) md_putc(out, '\n');
        show_entry(out, state, name, entry);
    }
    if (!out->len) md_puts(out, *filter ? "No matching names." : "The workspace is empty.");
}

static int history(MdCtx *ctx, const MdSession *session, const char *arg, MdBuf *out)
{
    size_t count = md_history_count(session);
    uint64_t limit = MD_HISTORY;
    if (*arg && !read_count(ctx, arg, 1, MD_HISTORY, &limit)) return 0;
    if (!count) md_puts(out, "No previous inputs.");
    size_t start = count > limit ? count - (size_t)limit : 0;
    for (size_t i = start; i < count && !out->failed; ++i) {
        if (i > start) md_putc(out, '\n');
        md_printf(out, "%3zu  %s", i + 1, md_history_line(session, i));
    }
    return 1;
}

static int evaluate(MdCtx *ctx, const char *expr, const char *target, int full,
                    MdBuf *out, MdKind *kind)
{
    MdNode *tree = md_parse(ctx, expr);
    MdValue value;
    if (!tree || !md_eval(ctx, tree, &value)) return 0;
    md_format_value(out, &ctx->state, &value, full);
    if (out->failed) return 0;
    *kind = MD_RESULT;
    return target ? md_assign(ctx, target, &value) : md_store(ctx, "ans", &value);
}

static int expression_line(MdCtx *ctx, char *line, MdBuf *out, MdKind *kind)
{
    /* An assignment has one top-level '='. Leave ==, !=, <= and >= for
       the expression parser, including comparisons in function bodies. */
    unsigned depth = 0;
    for (char *p = line; *p; ++p) {
        if (*p == '(' || *p == '[') ++depth;
        else if (*p == ')' || *p == ']') {
            if (!depth) break;
            --depth;
        }
        if (depth || *p != '=' || p[1] == '=' ||
            (p > line && strchr("!=<>", p[-1]))) continue;
        if (memchr(line, '(', (size_t)(p - line))) {
            if (!md_define(ctx, line)) return 0;
            *p = 0;
            md_printf(out, "Defined %s.", md_trim(line));
            return 1;
        }
        *p = 0;
        char *target = md_trim(line);
        if (!md_identifier(target))
            return md_fail(ctx, "Use name = expression for assignment or == to compare values.");
        if (md_reserved(target)) return md_fail(ctx, "'%s' is a built-in name.", target);
        ctx->source_offset += (size_t)(p + 1 - line);
        return evaluate(ctx, p + 1, target, 0, out, kind);
    }
    return evaluate(ctx, line, NULL, 0, out, kind);
}

int md_execute(MdCtx *ctx, MdSession *session, char *line, MdBuf *out, MdKind *kind)
{
    if (*line != ':') return expression_line(ctx, line, out, kind);
    char *name = line + 1;
    char *arg = name;
    while (*arg && !isspace((unsigned char)*arg)) ++arg;
    if (*arg) *arg++ = 0;
    arg = md_trim(arg);
    const Command *c = lookup(*name ? name : "help");
    if (!c) return md_fail(ctx, "Unknown command ':%s'. Try :help.", name);
    ctx->source_offset += (size_t)(arg - line);
    if (*arg) ctx->pos = ctx->source_offset;
    if (!c->args && *arg) return md_fail(ctx, ":%s takes no arguments.", c->name);
    switch (c->action) {
    case CMD_GUIDE: return md_help(ctx, arg, out);
    case CMD_EXAMPLES: md_examples(out); return 1;
    case CMD_FUNCTIONS: md_list_functions(arg, out); return 1;
    case CMD_CONSTANTS: md_list_constants(arg, out); return 1;
    case CMD_UNITS: md_units_catalog(arg, out); return 1;
    case CMD_VARS: variables(out, &ctx->state, arg); return 1;
    case CMD_HISTORY: return history(ctx, session, arg, out);
    case CMD_FULL:
        if (*arg) return evaluate(ctx, arg, NULL, 1, out, kind);
        if (!ctx->state.ans) return md_fail(ctx, "No previous result yet.");
        md_format_value(out, &ctx->state, &ctx->state.ans->as.value, 1);
        *kind = MD_RESULT;
        return 1;
    case CMD_DELETE_ENTRY:
        if (!md_identifier(arg)) return md_fail(ctx, "Use :del name.");
        if (!md_delete(ctx, arg)) return 0;
        md_printf(out, "Deleted %s.", arg);
        return 1;
    case CMD_RESET:
        md_reset_state(ctx);
        md_puts(out, "Workspace reset. Use :undo to restore it.");
        return 1;
    case CMD_UNDO: case CMD_REDO: {
        int redo = c->action == CMD_REDO;
        /* Moving the cursor changes the live session. Prepare the complete
           response first so an allocation failure cannot move it. */
        md_puts(out, redo ? "Change reapplied." : "Change undone.");
        if (out->failed) return 0;
        if (!md_move_version(session, redo)) return md_fail(ctx, "Nothing to %s.", c->name);
        return 1;
    }
    case CMD_SETTINGS: case CMD_ANGLE: case CMD_FORMAT: case CMD_PRECISION: case CMD_SEED:
        return setting(ctx, c, arg, out);
    case CMD_EXACT: {
        size_t column = 0;
        int ok = md_exact_at(arg, out, ctx->error, sizeof(ctx->error), &column);
        if (!ok && column) ctx->column = ctx->source_offset + column;
        return ok;
    }
    case CMD_BITS: return md_bits(ctx, arg, out);
    case CMD_SYMBOLIC: return md_symbolic(ctx, c->name, arg, out);
    case CMD_UNCERTAINTY: return md_uncertainty(ctx, arg, out);
    case CMD_GRAPH: return md_graph(ctx, c->name, arg, out);
    case CMD_DOMAIN: return md_domain(ctx, arg, out);
    case CMD_CSV: return md_csv(ctx, c->name, arg, out);
    case CMD_SAVE: case CMD_REPLACE:
        md_printf(out, "Saved workspace to %s", arg);
        return !out->failed && md_save(ctx, arg, c->action == CMD_REPLACE);
    case CMD_LOAD:
        if (!md_load(ctx, arg)) return 0;
        md_printf(out, "Loaded %zu workspace entries from %s", ctx->state.count, arg);
        return 1;
    case CMD_CLEAR: *kind = MD_CLEAR; return 1;
    case CMD_QUIT: *kind = MD_QUIT; return 1;
    }
    return md_fail(ctx, "Unknown command. Try :help.");
}
