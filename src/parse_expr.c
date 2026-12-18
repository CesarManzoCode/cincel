/* Expressions (C11 6.5) to typed nodes with the implicit conversions made
 * explicit, constants (6.4.4, 6.4.5), integer constant expressions (6.6)
 * and initializers as written (6.7.9). */
#include "parse.h"

#include <stdlib.h>
#include <string.h>

static Node *parse_cast(void);
static Node *parse_unary(void);
static Node *parse_postfix_tail(Node *n);
static Node *parse_primary(void);

/* ---- nodes ---- */

Node *new_node(NodeKind kind, Token *tok)
{
    Node *n = arena_alloc(&tu_arena, sizeof *n);
    n->kind = kind;
    n->tok = tok;
    return n;
}

Node *new_int(int64_t v, Type *t, Token *tok)
{
    Node *n = new_node(ND_NUM, tok);
    n->ival = v;
    n->type = t;
    return n;
}

Node *new_var_node(Obj *var, Token *tok)
{
    Node *n = new_node(ND_VAR, tok);
    n->var = var;
    n->type = var->type;
    var->is_used = 1;
    return n;
}

static Node *make_cast(Node *n, Type *t)
{
    Node *c = new_node(ND_CAST, n->tok);
    c->lhs = n;
    c->type = t;
    return c;
}

/* An implicit conversion; omitted when nothing changes. */
Node *new_cast(Node *n, Type *t)
{
    if (n->type->unqual == t->unqual && n->type->kind != TY_ARRAY && n->type->kind != TY_FUNC)
        return n;
    return make_cast(n, t);
}

int64_t wrap_to_type(int64_t v, Type *t)
{
    if (t->kind == TY_ENUM)
        t = t->rec->enum_base ? t->rec->enum_base : ty_int;
    if (t->kind == TY_BOOL)
        return v != 0;
    switch (type_size(t)) {
    case 1: return type_is_signed(t) ? (int64_t)(int8_t)v : (int64_t)(uint8_t)v;
    case 2: return type_is_signed(t) ? (int64_t)(int16_t)v : (int64_t)(uint16_t)v;
    case 4: return type_is_signed(t) ? (int64_t)(int32_t)v : (int64_t)(uint32_t)v;
    default: return v;
    }
}

/* ---- lvalues and conversions ---- */

static int is_lvalue(Node *n)
{
    switch (n->kind) {
    case ND_VAR:
        return n->var->kind == OBJ_VAR;
    case ND_DEREF:
    case ND_STR:
    case ND_COMPOUND_LIT:
        return 1;
    case ND_MEMBER:
        return n->op == P_ARROW || is_lvalue(n->lhs);
    default:
        return 0;
    }
}

static int record_has_const(Type *t)
{
    for (Member *m = t->rec->members; m; m = m->next) {
        if (m->type->quals & Q_CONST)
            return 1;
        Type *e = m->type;
        while (e->kind == TY_ARRAY)
            e = e->base;
        if ((e->quals & Q_CONST) || (type_is_record(e) && record_has_const(e)))
            return 1;
    }
    return 0;
}

static void check_modifiable(Node *n, Token *tok)
{
    if (!is_lvalue(n))
        error_tok(tok, "lvalue required as left operand of assignment");
    Type *t = n->type;
    if (t->kind == TY_ARRAY)
        error_tok(tok, "assignment to expression with array type");
    if (!type_is_complete(t))
        error_tok(tok, "assignment to an object of incomplete type '%s'", type_str(t));
    if ((t->quals & Q_CONST) || (type_is_record(t) && record_has_const(t)))
        error_tok(tok, "assignment of read-only location");
}

/* A value of incomplete structure or union type cannot be used (C11
 * 6.3.2.1p2: only `&`, `sizeof`, `.` and `->` may take such an lvalue). */
void check_complete_value(Node *n)
{
    if (type_is_record(n->type) && !type_is_complete(n->type))
        error_tok(n->tok, "invalid use of incomplete type '%s'", type_str(n->type));
}

/* Lvalue conversion and decay (C11 6.3.2.1). */
Node *rvalue(Node *n)
{
    check_complete_value(n);
    if (n->type->kind == TY_ARRAY || n->type->kind == TY_FUNC) {
        Node *a = new_node(ND_ADDR, n->tok);
        a->lhs = n;
        a->type = decay(n->type);
        return a;
    }
    return n;
}

static int is_null_ptr_const(Node *n)
{
    int64_t v;
    if (n->kind == ND_CAST && type_is_void_ptr(n->type) && n->type->base->quals == 0)
        return is_null_ptr_const(n->lhs);
    return type_is_integer(n->type) && eval_int_const(n, &v) && v == 0;
}

static _Noreturn void report_incompatible(Token *tok, const char *ctx, Type *to, Type *from)
{
    error_tok(tok, "incompatible types when %s type '%s' from type '%s'", ctx, type_str(to),
              type_str(from));
}

/* Errors in C99 and C11, warnings in C89 or with -fpermissive (CONTRACT 2.5). */
static void lenient(Token *tok, const char *msg, Type *to, Type *from)
{
    if (ps.c99 && !ps.opt->permissive)
        error_tok(tok, "%s ('%s' from '%s')", msg, type_str(to), type_str(from));
    warning_tok(tok, "%s ('%s' from '%s')", msg, type_str(to), type_str(from));
}

/* Converts `n` to `to` as if by assignment (C11 6.5.16.1). */
Node *assign_conv(Node *n, Type *to, Token *tok, const char *ctx)
{
    n = rvalue(n);
    Type *from = n->type;
    Type *t = type_unqualified(to);
    if (type_is_arith(t) && type_is_arith(from))
        return new_cast(n, t);
    if (type_is_record(t)) {
        if (!type_is_record(from) || !type_compatible(t, type_unqualified(from)))
            report_incompatible(tok, ctx, to, from);
        return n;
    }
    if (t->kind == TY_BOOL && from->kind == TY_PTR)
        return new_cast(n, t);
    if (t->kind == TY_PTR) {
        if (is_null_ptr_const(n))
            return new_cast(n, t);
        if (from->kind == TY_PTR) {
            Type *a = t->base, *b = from->base;
            if ((b->quals & ~a->quals) != 0)
                error_tok(tok, "%s '%s' from '%s' discards qualifiers from pointer target type",
                          ctx, type_str(to), type_str(from));
            int ok = type_compatible(type_unqualified(a), type_unqualified(b)) ||
                     (a->kind == TY_VOID && b->kind != TY_FUNC) ||
                     (b->kind == TY_VOID && a->kind != TY_FUNC);
            if (!ok)
                lenient(tok, "incompatible pointer types", to, from);
            return new_cast(n, t);
        }
        if (type_is_integer(from)) {
            lenient(tok, "making a pointer from an integer without a cast", to, from);
            return new_cast(n, t);
        }
        report_incompatible(tok, ctx, to, from);
    }
    if (type_is_integer(t) && from->kind == TY_PTR) {
        lenient(tok, "making an integer from a pointer without a cast", to, from);
        return new_cast(n, t);
    }
    report_incompatible(tok, ctx, to, from);
}

/* ---- constants ---- */

static int digit_value(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return 99;
}

/* A floating constant (C11 6.4.4.2), converted by the libc's strtof,
 * strtod or strtold for its type so that the value does not depend on the
 * compiler that built cincel. A value beyond the range of the type becomes
 * an infinity, as IEEE arithmetic gives (`1e10000` is HUGE_VAL). */
static Node *parse_float_constant(Token *t)
{
    const char *s = t->text;
    size_t n = t->len;
    Type *ty = ty_double;
    char last = s[n - 1];
    int hex = n > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
    if (last == 'f' || last == 'F') {
        ty = ty_float;
        n--;
    } else if (last == 'l' || last == 'L') {
        ty = ty_ldouble;
        n--;
    }
    char *copy = xstrndup(s, n);
    if (hex && !strpbrk(copy, "pP"))
        error_tok(t, "hexadecimal floating constant requires an exponent");
    char *end;
    long double v;
    if (ty == ty_float)
        v = strtof(copy, &end);
    else if (ty == ty_double)
        v = strtod(copy, &end);
    else
        v = strtold(copy, &end);
    if (*end != '\0' || end == copy)
        error_tok(t, "invalid suffix \"%s\" on floating constant", s + (end - copy));
    free(copy);
    Node *nd = new_node(ND_FNUM, t);
    nd->fval = v;
    nd->type = ty;
    return nd;
}

static Node *parse_number(Token *t)
{
    const char *s = t->text;
    const char *p = s;
    int base = 10;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && digit_value(p[2]) < 16) {
        base = 16;
        p += 2;
    } else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B') && ps.gnu &&
               (p[2] == '0' || p[2] == '1')) {
        base = 2;
        p += 2;
    } else if (p[0] == '0') {
        base = 8;
    }
    const char *digits = p;
    uint64_t v = 0;
    int overflow = 0;
    while (digit_value(*p) < base || (base == 8 && (*p == '8' || *p == '9'))) {
        int d = digit_value(*p);
        if (d >= base)
            break;
        if (v > (UINT64_MAX - (uint64_t)d) / (uint64_t)base)
            overflow = 1;
        v = v * (uint64_t)base + (uint64_t)d;
        p++;
    }
    /* Anything that is not digits and an integer suffix is a floating
     * constant or an error. */
    int u = 0, l = 0;
    const char *q = p;
    for (;;) {
        if ((*q == 'u' || *q == 'U') && !u) {
            u = 1;
            q++;
        } else if ((*q == 'l' || *q == 'L') && !l) {
            if (q[1] == *q) {
                l = 2;
                q += 2;
            } else {
                l = 1;
                q++;
            }
        } else {
            break;
        }
    }
    if (*q != '\0' || p == digits) {
        if (base != 2 && (strpbrk(s, ".pP") || (base != 16 && strpbrk(s, "eE"))))
            return parse_float_constant(t);
        if (base == 8 && (*p == '8' || *p == '9'))
            error_tok(t, "invalid digit \"%c\" in octal constant", *p);
        error_tok(t, "invalid integer constant '%s'", s);
    }
    if (overflow)
        error_tok(t, "integer constant is too large for its type");
    /* Type of an integer constant (C11 6.4.4.1p5). */
    static Type **const dec_types[] = {&ty_int, &ty_long, &ty_llong};
    Type *candidates[6];
    int nc = 0;
    if (base == 10 && !u) {
        for (int i = l; i < 3; i++)
            candidates[nc++] = *dec_types[i];
    } else if (u) {
        if (l == 0)
            candidates[nc++] = ty_uint;
        if (l <= 1)
            candidates[nc++] = ty_ulong;
        candidates[nc++] = ty_ullong;
    } else {
        if (l == 0) {
            candidates[nc++] = ty_int;
            candidates[nc++] = ty_uint;
        }
        if (l <= 1) {
            candidates[nc++] = ty_long;
            candidates[nc++] = ty_ulong;
        }
        candidates[nc++] = ty_llong;
        candidates[nc++] = ty_ullong;
    }
    for (int i = 0; i < nc; i++) {
        Type *ty = candidates[i];
        uint64_t max = type_size(ty) == 4 ? (type_is_signed(ty) ? INT32_MAX : UINT32_MAX)
                                          : (type_is_signed(ty) ? INT64_MAX : UINT64_MAX);
        if (v <= max)
            return new_int((int64_t)v, ty, t);
    }
    error_tok(t, "integer constant is too large for its type");
}

