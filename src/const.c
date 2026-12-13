/* Constant expressions of initializers (C11 6.6p7-9): arithmetic constant
 * expressions, null pointers and address constants (an object or function
 * of static storage duration, or a string literal, plus an offset).
 * Integer constant expressions proper are folded by eval_int_const in
 * parse_expr.c, whose integer folding this file shares.
 *
 * Floating-point values are folded in the precision of their type: float
 * and double through volatile variables of those types (FLT_EVAL_METHOD is
 * 0 on x86-64, and the volatile store rounds even where a compiler keeps
 * excess precision), long double in the host's x87 format. Every operation
 * used (+, -, *, / and conversions) is exactly rounded by IEEE 754, so the
 * values do not depend on the compiler that built cincel, and no libm
 * function is involved (CONTRACT 2.8, 2.9). Floating exceptions are masked
 * by default, so 0.0f / 0.0f folds to a NaN and 1.0 / 0.0 to an infinity. */
#include "parse.h"

static int cv(Node *n, ConstVal *v);

static void set_int(ConstVal *v, int64_t x)
{
    v->kind = CONST_INT;
    v->ival = x;
    v->sym = NULL;
    v->str = NULL;
}

static void set_float(ConstVal *v, long double x)
{
    v->kind = CONST_FLOAT;
    v->fval = x;
    v->ival = 0;
    v->sym = NULL;
    v->str = NULL;
}

/* ---- floating point ---- */

static long double round_to(long double x, Type *t)
{
    if (t->kind == TY_FLOAT) {
        volatile float f = (float)x;
        return f;
    }
    if (t->kind == TY_DOUBLE) {
        volatile double d = (double)x;
        return d;
    }
    return x;
}

static long double float_binary(NodeKind k, long double a, long double b, Type *t)
{
    if (t->kind == TY_FLOAT) {
        volatile float x = (float)a, y = (float)b, r;
        switch (k) {
        case ND_ADD: r = x + y; break;
        case ND_SUB: r = x - y; break;
        case ND_MUL: r = x * y; break;
        default: r = x / y; break;
        }
        return r;
    }
    if (t->kind == TY_DOUBLE) {
        volatile double x = (double)a, y = (double)b, r;
        switch (k) {
        case ND_ADD: r = x + y; break;
        case ND_SUB: r = x - y; break;
        case ND_MUL: r = x * y; break;
        default: r = x / y; break;
        }
        return r;
    }
    volatile long double x = a, y = b, r;
    switch (k) {
    case ND_ADD: r = x + y; break;
    case ND_SUB: r = x - y; break;
    case ND_MUL: r = x * y; break;
    default: r = x / y; break;
    }
    return r;
}

/* The integer value of an integer constant, as a long double (exact: the
 * x87 format has a 64-bit significand). */
static long double int_to_ld(int64_t x, Type *from)
{
    if (type_is_signed(from))
        return (long double)x;
    return (long double)(uint64_t)x;
}

/* Whether `f` truncated toward zero fits integer type `t` (6.3.1.4p1). */
static int float_fits(long double f, Type *t)
{
    if (t->kind == TY_BOOL)
        return 1;
    int bits = (int)type_size(t) * 8 - type_is_signed(t);
    long double hi = 1;
    for (int i = 0; i < bits; i++)
        hi *= 2;
    long double lo = type_is_signed(t) ? -hi - 1 : -1;
    return f > lo && f < hi;
}

/* ---- truth value of a scalar constant ---- */

static int truth(ConstVal *v, int *out)
{
    switch (v->kind) {
    case CONST_INT: *out = v->ival != 0; return 1;
    case CONST_FLOAT: *out = v->fval != 0; return 1;
    case CONST_ADDR:
        /* The address of an object or a literal is never null; a weak
         * symbol may be, so it is not a constant here. */
        if (v->sym && find_attr(v->sym->attrs, "weak"))
            return 0;
        *out = 1;
        return 1;
    }
    return 0;
}

/* ---- conversions ---- */

