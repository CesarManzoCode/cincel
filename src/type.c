/* C11 types (6.2.5) with the sizes, alignments and record layout of the
 * System V x86-64 ABI (3.1.2), compatibility and composite types (6.2.7),
 * and the usual conversions on types (6.3.1). */
#include "cincel.h"

#include <string.h>

#define BASIC(name, k)                                                         \
    static Type name##_obj = {.kind = k, .unqual = &name##_obj, .len = -1};    \
    Type *ty_##name = &name##_obj

BASIC(void, TY_VOID);
BASIC(bool, TY_BOOL);
BASIC(char, TY_CHAR);
BASIC(schar, TY_SCHAR);
BASIC(uchar, TY_UCHAR);
BASIC(short, TY_SHORT);
BASIC(ushort, TY_USHORT);
BASIC(int, TY_INT);
BASIC(uint, TY_UINT);
BASIC(long, TY_LONG);
BASIC(ulong, TY_ULONG);
BASIC(llong, TY_LLONG);
BASIC(ullong, TY_ULLONG);
BASIC(float, TY_FLOAT);
BASIC(double, TY_DOUBLE);
BASIC(ldouble, TY_LDOUBLE);

static Type *new_type(TypeKind kind)
{
    Type *t = arena_alloc(&tu_arena, sizeof *t);
    t->kind = kind;
    t->unqual = t;
    t->len = -1;
    return t;
}

Type *type_with_quals(Type *t, unsigned quals)
{
    if (t->quals == quals)
        return t;
    Type *u = t->unqual;
    if (quals == 0 && u->attr_align == t->attr_align)
        return u;
    Type *c = arena_alloc(&tu_arena, sizeof *c);
    *c = *t;
    c->quals = quals;
    c->unqual = u;
    return c;
}

Type *type_qualified(Type *t, unsigned quals)
{
    return type_with_quals(t, t->quals | quals);
}

Type *type_unqualified(Type *t)
{
    return type_with_quals(t, 0);
}

Type *pointer_to(Type *base)
{
    Type *t = new_type(TY_PTR);
    t->base = base;
    return t;
}

Type *array_of(Type *base, int64_t len)
{
    Type *t = new_type(TY_ARRAY);
    t->base = base;
    t->len = len;
    return t;
}

Type *vla_of(Type *base, Node *len)
{
    Type *t = new_type(TY_ARRAY);
    t->base = base;
    t->vla_len = len;
    t->is_vla = 1;
    return t;
}

Type *func_type(Type *ret, Type **params, int nparams, int variadic, int has_proto)
{
    Type *t = new_type(TY_FUNC);
    t->base = ret;
    t->params = params;
    t->nparams = nparams;
    t->variadic = variadic;
    t->has_proto = has_proto;
    return t;
}

Type *record_type(TypeKind kind, const char *tag, Token *tok)
{
    Record *r = arena_alloc(&tu_arena, sizeof *r);
    r->kind = kind;
    r->tag = tag;
    r->tok = tok;
    r->size = -1;
    Type *t = new_type(kind);
    t->rec = r;
    return t;
}

/* __builtin_va_list of the ABI (3.5.7): an array of one __va_list_tag. */
Type *va_list_type(void)
{
    static Type *cached;
    if (cached)
        return cached;
    static const char *const names[] = {"gp_offset", "fp_offset", "overflow_arg_area",
                                        "reg_save_area"};
    Type *tag = record_type(TY_STRUCT, intern_cstr("__va_list_tag"), NULL);
    Type *vp = pointer_to(ty_void);
    Type *types[] = {ty_uint, ty_uint, vp, vp};
    Member **link = &tag->rec->members;
    for (int i = 0; i < 4; i++) {
        Member *m = arena_alloc(&tu_arena, sizeof *m);
        m->name = intern_cstr(names[i]);
        m->type = types[i];
        *link = m;
        link = &m->next;
    }
    record_layout(tag->rec);
    cached = array_of(tag, 1);
    return cached;
}

/* ---- classification ---- */

int type_is_integer(Type *t)
{
    return (t->kind >= TY_BOOL && t->kind <= TY_ULLONG) || t->kind == TY_ENUM;
}

int type_is_float(Type *t)
{
    return t->kind == TY_FLOAT || t->kind == TY_DOUBLE || t->kind == TY_LDOUBLE;
}