static Node *parse_char_constant(Token *t)
{
    int prefix = lex_literal_prefix(t);
    if (prefix == '8')
        error_tok(t, "u8 character constants are not part of C11");
    int is_unsigned;
    int64_t v = lex_char_value(t, &is_unsigned);
    Type *ty = prefix == 'L' ? ty_wchar_t : prefix == 'u' ? ty_char16_t
             : prefix == 'U' ? ty_char32_t : ty_int;
    return new_int(wrap_to_type(v, ty), ty, t);
}

static Node *parse_string(void)
{
    Token *first = peek(0);
    int prefix = 0;
    for (size_t k = 0; peek(k)->kind == TK_STRING; k++) {
        int p = lex_literal_prefix(peek(k));
        if (p == '8')
            p = 0; /* u8 strings are plain char strings in C11 */
        if (p && prefix && p != prefix)
            error_tok(peek(k), "unsupported concatenation of string literals with different "
                               "encoding prefixes");
        if (p)
            prefix = p;
    }
    StrBuf sb = {0};
    size_t units = 0;
    while (peek(0)->kind == TK_STRING)
        units += lex_string_units(next_tok(), prefix, &sb);
    int size = prefix == 'u' ? 2 : prefix ? 4 : 1;
    for (int i = 0; i < size; i++)
        sb_putc(&sb, 0);
    units++;
    Node *n = new_node(ND_STR, first);
    n->str = arena_strndup(&tu_arena, sb.data, sb.len);
    n->strlen = units;
    Type *elem = prefix == 'L' ? ty_wchar_t : prefix == 'u' ? ty_char16_t
               : prefix == 'U' ? ty_char32_t : ty_char;
    n->type = array_of(elem, (int64_t)units);
    sb_free(&sb);
    return n;
}

/* ---- integer constant expressions (C11 6.6) ---- */

static int signed_overflow(NodeKind k, int64_t a, int64_t b, Type *t, int64_t *out)
{
    if (type_size(t) < 8) {
        int64_t r = k == ND_ADD ? a + b : k == ND_SUB ? a - b : a * b;
        *out = r;
        return r < INT32_MIN || r > INT32_MAX;
    }
    switch (k) {
    case ND_ADD:
        if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b))
            return 1;
        *out = a + b;
        return 0;
    case ND_SUB:
        if ((b < 0 && a > INT64_MAX + b) || (b > 0 && a < INT64_MIN + b))
            return 1;
        *out = a - b;
        return 0;
    default:
        if (a != 0 && b != 0) {
            if ((a == -1 && b == INT64_MIN) || (b == -1 && a == INT64_MIN))
                return 1;
            int64_t r = (int64_t)((uint64_t)a * (uint64_t)b);
            if (r / b != a)
                return 1;
        }
        *out = (int64_t)((uint64_t)a * (uint64_t)b);
        return 0;
    }
}

/* Set by __builtin_constant_p, which, like gcc, accepts any operand in an
 * arm of ?:, && or || that is not evaluated: (1 ? 2 : x) is constant. */
static int ev_skip_unevaluated;

/* Set by eval_int_const_soft: an evaluation that breaks 6.6p4 (overflow,
 * division by zero, bad shift) sets ev_soft_failed instead of an error. */
static int ev_soft, ev_soft_failed;
#define EV_ERROR(tok, ...) \
    (ev_soft ? (void)(ev_soft_failed = 1) : error_tok(tok, __VA_ARGS__))

/* Evaluates `n` as an integer constant expression. With `doit` zero it only
 * checks the form (for operands that are not evaluated, 6.6p3). */
static int ev(Node *n, int64_t *v, int doit)
{
    int64_t a = 0, b = 0;
    Type *t = n->type;
    switch (n->kind) {
    case ND_NUM:
        *v = n->ival;
        return type_is_integer(t);
    case ND_CAST:
        if (!type_is_integer(t))
            return 0;
        if (n->lhs->kind == ND_FNUM) {
            long double f = n->lhs->fval;
            if (t->kind == TY_BOOL) {
                *v = f != 0;
                return 1;
            }
            int bits = (int)type_size(t) * 8 - type_is_signed(t);
            long double hi = 1;
            for (int i = 0; i < bits; i++)
                hi *= 2;
            long double lo = type_is_signed(t) ? -hi - 1 : -1;
            if (!(f > lo && f < hi)) {
                if (doit)
                    EV_ERROR(n->tok, "floating constant out of range of '%s'", type_str(t));
                *v = 0;
                return 1;
            }
            *v = type_is_signed(t) ? (int64_t)f : (int64_t)(uint64_t)f;
            return 1;
        }
        if (!type_is_integer(n->lhs->type) || !ev(n->lhs, &a, doit))
            return 0;
        *v = wrap_to_type(a, t);
        return 1;
    case ND_NEG: case ND_BITNOT: case ND_NOT:
        if (!ev(n->lhs, &a, doit))
            return 0;
        if (n->kind == ND_NOT)
            *v = !a;
        else if (n->kind == ND_BITNOT)
            *v = wrap_to_type(~a, t);
        else {
            if (doit && type_is_signed(t) &&
                (type_size(t) < 8 ? a == INT32_MIN : a == INT64_MIN))
                EV_ERROR(n->tok, "integer overflow in constant expression");
            *v = wrap_to_type((int64_t)(0 - (uint64_t)a), t);
        }
        return 1;
    case ND_LOGAND: case ND_LOGOR:
        if (!ev(n->lhs, &a, doit))
            return 0;
        if (n->kind == ND_LOGAND ? !a : a) {
            *v = n->kind == ND_LOGOR;
            return ev_skip_unevaluated || ev(n->rhs, &b, 0);
        }
        if (!ev(n->rhs, &b, doit))
            return 0;
        *v = b != 0;
        return 1;
    case ND_COND:
        if (!ev(n->cond, &a, doit))
            return 0;
        if (!type_is_integer(t))
            return 0;
        if (a) {
            int ok = ev(n->then, v, doit);
            return ok && (ev_skip_unevaluated || ev(n->els, &b, 0));
        } else {
            int ok = ev(n->els, v, doit);
            return ok && (ev_skip_unevaluated || ev(n->then, &b, 0));
        }
    case ND_ADD: case ND_SUB: case ND_MUL: case ND_DIV: case ND_MOD: case ND_SHL: case ND_SHR:
    case ND_BITAND: case ND_BITOR: case ND_BITXOR:
        if (!type_is_integer(t))
            return 0;
        /* fall through */
    case ND_EQ: case ND_NE: case ND_LT: case ND_LE: case ND_GT: case ND_GE:
        if (!type_is_integer(n->lhs->type) || !type_is_integer(n->rhs->type))
            return 0;
        if (!ev(n->lhs, &a, doit) || !ev(n->rhs, &b, doit))
            return 0;
        return fold_int_binary(n, a, b, v, doit);
    default:
        return 0;
    }
}

/* Folds the integer binary operator `n` on operand values `a` and `b`,
 * already converted to the operand types. Overflow, division by zero and
 * bad shift counts are errors when `doit` is set (C11 6.6p4); otherwise the
 * result is 0. */
int fold_int_binary(Node *n, int64_t a, int64_t b, int64_t *v, int doit)
{
    Type *t = n->type;
    Type *ot = n->lhs->type;
    int sgn = type_is_signed(ot);
    uint64_t ua = (uint64_t)a, ub = (uint64_t)b;
    switch (n->kind) {
    case ND_ADD: case ND_SUB: case ND_MUL:
        if (type_is_signed(t)) {
            int64_t r;
            if (signed_overflow(n->kind, a, b, t, &r)) {
                if (doit)
                    EV_ERROR(n->tok, "integer overflow in constant expression");
                r = 0;
            }
            *v = wrap_to_type(r, t);
        } else {
            uint64_t r = n->kind == ND_ADD ? ua + ub : n->kind == ND_SUB ? ua - ub : ua * ub;
            *v = wrap_to_type((int64_t)r, t);
        }
        return 1;
    case ND_DIV: case ND_MOD:
        if (b == 0) {
            if (doit)
                EV_ERROR(n->tok, "division by zero in constant expression");
            *v = 0;
            return 1;
        }
        if (type_is_signed(t)) {
            if (b == -1 && (type_size(t) < 8 ? a == INT32_MIN : a == INT64_MIN)) {
                if (doit)
                    EV_ERROR(n->tok, "integer overflow in constant expression");
                *v = 0;
                return 1;
            }
            *v = n->kind == ND_DIV ? a / b : a % b;
        } else {
            *v = wrap_to_type((int64_t)(n->kind == ND_DIV ? ua / ub : ua % ub), t);
        }
        return 1;
    case ND_SHL: case ND_SHR: {
        int64_t width = type_size(t) * 8;
        if (type_is_signed(n->rhs->type) ? (b < 0 || b >= width) : ub >= (uint64_t)width) {
            if (doit)
                EV_ERROR(n->tok, "shift count out of range in constant expression");
            *v = 0;
            return 1;
        }
        if (n->kind == ND_SHL)
            *v = wrap_to_type((int64_t)(ua << b), t);
        else if (type_is_signed(t))
            *v = a < 0 ? ~(~a >> b) : a >> b;
        else
            *v = wrap_to_type((int64_t)(ua >> b), t);
        return 1;
    }
    case ND_BITAND: *v = a & b; return 1;
    case ND_BITOR: *v = a | b; return 1;
    case ND_BITXOR: *v = a ^ b; return 1;
    case ND_EQ: *v = a == b; return 1;
    case ND_NE: *v = a != b; return 1;
    case ND_LT: *v = sgn ? a < b : ua < ub; return 1;
    case ND_LE: *v = sgn ? a <= b : ua <= ub; return 1;
    case ND_GT: *v = sgn ? a > b : ua > ub; return 1;
    case ND_GE: *v = sgn ? a >= b : ua >= ub; return 1;
    default: return 0;
    }
}

int eval_int_const(Node *n, int64_t *val)
{
    if (!type_is_integer(n->type))
        return 0;
    return ev(n, val, 1);
}

/* Like eval_int_const, but an expression whose evaluation breaks 6.6p4
 * is not constant instead of an error: int a[1/0] in a block is a VLA. */
int eval_int_const_soft(Node *n, int64_t *val)
{
    ev_soft = 1;
    ev_soft_failed = 0;
    int ok = eval_int_const(n, val);
    ev_soft = 0;
    return ok && !ev_soft_failed;
}