static int cv_cast(Node *n, ConstVal *v)
{
    Type *to = n->type, *from = n->lhs->type;
    if (to->kind == TY_VOID)
        return 0;
    if (!cv(n->lhs, v))
        return 0;
    if (to->kind == TY_BOOL) {
        int b;
        if (!truth(v, &b))
            return 0;
        set_int(v, b);
        return 1;
    }
    if (type_is_integer(to)) {
        if (v->kind == CONST_INT) {
            v->ival = wrap_to_type(v->ival, to);
            return 1;
        }
        if (v->kind == CONST_FLOAT) {
            if (!float_fits(v->fval, to))
                error_tok(n->tok, "floating value out of range of '%s'", type_str(to));
            long double f = v->fval;
            set_int(v, type_is_signed(to) ? (int64_t)f : (int64_t)(uint64_t)f);
            v->ival = wrap_to_type(v->ival, to);
            return 1;
        }
        /* An address kept in an integer as wide as a pointer: the
         * implementation-defined form of 6.6p10 that the assembler can
         * relocate. */
        return type_size(to) == 8;
    }
    if (type_is_float(to)) {
        if (v->kind == CONST_INT)
            set_float(v, round_to(int_to_ld(v->ival, from), to));
        else if (v->kind == CONST_FLOAT)
            v->fval = round_to(v->fval, to);
        else
            return 0;
        return 1;
    }
    if (to->kind == TY_PTR)
        return v->kind == CONST_INT || v->kind == CONST_ADDR;
    return 0;
}

/* ---- addresses ---- */

/* The address of lvalue `n` as an address constant (6.6p9). */
static int cv_lvalue(Node *n, ConstVal *v)
{
    switch (n->kind) {
    case ND_VAR: {
        Obj *o = n->var;
        if (o->kind == OBJ_FUNC || (o->kind == OBJ_VAR && o->is_static_storage &&
                                    !o->is_thread_local)) {
            set_int(v, 0);
            v->kind = CONST_ADDR;
            v->sym = o;
            return 1;
        }
        return 0;
    }
    case ND_STR:
        set_int(v, 0);
        v->kind = CONST_ADDR;
        v->str = n;
        return 1;
    case ND_COMPOUND_LIT:
        if (!n->var->is_static_storage)
            return 0;
        set_int(v, 0);
        v->kind = CONST_ADDR;
        v->sym = n->var;
        return 1;
    case ND_MEMBER: {
        if (n->member->is_bitfield)
            return 0;
        int ok = n->op == P_ARROW ? cv(n->lhs, v) : cv_lvalue(n->lhs, v);
        if (!ok || v->kind == CONST_FLOAT)
            return 0;
        v->ival += n->member->offset;
        return 1;
    }
    case ND_DEREF:
        if (!cv(n->lhs, v))
            return 0;
        return v->kind != CONST_FLOAT;
    default:
        return 0;
    }
}

/* Pointer plus or minus an integer, scaled by the size of the pointee. */
static int cv_ptr_offset(Node *n, ConstVal *v)
{
    ConstVal r;
    if (!cv(n->lhs, v) || !cv(n->rhs, &r) || r.kind != CONST_INT || v->kind == CONST_FLOAT)
        return 0;
    int64_t size = type_size(n->lhs->type->base);
    if (size < 0)
        return 0;
    int64_t delta = (int64_t)((uint64_t)r.ival * (uint64_t)size);
    v->ival = (int64_t)(n->kind == ND_ADD ? (uint64_t)v->ival + (uint64_t)delta
                                          : (uint64_t)v->ival - (uint64_t)delta);
    return 1;
}

/* ---- the evaluator ---- */

static int same_base(ConstVal *a, ConstVal *b)
{
    if (a->kind != b->kind)
        return 0;
    if (a->kind == CONST_INT)
        return 1;
    return a->sym == b->sym && a->str == b->str;
}