int type_is_arith(Type *t)
{
    return type_is_integer(t) || type_is_float(t);
}

int type_is_scalar(Type *t)
{
    return type_is_arith(t) || t->kind == TY_PTR;
}

int type_is_record(Type *t)
{
    return t->kind == TY_STRUCT || t->kind == TY_UNION;
}

int type_is_signed(Type *t)
{
    switch (t->kind) {
    case TY_CHAR: case TY_SCHAR: case TY_SHORT: case TY_INT: case TY_LONG: case TY_LLONG:
        return 1;
    case TY_ENUM:
        return t->rec->enum_base ? type_is_signed(t->rec->enum_base) : 1;
    default:
        return type_is_float(t);
    }
}

int type_is_object(Type *t)
{
    return t->kind != TY_FUNC;
}

int type_is_void_ptr(Type *t)
{
    return t->kind == TY_PTR && t->base->kind == TY_VOID;
}

int type_is_vm(Type *t)
{
    for (; t; t = t->base) {
        if (t->kind == TY_ARRAY && t->is_vla)
            return 1;
        if (t->kind != TY_ARRAY && t->kind != TY_PTR && t->kind != TY_FUNC)
            return 0;
        if (t->kind == TY_FUNC)
            return 0; /* parameters of a function type do not make it VM */
    }
    return 0;
}

int type_is_complete(Type *t)
{
    switch (t->kind) {
    case TY_VOID:
    case TY_FUNC:
        return 0;
    case TY_ARRAY:
        return t->is_vla || t->len >= 0;
    case TY_STRUCT:
    case TY_UNION:
    case TY_ENUM:
        return t->rec->complete;
    default:
        return 1;
    }
}

int type_int_rank(Type *t)
{
    switch (t->kind) {
    case TY_BOOL: return 1;
    case TY_CHAR: case TY_SCHAR: case TY_UCHAR: return 2;
    case TY_SHORT: case TY_USHORT: return 3;
    case TY_INT: case TY_UINT: return 4;
    case TY_ENUM: return t->rec->enum_base ? type_int_rank(t->rec->enum_base) : 4;
    case TY_LONG: case TY_ULONG: return 5;
    case TY_LLONG: case TY_ULLONG: return 6;
    default: return 0;
    }
}

/* ---- size and alignment ---- */

static int64_t round_up(int64_t n, int64_t align)
{
    return align > 1 ? (n + align - 1) / align * align : n;
}

int64_t type_size(Type *t)
{
    switch (t->kind) {
    case TY_VOID: case TY_FUNC: return -1;
    case TY_BOOL: case TY_CHAR: case TY_SCHAR: case TY_UCHAR: return 1;
    case TY_SHORT: case TY_USHORT: return 2;
    case TY_INT: case TY_UINT: case TY_FLOAT: return 4;
    case TY_LONG: case TY_ULONG: case TY_LLONG: case TY_ULLONG: case TY_DOUBLE: case TY_PTR:
        return 8;
    case TY_LDOUBLE: return 16;
    case TY_ENUM: case TY_STRUCT: case TY_UNION:
        return t->rec->complete ? t->rec->size : -1;
    case TY_ARRAY: {
        if (t->is_vla || t->len < 0)
            return -1;
        int64_t elem = type_size(t->base);
        return elem < 0 ? -1 : elem * t->len;
    }
    }
    UNREACHABLE();
}

int type_align(Type *t)
{
    if (t->attr_align)
        return t->attr_align;
    switch (t->kind) {
    case TY_VOID: case TY_FUNC: return 0;
    case TY_ARRAY: return type_align(t->base);
    case TY_ENUM: case TY_STRUCT: case TY_UNION:
        return t->rec->complete ? t->rec->align : 0;
    default: return (int)type_size(t);
    }
}

/* ---- conversions ---- */

Type *int_promote(Type *t)
{
    if (t->kind == TY_ENUM)
        t = t->rec->enum_base ? t->rec->enum_base : ty_int;
    if (type_is_integer(t) && type_int_rank(t) < 4)
        return ty_int; /* every smaller type fits in int */
    return type_unqualified(t);
}