int64_t parse_int_const(const char *what)
{
    Node *e = parse_cond_expr();
    int64_t v;
    if (!type_is_integer(e->type) || !eval_int_const(e, &v))
        error_tok(e->tok, "%s is not an integer constant expression", what);
    return v;
}

/* ---- binary operators ---- */

static Node *binary(NodeKind k, Node *l, Node *r, Type *t, Token *tok)
{
    Node *n = new_node(k, tok);
    n->lhs = l;
    n->rhs = r;
    n->type = t;
    return n;
}

/* An unsigned int bit-field narrower than int promotes to int, since int
 * represents all its values (C11 6.3.1.1p2); int_promote only sees the
 * declared type. */
static Node *promote_bitfield(Node *n)
{
    if (n->kind == ND_MEMBER && n->member->is_bitfield && n->type->kind == TY_UINT &&
        n->member->bit_width < 32)
        return new_cast(n, ty_int);
    return n;
}

static Node *arith_binary(NodeKind k, Node *l, Node *r, Token *tok)
{
    l = promote_bitfield(l);
    r = promote_bitfield(r);
    Type *t = arith_conv(l->type, r->type);
    return binary(k, new_cast(l, t), new_cast(r, t), t, tok);
}

static void check_pointer_arith(Type *p, Token *tok)
{
    Type *b = p->base;
    if (b->kind == TY_VOID)
        error_tok(tok, "arithmetic on a pointer to void");
    if (b->kind == TY_FUNC)
        error_tok(tok, "arithmetic on a pointer to a function");
    if (!type_is_complete(b))
        error_tok(tok, "arithmetic on a pointer to an incomplete type '%s'", type_str(b));
}

static _Noreturn void invalid_operands(Token *tok, Node *l, Node *r)
{
    error_tok(tok, "invalid operands to binary %s (have '%s' and '%s')", tok->text,
              type_str(l->type), type_str(r->type));
}

static Node *new_add(Node *l, Node *r, Token *tok)
{
    l = rvalue(l);
    r = rvalue(r);
    if (type_is_arith(l->type) && type_is_arith(r->type))
        return arith_binary(ND_ADD, l, r, tok);
    if (type_is_integer(l->type) && r->type->kind == TY_PTR) {
        Node *t = l;
        l = r;
        r = t;
    }
    if (l->type->kind == TY_PTR && type_is_integer(r->type)) {
        check_pointer_arith(l->type, tok);
        return binary(ND_ADD, l, new_cast(r, ty_long), type_unqualified(l->type), tok);
    }
    invalid_operands(tok, l, r);
}

static Node *new_sub(Node *l, Node *r, Token *tok)
{
    l = rvalue(l);
    r = rvalue(r);
    if (type_is_arith(l->type) && type_is_arith(r->type))
        return arith_binary(ND_SUB, l, r, tok);
    if (l->type->kind == TY_PTR && type_is_integer(r->type)) {
        check_pointer_arith(l->type, tok);
        return binary(ND_SUB, l, new_cast(r, ty_long), type_unqualified(l->type), tok);
    }
    if (l->type->kind == TY_PTR && r->type->kind == TY_PTR) {
        check_pointer_arith(l->type, tok);
        check_pointer_arith(r->type, tok);
        if (!type_compatible(type_unqualified(l->type->base), type_unqualified(r->type->base)))
            error_tok(tok, "subtraction of pointers to incompatible types ('%s' and '%s')",
                      type_str(l->type), type_str(r->type));
        return binary(ND_SUB, l, r, ty_ptrdiff_t, tok);
    }
    invalid_operands(tok, l, r);
}

static Node *new_binary(NodeKind k, Node *l, Node *r, Token *tok)
{
    l = rvalue(l);
    r = rvalue(r);
    Type *lt = l->type, *rt = r->type;
    switch (k) {
    case ND_ADD:
        return new_add(l, r, tok);
    case ND_SUB:
        return new_sub(l, r, tok);
    case ND_MUL: case ND_DIV:
        if (!type_is_arith(lt) || !type_is_arith(rt))
            invalid_operands(tok, l, r);
        return arith_binary(k, l, r, tok);
    case ND_MOD: case ND_BITAND: case ND_BITOR: case ND_BITXOR:
        if (!type_is_integer(lt) || !type_is_integer(rt))
            invalid_operands(tok, l, r);
        return arith_binary(k, l, r, tok);
    case ND_SHL: case ND_SHR: {
        if (!type_is_integer(lt) || !type_is_integer(rt))
            invalid_operands(tok, l, r);
        l = promote_bitfield(l);
        r = promote_bitfield(r);
        Type *t = int_promote(l->type);
        return binary(k, new_cast(l, t), new_cast(r, int_promote(r->type)), t, tok);
    }
    case ND_EQ: case ND_NE: case ND_LT: case ND_LE: case ND_GT: case ND_GE: {
        if (type_is_arith(lt) && type_is_arith(rt)) {
            Node *n = arith_binary(k, l, r, tok);
            n->type = ty_int;
            return n;
        }
        int eq = k == ND_EQ || k == ND_NE;
        /* A null pointer constant such as ((void *)0) compares with any
         * pointer, a pointer to a function included (6.5.9p2). */
        if (eq && lt->kind == TY_PTR && is_null_ptr_const(r))
            return binary(k, l, new_cast(r, lt), ty_int, tok);
        if (eq && rt->kind == TY_PTR && is_null_ptr_const(l))
            return binary(k, new_cast(l, rt), r, ty_int, tok);
        if (lt->kind == TY_PTR && rt->kind == TY_PTR) {
            Type *a = type_unqualified(lt->base), *b = type_unqualified(rt->base);
            int ok = type_compatible(a, b);
            if (eq && !ok)
                ok = (a->kind == TY_VOID && b->kind != TY_FUNC) ||
                     (b->kind == TY_VOID && a->kind != TY_FUNC);
            if (!eq && ok && a->kind == TY_FUNC)
                ok = 0;
            if (!ok)
                lenient(tok, "comparison of distinct pointer types lacks a cast", lt, rt);
            return binary(k, l, r, ty_int, tok);
        }
        if ((lt->kind == TY_PTR && type_is_integer(rt)) ||
            (rt->kind == TY_PTR && type_is_integer(lt))) {
            lenient(tok, "comparison between pointer and integer", lt, rt);
            return binary(k, l, r, ty_int, tok);
        }
        invalid_operands(tok, l, r);
    }
    case ND_LOGAND: case ND_LOGOR:
        if (!type_is_scalar(lt) || !type_is_scalar(rt))
            invalid_operands(tok, l, r);
        return binary(k, l, r, ty_int, tok);
    default:
        UNREACHABLE();
    }
}

/* ---- conditional operator (C11 6.5.15) ---- */

static Node *new_cond(Node *c, Node *a, Node *b, Token *tok)
{
    c = rvalue(c);
    if (!type_is_scalar(c->type))
        error_tok(c->tok, "used '%s' where a scalar is required", type_str(c->type));
    a = rvalue(a);
    b = rvalue(b);
    Type *at = a->type, *bt = b->type, *t;
    if (type_is_arith(at) && type_is_arith(bt)) {
        a = promote_bitfield(a);
        b = promote_bitfield(b);
        t = arith_conv(a->type, b->type);
        a = new_cast(a, t);
        b = new_cast(b, t);
    } else if (at->kind == TY_VOID && bt->kind == TY_VOID) {
        t = ty_void;
    } else if (type_is_record(at) && type_compatible(type_unqualified(at), type_unqualified(bt))) {
        t = type_unqualified(at);
    } else if (at->kind == TY_PTR && is_null_ptr_const(b)) {
        t = at;
        b = new_cast(b, t);
    } else if (bt->kind == TY_PTR && is_null_ptr_const(a)) {
        t = bt;
        a = new_cast(a, t);
    } else if (at->kind == TY_PTR && bt->kind == TY_PTR) {
        unsigned q = at->base->quals | bt->base->quals;
        Type *x = type_unqualified(at->base), *y = type_unqualified(bt->base);
        if ((x->kind == TY_VOID && y->kind == TY_FUNC) ||
            (y->kind == TY_VOID && x->kind == TY_FUNC))
            error_tok(tok, "conditional expression between 'void *' and a function pointer");
        if (x->kind == TY_VOID || y->kind == TY_VOID)
            t = pointer_to(type_qualified(ty_void, q));
        else if (type_compatible(x, y))
            t = pointer_to(type_qualified(type_composite(x, y), q));
        else {
            lenient(tok, "pointer type mismatch in conditional expression", at, bt);
            t = pointer_to(type_qualified(ty_void, q));
        }
    } else {
        error_tok(tok, "type mismatch in conditional expression ('%s' and '%s')", type_str(at),
                  type_str(bt));
    }
    Node *n = new_node(ND_COND, tok);
    n->cond = c;
    n->then = a;
    n->els = b;
    n->type = t;
    return n;
}

/* ---- assignment and comma ---- */

static NodeKind assign_op(int punct)
{
    switch (punct) {
    case P_MUL_ASSIGN: return ND_MUL;
    case P_DIV_ASSIGN: return ND_DIV;
    case P_MOD_ASSIGN: return ND_MOD;
    case P_ADD_ASSIGN: return ND_ADD;
    case P_SUB_ASSIGN: return ND_SUB;
    case P_SHL_ASSIGN: return ND_SHL;
    case P_SHR_ASSIGN: return ND_SHR;
    case P_AND_ASSIGN: return ND_BITAND;
    case P_XOR_ASSIGN: return ND_BITXOR;
    case P_OR_ASSIGN: return ND_BITOR;
    default: return ND_NUM;
    }
}

Node *parse_assign(void)
{
    enter_depth();
    Node *l = parse_cond_expr();
    Token *t = peek(0);
    if (t->kind == TK_PUNCT && (t->punct == P_ASSIGN || assign_op(t->punct) != ND_NUM)) {
        next_tok();
        Node *r = parse_assign();
        check_modifiable(l, t);
        Node *n;
        if (t->punct == P_ASSIGN) {
            n = new_node(ND_ASSIGN, t);
            n->rhs = assign_conv(r, l->type, t, "assigning to");
        } else {
            NodeKind op = assign_op(t->punct);
            /* C11 6.5.16.2p1: for += and -= either the left operand is a
             * pointer to a complete object type and the right one an
             * integer, or both are arithmetic; for the others both are as
             * the binary operator requires, which excludes pointers. */
            r = rvalue(r);
            if ((op == ND_ADD || op == ND_SUB) && l->type->kind == TY_PTR) {
                if (!type_is_integer(r->type))
                    invalid_operands(t, l, r);
                check_pointer_arith(l->type, t);
            } else if (!type_is_arith(l->type) || !type_is_arith(r->type)) {
                invalid_operands(t, l, r);
            }
            /* Check the operation as if written `l op r`. */
            Node *check = new_binary(op, l, r, t);
            n = new_node(ND_COMPOUND_ASSIGN, t);
            n->op = op;
            n->rhs = check->rhs;
            n->sizeof_type = check->type; /* type the operation is done in */
        }
        n->lhs = l;
        n->type = type_unqualified(l->type);
        leave_depth();
        return n;
    }
    leave_depth();
    return l;
}

