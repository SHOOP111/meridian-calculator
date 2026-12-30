#include "engine.h"

#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Binding powers run from conversion at the bottom to postfix operations.
   Implicit multiplication and explicit * and / have identical precedence. */
enum {
    BP_CONVERT = 1, BP_OR, BP_AND, BP_EQ, BP_ORDER, BP_BITOR, BP_BITAND,
    BP_SHIFT, BP_SUM, BP_PRODUCT, BP_SIGN, BP_POWER, BP_POSTFIX
};

typedef enum {
    T_END, T_BAD, T_NUMBER, T_IDENT, T_OP, T_OPEN, T_CLOSE, T_LEFT,
    T_RIGHT, T_COMMA, T_SEMI, T_ARROW, T_DEG, T_SQUARE, T_CUBE, T_ROOT
} Token;

typedef struct {
    MdCtx *ctx;
    const char *src;
    size_t at, start, nodes;
    unsigned level;
    Token token;
    const char *word;
    double number;
} Parser;

static MdNode *expression(Parser *p, int minimum);

static size_t position(const Parser *p)
{
    return p->start + p->ctx->source_offset;
}

static void invalid(Parser *p, const char *what)
{
    p->token = T_BAD;
    md_error_at(p->ctx, position(p), "%s", what);
}

static int digit_value(unsigned char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 99;
}

static int scan_digits(Parser *p, int base)
{
    const char *s = p->src;
    size_t begin = p->at;
    while (digit_value((unsigned char)s[p->at]) < base) {
        ++p->at;
        if (s[p->at] == '_') {
            if (digit_value((unsigned char)s[p->at+1]) >= base) {
                invalid(p, "Use a digit separator only between digits.");
                return 0;
            }
            ++p->at;
        }
    }
    return p->at > begin;
}

static void number(Parser *p)
{
    const char *s = p->src;
    p->token = T_NUMBER;
    int base = 10;
    if (s[p->at] == '0') {
        switch (s[p->at+1]) {
            case 'b': case 'B': base = 2; break;
            case 'o': case 'O': base = 8; break;
            case 'x': case 'X': base = 16; break;
        }
    }
    if (base != 10) {
        p->at += 2;
        if (!scan_digits(p, base) || isdigit((unsigned char)s[p->at])) {
            invalid(p, "Invalid digits in base-prefixed number.");
            return;
        }
        double value = 0;
        for (size_t i = p->start + 2; i < p->at; ++i) {
            if (s[i] != '_') value = value * base + digit_value((unsigned char)s[i]);
            if (value >= 0x1p53) {
                invalid(p, "Base literal exceeds 53 bits. Use :exact for larger integers.");
                return;
            }
        }
        p->number = value;
        return;
    }

    scan_digits(p, 10);
    if (p->token == T_BAD) return;
    if (s[p->at] == '.' && (!s[p->at+1] || !strchr("*/^", s[p->at+1]))) {
        ++p->at;
        if (s[p->at] == '_') {
            invalid(p, "Use a digit separator only between digits.");
            return;
        }
        scan_digits(p, 10);
    }
    if (p->token == T_BAD) return;
    if (s[p->at] == 'E' || s[p->at] == 'e') {
        size_t i = p->at + 1;
        if (s[i] == '-' || s[i] == '+') ++i;
        if (isdigit((unsigned char)s[i])) {
            p->at = i;
            scan_digits(p, 10);
            if (p->token == T_BAD) return;
        }
    }
    size_t len = p->at - p->start;
    char small[80];
    char *tmp = len < sizeof(small) ? small : md_alloc(p->ctx, len + 1);
    if (!tmp) { p->token = T_BAD; return; }
    size_t j = 0;
    int significand = 1, nonzero = 0;
    for (size_t i = p->start; i < p->at; ++i) {
        if (s[i] == '_') continue;
        if (s[i] == 'e' || s[i] == 'E') significand = 0;
        if (significand && s[i] >= '1' && s[i] <= '9') nonzero = 1;
        tmp[j++] = s[i];
    }
    tmp[j] = 0;
    char *end;
    errno = 0;
    p->number = strtod(tmp, &end);
    /* ERANGE is permitted for a representable subnormal. Conversely some
       libraries do not set it on complete underflow to zero. */
    if (*end || !isfinite(p->number) || (nonzero && p->number == 0) ||
        (errno == ERANGE && p->number >= DBL_MAX))
        invalid(p, "Number outside floating-point range. Try :exact.");
}