Type *arith_conv(Type *a, Type *b)
{
    if (a->kind == TY_LDOUBLE || b->kind == TY_LDOUBLE)
        return ty_ldouble;
    if (a->kind == TY_DOUBLE || b->kind == TY_DOUBLE)
        return ty_double;
    if (a->kind == TY_FLOAT || b->kind == TY_FLOAT)
        return ty_float;
    a = int_promote(a);
    b = int_promote(b);
    if (a->kind == b->kind)
        return a;
    int ra = type_int_rank(a), rb = type_int_rank(b);
    int sa = type_is_signed(a), sb = type_is_signed(b);
    if (sa == sb)
        return ra >= rb ? a : b;
    Type *u = sa ? b : a, *s = sa ? a : b;
    if (type_int_rank(u) >= type_int_rank(s))
        return u;
    if (type_size(s) > type_size(u))
        return s;
    switch (s->kind) { /* the unsigned type of the signed operand */
    case TY_LONG: return ty_ulong;
    case TY_LLONG: return ty_ullong;
    default: return ty_uint;
    }
}

Type *default_arg_promote(Type *t)
{
    if (t->kind == TY_FLOAT)
        return ty_double;
    if (type_is_integer(t))
        return int_promote(t);
    return type_unqualified(t);
}

Type *decay(Type *t)
{
    if (t->kind == TY_ARRAY)
        return pointer_to(t->base);
    if (t->kind == TY_FUNC)
        return pointer_to(t);
    return t;
}

/* ---- compatibility (C11 6.2.7, 6.7.2.2p4, 6.7.6.1-3) ---- */

static Type *enum_or_self(Type *t)
{
    return t->kind == TY_ENUM && t->rec->enum_base ? t->rec->enum_base : t;
}

/* A function type without prototype against one with prototype `p`. */
static int proto_matches_old(Type *p, Type *old)
{
    if (p->variadic)
        return 0;
    if (old->kr_def) {
        if (p->nparams != old->nparams)
            return 0;
        for (int i = 0; i < p->nparams; i++)
            if (!type_compatible(type_unqualified(p->params[i]),
                                 default_arg_promote(old->params[i])))
                return 0;
        return 1;
    }
    for (int i = 0; i < p->nparams; i++) {
        Type *pt = type_unqualified(p->params[i]);
        if (!type_compatible(pt, default_arg_promote(pt)))
            return 0;
    }
    return 1;
}

int type_compatible(Type *a, Type *b)
{
    if (a == b)
        return 1;
    if (a->quals != b->quals)
        return 0;
    if (a->unqual == b->unqual)
        return 1;
    if (a->kind != b->kind) {
        /* An enum is compatible with its underlying integer type. */
        if (a->kind == TY_ENUM || b->kind == TY_ENUM) {
            Type *x = enum_or_self(a), *y = enum_or_self(b);
            return x->kind == y->kind && x->kind != TY_ENUM;
        }
        return 0;
    }
    switch (a->kind) {
    case TY_PTR:
        return type_compatible(a->base, b->base);
    case TY_ARRAY:
        if (!type_compatible(a->base, b->base))
            return 0;
        if (a->is_vla || b->is_vla || a->len < 0 || b->len < 0)
            return 1;
        return a->len == b->len;
    case TY_FUNC:
        if (!type_compatible(a->base, b->base))
            return 0;
        if (a->has_proto && b->has_proto) {
            if (a->nparams != b->nparams || a->variadic != b->variadic)
                return 0;
            for (int i = 0; i < a->nparams; i++)
                if (!type_compatible(type_unqualified(a->params[i]),
                                     type_unqualified(b->params[i])))
                    return 0;
            return 1;
        }
        if (a->has_proto)
            return proto_matches_old(a, b);
        if (b->has_proto)
            return proto_matches_old(b, a);
        if (a->kr_def && b->kr_def && a->nparams != b->nparams)
            return 0;
        return 1;
    case TY_STRUCT:
    case TY_UNION:
    case TY_ENUM:
        return a->rec == b->rec;
    default:
        return 1; /* same basic type */
    }
}