Node *parse_expr(void)
{
    Node *n = parse_assign();
    int links = 0;
    while (at_punct(P_COMMA)) {
        chain_link(&links);
        check_complete_value(n);
        Token *t = next_tok();
        Node *r = rvalue(parse_assign());
        Node *c = new_node(ND_COMMA, t);
        c->lhs = n;
        c->rhs = r;
        c->type = r->type;
        n = c;
    }
    chain_end(links);
    return n;
}

/* An expression whose value is discarded: an expression statement or a
 * clause of `for`. */
Node *parse_full_expr(void)
{
    Node *n = parse_expr();
    check_complete_value(n);
    return n;
}

/* ---- binary precedence ---- */

static int binary_prec(Token *t, NodeKind *kind)
{
    if (t->kind != TK_PUNCT)
        return -1;
    switch (t->punct) {
    case P_OROR: *kind = ND_LOGOR; return 1;
    case P_ANDAND: *kind = ND_LOGAND; return 2;
    case P_OR: *kind = ND_BITOR; return 3;
    case P_XOR: *kind = ND_BITXOR; return 4;
    case P_AMP: *kind = ND_BITAND; return 5;
    case P_EQ: *kind = ND_EQ; return 6;
    case P_NE: *kind = ND_NE; return 6;
    case P_LT: *kind = ND_LT; return 7;
    case P_GT: *kind = ND_GT; return 7;
    case P_LE: *kind = ND_LE; return 7;
    case P_GE: *kind = ND_GE; return 7;
    case P_SHL: *kind = ND_SHL; return 8;
    case P_SHR: *kind = ND_SHR; return 8;
    case P_PLUS: *kind = ND_ADD; return 9;
    case P_MINUS: *kind = ND_SUB; return 9;
    case P_STAR: *kind = ND_MUL; return 10;
    case P_SLASH: *kind = ND_DIV; return 10;
    case P_PERCENT: *kind = ND_MOD; return 10;
    default: return -1;
    }
}

static Node *parse_binary(int min_prec)
{
    Node *l = parse_cast();
    int links = 0;
    for (;;) {
        NodeKind k;
        Token *t = peek(0);
        int prec = binary_prec(t, &k);
        if (prec < min_prec) {
            chain_end(links);
            return l;
        }
        chain_link(&links);
        next_tok();
        enter_depth();
        Node *r = parse_binary(prec + 1);
        leave_depth();
        l = new_binary(k, l, r, t);
    }
}

Node *parse_cond_expr(void)
{
    Node *c = parse_binary(1);
    if (!at_punct(P_QUESTION))
        return c;
    Token *t = next_tok();
    enter_depth();
    Node *a = parse_expr();
    expect_punct(P_COLON);
    Node *b = parse_cond_expr();
    leave_depth();
    return new_cond(c, a, b, t);
}

/* ---- casts, compound literals, sizeof ---- */

static Node *explicit_cast(Node *e, Type *t, Token *tok)
{
    e = rvalue(e);
    if (t->kind == TY_VOID)
        return make_cast(e, t);
    if (!type_is_scalar(t))
        error_tok(tok, "conversion to non-scalar type '%s' requested", type_str(t));
    if (!type_is_scalar(e->type))
        error_tok(tok, "cannot convert a value of type '%s' to '%s'", type_str(e->type),
                  type_str(t));
    if ((t->kind == TY_PTR && type_is_float(e->type)) ||
        (type_is_float(t) && e->type->kind == TY_PTR))
        error_tok(tok, "cannot convert between pointer and floating type");
    return make_cast(e, type_unqualified(t));
}

/* A compound literal (C11 6.5.2.5): an unnamed object with static storage
 * outside functions and automatic storage inside them. */
static Node *compound_literal(Type *t, Token *tok)
{
    if (t->kind == TY_FUNC)
        error_tok(tok, "compound literal has function type");
    if (type_is_vm(t))
        error_tok(tok, "compound literal has variable size");
    if (!type_is_complete(t) && !(t->kind == TY_ARRAY && t->len < 0))
        error_tok(tok, "compound literal has incomplete type '%s'", type_str(t));
    Obj *o = arena_alloc(&tu_arena, sizeof *o);
    o->kind = OBJ_VAR;
    o->tok = tok;
    o->type = t;
    o->is_defined = 1;
    if (ps.fn) {
        o->is_local = 1;
        add_local(o);
    } else {
        o->is_static_storage = 1;
        vec_push(&ps.prog->objs, o);
    }
    o->init = parse_initializer();
    init_resolve(o);
    Node *n = new_node(ND_COMPOUND_LIT, tok);
    n->var = o;
    n->type = o->type;
    return n;
}

static Node *sizeof_type(Type *t, Token *tok)
{
    if (t->kind == TY_FUNC)
        error_tok(tok, "invalid application of 'sizeof' to a function type");
    if (!type_is_complete(t))
        error_tok(tok, "invalid application of 'sizeof' to incomplete type '%s'", type_str(t));
    if (type_is_vm(t) && t->kind == TY_ARRAY) {
        Node *n = new_node(ND_SIZEOF_VLA, tok);
        n->sizeof_type = t;
        n->type = ty_size_t;
        return n;
    }
    return new_int(type_size(t), ty_size_t, tok);
}

static Node *alignof_type(Type *t, Token *tok)
{
    if (t->kind == TY_FUNC)
        error_tok(tok, "invalid application of '_Alignof' to a function type");
    if (!type_is_complete(t))
        error_tok(tok, "invalid application of '_Alignof' to incomplete type '%s'",
                  type_str(t));
    return new_int(type_align(t), ty_size_t, tok);
}

static int at_paren_type_name(void)
{
    return at_punct(P_LPAREN) && is_type_start(1);
}

static Node *parse_sizeof(Token *t)
{
    if (at_paren_type_name()) {
        Token *open = next_tok();
        Type *ty = parse_type_name();
        expect_punct(P_RPAREN);
        if (!at_punct(P_LBRACE))
            return sizeof_type(ty, t);
        Node *e = parse_postfix_tail(compound_literal(ty, open));
        return sizeof_type(e->type, t);
    }
    Node *e = parse_unary();
    if (e->kind == ND_MEMBER && e->member->is_bitfield)
        error_tok(t, "'sizeof' applied to a bit-field");
    if (type_is_vm(e->type) && e->type->kind == TY_ARRAY) {
        Node *n = new_node(ND_SIZEOF_VLA, t);
        n->lhs = e;
        n->sizeof_type = e->type;
        n->type = ty_size_t;
        return n;
    }
    return sizeof_type(e->type, t);
}

static Node *parse_alignof(Token *t, int gnu)
{
    if (at_paren_type_name()) {
        next_tok();
        Type *ty = parse_type_name();
        expect_punct(P_RPAREN);
        return alignof_type(ty, t);
    }
    if (!gnu)
        error_tok(t, "'_Alignof' requires a parenthesized type name");
    Node *e = parse_unary();
    if (e->kind == ND_MEMBER && e->member->is_bitfield)
        error_tok(t, "'__alignof__' applied to a bit-field");
    if (e->kind == ND_VAR && e->var->align)
        return new_int(e->var->align, ty_size_t, t);
    return alignof_type(e->type, t);
}

static Node *parse_cast(void)
{
    if (at_paren_type_name()) {
        Token *open = next_tok();
        Type *t = parse_type_name();
        expect_punct(P_RPAREN);
        if (at_punct(P_LBRACE))
            return parse_postfix_tail(compound_literal(t, open));
        enter_depth();
        Node *e = parse_cast();
        leave_depth();
        return explicit_cast(e, t, open);
    }
    return parse_unary();
}

/* ---- unary operators ---- */

static Node *new_unary(NodeKind k, Node *e, Type *t, Token *tok)
{
    Node *n = new_node(k, tok);
    n->lhs = e;
    n->type = t;
    return n;
}

static Node *new_incdec(NodeKind k, Node *e, Token *tok)
{
    check_modifiable(e, tok);
    Type *t = e->type;
    if (t->kind == TY_PTR)
        check_pointer_arith(t, tok);
    else if (!type_is_arith(t))
        error_tok(tok, "wrong type argument to %s", tok->text);
    return new_unary(k, e, type_unqualified(t), tok);
}

static Node *new_deref(Node *e, Token *tok)
{
    e = rvalue(e);
    if (e->type->kind != TY_PTR)
        error_tok(tok, "invalid type argument of unary '*' (have '%s')", type_str(e->type));
    return new_unary(ND_DEREF, e, e->type->base, tok);
}

static Node *parse_unary(void)
{
    Token *t = peek(0);
    enter_depth();
    Node *n;
    if (t->kind == TK_PUNCT) {
        switch (t->punct) {
        case P_INC: case P_DEC:
            next_tok();
            n = new_incdec(t->punct == P_INC ? ND_PRE_INC : ND_PRE_DEC, parse_unary(), t);
            leave_depth();
            return n;
        case P_AMP: {
            next_tok();
            Node *e = parse_cast();
            if (e->kind == ND_MEMBER && e->member->is_bitfield)
                error_tok(t, "cannot take address of bit-field '%s'", e->member->name);
            if (e->kind == ND_VAR && e->var->storage == SC_REGISTER)
                error_tok(t, "address of register variable '%s' requested", e->var->name);
            if (!is_lvalue(e) && !(e->kind == ND_VAR && e->var->kind == OBJ_FUNC) &&
                !(e->kind == ND_DEREF))
                error_tok(t, "lvalue required as unary '&' operand");
            n = new_unary(ND_ADDR, e, pointer_to(e->type), t);
            leave_depth();
            return n;
        }
        case P_STAR:
            next_tok();
            n = new_deref(parse_cast(), t);
            leave_depth();
            return n;
        case P_PLUS: case P_MINUS: {
            next_tok();
            Node *e = promote_bitfield(rvalue(parse_cast()));
            if (!type_is_arith(e->type))
                error_tok(t, "wrong type argument to unary %s", t->text);
            Type *ty = int_promote(e->type);
            e = new_cast(e, ty);
            n = t->punct == P_PLUS ? (e->kind == ND_CAST ? e : make_cast(e, ty))
                                   : new_unary(ND_NEG, e, ty, t);
            leave_depth();
            return n;
        }
        case P_TILDE: {
            next_tok();
            Node *e = promote_bitfield(rvalue(parse_cast()));
            if (!type_is_integer(e->type))
                error_tok(t, "wrong type argument to bit-complement");
            Type *ty = int_promote(e->type);
            n = new_unary(ND_BITNOT, new_cast(e, ty), ty, t);
            leave_depth();
            return n;
        }
        case P_NOT: {
            next_tok();
            Node *e = rvalue(parse_cast());
            if (!type_is_scalar(e->type))
                error_tok(t, "wrong type argument to unary exclamation mark");
            n = new_unary(ND_NOT, e, ty_int, t);
            leave_depth();
            return n;
        }
        default:
            break;
        }
    }
    switch (peek_kw(0)) {
    case KW_SIZEOF:
        next_tok();
        n = parse_sizeof(t);
        break;
    case KW_ALIGNOF:
    case KW_GNU_ALIGNOF: {
        int gnu = peek_kw(0) == KW_GNU_ALIGNOF;
        next_tok();
        n = parse_alignof(t, gnu);
        break;
    }
    case KW_EXTENSION:
        next_tok();
        n = parse_cast();
        break;
    default:
        n = parse_postfix_tail(NULL);
        break;
    }
    leave_depth();
    return n;
}