static void next(Parser *p)
{
    const char *s = p->src;
    while (isspace((unsigned char)s[p->at])) ++p->at;
    p->start = p->at;
    p->word = NULL;
    unsigned char c = (unsigned char)s[p->at];
    if (!c) { p->token = T_END; return; }
    if (isdigit(c) || (c == '.' && isdigit((unsigned char)s[p->at+1]))) {
        number(p);
        return;
    }
    if (isalpha(c) || c == '_') {
        ++p->at;
        while (isalnum((unsigned char)s[p->at]) || s[p->at] == '_') ++p->at;
        size_t len = p->at - p->start;
        if (len > MD_NAME_MAX) { invalid(p, "Name is longer than 63 bytes."); return; }
        p->word = md_strndup(p->ctx, s + p->start, len);
        if (!p->word) { p->token = T_BAD; return; }
        p->token = T_IDENT;
        if (!strcmp(p->word, "and")) { p->token = T_OP; p->word = "&&"; }
        if (!strcmp(p->word, "or"))  { p->token = T_OP; p->word = "||"; }
        if (!strcmp(p->word, "not")) { p->token = T_OP; p->word = "not"; }
        return;
    }

    static const struct { const char *spelling; Token kind; const char *word; } symbols[] = {
        {"->",T_ARROW,0}, {"**",T_OP,"^"}, {"!!",T_OP,"!!"}, {"!=",T_OP,"!="},
        {"==",T_OP,"=="}, {"<=",T_OP,"<="}, {">=",T_OP,">="},
        {"<<",T_OP,"<<"}, {">>",T_OP,">>"}, {"&&",T_OP,"&&"}, {"||",T_OP,"||"},
        {".*",T_OP,".*"}, {"./",T_OP,"./"}, {".^",T_OP,".^"},
        {"(",T_OPEN,0}, {")",T_CLOSE,0}, {"[",T_LEFT,0}, {"]",T_RIGHT,0},
        {",",T_COMMA,0}, {";",T_SEMI,0},
        {"+",T_OP,"+"}, {"-",T_OP,"-"}, {"*",T_OP,"*"}, {"/",T_OP,"/"},
        {"^",T_OP,"^"}, {"!",T_OP,"!"}, {"%",T_OP,"%"},
        {"&",T_OP,"&"}, {"|",T_OP,"|"}, {"~",T_OP,"~"},
        {"<",T_OP,"<"}, {">",T_OP,">"},
        {"π",T_IDENT,"pi"}, {"τ",T_IDENT,"tau"}, {"φ",T_IDENT,"phi"},
        {"×",T_OP,"*"}, {"·",T_OP,"*"}, {"⋅",T_OP,"*"}, {"÷",T_OP,"/"}, {"−",T_OP,"-"},
        {"≤",T_OP,"<="}, {"≥",T_OP,">="}, {"≠",T_OP,"!="}, {"→",T_ARROW,0},
        {"²",T_SQUARE,0}, {"³",T_CUBE,0}, {"√",T_ROOT,0}, {"°",T_DEG,0}
    };
    for (size_t i = 0; i < sizeof(symbols) / sizeof(*symbols); ++i) {
        const char *sym = symbols[i].spelling;
        if ((unsigned char)*sym != c) continue;
        size_t len = strlen(sym);
        if (!strncmp(s + p->at, sym, len)) {
            p->token = symbols[i].kind;
            p->word = symbols[i].word;
            p->at += len;
            return;
        }
    }
    invalid(p, c == '=' ? "Use == for comparison or assign at the beginning of a line."
                         : "Unrecognized symbol in expression.");
}

static int op(const Parser *p, const char *name)
{
    return p->token == T_OP && !strcmp(p->word, name);
}

static MdNode *node(Parser *p, MdNodeKind kind, const char *name, size_t pos,
                    size_t count, MdNode *const *args)
{
    if (++p->nodes > MD_MAX_NODES) {
        md_error_at(p->ctx, pos, "Expression exceeds %d nodes.", MD_MAX_NODES);
        return NULL;
    }
    /* Store the child pointers directly after the node in the same block.
       Count is bounded by MD_MAX_CELLS for lists, or two for operators. */
    MdNode *n = md_alloc(p->ctx, sizeof(*n) + count * sizeof(*n->args));
    if (!n) return NULL;
    n->kind = kind;
    n->name = name;
    if (kind == MD_CALL) {
        const MdGroup *group = NULL;
        n->builtin = md_builtin(name, &group);
        if (group) n->family = group->list;
    } else if (kind == MD_NAME) {
        /* Constant units never depend on the session. Local bindings still
           take precedence at evaluation time. */
        n->constant = md_constant(name);
        if (n->constant && n->constant->unit) {
            char why[MD_ERR_MAX] = {0};
            n->unit = md_alloc(p->ctx, sizeof(*n->unit));
            if (!n->unit) return NULL;
            if (!md_unit_parse(n->constant->unit, n->unit, why, sizeof(why))) {
                md_error_at(p->ctx, pos, "Cannot resolve %s. %s", name, why);
                return NULL;
            }
        }
    }
    n->pos = pos;
    n->argc = count;
    n->depth = 1;
    if (count) {
        n->args = (MdNode **)(n + 1);
        for (size_t i = 0; i < count; i++) {
            if (!args[i]) return NULL;
            n->args[i] = args[i];
            if (n->depth <= args[i]->depth) n->depth = args[i]->depth + 1;
        }
        if (n->depth > MD_MAX_DEPTH) {
            md_error_at(p->ctx, pos, "Expression exceeds %d nested operations.", MD_MAX_DEPTH);
            return NULL;
        }
        /* Nested sums and integrals can themselves be sampled many times.
           Only cache the dependency. Each call still uses its own scope. */
        if (n->family == md_numeric_fns && count >= 2 && args[1]->kind == MD_NAME)
            n->independent_x = !md_references(args[0], args[1]->name);
    }
    return n;
}