static int cv_binary(Node *n, ConstVal *v)
{
    Type *t = n->type, *lt = n->lhs->type, *rt = n->rhs->type;
    if ((n->kind == ND_ADD || n->kind == ND_SUB) && lt->kind == TY_PTR && type_is_integer(rt))
        return cv_ptr_offset(n, v);
    ConstVal a, b;
    if (n->kind == ND_SUB && lt->kind == TY_PTR && rt->kind == TY_PTR) {
        if (!cv(n->lhs, &a) || !cv(n->rhs, &b) || !same_base(&a, &b))
            return 0;
        int64_t size = type_size(lt->base);
        if (size <= 0)
            return 0;
        set_int(v, (a.ival - b.ival) / size);
        return 1;
    }
    if (!cv(n->lhs, &a) || !cv(n->rhs, &b))
        return 0;
    if (a.kind == CONST_INT && b.kind == CONST_INT && type_is_integer(lt) &&
        type_is_integer(rt)) {
        int64_t r;
        if (!fold_int_binary(n, a.ival, b.ival, &r, 1))
            return 0;
        set_int(v, r);
        return 1;
    }
    if (type_is_float(t)) {
        if (a.kind != CONST_FLOAT || b.kind != CONST_FLOAT)
            return 0;
        set_float(v, float_binary(n->kind, a.fval, b.fval, t));
        return 1;
    }
    if (n->kind >= ND_EQ && n->kind <= ND_GE) {
        int r;
        if (a.kind == CONST_FLOAT && b.kind == CONST_FLOAT) {
            long double x = a.fval, y = b.fval;
            switch (n->kind) {
            case ND_EQ: r = x == y; break;
            case ND_NE: r = x != y; break;
            case ND_LT: r = x < y; break;
            case ND_LE: r = x <= y; break;
            case ND_GT: r = x > y; break;
            default: r = x >= y; break;
            }
        } else if (same_base(&a, &b)) {
            /* Pointers into the same object compare by offset. */
            uint64_t x = (uint64_t)a.ival, y = (uint64_t)b.ival;
            switch (n->kind) {
            case ND_EQ: r = x == y; break;
            case ND_NE: r = x != y; break;
            case ND_LT: r = x < y; break;
            case ND_LE: r = x <= y; break;
            case ND_GT: r = x > y; break;
            default: r = x >= y; break;
            }
        } else if ((n->kind == ND_EQ || n->kind == ND_NE) &&
                   ((a.kind == CONST_ADDR && b.kind == CONST_INT && b.ival == 0) ||
                    (b.kind == CONST_ADDR && a.kind == CONST_INT && a.ival == 0))) {
            int nonnull;
            if (!truth(a.kind == CONST_ADDR ? &a : &b, &nonnull))
                return 0;
            r = n->kind == ND_EQ ? !nonnull : nonnull;
        } else {
            return 0;
        }
        set_int(v, r);
        return 1;
    }
    return 0;
}

static int cv(Node *n, ConstVal *v)
{
    switch (n->kind) {
    case ND_NUM:
        set_int(v, n->ival);
        return 1;
    case ND_FNUM:
        set_float(v, round_to(n->fval, n->type));
        return 1;
    case ND_CAST:
        return cv_cast(n, v);
    case ND_ADDR:
        return cv_lvalue(n->lhs, v);
    case ND_NEG:
        if (!cv(n->lhs, v))
            return 0;
        if (v->kind == CONST_FLOAT) {
            v->fval = -v->fval;
            return 1;
        }
        if (v->kind != CONST_INT)
            return 0;
        if (type_is_signed(n->type) &&
            (type_size(n->type) < 8 ? v->ival == INT32_MIN : v->ival == INT64_MIN))
            error_tok(n->tok, "integer overflow in constant expression");
        v->ival = wrap_to_type((int64_t)(0 - (uint64_t)v->ival), n->type);
        return 1;
    case ND_BITNOT:
        if (!cv(n->lhs, v) || v->kind != CONST_INT)
            return 0;
        v->ival = wrap_to_type(~v->ival, n->type);
        return 1;
    case ND_NOT: {
        int b;
        if (!cv(n->lhs, v) || !truth(v, &b))
            return 0;
        set_int(v, !b);
        return 1;
    }
    case ND_LOGAND:
    case ND_LOGOR: {
        int a, b;
        if (!cv(n->lhs, v) || !truth(v, &a))
            return 0;
        if (n->kind == ND_LOGAND ? !a : a) {
            set_int(v, n->kind == ND_LOGOR);
            return 1;
        }
        if (!cv(n->rhs, v) || !truth(v, &b))
            return 0;
        set_int(v, b);
        return 1;
    }
    case ND_COND: {
        int c;
        if (!cv(n->cond, v) || !truth(v, &c))
            return 0;
        return cv(c ? n->then : n->els, v);
    }
    case ND_ADD: case ND_SUB: case ND_MUL: case ND_DIV: case ND_MOD: case ND_SHL: case ND_SHR:
    case ND_BITAND: case ND_BITOR: case ND_BITXOR:
    case ND_EQ: case ND_NE: case ND_LT: case ND_LE: case ND_GT: case ND_GE:
        return cv_binary(n, v);
    default:
        return 0;
    }
}

int eval_const(Node *n, ConstVal *out)
{
    ConstVal v = {0};
    if (!cv(n, &v))
        return 0;
    *out = v;
    return 1;
}