/* ---- postfix operators ---- */

static Node *member_access(Node *base, Token *op, int arrow)
{
    Token *name = peek(0);
    if (name->kind != TK_IDENT)
        error_expected("identifier");
    next_tok();
    Type *t = base->type;
    if (arrow) {
        base = rvalue(base);
        t = base->type;
        if (t->kind != TY_PTR)
            error_tok(op, "invalid type argument of '->' (have '%s')", type_str(t));
        t = t->base;
    }
    if (!type_is_record(t))
        error_tok(op, "request for member '%s' in something not a structure or union",
                  name->text);
    if (!type_is_complete(t))
        error_tok(op, "invalid use of incomplete type '%s'", type_str(t));
    Member *path[MAX_MEMBER_PATH];
    int n = record_find(t, name->text, path, MAX_MEMBER_PATH);
    if (!n)
        error_tok(name, "'%s' has no member named '%s'", type_str(t), name->text);
    unsigned quals = t->quals;
    Node *cur = base;
    for (int i = 0; i < n; i++) {
        Node *m = new_node(ND_MEMBER, name);
        m->lhs = cur;
        m->member = path[i];
        m->op = i == 0 && arrow ? P_ARROW : P_DOT;
        quals |= path[i]->type->quals;
        m->type = type_qualified(path[i]->type, quals);
        cur = m;
    }
    return cur;
}

static Node *parse_call(Node *fn, Token *open)
{
    fn = rvalue(fn);
    Type *ft = fn->type;
    if (ft->kind != TY_PTR || ft->base->kind != TY_FUNC)
        error_tok(open, "called object is not a function or function pointer");
    ft = ft->base;
    Type *ret = ft->base;
    if (ret->kind != TY_VOID && !type_is_complete(ret))
        error_tok(open, "calling a function with incomplete return type '%s'", type_str(ret));
    Node head = {0};
    Node *tail = &head;
    int n = 0;
    if (!at_punct(P_RPAREN)) {
        for (;;) {
            Node *a = parse_assign();
            if (ft->has_proto && n < ft->nparams) {
                a = assign_conv(a, ft->params[n], a->tok, "passing argument of");
            } else {
                if (ft->has_proto && !ft->variadic)
                    error_tok(a->tok, "too many arguments to function");
                a = rvalue(a);
                if (a->type->kind == TY_VOID)
                    error_tok(a->tok, "invalid use of void expression");
                if (!type_is_complete(a->type))
                    error_tok(a->tok, "argument has incomplete type '%s'", type_str(a->type));
                a = new_cast(a, default_arg_promote(a->type));
            }
            tail = tail->next = a;
            n++;
            if (!accept_punct(P_COMMA))
                break;
        }
    }
    expect_punct(P_RPAREN);
    if (ft->has_proto && n < ft->nparams)
        error_tok(open, "too few arguments to function");
    Node *c = new_node(ND_CALL, open);
    c->lhs = fn;
    c->args = head.next;
    c->type = type_unqualified(ret);
    return c;
}

static Node *parse_postfix_tail(Node *n)
{
    if (!n)
        n = parse_primary();
    int links = 0;
    for (;;) {
        Token *t = peek(0);
        if (at_punct(P_LBRACKET) || at_punct(P_LPAREN) || at_punct(P_DOT) ||
            at_punct(P_ARROW) || at_punct(P_INC) || at_punct(P_DEC))
            chain_link(&links);
        if (accept_punct(P_LBRACKET)) {
            Node *i = parse_expr();
            expect_punct(P_RBRACKET);
            Node *l = rvalue(n), *r = rvalue(i);
            if (!(l->type->kind == TY_PTR && type_is_integer(r->type)) &&
                !(r->type->kind == TY_PTR && type_is_integer(l->type)))
                error_tok(t, "subscripted value is neither array nor pointer");
            n = new_deref(new_add(l, r, t), t);
        } else if (accept_punct(P_LPAREN)) {
            n = parse_call(n, t);
        } else if (accept_punct(P_DOT)) {
            n = member_access(n, t, 0);
        } else if (accept_punct(P_ARROW)) {
            n = member_access(n, t, 1);
        } else if (accept_punct(P_INC)) {
            n = new_incdec(ND_POST_INC, n, t);
        } else if (accept_punct(P_DEC)) {
            n = new_incdec(ND_POST_DEC, n, t);
        } else {
            chain_end(links);
            return n;
        }
    }
}

/* ---- primary expressions ---- */

static Node *parse_generic(Token *t)
{
    expect_punct(P_LPAREN);
    Node *ctl = rvalue(parse_assign());
    Type *ct = type_unqualified(ctl->type);
    Node *chosen = NULL, *dflt = NULL;
    Token *dflt_tok = NULL;
    Vec(Type *) seen = {0};
    while (accept_punct(P_COMMA)) {
        Token *at = peek(0);
        Type *ty = NULL;
        if (accept_kw(KW_DEFAULT)) {
            if (dflt_tok)
                error_tok(at, "duplicate 'default' association in '_Generic'");
            dflt_tok = at;
        } else {
            ty = parse_type_name();
            if (!type_is_complete(ty) || ty->kind == TY_FUNC)
                error_tok(at, "'_Generic' association has incomplete or function type '%s'",
                          type_str(ty));
            if (type_is_vm(ty))
                error_tok(at, "'_Generic' association has variably modified type");
            for (size_t i = 0; i < seen.len; i++)
                if (type_compatible(seen.data[i], ty))
                    error_tok(at, "'_Generic' specifies two compatible types");
            vec_push(&seen, ty);
        }
        expect_punct(P_COLON);
        Node *e = parse_assign();
        if (!ty)
            dflt = e;
        else if (type_compatible(ct, ty))
            chosen = e;
    }
    expect_punct(P_RPAREN);
    vec_free(&seen);
    if (!chosen)
        chosen = dflt;
    if (!chosen)
        error_tok(t, "'_Generic' selector of type '%s' is not compatible with any association",
                  type_str(ct));
    return chosen;
}

static Node *parse_offsetof(Token *t)
{
    expect_punct(P_LPAREN);
    Type *ty = parse_type_name();
    expect_punct(P_COMMA);
    int64_t off = 0;
    Token *name = peek(0);
    for (int first = 1;; first = 0) {
        if (first || accept_punct(P_DOT)) {
            name = peek(0);
            if (name->kind != TK_IDENT)
                error_expected("identifier");
            next_tok();
            if (!type_is_record(ty) || !type_is_complete(ty))
                error_tok(name, "offsetof of a member of a non-structure type '%s'",
                          type_str(ty));
            Member *path[MAX_MEMBER_PATH];
            int n = record_find(ty, name->text, path, MAX_MEMBER_PATH);
            if (!n)
                error_tok(name, "'%s' has no member named '%s'", type_str(ty), name->text);
            for (int i = 0; i < n; i++)
                off += path[i]->offset;
            if (path[n - 1]->is_bitfield)
                error_tok(name, "cannot apply 'offsetof' to a bit-field");
            ty = path[n - 1]->type;
        } else if (accept_punct(P_LBRACKET)) {
            int64_t i = parse_int_const("offsetof index");
            expect_punct(P_RBRACKET);
            if (ty->kind != TY_ARRAY)
                error_tok(t, "subscripted value in offsetof is not an array");
            off += i * type_size(ty->base);
            ty = ty->base;
        } else {
            break;
        }
    }
    expect_punct(P_RPAREN);
    return new_int(off, ty_size_t, t);
}

static Node *parse_builtin(Keyword kw, Token *t)
{
    switch (kw) {
    case KW_OFFSETOF:
        return parse_offsetof(t);
    case KW_TYPES_COMPATIBLE_P: {
        expect_punct(P_LPAREN);
        Type *a = parse_type_name();
        expect_punct(P_COMMA);
        Type *b = parse_type_name();
        expect_punct(P_RPAREN);
        return new_int(type_compatible(type_unqualified(a), type_unqualified(b)), ty_int, t);
    }
    case KW_CHOOSE_EXPR: {
        expect_punct(P_LPAREN);
        int64_t c = parse_int_const("first argument of '__builtin_choose_expr'");
        expect_punct(P_COMMA);
        Node *a = parse_assign();
        expect_punct(P_COMMA);
        Node *b = parse_assign();
        expect_punct(P_RPAREN);
        return c ? a : b;
    }
    case KW_CONSTANT_P: {
        expect_punct(P_LPAREN);
        Node *e = parse_assign();
        expect_punct(P_RPAREN);
        int64_t v;
        ev_skip_unevaluated = 1;
        int is_const = e->kind == ND_FNUM || (type_is_integer(e->type) && eval_int_const(e, &v));
        ev_skip_unevaluated = 0;
        return new_int(is_const, ty_int, t);
    }
    case KW_VA_START: case KW_VA_END: case KW_VA_COPY: case KW_VA_ARG: {
        expect_punct(P_LPAREN);
        Node *ap = rvalue(parse_assign());
        if (ap->type->kind != TY_PTR || ap->type->base->unqual != va_list_type()->base->unqual)
            error_tok(ap->tok, "first argument to '%s' is not of type 'va_list'", t->text);
        Node *n;
        if (kw == KW_VA_ARG) {
            expect_punct(P_COMMA);
            Type *ty = parse_type_name();
            if (!type_is_complete(ty) || ty->kind == TY_FUNC)
                error_tok(t, "second argument to 'va_arg' is of incomplete type '%s'",
                          type_str(ty));
            n = new_unary(ND_VA_ARG, ap, type_unqualified(ty), t);
        } else if (kw == KW_VA_START) {
            if (!ps.fn || !ps.fn->type->variadic)
                error_tok(t, "'va_start' used in function with fixed arguments");
            expect_punct(P_COMMA);
            n = new_unary(ND_VA_START, ap, ty_void, t);
            n->rhs = parse_assign();
        } else if (kw == KW_VA_COPY) {
            expect_punct(P_COMMA);
            n = new_unary(ND_VA_COPY, ap, ty_void, t);
            n->rhs = rvalue(parse_assign());
        } else {
            n = new_unary(ND_VA_END, ap, ty_void, t);
        }
        expect_punct(P_RPAREN);
        return n;
    }
    default:
        UNREACHABLE();
    }
}