Type *type_composite(Type *a, Type *b)
{
    if (a == b)
        return a;
    switch (a->kind) {
    case TY_PTR:
        return type_with_quals(pointer_to(type_composite(a->base, b->base)), a->quals);
    case TY_ARRAY: {
        Type *elem = type_composite(a->base, b->base);
        Type *t;
        if (!a->is_vla && a->len >= 0)
            t = array_of(elem, a->len);
        else if (!b->is_vla && b->len >= 0)
            t = array_of(elem, b->len);
        else if (a->is_vla)
            t = vla_of(elem, a->vla_len);
        else if (b->is_vla)
            t = vla_of(elem, b->vla_len);
        else
            t = array_of(elem, -1);
        return type_with_quals(t, a->quals);
    }
    case TY_FUNC: {
        Type *ret = type_composite(a->base, b->base);
        if (!a->has_proto && !b->has_proto) {
            Type *keep = a->kr_def ? a : b;
            Type *t = func_type(ret, keep->params, keep->nparams, 0, 0);
            t->kr_def = keep->kr_def;
            return t;
        }
        if (!a->has_proto || !b->has_proto) {
            Type *p = a->has_proto ? a : b;
            return func_type(ret, p->params, p->nparams, p->variadic, 1);
        }
        Type **params = arena_alloc(&tu_arena, sizeof *params * (size_t)(a->nparams + 1));
        for (int i = 0; i < a->nparams; i++)
            params[i] = type_composite(type_unqualified(a->params[i]),
                                       type_unqualified(b->params[i]));
        return func_type(ret, params, a->nparams, a->variadic, 1);
    }
    default:
        return a->kind == TY_ENUM ? a : b->kind == TY_ENUM ? b : a;
    }
}

int type_same(Type *a, Type *b)
{
    if (!type_compatible(a, b) || a->kind != b->kind || a->attr_align != b->attr_align)
        return 0;
    switch (a->kind) {
    case TY_PTR:
        return type_same(a->base, b->base);
    case TY_ARRAY:
        if (a->is_vla || b->is_vla || a->len != b->len)
            return 0;
        return type_same(a->base, b->base);
    case TY_FUNC:
        if (a->has_proto != b->has_proto || a->nparams != b->nparams)
            return 0;
        for (int i = 0; i < a->nparams; i++)
            if (!type_same(a->params[i], b->params[i]))
                return 0;
        return type_same(a->base, b->base);
    default:
        return 1;
    }
}

/* ---- record layout (ABI 3.1.2: aggregates, unions and bit-fields) ---- */

void record_layout(Record *r)
{
    int64_t bitpos = 0; /* next free bit; for unions, the size so far in bits */
    int align = 1;
    int is_union = r->kind == TY_UNION;
    for (Member *m = r->members; m; m = m->next) {
        Type *t = m->type;
        int talign = type_align(t);
        int64_t tsize = type_size(t);
        int packed = r->packed || m->packed;
        int malign = packed ? 1 : talign;
        if (m->explicit_align > malign)
            malign = m->explicit_align;
        m->align = malign;
        int is_flex = !m->next && t->kind == TY_ARRAY && t->len < 0 && !t->is_vla;

        if (m->is_bitfield) {
            int64_t unit = tsize * 8;
            int64_t pos = is_union ? 0 : bitpos;
            if (m->bit_width == 0) {
                /* An unnamed zero-width bit-field ends the current unit
                 * (or does nothing in a packed record). */
                if (!packed && !is_union)
                    bitpos = round_up(bitpos, (int64_t)talign * 8);
                m->offset = bitpos / 8;
                m->bit_offset = 0;
                continue;
            }
            if (m->explicit_align)
                pos = round_up(pos, (int64_t)m->explicit_align * 8);
            if (!packed && pos / unit != (pos + m->bit_width - 1) / unit)
                pos = round_up(pos, (int64_t)talign * 8);
            if (packed && pos / unit != (pos + m->bit_width - 1) / unit) {
                m->offset = pos / 8;
                m->bit_offset = (int)(pos % 8);
            } else {
                m->offset = pos / unit * tsize;
                m->bit_offset = (int)(pos - m->offset * 8);
            }
            /* Unnamed bit-fields do not affect the record's alignment. */
            if (m->name && malign > align)
                align = malign;
            if (is_union) {
                int64_t bits = round_up(m->bit_width, 8);
                if (bits > bitpos)
                    bitpos = bits;
            } else {
                bitpos = pos + m->bit_width;
            }
            continue;
        }

        if (malign > align)
            align = malign;
        if (is_union) {
            m->offset = 0;
            if (!is_flex && tsize * 8 > bitpos)
                bitpos = tsize * 8;
            continue;
        }
        bitpos = round_up(bitpos, (int64_t)malign * 8);
        m->offset = bitpos / 8;
        if (!is_flex)
            bitpos += tsize * 8;
    }
    if (r->attr_align > align)
        align = r->attr_align;
    r->align = align;
    r->size = round_up(round_up(bitpos, 8) / 8, align);
    r->complete = 1;
}