static MdNode *binary(Parser *p, const char *name, size_t pos, MdNode *a, MdNode *b)
{
    MdNode *args[] = {a,b};
    return node(p, MD_BINARY, name, pos, 2, args);
}

static MdNode *list(Parser *p, size_t pos, const char *function)
{
    next(p);
    size_t argc = 0, cap = 0, rows = 0, cols = 0, width = 0;
    MdNode **args = NULL;
    if (function && p->token == T_CLOSE) {
        next(p);
        return node(p, MD_CALL, function, pos, 0, NULL);
    }
    for (;;) {
        if (argc == (function ? MD_MAX_ARGS : MD_MAX_CELLS)) {
            invalid(p, function ? "Too many function arguments." : "Matrix literal too large.");
            return NULL;
        }
        if (argc == cap) {
            cap = cap ? cap * 2 : 4;
            MdNode **more = md_alloc(p->ctx, cap * sizeof(*args));
            if (!more) return NULL;
            if (argc) memcpy(more, args, argc * sizeof(*args));
            args = more;
        }
        MdNode *item = expression(p, BP_CONVERT);
        if (!item) return NULL;
        args[argc++] = item;
        ++width;
        if (p->token == T_COMMA) { next(p); continue; }
        if (function) {
            if (p->token != T_CLOSE) {
                invalid(p, "Expected ',' or ')' after an argument.");
                return NULL;
            }
            next(p);
            return node(p, MD_CALL, function, pos, argc, args);
        }
        if (p->token != T_RIGHT && p->token != T_SEMI) {
            invalid(p, "Expected ',' between entries, ';' between rows, or ']'.");
            return NULL;
        }
        if (rows && width != cols) {
            invalid(p, "All matrix rows must have the same width.");
            return NULL;
        }
        ++rows;
        cols = width;
        width = 0;
        int done = p->token == T_RIGHT;
        next(p);
        if (done) break;
    }
    MdNode *m = node(p, MD_MATRIX, NULL, pos, argc, args);
    if (m) { m->rows = rows; m->cols = cols; }
    return m;
}

static MdNode *quantity(Parser *p, MdNode *value)
{
    const char *s = p->src;
    size_t pos = position(p);
    int convert = p->token == T_ARROW;
    const char *text;
    if (p->token == T_DEG) {
        text = "deg";
    } else {
        while (isspace((unsigned char)s[p->at])) ++p->at;
        int bracket = !convert || s[p->at] == '[';
        if (convert && bracket) ++p->at;
        size_t start = p->at;
        int level = 0;
        while (s[p->at]) {
            char c = s[p->at];
            if (c == ']') break;
            if (!bracket) {
                if (!level && (c == ',' || c == ';' || c == ')')) break;
                if (c == '(') ++level;
                if (c == ')') --level;
            }
            ++p->at;
        }
        size_t end = p->at;
        while (end > start && isspace((unsigned char)s[end-1])) --end;
        if (bracket && s[p->at] != ']') {
            invalid(p, "Missing ']' after unit.");
            return NULL;
        }
        if (bracket) ++p->at;
        if (start == end) { invalid(p, "Expected a unit such as m/s."); return NULL; }
        text = md_strndup(p->ctx, s + start, end - start);
        if (!text) return NULL;
    }
    MdNode *n = node(p, convert ? MD_CONVERT : MD_ATTACH, text, pos, 1, &value);
    if (!n) return NULL;
    n->unit = md_alloc(p->ctx, sizeof(MdUnit));
    if (!n->unit) return NULL;
    char msg[MD_ERR_MAX] = {0};
    if (!md_unit_parse(text, n->unit, msg, sizeof(msg))) {
        md_error_at(p->ctx, pos, "%s", msg[0] ? msg : "Invalid unit.");
        return NULL;
    }
    next(p);
    return n;
}