/* ---- builtins of CONTRACT 2.6 named by identifiers ---- */

/* Builtins that name a libc function: a call to that function under the
 * builtin's name, with the prototype the libc gives it. Signature letters:
 * v void, i int, l long, L long long, z size_t, p void *, P const void *,
 * c char *, C const char *, f float, d double, D long double, F float *,
 * G double *, H long double *, and a final '.' for `...`; the first letter
 * is the result. Besides those of CONTRACT 2.6, the GNU spellings of other
 * functions of the libc (and of libm, which the program links itself) that
 * programs and gcc.c-torture call through __builtin_ are accepted. */
typedef struct LibBuiltin {
    const char *name;
    const char *sig;
    int noreturn;
} LibBuiltin;

static const LibBuiltin lib_builtins[] = {
    {"abort", "v", 1}, {"exit", "vi", 1}, {"alloca", "pz", 0},
    {"memcpy", "ppPz", 0}, {"memset", "ppiz", 0}, {"memcmp", "iPPz", 0},
    {"memmove", "ppPz", 0}, {"strlen", "zC", 0}, {"strcmp", "iCC", 0},
    {"strcpy", "ccC", 0}, {"printf", "iC.", 0}, {"puts", "iC", 0},
    {"putchar", "ii", 0}, {"malloc", "pz", 0}, {"free", "vp", 0},
    {"abs", "ii", 0}, {"labs", "ll", 0}, {"llabs", "LL", 0},
    {"strncpy", "ccCz", 0}, {"stpcpy", "ccC", 0}, {"stpncpy", "ccCz", 0},
    {"strcat", "ccC", 0}, {"strncat", "ccCz", 0}, {"strncmp", "iCCz", 0},
    {"strcasecmp", "iCC", 0}, {"strncasecmp", "iCCz", 0}, {"strchr", "cCi", 0},
    {"strrchr", "cCi", 0}, {"strstr", "cCC", 0}, {"strpbrk", "cCC", 0},
    {"strspn", "zCC", 0}, {"strcspn", "zCC", 0}, {"strdup", "cC", 0},
    {"strndup", "cCz", 0}, {"strnlen", "zCz", 0}, {"index", "cCi", 0},
    {"rindex", "cCi", 0}, {"memchr", "pPiz", 0}, {"mempcpy", "ppPz", 0},
    {"bzero", "vpz", 0}, {"bcopy", "vPpz", 0}, {"bcmp", "iPPz", 0},
    {"sprintf", "icC.", 0}, {"snprintf", "iczC.", 0}, {"fprintf", "ipC.", 0},
    {"fputs", "iCp", 0}, {"fputc", "iip", 0}, {"putc", "iip", 0},
    {"fwrite", "zPzzp", 0}, {"calloc", "pzz", 0}, {"realloc", "ppz", 0},
    {"_exit", "vi", 1}, {"_Exit", "vi", 1},
    {"sqrt", "dd", 0}, {"sqrtf", "ff", 0}, {"sqrtl", "DD", 0},
    {"ceil", "dd", 0}, {"ceilf", "ff", 0}, {"ceill", "DD", 0},
    {"floor", "dd", 0}, {"floorf", "ff", 0}, {"floorl", "DD", 0},
    {"trunc", "dd", 0}, {"truncf", "ff", 0}, {"truncl", "DD", 0},
    {"round", "dd", 0}, {"roundf", "ff", 0}, {"roundl", "DD", 0},
    {"pow", "ddd", 0}, {"powf", "fff", 0}, {"powl", "DDD", 0},
    {"fmod", "ddd", 0}, {"fmodf", "fff", 0}, {"fmodl", "DDD", 0},
    {"modf", "ddG", 0}, {"modff", "ffF", 0}, {"modfl", "DDH", 0},
    {"ilogb", "id", 0}, {"ilogbf", "if", 0}, {"ilogbl", "iD", 0},
    {"ldexp", "ddi", 0}, {"ldexpf", "ffi", 0}, {"ldexpl", "DDi", 0},
    {"fmin", "ddd", 0}, {"fmax", "ddd", 0}, {"exp", "dd", 0}, {"log", "dd", 0},
    {"sin", "dd", 0}, {"cos", "dd", 0},
};

static Type *sig_type(char c)
{
    switch (c) {
    case 'v': return ty_void;
    case 'i': return ty_int;
    case 'l': return ty_long;
    case 'L': return ty_llong;
    case 'z': return ty_size_t;
    case 'p': return pointer_to(ty_void);
    case 'P': return pointer_to(type_qualified(ty_void, Q_CONST));
    case 'c': return pointer_to(ty_char);
    case 'f': return ty_float;
    case 'd': return ty_double;
    case 'D': return ty_ldouble;
    case 'F': return pointer_to(ty_float);
    case 'G': return pointer_to(ty_double);
    case 'H': return pointer_to(ty_ldouble);
    default: return pointer_to(type_qualified(ty_char, Q_CONST));
    }
}

/* The function object of a libc builtin, made on first use. Its assembler
 * name is the libc function's, so the call goes to the libc. */
static Obj *lib_builtin(Token *t, const LibBuiltin *b)
{
    Obj *e = map_get(&ps.linked, t->text, t->len);
    if (e)
        return e;
    Type **params = arena_alloc(&tu_arena, sizeof(Type *) * (strlen(b->sig) + 1));
    int n = 0, variadic = 0;
    for (const char *s = b->sig + 1; *s; s++) {
        if (*s == '.')
            variadic = 1;
        else
            params[n++] = sig_type(*s);
    }
    e = arena_alloc(&tu_arena, sizeof *e);
    e->kind = OBJ_FUNC;
    e->name = t->text;
    e->asm_name = intern_cstr(b->name);
    e->tok = t;
    e->type = func_type(sig_type(b->sig[0]), params, n, variadic, 1);
    e->linkage = LINK_EXTERNAL;
    e->is_noreturn = b->noreturn;
    map_put(&ps.linked, t->text, t->len, e);
    vec_push(&ps.prog->objs, e);
    return e;
}

/* Forms of the builtins computed in place. */
enum {
    F_EXPECT, F_TRAP, F_ASSUME_ALIGNED, F_PREFETCH, F_OBJECT_SIZE, F_INF, F_NAN,
    F_INT, F_FLOAT, F_COPYSIGN, F_CLASS, F_OVERFLOW, F_OVERFLOW_P, F_COMPARE, F_PARITY,
    F_CLRSB, F_CLASSIFY
};

/* Comparisons of <math.h> as builtins (C11 7.12.14), in F_COMPARE's op. */
enum { CMP_GT, CMP_GE, CMP_LT, CMP_LE, CMP_LG, CMP_UNORD, CMP_EQSIG };

typedef struct InlineBuiltin {
    const char *name;
    int form;
    int op;      /* BuiltinOp */
    Type **type; /* parameter type (F_INT, F_FLOAT, F_COPYSIGN); result (F_INF, F_NAN) */
} InlineBuiltin;

static const InlineBuiltin inline_builtins[] = {
    {"expect", F_EXPECT, 0, NULL},
    {"trap", F_TRAP, BI_TRAP, NULL}, {"unreachable", F_TRAP, BI_TRAP, NULL},
    {"assume_aligned", F_ASSUME_ALIGNED, 0, NULL},
    {"prefetch", F_PREFETCH, 0, NULL},
    {"object_size", F_OBJECT_SIZE, 0, NULL},
    {"huge_val", F_INF, 0, &ty_double}, {"huge_valf", F_INF, 0, &ty_float},
    {"huge_vall", F_INF, 0, &ty_ldouble},
    {"inf", F_INF, 0, &ty_double}, {"inff", F_INF, 0, &ty_float},
    {"infl", F_INF, 0, &ty_ldouble},
    {"nan", F_NAN, 0, &ty_double}, {"nanf", F_NAN, 0, &ty_float},
    {"nanl", F_NAN, 0, &ty_ldouble},
    {"bswap16", F_INT, BI_BSWAP, &ty_ushort}, {"bswap32", F_INT, BI_BSWAP, &ty_uint},
    {"bswap64", F_INT, BI_BSWAP, &ty_ulong},
    {"clz", F_INT, BI_CLZ, &ty_uint}, {"clzl", F_INT, BI_CLZ, &ty_ulong},
    {"clzll", F_INT, BI_CLZ, &ty_ullong},
    {"ctz", F_INT, BI_CTZ, &ty_uint}, {"ctzl", F_INT, BI_CTZ, &ty_ulong},
    {"ctzll", F_INT, BI_CTZ, &ty_ullong},
    {"popcount", F_INT, BI_POPCOUNT, &ty_uint}, {"popcountl", F_INT, BI_POPCOUNT, &ty_ulong},
    {"popcountll", F_INT, BI_POPCOUNT, &ty_ullong},
    {"ffs", F_INT, BI_FFS, &ty_int}, {"ffsl", F_INT, BI_FFS, &ty_long},
    {"ffsll", F_INT, BI_FFS, &ty_llong},
    {"fabs", F_FLOAT, BI_FABS, &ty_double}, {"fabsf", F_FLOAT, BI_FABS, &ty_float},
    {"fabsl", F_FLOAT, BI_FABS, &ty_ldouble},
    {"copysign", F_COPYSIGN, BI_COPYSIGN, &ty_double},
    {"copysignf", F_COPYSIGN, BI_COPYSIGN, &ty_float},
    {"copysignl", F_COPYSIGN, BI_COPYSIGN, &ty_ldouble},
    {"isnan", F_CLASS, BI_ISNAN, NULL}, {"isnanf", F_CLASS, BI_ISNAN, NULL},
    {"isnanl", F_CLASS, BI_ISNAN, NULL},
    {"isinf", F_CLASS, BI_ISINF, NULL}, {"isinff", F_CLASS, BI_ISINF, NULL},
    {"isinfl", F_CLASS, BI_ISINF, NULL},
    {"signbit", F_CLASS, BI_SIGNBIT, NULL}, {"signbitf", F_CLASS, BI_SIGNBIT, NULL},
    {"signbitl", F_CLASS, BI_SIGNBIT, NULL},
    {"add_overflow", F_OVERFLOW, BI_ADD_OVERFLOW, NULL},
    {"sub_overflow", F_OVERFLOW, BI_SUB_OVERFLOW, NULL},
    {"mul_overflow", F_OVERFLOW, BI_MUL_OVERFLOW, NULL},
    {"add_overflow_p", F_OVERFLOW_P, BI_ADD_OVERFLOW, NULL},
    {"sub_overflow_p", F_OVERFLOW_P, BI_SUB_OVERFLOW, NULL},
    {"mul_overflow_p", F_OVERFLOW_P, BI_MUL_OVERFLOW, NULL},
    {"isgreater", F_COMPARE, CMP_GT, NULL}, {"isgreaterequal", F_COMPARE, CMP_GE, NULL},
    {"isless", F_COMPARE, CMP_LT, NULL}, {"islessequal", F_COMPARE, CMP_LE, NULL},
    {"islessgreater", F_COMPARE, CMP_LG, NULL}, {"isunordered", F_COMPARE, CMP_UNORD, NULL},
    {"iseqsig", F_COMPARE, CMP_EQSIG, NULL},
    {"parity", F_PARITY, BI_POPCOUNT, &ty_uint}, {"parityl", F_PARITY, BI_POPCOUNT, &ty_ulong},
    {"parityll", F_PARITY, BI_POPCOUNT, &ty_ullong},
    {"clrsb", F_CLRSB, BI_CLZ, &ty_int}, {"clrsbl", F_CLRSB, BI_CLZ, &ty_long},
    {"clrsbll", F_CLRSB, BI_CLZ, &ty_llong},
    {"classify_type", F_CLASSIFY, 0, NULL},
};