int record_find(Type *t, const char *name, Member **path, int max)
{
    if (max <= 0)
        return 0;
    for (Member *m = t->rec->members; m; m = m->next) {
        if (m->name == name) {
            path[0] = m;
            return 1;
        }
        if (!m->name && type_is_record(m->type)) {
            int n = record_find(m->type, name, path + 1, max - 1);
            if (n) {
                path[0] = m;
                return n + 1;
            }
        }
    }
    return 0;
}

/* ---- printing ---- */

static const char *basic_name(TypeKind k)
{
    switch (k) {
    case TY_VOID: return "void";
    case TY_BOOL: return "_Bool";
    case TY_CHAR: return "char";
    case TY_SCHAR: return "signed char";
    case TY_UCHAR: return "unsigned char";
    case TY_SHORT: return "short";
    case TY_USHORT: return "unsigned short";
    case TY_INT: return "int";
    case TY_UINT: return "unsigned int";
    case TY_LONG: return "long";
    case TY_ULONG: return "unsigned long";
    case TY_LLONG: return "long long";
    case TY_ULLONG: return "unsigned long long";
    case TY_FLOAT: return "float";
    case TY_DOUBLE: return "double";
    case TY_LDOUBLE: return "long double";
    default: return NULL;
    }
}

static void print_quals(StrBuf *sb, unsigned q)
{
    if (q & Q_CONST)
        sb_puts(sb, "const ");
    if (q & Q_VOLATILE)
        sb_puts(sb, "volatile ");
    if (q & Q_RESTRICT)
        sb_puts(sb, "restrict ");
}

/* Prints the declarator part of `t` around `inner` (already printed text). */
static void print_decl(StrBuf *sb, Type *t, const char *inner);

void type_print(StrBuf *sb, Type *t)
{
    print_decl(sb, t, "");
}

static void print_decl(StrBuf *sb, Type *t, const char *inner)
{
    StrBuf in = {0};
    switch (t->kind) {
    case TY_PTR: {
        int paren = t->base->kind == TY_ARRAY || t->base->kind == TY_FUNC;
        sb_puts(&in, paren ? "(*" : "*");
        if (t->quals) {
            StrBuf q = {0};
            print_quals(&q, t->quals);
            sb_append(&in, q.data, q.len - 1);
            sb_putc(&in, ' ');
            sb_free(&q);
        }
        sb_puts(&in, inner);
        if (paren)
            sb_putc(&in, ')');
        print_decl(sb, t->base, sb_cstr(&in));
        break;
    }
    case TY_ARRAY:
        sb_puts(&in, inner);
        if (t->is_vla)
            sb_puts(&in, "[*]");
        else if (t->len >= 0)
            sb_printf(&in, "[%lld]", (long long)t->len);
        else
            sb_puts(&in, "[]");
        print_decl(sb, t->base, sb_cstr(&in));
        break;
    case TY_FUNC:
        sb_puts(&in, inner);
        sb_putc(&in, '(');
        for (int i = 0; i < t->nparams; i++) {
            if (i)
                sb_puts(&in, ", ");
            type_print(&in, t->params[i]);
        }
        if (t->variadic)
            sb_puts(&in, t->nparams ? ", ..." : "...");
        else if (t->has_proto && t->nparams == 0)
            sb_puts(&in, "void");
        sb_putc(&in, ')');
        print_decl(sb, t->base, sb_cstr(&in));
        break;
    default:
        print_quals(sb, t->quals);
        if (t->rec) {
            sb_puts(sb, t->kind == TY_STRUCT ? "struct " : t->kind == TY_UNION ? "union " : "enum ");
            sb_puts(sb, t->rec->tag ? t->rec->tag : "<anonymous>");
        } else {
            sb_puts(sb, basic_name(t->kind));
        }
        if (*inner) {
            if (*inner != '[' && *inner != '(')
                sb_putc(sb, ' ');
            else if (*inner == '(' && inner[1] == '*')
                sb_putc(sb, ' ');
            sb_puts(sb, inner);
        }
        break;
    }
    sb_free(&in);
}

const char *type_str(Type *t)
{
    StrBuf sb = {0};
    type_print(&sb, t);
    const char *s = arena_strndup(&tu_arena, sb_cstr(&sb), sb.len);
    sb_free(&sb);
    return s;
}