static MdNode *prefix(Parser *p)
{
    size_t pos = position(p);
    if (p->token == T_NUMBER) {
        MdNode *n = node(p, MD_NUMBER, NULL, pos, 0, NULL);
        if (n) n->number = p->number;
        next(p);
        return n;
    }
    if (p->token == T_IDENT) {
        const char *name = p->word;
        next(p);
        if (p->token == T_OPEN) return list(p, pos, name);
        return node(p, MD_NAME, name, pos, 0, NULL);
    }
    if (p->token == T_LEFT) return list(p, pos, NULL);
    if (p->token == T_OPEN) {
        next(p);
        MdNode *n = expression(p, BP_CONVERT);
        if (!n) return NULL;
        if (p->token != T_CLOSE) { invalid(p, "Expected ')'."); return NULL; }
        next(p);
        return n;
    }
    if (op(p,"+") || op(p,"-") || op(p,"not") || op(p,"!") || op(p,"~") ||
        p->token == T_ROOT) {
        int root = p->token == T_ROOT;
        const char *name = root ? "sqrt" : op(p,"!") ? "not" : p->word;
        next(p);
        MdNode *child = expression(p, BP_SIGN);
        if (!child) return NULL;
        return node(p, root ? MD_CALL : MD_UNARY, name, pos, 1, &child);
    }
    invalid(p, "Expected a number, name, matrix or parenthesized expression.");
    return NULL;
}

static int binding(const Parser *p)
{
    if (p->token == T_ARROW) return BP_CONVERT;
    if (p->token == T_LEFT || p->token == T_DEG ||
        p->token == T_SQUARE || p->token == T_CUBE || op(p,"!") || op(p,"!!"))
        return BP_POSTFIX;
    if (op(p,"^") || op(p,".^")) return BP_POWER;
    if (op(p,"*") || op(p,"/") || op(p,"%") || op(p,".*") || op(p,"./") ||
        p->token == T_IDENT || p->token == T_OPEN || p->token == T_ROOT)
        return BP_PRODUCT;
    if (op(p,"+") || op(p,"-")) return BP_SUM;
    if (op(p,"<<") || op(p,">>")) return BP_SHIFT;
    if (op(p,"&")) return BP_BITAND;
    if (op(p,"|")) return BP_BITOR;
    if (op(p,"<") || op(p,">") || op(p,"<=") || op(p,">=")) return BP_ORDER;
    if (op(p,"==") || op(p,"!=")) return BP_EQ;
    if (op(p,"&&")) return BP_AND;
    if (op(p,"||")) return BP_OR;
    return 0;
}

static MdNode *parse_level(Parser *p, int minimum)
{
    MdNode *left = prefix(p);
    while (left) {
        int power = binding(p);
        if (power < minimum) break;
        size_t pos = position(p);
        if (p->token == T_LEFT || p->token == T_ARROW || p->token == T_DEG) {
            left = quantity(p, left);
        } else if (p->token == T_SQUARE || p->token == T_CUBE) {
            MdNode *n = node(p, MD_NUMBER, NULL, pos, 0, NULL);
            if (!n) return NULL;
            n->number = p->token == T_SQUARE ? 2 : 3;
            next(p);
            left = binary(p, "^", pos, left, n);
        } else if (power == BP_POSTFIX) {
            const char *name = p->word;
            next(p);
            left = node(p, MD_UNARY, name, pos, 1, &left);
        } else {
            const char *name = "*";
            if (p->token == T_OP) { name = p->word; next(p); }
            MdNode *right = expression(p, power == BP_POWER ? power : power + 1);
            if (!right) return NULL;
            left = binary(p, name, pos, left, right);
        }
    }
    return left;
}

static MdNode *expression(Parser *p, int minimum)
{
    if (p->level >= MD_MAX_DEPTH) {
        invalid(p, "Too many nested expressions.");
        return NULL;
    }
    ++p->level;
    MdNode *result = parse_level(p, minimum);
    --p->level;
    return result;
}

MdNode *md_parse(MdCtx *ctx, const char *expr)
{
    if (!expr || strlen(expr) > MD_LINE_MAX) {
        md_fail(ctx, "Expressions are limited to %d bytes.", MD_LINE_MAX);
        return NULL;
    }
    Parser p = {.ctx=ctx, .src=expr};
    next(&p);
    MdNode *root = expression(&p, BP_CONVERT);
    if (!root || ctx->error[0]) return NULL;
    if (p.token != T_END) {
        md_error_at(ctx, position(&p), "Unexpected input. Check operators and brackets.");
        return NULL;
    }
    return root;
}