static Node *builtin_node(int op, Type *t, Token *tok, Node *args)
{
    Node *n = new_node(ND_BUILTIN, tok);
    n->op = op;
    n->type = t;
    n->args = args;
    return n;
}

static Node *float_node(long double v, Type *t, Token *tok)
{
    Node *n = new_node(ND_FNUM, tok);
    n->fval = v;
    n->type = t;
    return n;
}

/* `value`, after evaluating `first` for its side effects; `first` is
 * dropped when it is a constant. */
static Node *discard_then(Node *first, Node *value)
{
    int64_t v;
    if (first->kind == ND_FNUM || (type_is_integer(first->type) && eval_int_const(first, &v)))
        return value;
    Node *n = new_node(ND_COMMA, first->tok);
    n->lhs = first;
    n->rhs = value;
    n->type = value->type;
    return n;
}

/* The value of `n` if it is a floating constant, possibly converted from
 * an integer or another floating constant, rounded to its type. */
static int float_const(Node *n, long double *v)
{
    if (n->kind == ND_FNUM) {
        *v = n->fval;
        return 1;
    }
    if (n->kind == ND_NEG && type_is_float(n->type) && float_const(n->lhs, v)) {
        *v = -*v;
        return 1;
    }
    if (n->kind != ND_CAST || !type_is_float(n->type))
        return 0;
    int64_t i;
    if (type_is_integer(n->lhs->type) && eval_int_const(n->lhs, &i))
        *v = type_is_signed(n->lhs->type) ? (long double)i : (long double)(uint64_t)i;
    else if (!float_const(n->lhs, v))
        return 0;
    if (n->type->kind == TY_FLOAT)
        *v = (float)*v;
    else if (n->type->kind == TY_DOUBLE)
        *v = (double)*v;
    return 1;
}

/* The sign of a value of the x87 format cincel itself is built with
 * (CONTRACT 2.7: x86-64 only), read and written in its bytes so that no
 * libm function is needed (CONTRACT 2.9). */
static int ld_signbit(long double x)
{
    unsigned char b[sizeof(long double)];
    memcpy(b, &x, sizeof b);
    return b[9] >> 7;
}

static long double ld_with_sign(long double x, int neg)
{
    unsigned char b[sizeof(long double)];
    memcpy(b, &x, sizeof b);
    b[9] = (unsigned char)((b[9] & 0x7f) | (neg ? 0x80 : 0));
    memcpy(&x, b, sizeof b);
    return x;
}

/* Folds a bit builtin on constant `v` of parameter type `t`. */
static int64_t fold_bits(int op, int64_t v, Type *t)
{
    int w = (int)type_size(t) * 8;
    uint64_t u = w == 64 ? (uint64_t)v : (uint64_t)v & (((uint64_t)1 << w) - 1);
    int64_t r = 0;
    switch (op) {
    case BI_BSWAP: {
        uint64_t s = 0;
        for (int i = 0; i < w / 8; i++)
            s |= ((u >> (8 * i)) & 0xff) << (8 * (w / 8 - 1 - i));
        return wrap_to_type((int64_t)s, t);
    }
    case BI_CLZ:
        while (r < w && !(u & ((uint64_t)1 << (w - 1 - r))))
            r++;
        return r;
    case BI_CTZ:
        while (r < w && !(u & ((uint64_t)1 << r)))
            r++;
        return r;
    case BI_POPCOUNT:
        for (; u; u &= u - 1)
            r++;
        return r;
    default: /* BI_FFS */
        if (!u)
            return 0;
        while (!(u & ((uint64_t)1 << r)))
            r++;
        return r + 1;
    }
}

/* `e` saved in a fresh local: returns a use of the local and sets *set to
 * the assignment that must run first, so that a builtin which uses an
 * argument twice evaluates it once. Outside a function (a constant
 * context) `e` itself is returned and *set is NULL. */
static Node *temp_of(Node *e, Node **set)
{
    e = rvalue(e);
    if (!ps.fn) {
        *set = NULL;
        return e;
    }
    Obj *o = arena_alloc(&tu_arena, sizeof *o);
    o->kind = OBJ_VAR;
    o->tok = e->tok;
    o->type = type_unqualified(e->type);
    o->is_defined = 1;
    o->is_local = 1;
    add_local(o);
    Node *a = new_node(ND_ASSIGN, e->tok);
    a->lhs = new_var_node(o, e->tok);
    a->rhs = e;
    a->type = o->type;
    *set = a;
    return new_var_node(o, e->tok);
}

/* `value` after `set` (if any). */
static Node *after(Node *set, Node *value)
{
    if (!set)
        return value;
    Node *n = new_node(ND_COMMA, set->tok);
    n->lhs = set;
    n->rhs = value;
    n->type = value->type;
    return n;
}

static Type *unsigned_of(Type *t)
{
    switch (t->kind) {
    case TY_INT: return ty_uint;
    case TY_LONG: return ty_ulong;
    case TY_LLONG: return ty_ullong;
    default: return t;
    }
}

/* __builtin_classify_type: GCC's type classes of the argument's type
 * after the usual conversions of arrays and functions to pointers. */
static int type_class(Type *t)
{
    switch (t->kind) {
    case TY_VOID: return 0;
    case TY_BOOL: return 4;
    case TY_ENUM: return 3;
    case TY_PTR: case TY_ARRAY: case TY_FUNC: return 5;
    case TY_FLOAT: case TY_DOUBLE: case TY_LDOUBLE: return 8;
    case TY_STRUCT: return 12;
    case TY_UNION: return 13;
    default: return 1;
    }
}

static Node *builtin_arg(Type *to, Token *t)
{
    return assign_conv(parse_assign(), to, t, "passing argument of");
}

