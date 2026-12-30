#include "engine.h"

#include <ctype.h>
#include <string.h>

void md_list_functions(const char *filter, MdBuf *out)
{
    if (!filter) filter = "";
    for (const MdGroup *g = md_groups; g->list; ++g) {
        int whole = md_contains(g->group, filter);
        int heading = 0;
        for (const MdFn *f = g->list; f->name; ++f) {
            if (!whole && !md_contains(f->usage, filter) && !md_contains(f->help, filter)
                && !md_contains(f->name, filter)) continue;
            if (!heading) {
                if (out->len) md_puts(out, "\n\n");
                md_puts(out, g->group);
                heading = 1;
            }
            md_printf(out, "\n  %-30s %s", f->usage, f->help);
        }
    }
    if (!out->len) md_puts(out, "No matching functions. Try :functions for the full catalog.");
}

void md_show_constant(const MdConstant *c, MdBuf *out)
{
    MdState display = {.precision = 17, .format = MD_AUTO};
    MdValue value = md_scalar(c->re + I * c->im);
    md_printf(out, "%s = ", c->name);
    md_format_value(out, &display, &value, 0);
    if (c->unit) md_printf(out, "[%s]", c->unit);
    md_printf(out, "  %s", c->description);
}

void md_list_constants(const char *filter, MdBuf *out)
{
    if (!filter) filter = "";
    for (const MdConstant *c = md_constants; c->name; ++c) {
        if (!md_contains(c->name, filter) && !md_contains(c->description, filter)
            && !(c->unit && md_contains(c->unit, filter))) continue;
        if (out->len) md_putc(out, '\n');
        md_show_constant(c, out);
    }
    if (!out->len) md_puts(out, "No matching constants. Try :constants for the full list.");
}

void md_examples(MdBuf *out)
{
    md_puts(out,
        "Enter each line separately\n"
        "\nWorkspace and units\n"
        "  distance = 12[km]\n"
        "  speed(d,t) = d / t\n"
        "  speed(distance, 45[min]) -> km/h\n"
        "  ans -> m/s\n"
        "\nNumbers and logic\n"
        "  if(3 > 2, sqrt(-4), 1/0)\n"
        "  :exact -r 1/28\n"
        "  :bits rol(0x80000001, 4)\n"
        "\nAnalysis\n"
        "  :diff x^2 * sin(x)\n"
        "  integrate(exp(-x^2), x, -1, 1)\n"
        "  solve(x^3-2, x, 1, 2)\n"
        "  linsolve([2,1;1,3], [5;6])\n"
        "  linfit([1,2,3,4], [2,3,5,8])\n"
        "  :uncertainty pi*r^2 ; r=2[cm],0.01\n"
        "\nGraphs\n"
        "  :plot sin(x), cos(x) ; -2*pi ; 2*pi\n"
        "  :polar 1 + cos(t)");
}

/* Edit distance with adjacent transpositions. Only three rows are needed.
   Names are bounded identifiers and suggestions are computed on errors only. */
static unsigned distance(const char *a, size_t n, const char *b, size_t m)
{
    unsigned char rows[3][MD_NAME_MAX + 1];
    for (size_t j = 0; j <= m; ++j) rows[0][j] = (unsigned char)j;
    for (size_t i = 1; i <= n; ++i) {
        unsigned char *row = rows[i % 3], *prev = rows[(i-1) % 3];
        row[0] = (unsigned char)i;
        for (size_t j = 1; j <= m; ++j) {
            unsigned d = prev[j-1] + (tolower((unsigned char)a[i-1]) !=
                                      tolower((unsigned char)b[j-1]));
            if (prev[j] + 1u < d) d = prev[j] + 1u;
            if (row[j-1] + 1u < d) d = row[j-1] + 1u;
            if (i > 1 && j > 1 && a[i-1] == b[j-2] && a[i-2] == b[j-1]) {
                unsigned swap = rows[(i-2) % 3][j-2] + 1u;
                if (swap < d) d = swap;
            }
            row[j] = (unsigned char)d;
        }
    }
    return rows[n % 3][m];
}

typedef struct {
    const char *input, *best;
    size_t length;
    unsigned limit;
} Suggestion;

static void consider(Suggestion *s, const char *name)
{
    size_t n = strlen(name);
    if (!s->limit || n > MD_NAME_MAX || n + s->limit <= s->length ||
        s->length + s->limit <= n) return;
    unsigned cost = distance(s->input, s->length, name, n);
    if (cost < s->limit) {
        s->best = name;
        s->limit = cost;
    }
}

void md_suggest(MdCtx *ctx, const char *name, int function)
{
    size_t n = strlen(name);
    Suggestion s = {name, NULL, n, n <= 1 ? 1u : n <= 5 ? 2u : 3u};
    if (!function)
        for (const MdBinding *b = ctx->locals; b; b = b->next) consider(&s, b->name);
    for (size_t i = 0; i < ctx->state.count; ++i) {
        const MdEntry *e = ctx->state.entries[i];
        if (e->is_function == function) consider(&s, e->name);
    }
    if (function) {
        for (const MdGroup *g = md_groups; g->list; ++g)
            for (const MdFn *f = g->list; f->name; ++f) consider(&s, f->name);
    } else {
        if (ctx->state.ans) consider(&s, "ans");
        for (const MdConstant *c = md_constants; c->name; ++c) consider(&s, c->name);
    }
    const char *what = function ? "function" : "name";
    if (s.best) md_hard_fail(ctx, "Unknown %s '%s'. Did you mean '%s'?", what, name, s.best);
    else md_hard_fail(ctx, "Unknown %s '%s'. Try %s.", what, name,
                      function ? ":functions" : ":vars or :constants");
}