static Node *parse_inline_builtin(Token *t, const InlineBuiltin *b)
{
    expect_punct(P_LPAREN);
    Node *n;
    long double x = 0, y = 0;
    switch (b->form) {
    case F_EXPECT: {
        Node *e = builtin_arg(ty_long, t);
        expect_punct(P_COMMA);
        n = discard_then(builtin_arg(ty_long, t), e);
        break;
    }
    case F_TRAP:
        n = builtin_node(BI_TRAP, ty_void, t, NULL);
        break;
    case F_ASSUME_ALIGNED: {
        Node *p = builtin_arg(pointer_to(type_qualified(ty_void, Q_CONST)), t);
        n = new_cast(p, pointer_to(ty_void));
        while (accept_punct(P_COMMA))
            n = discard_then(builtin_arg(ty_size_t, t), n);
        break;
    }
    case F_PREFETCH: {
        Node *p = builtin_arg(pointer_to(type_qualified(ty_void, Q_CONST)), t);
        n = new_cast(p, ty_void);
        while (accept_punct(P_COMMA))
            parse_int_const("argument of '__builtin_prefetch'");
        break;
    }
    case F_OBJECT_SIZE: {
        /* Nothing is known about any object: (size_t)-1 for the maximum
         * kinds 0 and 1, 0 for the minimum kinds 2 and 3. The pointer is
         * not evaluated. */
        Node *p = rvalue(parse_assign());
        if (p->type->kind != TY_PTR)
            error_tok(p->tok, "first argument of '%s' is not a pointer", t->text);
        expect_punct(P_COMMA);
        int64_t k = parse_int_const("second argument of '__builtin_object_size'");
        if (k < 0 || k > 3)
            error_tok(t, "second argument of '%s' is not in the range 0 to 3", t->text);
        n = new_int(k < 2 ? -1 : 0, ty_size_t, t);
        break;
    }
    case F_INF:
        n = float_node(strtold("inf", NULL), *b->type, t);
        break;
    case F_NAN: {
        /* As strtod("NAN(s)"), the payload read by the libc (C11 7.22.1.3). */
        if (peek(0)->kind != TK_STRING)
            error_tok(peek(0), "argument of '%s' is not a string literal", t->text);
        Node *s = parse_string();
        if (type_size(s->type->base) != 1)
            error_tok(s->tok, "argument of '%s' is not a character string", t->text);
        char *text = s->str[0] ? format("NAN(%s)", s->str) : format("NAN");
        long double v;
        if (*b->type == ty_float)
            v = strtof(text, NULL);
        else if (*b->type == ty_double)
            v = strtod(text, NULL);
        else
            v = strtold(text, NULL);
        free(text);
        n = float_node(v, *b->type, t);
        break;
    }
    case F_INT: {
        Node *e = builtin_arg(*b->type, t);
        Type *rt = b->op == BI_BSWAP ? *b->type : ty_int;
        int64_t v;
        if (eval_int_const(e, &v))
            n = new_int(fold_bits(b->op, v, *b->type), rt, t);
        else
            n = builtin_node(b->op, rt, t, e);
        break;
    }
    case F_FLOAT: {
        Node *e = builtin_arg(*b->type, t);
        if (float_const(e, &x))
            n = float_node(ld_with_sign(x, 0), *b->type, t);
        else
            n = builtin_node(BI_FABS, *b->type, t, e);
        break;
    }
    case F_COPYSIGN: {
        Node *a = builtin_arg(*b->type, t);
        expect_punct(P_COMMA);
        Node *s = builtin_arg(*b->type, t);
        if (float_const(a, &x) && float_const(s, &y)) {
            n = float_node(ld_with_sign(x, ld_signbit(y)), *b->type, t);
        } else {
            a->next = s;
            n = builtin_node(BI_COPYSIGN, *b->type, t, a);
        }
        break;
    }
    case F_CLASS: {
        Node *e = rvalue(parse_assign());
        if (!type_is_float(e->type))
            error_tok(e->tok, "non-floating-point argument in call to '%s'", t->text);
        if (float_const(e, &x)) {
            long double inf = strtold("inf", NULL);
            int r = b->op == BI_ISNAN   ? x != x
                    : b->op == BI_ISINF ? x == inf || x == -inf
                                        : ld_signbit(x);
            n = new_int(r, ty_int, t);
        } else {
            n = builtin_node(b->op, ty_int, t, e);
        }
        break;
    }
    case F_OVERFLOW_P: {
        /* (a, b, c): whether a op b overflows the type of c, which is not
         * evaluated; computed as F_OVERFLOW into a temporary of that type. */
        Node *a = rvalue(parse_assign());
        expect_punct(P_COMMA);
        Node *c = rvalue(parse_assign());
        expect_punct(P_COMMA);
        Node *r = rvalue(parse_assign());
        if (!type_is_integer(a->type) || !type_is_integer(c->type) ||
            !type_is_integer(r->type))
            error_tok(t, "operands of '%s' are not integers", t->text);
        Type *rt = type_unqualified(r->type);
        if (rt->kind == TY_BOOL || rt->kind == TY_ENUM)
            error_tok(r->tok, "third argument of '%s' has boolean or enumerated type", t->text);
        if (!ps.fn)
            error_tok(t, "'%s' outside a function is not supported", t->text);
        Node *set;
        Node *tmp = temp_of(new_int(0, rt, t), &set);
        Node *addr = new_node(ND_ADDR, t);
        addr->lhs = tmp;
        addr->type = pointer_to(rt);
        a->next = c;
        c->next = addr;
        n = after(set, builtin_node(b->op, ty_bool, t, a));
        break;
    }
    case F_COMPARE: {
        Node *x = rvalue(parse_assign());
        expect_punct(P_COMMA);
        Node *y = rvalue(parse_assign());
        if (!type_is_arith(x->type) || !type_is_arith(y->type) ||
            (!type_is_float(x->type) && !type_is_float(y->type)))
            error_tok(t, "non-floating-point arguments in call to '%s'", t->text);
        if (b->op == CMP_LG || b->op == CMP_UNORD) {
            Node *sx, *sy;
            Node *vx = temp_of(x, &sx), *vy = temp_of(y, &sy);
            Node *c = b->op == CMP_LG
                          ? new_binary(ND_LOGOR, new_binary(ND_LT, vx, vy, t),
                                       new_binary(ND_GT, vx, vy, t), t)
                          : new_binary(ND_LOGOR, new_binary(ND_NE, vx, vx, t),
                                       new_binary(ND_NE, vy, vy, t), t);
            n = after(sx, after(sy, c));
        } else {
            NodeKind k = b->op == CMP_GT   ? ND_GT
                         : b->op == CMP_GE ? ND_GE
                         : b->op == CMP_LT ? ND_LT
                         : b->op == CMP_LE ? ND_LE
                                           : ND_EQ;
            n = new_binary(k, x, y, t);
        }
        break;
    }
    case F_PARITY: {
        Node *e = builtin_arg(*b->type, t);
        int64_t v;
        if (eval_int_const(e, &v))
            n = new_int(fold_bits(BI_POPCOUNT, v, *b->type) & 1, ty_int, t);
        else
            n = new_binary(ND_BITAND, builtin_node(BI_POPCOUNT, ty_int, t, e),
                           new_int(1, ty_int, t), t);
        break;
    }
    case F_CLRSB: {
        /* Redundant sign bits: y = x ^ (x >> (w - 1)) clears the copies of
         * the sign, and clz((y << 1) | 1) counts them less one (w - 1 for
         * y == 0). */
        Type *st = *b->type, *ut = unsigned_of(st);
        int w = (int)type_size(st) * 8;
        Node *e = builtin_arg(st, t);
        int64_t v;
        if (eval_int_const(e, &v)) {
            uint64_t y = (uint64_t)(v ^ (v < 0 ? -1 : 0));
            uint64_t z = (y << 1) | 1;
            n = new_int(fold_bits(BI_CLZ, (int64_t)z, ut), ty_int, t);
            break;
        }
        Node *set;
        Node *x = temp_of(e, &set);
        Node *y = new_binary(ND_BITXOR, x, new_binary(ND_SHR, x, new_int(w - 1, ty_int, t), t), t);
        Node *z = new_binary(ND_BITOR, new_binary(ND_SHL, new_cast(y, ut), new_int(1, ty_int, t), t),
                             new_int(1, ut, t), t);
        n = after(set, builtin_node(BI_CLZ, ty_int, t, new_cast(z, ut)));
        break;
    }
    case F_CLASSIFY: {
        /* The argument is not evaluated. */
        Node *e = rvalue(parse_assign());
        n = new_int(type_class(e->type), ty_int, t);
        break;
    }
    default: { /* F_OVERFLOW: (a, b, &result), a and b of any integer types */
        Node *a = rvalue(parse_assign());
        expect_punct(P_COMMA);
        Node *c = rvalue(parse_assign());
        expect_punct(P_COMMA);
        Node *r = rvalue(parse_assign());
        if (!type_is_integer(a->type) || !type_is_integer(c->type))
            error_tok(t, "operands of '%s' are not integers", t->text);
        Type *rt = r->type->kind == TY_PTR ? r->type->base : NULL;
        if (!rt || !type_is_integer(rt) || rt->kind == TY_BOOL || rt->kind == TY_ENUM)
            error_tok(r->tok, "third argument of '%s' does not have pointer to integer type",
                      t->text);
        if (rt->quals & Q_CONST)
            error_tok(r->tok, "third argument of '%s' points to a const-qualified object",
                      t->text);
        a->next = c;
        c->next = r;
        n = builtin_node(b->op, ty_bool, t, a);
        break;
    }
    }
    expect_punct(P_RPAREN);
    return n;
}

/* A builtin named by identifier `t` (already consumed), or NULL if `t`
 * names none. */
static Node *parse_named_builtin(Token *t)
{
    if (strncmp(t->text, "__builtin_", 10) != 0)
        return NULL;
    const char *name = t->text + 10;
    for (size_t i = 0; i < sizeof lib_builtins / sizeof lib_builtins[0]; i++)
        if (!strcmp(name, lib_builtins[i].name))
            return new_var_node(lib_builtin(t, &lib_builtins[i]), t);
    for (size_t i = 0; i < sizeof inline_builtins / sizeof inline_builtins[0]; i++)
        if (!strcmp(name, inline_builtins[i].name))
            return parse_inline_builtin(t, &inline_builtins[i]);
    return NULL;
}

static Node *parse_stmt_expr(Token *t)
{
    if (!ps.fn)
        error_tok(t, "braced-group within expression allowed only inside a function");
    Token *open = next_tok();
    push_scope(SCOPE_BLOCK);
    ps.stmt_expr_depth++;
    Node *body = parse_compound_body(open);
    ps.stmt_expr_depth--;
    pop_scope();
    expect_punct(P_RPAREN);
    Node *n = new_node(ND_STMT_EXPR, t);
    n->body = body;
    n->type = ty_void;
    Node *last = body->body;
    while (last && last->next)
        last = last->next;
    if (last && last->kind == ND_EXPR_STMT)
        n->type = type_unqualified(rvalue(last->lhs)->type);
    return n;
}

static Obj *implicit_function(Token *t)
{
    if (ps.c99 && !ps.opt->permissive)
        error_soft_tok(t, "implicit declaration of function '%s'", t->text);
    else
        warning_tok(t, "implicit declaration of function '%s'", t->text);
    Obj *e = map_get(&ps.linked, t->text, t->len);
    if (!e) {
        e = arena_alloc(&tu_arena, sizeof *e);
        e->kind = OBJ_FUNC;
        e->name = t->text;
        e->tok = t;
        e->type = func_type(ty_int, NULL, 0, 0, 0);
        e->linkage = LINK_EXTERNAL;
        map_put(&ps.linked, t->text, t->len, e);
        vec_push(&ps.prog->objs, e);
    }
    declare_ident(t->text, e);
    return e;
}

static Node *parse_primary(void)
{
    Token *t = peek(0);
    switch (t->kind) {
    case TK_NUMBER:
        next_tok();
        return parse_number(t);
    case TK_CHAR:
        next_tok();
        return parse_char_constant(t);
    case TK_STRING:
        return parse_string();
    case TK_PUNCT:
        if (t->punct == P_LPAREN) {
            if (at_punct_k(1, P_LBRACE)) {
                next_tok();
                return parse_stmt_expr(t);
            }
            next_tok();
            Node *e = parse_expr();
            expect_punct(P_RPAREN);
            return e;
        }
        break;
    case TK_IDENT: {
        Keyword kw = peek_kw(0);
        if (kw == KW_GENERIC) {
            next_tok();
            return parse_generic(t);
        }
        if (kw >= KW_OFFSETOF && kw <= KW_CONSTANT_P) {
            next_tok();
            return parse_builtin(kw, t);
        }
        if (kw != KW_NONE)
            break;
        next_tok();
        Obj *o = lookup_ident(t->text);
        if (!o) {
            Node *b = parse_named_builtin(t);
            if (b)
                return b;
            if (at_punct(P_LPAREN))
                o = implicit_function(t);
            else
                error_tok(t, "'%s' undeclared", t->text);
        }
        if (o->kind == OBJ_TYPEDEF)
            error_tok(t, "expected expression before '%s'", t->text);
        if (o->kind == OBJ_ENUM_CONST)
            return new_int(o->enum_value, o->type, t);
        return new_var_node(o, t);
    }
    default:
        break;
    }
    error_expected("expression");
}

/* ---- initializers (C11 6.7.9) ---- */

static Designator *parse_designators(void)
{
    Designator head = {0};
    Designator *tail = &head;
    for (;;) {
        Token *t = peek(0);
        Designator *d;
        if (accept_punct(P_LBRACKET)) {
            d = arena_alloc(&tu_arena, sizeof *d);
            d->index = parse_cond_expr();
            int64_t v;
            if (!eval_int_const(d->index, &v))
                error_tok(d->index->tok, "array index in initializer is not an integer "
                                         "constant expression");
            if (accept_punct(P_ELLIPSIS)) {
                d->index_hi = parse_cond_expr();
                if (!eval_int_const(d->index_hi, &v))
                    error_tok(d->index_hi->tok, "array index in initializer is not an "
                                                "integer constant expression");
            }
            expect_punct(P_RBRACKET);
        } else if (accept_punct(P_DOT)) {
            Token *name = peek(0);
            if (name->kind != TK_IDENT)
                error_expected("identifier");
            next_tok();
            d = arena_alloc(&tu_arena, sizeof *d);
            d->field = name->text;
        } else {
            break;
        }
        d->tok = t;
        tail = tail->next = d;
    }
    if (head.next)
        expect_punct(P_ASSIGN);
    return head.next;
}

Initializer *parse_initializer(void)
{
    enter_depth();
    Initializer *init = arena_alloc(&tu_arena, sizeof *init);
    init->tok = peek(0);
    if (!accept_punct(P_LBRACE)) {
        init->expr = parse_assign();
        leave_depth();
        return init;
    }
    if (at_punct(P_RBRACE))
        error_tok(init->tok, "empty initializer braces are not allowed in C11");
    Initializer head = {0};
    Initializer *tail = &head;
    while (!accept_punct(P_RBRACE)) {
        Designator *ds = parse_designators();
        Initializer *item = parse_initializer();
        item->designators = ds;
        tail = tail->next = item;
        if (accept_punct(P_RBRACE))
            break;
        expect_punct(P_COMMA);
    }
    init->items = head.next;
    leave_depth();
    return init;
}
