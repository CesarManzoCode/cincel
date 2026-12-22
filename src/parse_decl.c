/* Declarations (C11 6.7): specifiers in any order, declarators, abstract
 * type names, struct, union and enum specifiers, typedef names, linkage and
 * redeclaration (6.2.2, 6.7p3-4), tentative definitions (6.9.2), function
 * definitions in both styles (6.9.1), _Static_assert, and the GNU
 * __attribute__ and __asm__ labels of CONTRACT 2.1. */
#include "parse.h"

#include <string.h>

/* Where a list of declaration specifiers appears. */
typedef enum SpecContext {
    CTX_DECL,     /* declaration at file or block scope */
    CTX_PARAM,    /* parameter declaration (or K&R parameter declaration) */
    CTX_MEMBER,   /* struct or union member */
    CTX_TYPENAME  /* type name */
} SpecContext;

typedef struct DeclSpec {
    Token *tok; /* first token */
    StorageClass storage;
    Token *storage_tok;
    int is_thread_local;
    Token *thread_tok;
    int is_inline;
    int is_noreturn;
    Token *funcspec_tok;
    unsigned quals;
    int align; /* largest _Alignas; 0 if none */
    Token *align_tok;
    int has_type; /* some type specifier was written */
    Type *type;
    int declares_tag; /* `struct s;`, a struct/union/enum with a body, ... */
    Type *anon_record; /* a struct or union without tag defined here */
    Attr *attrs;
} DeclSpec;

typedef struct DeclOp {
    TypeKind kind; /* TY_PTR, TY_ARRAY or TY_FUNC */
    Token *tok;
    unsigned quals;
    int array_static;
    int64_t len;
    Node *vla_len;
    int vla_star;
    Type **params;
    Obj **param_objs;
    int nparams;
    int variadic;
    int has_proto;
    int kr; /* identifier list */
} DeclOp;

typedef Vec(DeclOp) DeclOpVec;

typedef struct Declarator {
    Token *tok; /* the identifier, or where an abstract declarator starts */
    const char *name;
    DeclOpVec ops; /* in the order they apply to the base type */
    Attr *attrs;
    const char *asm_name;
} Declarator;

typedef enum DeclMode {
    DECL_NAMED,
    DECL_ABSTRACT,
    DECL_EITHER
} DeclMode;

static Type *parse_record_spec(DeclSpec *ds, SpecContext ctx);
static Type *parse_enum_spec(DeclSpec *ds, SpecContext ctx);
static void parse_declarator(Declarator *d, DeclMode mode);
static Type *build_type(Type *base, Declarator *d);
static void check_array_quals(Declarator *d, int allow_outermost);

static const char *ctx_name(SpecContext ctx)
{
    switch (ctx) {
    case CTX_PARAM: return "parameter";
    case CTX_MEMBER: return "structure member";
    case CTX_TYPENAME: return "type name";
    default: return "declaration";
    }
}

static int at_file_scope(void)
{
    return ps.scope == ps.file_scope;
}

static Obj *new_obj(ObjKind kind, const char *name, Token *tok, Type *type)
{
    Obj *o = arena_alloc(&tu_arena, sizeof *o);
    o->kind = kind;
    o->name = name;
    o->tok = tok;
    o->type = type;
    return o;
}

static int is_typedef_name(Token *t, Keyword kw)
{
    if (t->kind != TK_IDENT || kw != KW_NONE)
        return 0;
    Obj *o = lookup_ident(t->text);
    return o && o->kind == OBJ_TYPEDEF;
}

int is_type_start(size_t k)
{
    switch (peek_kw(k)) {
    case KW_VOID: case KW_CHAR: case KW_SHORT: case KW_INT: case KW_LONG: case KW_FLOAT:
    case KW_DOUBLE: case KW_SIGNED: case KW_UNSIGNED: case KW_BOOL: case KW_COMPLEX:
    case KW_IMAGINARY: case KW_STRUCT: case KW_UNION: case KW_ENUM: case KW_CONST:
    case KW_VOLATILE: case KW_RESTRICT: case KW_ATOMIC: case KW_TYPEOF: case KW_VA_LIST:
    case KW_ALIGNAS:
        return 1;
    case KW_EXTENSION:
        return is_type_start(k + 1);
    case KW_ATTRIBUTE: {
        /* __attribute__((...)) before the specifiers, as in the cast
         * `(__attribute__((noinline)) int (*)(void))f`. */
        size_t j = k + 1;
        int depth = 0;
        do {
            if (peek(j)->kind == TK_EOF)
                return 0;
            if (at_punct_k(j, P_LPAREN))
                depth++;
            else if (at_punct_k(j, P_RPAREN))
                depth--;
            else if (depth == 0)
                return 0;
            j++;
        } while (depth > 0);
        return is_type_start(j);
    }
    case KW_NONE:
        return is_typedef_name(peek(k), KW_NONE);
    default:
        return 0;
    }
}

int at_declaration(void)
{
    switch (peek_kw(0)) {
    case KW_TYPEDEF: case KW_EXTERN: case KW_STATIC: case KW_AUTO: case KW_REGISTER:
    case KW_THREAD_LOCAL: case KW_INLINE: case KW_NORETURN: case KW_STATIC_ASSERT:
        return 1;
    case KW_ATTRIBUTE: {
        /* Attributes followed by ';' are an attribute statement, such as
         * __attribute__((fallthrough));, not a declaration. */
        size_t j = 0;
        while (peek_kw(j) == KW_ATTRIBUTE) {
            j++;
            int depth = 0;
            do {
                if (peek(j)->kind == TK_EOF)
                    return 1;
                if (at_punct_k(j, P_LPAREN))
                    depth++;
                else if (at_punct_k(j, P_RPAREN))
                    depth--;
                else if (depth == 0)
                    return 1;
                j++;
            } while (depth > 0);
        }
        return !at_punct_k(j, P_SEMI);
    }
    case KW_EXTENSION: {
        size_t k = 0;
        while (peek_kw(k) == KW_EXTENSION)
            k++;
        size_t save = ps.pos;
        ps.pos += k;
        int r = at_declaration();
        ps.pos = save;
        return r;
    }
    default:
        return is_type_start(0);
    }
}

/* ---- attributes and asm labels ---- */

static const char *attr_base_name(Token *t)
{
    const char *s = t->text;
    size_t n = t->len;
    if (n > 4 && s[0] == '_' && s[1] == '_' && s[n - 1] == '_' && s[n - 2] == '_')
        return intern(s + 2, n - 4);
    return t->text;
}

static int is_power_of_two(int64_t v)
{
    return v > 0 && (v & (v - 1)) == 0;
}

int parse_attributes(Attr **list)
{
    int any = 0;
    while (peek_kw(0) == KW_ATTRIBUTE) {
        any = 1;
        next_tok();
        expect_punct(P_LPAREN);
        expect_punct(P_LPAREN);
        while (!at_punct(P_RPAREN)) {
            if (accept_punct(P_COMMA))
                continue;
            Token *t = peek(0);
            if (t->kind != TK_IDENT)
                error_expected("attribute name");
            next_tok();
            Attr *a = arena_alloc(&tu_arena, sizeof *a);
            a->name = attr_base_name(t);
            a->tok = t;
            a->value = -1;
            if (accept_punct(P_LPAREN)) {
                if (!strcmp(a->name, "aligned")) {
                    a->value = parse_int_const("requested alignment");
                    if (!is_power_of_two(a->value))
                        error_tok(t, "requested alignment is not a positive power of 2");
                    if (a->value > (1 << 28))
                        error_tok(t, "requested alignment is too large");
                    expect_punct(P_RPAREN);
                } else {
                    Vec(Token *) args = {0};
                    int depth = 0;
                    for (;;) {
                        Token *u = peek(0);
                        if (u->kind == TK_EOF)
                            error_expected("')'");
                        if (at_punct(P_LPAREN))
                            depth++;
                        else if (at_punct(P_RPAREN) && depth-- == 0)
                            break;
                        vec_push(&args, u);
                        next_tok();
                    }
                    next_tok();
                    a->nargs = args.len;
                    if (args.len) {
                        a->args = arena_alloc(&tu_arena, sizeof(Token *) * args.len);
                        memcpy(a->args, args.data, sizeof(Token *) * args.len);
                        Token *first = args.data[0];
                        if (first->kind == TK_STRING)
                            a->string = arena_strndup(&tu_arena, first->text + 1, first->len - 2);
                        else if (first->kind == TK_NUMBER && args.len == 1)
                            a->value = strtoll(first->text, NULL, 0);
                    }
                    vec_free(&args);
                }
            } else if (!strcmp(a->name, "aligned")) {
                a->value = BIGGEST_ALIGNMENT;
            }
            /* Keep the attributes in source order. */
            Attr **p = list;
            while (*p)
                p = &(*p)->next;
            *p = a;
        }
        expect_punct(P_RPAREN);
        expect_punct(P_RPAREN);
    }
    return any;
}

Attr *find_attr(Attr *list, const char *name)
{
    for (Attr *a = list; a; a = a->next)
        if (!strcmp(a->name, name))
            return a;
    return NULL;
}

/* Largest `aligned` value in `list`; 0 if none. */
static int attr_alignment(Attr *list)
{
    int64_t align = 0;
    for (Attr *a = list; a; a = a->next)
        if (!strcmp(a->name, "aligned") && a->value > align)
            align = a->value;
    return (int)align;
}

static void parse_asm_label(Declarator *d)
{
    Token *t = next_tok();
    expect_punct(P_LPAREN);
    if (peek(0)->kind != TK_STRING)
        error_expected("string literal");
    StrBuf sb = {0};
    while (peek(0)->kind == TK_STRING) {
        Token *s = next_tok();
        if (lex_literal_prefix(s))
            error_tok(s, "wide string literal in 'asm'");
        lex_string_units(s, 0, &sb);
    }
    expect_punct(P_RPAREN);
    if (d->asm_name)
        error_tok(t, "more than one asm label");
    d->asm_name = arena_strndup(&tu_arena, sb_cstr(&sb), sb.len);
    sb_free(&sb);
}

static void parse_declarator_suffix(Declarator *d)
{
    for (;;) {
        if (peek_kw(0) == KW_ASM)
            parse_asm_label(d);
        else if (!parse_attributes(&d->attrs))
            break;
    }
}

/* ---- _Static_assert (C11 6.7.10) ---- */

void parse_static_assert(void)
{
    Token *t = next_tok();
    expect_punct(P_LPAREN);
    int64_t v = parse_int_const("static assertion");
    expect_punct(P_COMMA);
    if (peek(0)->kind != TK_STRING)
        error_expected("string literal");
    StrBuf msg = {0};
    while (peek(0)->kind == TK_STRING) {
        Token *s = next_tok();
        if (msg.len)
            sb_putc(&msg, ' ');
        sb_append(&msg, s->text, s->len);
    }
    expect_punct(P_RPAREN);
    expect_punct(P_SEMI);
    if (v == 0)
        error_tok(t, "static assertion failed: %s", sb_cstr(&msg));
    sb_free(&msg);
}

/* ---- declaration specifiers (C11 6.7.1-6.7.5) ---- */

typedef struct SpecCount {
    int n_void, n_bool, n_char, n_short, n_int, n_long, n_float, n_double, n_signed,
        n_unsigned;
    Token *first;
} SpecCount;

static Type *qualify(Type *t, unsigned q, Token *tok)
{
    if (!q)
        return t;
    if (t->kind == TY_ARRAY) {
        /* Qualifiers of an array type apply to its elements (6.7.3p9). */
        Type *a = arena_alloc(&tu_arena, sizeof *a);
        *a = *t;
        a->unqual = a;
        a->quals = 0;
        a->base = qualify(t->base, q, tok);
        return a;
    }
    if (t->kind == TY_FUNC)
        return t; /* undefined behavior (6.7.3p9); the qualifiers are dropped */
    if ((q & Q_RESTRICT) && (t->kind != TY_PTR || t->base->kind == TY_FUNC))
        error_tok(tok, "invalid use of 'restrict'");
    return type_qualified(t, q);
}

static Type *spec_type(SpecCount *c, Token *tok)
{
    int total = c->n_void + c->n_bool + c->n_char + c->n_short + c->n_int + c->n_long +
                c->n_float + c->n_double + c->n_signed + c->n_unsigned;
    if (total == 0)
        return NULL;
    if (c->n_signed && c->n_unsigned)
        error_tok(tok, "both 'signed' and 'unsigned' in declaration specifiers");
    if (c->n_long > 2)
        error_tok(tok, "'long long long' is too long");
    if (c->n_void > 1 || c->n_bool > 1 || c->n_char > 1 || c->n_short > 1 || c->n_int > 1 ||
        c->n_float > 1 || c->n_double > 1 || c->n_signed > 1 || c->n_unsigned > 1)
        error_tok(tok, "duplicate type specifier in declaration specifiers");
    int ints = c->n_short + c->n_int + c->n_long;
    if (c->n_void || c->n_bool || c->n_float) {
        if (total != 1)
            error_tok(tok, "two or more data types in declaration specifiers");
        return c->n_void ? ty_void : c->n_bool ? ty_bool : ty_float;
    }
    if (c->n_double) {
        if (total == 1)
            return ty_double;
        if (total == 2 && c->n_long == 1)
            return ty_ldouble;
        error_tok(tok, "two or more data types in declaration specifiers");
    }
    if (c->n_char) {
        if (ints)
            error_tok(tok, "two or more data types in declaration specifiers");
        return c->n_signed ? ty_schar : c->n_unsigned ? ty_uchar : ty_char;
    }
    if (c->n_short && c->n_long)
        error_tok(tok, "both 'long' and 'short' in declaration specifiers");
    if (c->n_short)
        return c->n_unsigned ? ty_ushort : ty_short;
    if (c->n_long == 2)
        return c->n_unsigned ? ty_ullong : ty_llong;
    if (c->n_long == 1)
        return c->n_unsigned ? ty_ulong : ty_long;
    return c->n_unsigned ? ty_uint : ty_int;
}

static void set_storage(DeclSpec *ds, StorageClass sc, Token *t, SpecContext ctx)
{
    if (ctx == CTX_MEMBER || ctx == CTX_TYPENAME || (ctx == CTX_PARAM && sc != SC_REGISTER))
        error_tok(t, "storage class specified for %s", ctx_name(ctx));
    if (ds->storage != SC_NONE)
        error_tok(t, "multiple storage classes in declaration specifiers");
    if (ds->is_thread_local && sc != SC_STATIC && sc != SC_EXTERN)
        error_tok(t, "'_Thread_local' used with '%s'", t->text);
    ds->storage = sc;
    ds->storage_tok = t;
}

static int parse_alignas(SpecContext ctx)
{
    Token *t = next_tok();
    if (ctx == CTX_PARAM || ctx == CTX_TYPENAME)
        error_tok(t, "'_Alignas' specified for %s", ctx_name(ctx));
    expect_punct(P_LPAREN);
    int64_t align;
    if (is_type_start(0)) {
        Type *ty = parse_type_name();
        if (!type_is_complete(ty) || ty->kind == TY_FUNC)
            error_tok(t, "'_Alignas' applied to an incomplete type");
        align = type_align(ty);
    } else {
        align = parse_int_const("alignment");
        if (align != 0 && !is_power_of_two(align))
            error_tok(t, "requested alignment is not a positive power of 2");
        if (align > (1 << 28))
            error_tok(t, "requested alignment is too large");
    }
    expect_punct(P_RPAREN);
    return (int)align;
}

static Type *parse_typeof(void)
{
    Token *t = next_tok();
    expect_punct(P_LPAREN);
    Type *ty;
    if (is_type_start(0)) {
        ty = parse_type_name();
    } else {
        Node *e = parse_expr();
        if (e->kind == ND_MEMBER && e->member->is_bitfield)
            error_tok(t, "'typeof' applied to a bit-field");
        ty = e->type;
    }
    expect_punct(P_RPAREN);
    return ty;
}

/* Parses declaration specifiers; returns 0 if there were none. */
static int parse_declspec(DeclSpec *ds, SpecContext ctx)
{
    memset(ds, 0, sizeof *ds);
    ds->tok = peek(0);
    SpecCount c = {0};
    Type *other = NULL;
    int any = 0;
    for (;; any = 1) {
        Token *t = peek(0);
        Keyword kw = peek_kw(0);
        if (!c.first && kw != KW_NONE)
            c.first = t;
        switch (kw) {
        case KW_TYPEDEF: next_tok(); set_storage(ds, SC_TYPEDEF, t, ctx); continue;
        case KW_EXTERN: next_tok(); set_storage(ds, SC_EXTERN, t, ctx); continue;
        case KW_STATIC: next_tok(); set_storage(ds, SC_STATIC, t, ctx); continue;
        case KW_AUTO: next_tok(); set_storage(ds, SC_AUTO, t, ctx); continue;
        case KW_REGISTER: next_tok(); set_storage(ds, SC_REGISTER, t, ctx); continue;
        case KW_THREAD_LOCAL:
            next_tok();
            if (ctx != CTX_DECL)
                error_tok(t, "'_Thread_local' specified for %s", ctx_name(ctx));
            if (ds->is_thread_local)
                error_tok(t, "duplicate '_Thread_local'");
            if (ds->storage != SC_NONE && ds->storage != SC_STATIC && ds->storage != SC_EXTERN)
                error_tok(t, "'_Thread_local' used with '%s'", ds->storage_tok->text);
            ds->is_thread_local = 1;
            ds->thread_tok = t;
            continue;
        case KW_CONST: next_tok(); ds->quals |= Q_CONST; continue;
        case KW_VOLATILE: next_tok(); ds->quals |= Q_VOLATILE; continue;
        case KW_RESTRICT: next_tok(); ds->quals |= Q_RESTRICT; continue;
        case KW_ATOMIC:
            error_tok(t, "'_Atomic' is not supported (__STDC_NO_ATOMICS__ is defined)");
        case KW_COMPLEX: case KW_IMAGINARY:
            error_tok(t, "'%s' is not supported (__STDC_NO_COMPLEX__ is defined)", t->text);
        case KW_INLINE: case KW_NORETURN:
            next_tok();
            if (ctx != CTX_DECL)
                error_tok(t, "'%s' specified for %s", t->text, ctx_name(ctx));
            if (kw == KW_INLINE)
                ds->is_inline = 1;
            else
                ds->is_noreturn = 1;
            ds->funcspec_tok = t;
            continue;
        case KW_ALIGNAS: {
            Token *at = t;
            int a = parse_alignas(ctx);
            if (a > ds->align)
                ds->align = a;
            ds->align_tok = at;
            continue;
        }
        case KW_ATTRIBUTE: parse_attributes(&ds->attrs); continue;
        case KW_EXTENSION: next_tok(); continue;
        case KW_VOID: next_tok(); c.n_void++; break;
        case KW_BOOL: next_tok(); c.n_bool++; break;
        case KW_CHAR: next_tok(); c.n_char++; break;
        case KW_SHORT: next_tok(); c.n_short++; break;
        case KW_INT: next_tok(); c.n_int++; break;
        case KW_LONG: next_tok(); c.n_long++; break;
        case KW_FLOAT: next_tok(); c.n_float++; break;
        case KW_DOUBLE: next_tok(); c.n_double++; break;
        case KW_SIGNED: next_tok(); c.n_signed++; break;
        case KW_UNSIGNED: next_tok(); c.n_unsigned++; break;
        case KW_STRUCT: case KW_UNION: case KW_ENUM: case KW_TYPEOF: case KW_VA_LIST: {
            if (other || ds->has_type)
                error_tok(t, "two or more data types in declaration specifiers");
            if (kw == KW_STRUCT || kw == KW_UNION)
                other = parse_record_spec(ds, ctx);
            else if (kw == KW_ENUM)
                other = parse_enum_spec(ds, ctx);
            else if (kw == KW_TYPEOF)
                other = parse_typeof();
            else {
                next_tok();
                other = va_list_type();
            }
            ds->has_type = 1;
            continue;
        }
        case KW_NONE:
            if (!ds->has_type && !other && is_typedef_name(t, kw)) {
                next_tok();
                Obj *td = lookup_ident(t->text);
                other = td->type;
                ds->has_type = 1;
                continue;
            }
            goto done;
        default:
            goto done;
        }
        /* A basic type specifier. */
        if (other)
            error_tok(t, "two or more data types in declaration specifiers");
        ds->has_type = 1;
    }
done:
    if (!any)
        return 0;
    Type *base = other ? other : spec_type(&c, c.first ? c.first : ds->tok);
    if (!base) {
        /* Implicit int: an error since C99 (CONTRACT 2.5). */
        Token *at = peek(0);
        if (ps.c99 && !ps.opt->permissive)
            error_soft_tok(at, "type specifier missing, defaults to 'int'");
        else
            warning_tok(at, "type specifier missing, defaults to 'int'");
        base = ty_int;
    }
    ds->type = qualify(base, ds->quals, ds->tok);
    return 1;
}

/* ---- struct and union (C11 6.7.2.1) ---- */

static void check_member_names(Record *r, Map *seen)
{
    for (Member *m = r->members; m; m = m->next) {
        if (m->name) {
            if (map_get(seen, m->name, strlen(m->name)))
                error_tok(m->tok, "duplicate member '%s'", m->name);
            map_put(seen, m->name, strlen(m->name), m);
        } else if (!m->is_bitfield && type_is_record(m->type)) {
            check_member_names(m->type->rec, seen);
        }
    }
}

static int has_named_member(Record *r)
{
    for (Member *m = r->members; m; m = m->next) {
        if (m->name)
            return 1;
        if (!m->is_bitfield && type_is_record(m->type) && has_named_member(m->type->rec))
            return 1;
    }
    return 0;
}

static Member *parse_member_declarator(DeclSpec *ds, Record *r)
{
    Member *m = arena_alloc(&tu_arena, sizeof *m);
    Declarator d = {0};
    d.tok = peek(0);
    Type *t = ds->type;
    if (!at_punct(P_COLON)) {
        parse_declarator(&d, DECL_NAMED);
        check_array_quals(&d, 0);
        t = build_type(ds->type, &d);
        m->name = d.name;
    }
    m->tok = d.tok;
    const char *what = m->name ? m->name : "<anonymous>";
    if (accept_punct(P_COLON)) {
        Token *wt = peek(0);
        int64_t width = parse_int_const("bit-field width");
        if (!type_is_integer(t))
            error_tok(m->tok, "bit-field '%s' has invalid type", what);
        if (width < 0)
            error_tok(wt, "negative width in bit-field '%s'", what);
        int64_t max = t->kind == TY_BOOL ? 1 : type_size(t) * 8;
        if (width > max)
            error_tok(wt, "width of '%s' exceeds its type", what);
        if (width == 0 && m->name)
            error_tok(wt, "zero width for bit-field '%s'", what);
        if (ds->align)
            error_tok(ds->align_tok, "'_Alignas' specified for bit-field '%s'", what);
        m->is_bitfield = 1;
        m->bit_width = (int)width;
    }
    parse_declarator_suffix(&d);
    if (d.asm_name)
        error_tok(m->tok, "asm label on structure member '%s'", what);
    if (t->kind == TY_FUNC)
        error_tok(m->tok, "field '%s' declared as a function", what);
    if (type_is_vm(t))
        error_tok(m->tok, "member '%s' has a variably modified type", what);
    if (!type_is_complete(t) && !(t->kind == TY_ARRAY && t->len < 0))
        error_tok(m->tok, "field '%s' has incomplete type", what);
    if (t->kind == TY_STRUCT && t->rec->has_flex && r->kind == TY_STRUCT)
        error_tok(m->tok, "invalid use of structure with flexible array member");
    m->type = t;
    int explicit_align = ds->align;
    int aa = attr_alignment(ds->attrs);
    if (attr_alignment(d.attrs) > aa)
        aa = attr_alignment(d.attrs);
    if (aa > explicit_align)
        explicit_align = aa;
    if (ds->align && ds->align < type_align(t))
        error_tok(ds->align_tok, "'_Alignas' would reduce the alignment of '%s'", what);
    m->explicit_align = explicit_align;
    m->packed = find_attr(ds->attrs, "packed") || find_attr(d.attrs, "packed");
    return m;
}

static void parse_members(Type *ty, Token *open)
{
    Record *r = ty->rec;
    r->being_defined = 1;
    Member head = {0};
    Member *tail = &head;
    if (at_punct(P_RBRACE))
        error_tok(open, "empty %s is invalid in C", r->kind == TY_STRUCT ? "struct" : "union");
    while (!accept_punct(P_RBRACE)) {
        if (peek(0)->kind == TK_EOF)
            error_tok(open, "expected '}' at end of input");
        if (at_punct(P_SEMI))
            error_tok(peek(0), "extra semicolon in struct or union specified");
        if (peek_kw(0) == KW_STATIC_ASSERT) {
            parse_static_assert();
            continue;
        }
        DeclSpec ds;
        Token *start = peek(0);
        if (!parse_declspec(&ds, CTX_MEMBER))
            error_expected("specifier-qualifier-list");
        if (accept_punct(P_SEMI)) {
            /* No declarator: only an anonymous struct or union (6.7.2.1p2). */
            if (!ds.anon_record || ds.type->unqual != ds.anon_record->unqual)
                error_tok(start, "declaration does not declare anything");
            Member *m = arena_alloc(&tu_arena, sizeof *m);
            m->tok = start;
            m->type = ds.type;
            m->explicit_align = ds.align;
            tail = tail->next = m;
            continue;
        }
        for (;;) {
            tail = tail->next = parse_member_declarator(&ds, r);
            if (accept_punct(P_COMMA))
                continue;
            if (!at_punct(P_SEMI))
                error_expected("';' at end of member declaration");
            next_tok();
            break;
        }
    }
    r->members = head.next;
    for (Member *m = r->members; m; m = m->next) {
        Type *t = m->type;
        if (t->kind != TY_ARRAY || t->len >= 0 || t->is_vla)
            continue;
        if (m->next)
            error_tok(m->tok, "flexible array member not at end of struct");
        if (r->kind == TY_UNION)
            error_tok(m->tok, "flexible array member in union");
        r->has_flex = 1;
    }
    if (!has_named_member(r))
        error_tok(open, "%s has no named members", r->kind == TY_STRUCT ? "struct" : "union");
    if (r->has_flex) {
        int named = 0;
        for (Member *m = r->members; m && m->next; m = m->next)
            if (m->name || (!m->is_bitfield && type_is_record(m->type)))
                named = 1;
        if (!named)
            error_tok(open, "flexible array member in a struct with no named members");
    }
    Map seen = {0};
    check_member_names(r, &seen);
    map_free(&seen);
    r->being_defined = 0;
}

static Type *parse_record_spec(DeclSpec *ds, SpecContext ctx)
{
    TypeKind kind = peek_kw(0) == KW_STRUCT ? TY_STRUCT : TY_UNION;
    Token *kwt = next_tok();
    const char *kname = kind == TY_STRUCT ? "struct" : "union";
    Attr *attrs = NULL;
    parse_attributes(&attrs);
    const char *tag = NULL;
    Token *tag_tok = kwt;
    if (peek(0)->kind == TK_IDENT && peek_kw(0) == KW_NONE) {
        tag_tok = next_tok();
        tag = tag_tok->text;
        parse_attributes(&attrs);
    }
    if (!tag && !at_punct(P_LBRACE))
        error_expected("identifier or '{'");

    if (!at_punct(P_LBRACE)) {
        Type *t;
        if (ctx == CTX_DECL && at_punct(P_SEMI)) {
            /* `struct s;` declares a new incomplete type in this scope (6.7.2.3p7). */
            t = lookup_tag(tag, 1);
            if (t && t->kind != kind)
                error_tok(tag_tok, "'%s' defined as wrong kind of tag", tag);
            if (!t) {
                t = record_type(kind, tag, tag_tok);
                declare_tag(tag, t);
            }
            ds->declares_tag = 1;
            return t;
        }
        t = lookup_tag(tag, 0);
        if (t && t->kind != kind)
            error_tok(tag_tok, "'%s' defined as wrong kind of tag", tag);
        if (!t) {
            t = record_type(kind, tag, tag_tok);
            declare_tag(tag, t);
        }
        return t;
    }

    Token *open = next_tok();
    Type *t = NULL;
    if (tag) {
        t = lookup_tag(tag, 1);
        if (t && t->kind != kind)
            error_tok(tag_tok, "'%s' defined as wrong kind of tag", tag);
        if (t && t->rec->being_defined)
            error_tok(tag_tok, "nested redefinition of '%s %s'", kname, tag);
        if (t && t->rec->complete)
            error_tok(tag_tok, "redefinition of '%s %s'", kname, tag);
        if (!t) {
            t = record_type(kind, tag, tag_tok);
            declare_tag(tag, t);
        }
        t->rec->tok = tag_tok;
    } else {
        t = record_type(kind, NULL, kwt);
        ds->anon_record = t;
    }
    parse_members(t, open);
    parse_attributes(&attrs);
    Record *r = t->rec;
    r->attrs = attrs;
    r->packed = find_attr(attrs, "packed") != NULL;
    r->attr_align = attr_alignment(attrs);
    record_layout(r);
    ds->declares_tag = 1;
    return t;
}

/* ---- enumerations (C11 6.7.2.2) ---- */

static Type *parse_enum_spec(DeclSpec *ds, SpecContext ctx)
{
    Token *kwt = next_tok();
    Attr *attrs = NULL;
    parse_attributes(&attrs);
    const char *tag = NULL;
    Token *tag_tok = kwt;
    if (peek(0)->kind == TK_IDENT && peek_kw(0) == KW_NONE) {
        tag_tok = next_tok();
        tag = tag_tok->text;
        parse_attributes(&attrs);
    }
    if (!tag && !at_punct(P_LBRACE))
        error_expected("identifier or '{'");
    if (!at_punct(P_LBRACE)) {
        Type *t = lookup_tag(tag, 0);
        if (t && t->kind != TY_ENUM)
            error_tok(tag_tok, "'%s' defined as wrong kind of tag", tag);
        /* `enum e` needs the complete type first (6.7.2.3p3). */
        if (!t)
            error_tok(tag_tok, "use of undeclared enumeration 'enum %s'", tag);
        if (ctx == CTX_DECL && at_punct(P_SEMI))
            ds->declares_tag = 1;
        return t;
    }
    Token *open = next_tok();
    Type *t;
    if (tag) {
        t = lookup_tag(tag, 1);
        if (t && t->kind != TY_ENUM)
            error_tok(tag_tok, "'%s' defined as wrong kind of tag", tag);
        if (t)
            error_tok(tag_tok, "redefinition of 'enum %s'", tag);
        t = record_type(TY_ENUM, tag, tag_tok);
        declare_tag(tag, t);
    } else {
        t = record_type(TY_ENUM, NULL, kwt);
    }
    if (at_punct(P_RBRACE))
        error_tok(open, "empty enum is invalid");
    int64_t value = 0, min = 0, max = 0;
    int first = 1;
    while (!accept_punct(P_RBRACE)) {
        Token *nt = peek(0);
        if (nt->kind != TK_IDENT || peek_kw(0) != KW_NONE)
            error_expected("identifier");
        next_tok();
        int sys = (nt->flags & TF_SYSTEM) != 0;
        Attr *ea = NULL;
        parse_attributes(&ea);
        if (accept_punct(P_ASSIGN)) {
            value = parse_int_const("enumerator value");
        } else if (!first) {
            if (value == (sys ? (int64_t)UINT32_MAX : INT32_MAX))
                error_tok(nt, "overflow in enumeration values");
            value++;
        }
        /* 6.7.2.2p2 is a constraint, but the glibc's <sys/epoll.h> has
         * EPOLLET = 1u << 31: in a system header, as gcc does, a value
         * that only fits unsigned int is accepted and has that type. */
        if (value < INT32_MIN || value > (sys ? (int64_t)UINT32_MAX : INT32_MAX))
            error_tok(nt, "enumerator value for '%s' is not representable as 'int'", nt->text);
        Obj *here = lookup_ident_here(nt->text);
        if (here)
            error_tok(nt, "redeclaration of '%s'", nt->text);
        Obj *c = new_obj(OBJ_ENUM_CONST, nt->text, nt, value > INT32_MAX ? ty_uint : ty_int);
        c->enum_value = value;
        declare_ident(nt->text, c);
        if (first || value < min)
            min = value;
        if (first || value > max)
            max = value;
        first = 0;
        if (accept_punct(P_COMMA))
            continue;
        if (!at_punct(P_RBRACE))
            error_expected("',' or '}'");
    }
    parse_attributes(&attrs);
    Record *r = t->rec;
    r->attrs = attrs;
    /* Like gcc: unsigned int when no value is negative, else int; packed
     * picks the smallest type that holds every value. */
    Type *base;
    if (find_attr(attrs, "packed")) {
        if (min >= 0)
            base = max <= 0xFF ? ty_uchar : max <= 0xFFFF ? ty_ushort : ty_uint;
        else
            base = min >= -128 && max <= 127 ? ty_schar
                 : min >= -32768 && max <= 32767 ? ty_short : ty_int;
    } else {
        base = min < 0 ? ty_int : ty_uint;
    }
    r->enum_base = base;
    r->size = type_size(base);
    r->align = type_align(base);
    if (attr_alignment(attrs) > r->align)
        r->align = attr_alignment(attrs);
    r->complete = 1;
    ds->declares_tag = 1;
    return t;
}

/* ---- declarators (C11 6.7.6) ---- */

static void parse_params(DeclOp *op)
{
    push_scope(SCOPE_PROTO);
    Vec(Type *) types = {0};
    Vec(Obj *) objs = {0};
    op->has_proto = 1;
    if (accept_punct(P_RPAREN)) {
        op->has_proto = 0;
    } else if (peek(0)->kind == TK_IDENT && peek_kw(0) == KW_NONE &&
               !is_typedef_name(peek(0), KW_NONE)) {
        /* An identifier list (K&R). */
        op->has_proto = 0;
        op->kr = 1;
        for (;;) {
            Token *t = peek(0);
            if (t->kind != TK_IDENT || peek_kw(0) != KW_NONE)
                error_expected("identifier");
            if (is_typedef_name(t, KW_NONE))
                error_tok(t, "unexpected type name '%s' in identifier list", t->text);
            next_tok();
            if (lookup_ident_here(t->text))
                error_tok(t, "redefinition of parameter '%s'", t->text);
            Obj *p = new_obj(OBJ_VAR, t->text, t, NULL);
            p->is_param = 1;
            p->is_local = 1;
            declare_ident(t->text, p);
            vec_push(&objs, p);
            vec_push(&types, (Type *)NULL);
            if (accept_punct(P_COMMA))
                continue;
            expect_punct(P_RPAREN);
            break;
        }
    } else {
        for (;;) {
            Token *t = peek(0);
            if (accept_punct(P_ELLIPSIS)) {
                if (types.len == 0)
                    error_tok(t, "ISO C requires a named argument before '...'");
                op->variadic = 1;
                expect_punct(P_RPAREN);
                break;
            }
            DeclSpec ds;
            if (!parse_declspec(&ds, CTX_PARAM))
                error_expected("declaration specifiers or '...'");
            Declarator d = {0};
            parse_declarator(&d, DECL_EITHER);
            parse_declarator_suffix(&d);
            if (d.asm_name)
                error_tok(d.tok, "asm label on parameter");
            Type *ty = build_type(ds.type, &d);
            if (ty->kind == TY_VOID) {
                /* `(void)`, possibly through a typedef (6.7.6.3p10). */
                if (d.name || types.len || ty->quals || ds.storage || !at_punct(P_RPAREN))
                    error_tok(d.tok, "'void' must be the only parameter");
                next_tok();
                break;
            }
            check_array_quals(&d, 1);
            if (ty->kind == TY_ARRAY) {
                unsigned q = d.ops.len && vec_last(&d.ops).kind == TY_ARRAY
                                 ? vec_last(&d.ops).quals : 0;
                ty = type_with_quals(pointer_to(ty->base), q);
            } else if (ty->kind == TY_FUNC) {
                ty = pointer_to(ty);
            }
            Obj *p = new_obj(OBJ_VAR, d.name, d.tok, ty);
            p->is_param = 1;
            p->is_local = 1;
            p->storage = ds.storage;
            for (size_t i = 0; i < d.ops.len; i++)
                if (d.ops.data[i].vla_star)
                    p->param_vla_star = 1;
            p->attrs = d.attrs;
            if (d.name) {
                if (lookup_ident_here(d.name))
                    error_tok(d.tok, "redefinition of parameter '%s'", d.name);
                declare_ident(d.name, p);
            }
            vec_push(&types, ty);
            vec_push(&objs, p);
            if (accept_punct(P_COMMA))
                continue;
            if (!at_punct(P_RPAREN))
                error_expected("',' or ')'");
            next_tok();
            break;
        }
    }
    pop_scope();
    op->nparams = (int)types.len;
    op->params = arena_alloc(&tu_arena, sizeof(Type *) * (types.len + 1));
    op->param_objs = arena_alloc(&tu_arena, sizeof(Obj *) * (objs.len + 1));
    if (types.len)
        memcpy(op->params, types.data, sizeof(Type *) * types.len);
    if (objs.len)
        memcpy(op->param_objs, objs.data, sizeof(Obj *) * objs.len);
    vec_free(&types);
    vec_free(&objs);
}

static void parse_array_suffix(DeclOp *op)
{
    op->len = -1;
    for (;;) {
        Keyword kw = peek_kw(0);
        if (kw == KW_STATIC) {
            if (op->array_static)
                error_tok(peek(0), "duplicate 'static'");
            op->array_static = 1;
        } else if (kw == KW_CONST) {
            op->quals |= Q_CONST;
        } else if (kw == KW_VOLATILE) {
            op->quals |= Q_VOLATILE;
        } else if (kw == KW_RESTRICT) {
            op->quals |= Q_RESTRICT;
        } else if (kw == KW_ATOMIC) {
            error_tok(peek(0), "'_Atomic' is not supported (__STDC_NO_ATOMICS__ is defined)");
        } else {
            break;
        }
        next_tok();
    }
    if (at_punct(P_STAR) && at_punct_k(1, P_RBRACKET)) {
        Token *t = next_tok();
        next_tok();
        if (ps.scope->kind != SCOPE_PROTO)
            error_tok(t, "'[*]' not allowed in other than function prototype scope");
        if (op->array_static)
            error_tok(t, "'static' may not be used with an unspecified variable length array");
        op->vla_star = 1;
        return;
    }
    if (accept_punct(P_RBRACKET)) {
        if (op->array_static)
            error_tok(op->tok, "'static' may not be used without an array size");
        return;
    }
    Node *e = parse_assign();
    expect_punct(P_RBRACKET);
    if (!type_is_integer(e->type))
        error_tok(e->tok, "size of array has non-integer type");
    int64_t v;
    /* A size such as 1/0 is not a constant expression (6.6p4): the array
     * is a VLA, as in gcc, and an error only where a VLA is one. */
    if (eval_int_const_soft(e, &v)) {
        if (type_is_signed(e->type) ? v < 0 : (uint64_t)v > INT64_MAX / 2)
            error_tok(e->tok, "size of array is negative or too large");
        /* A constraint (6.7.6.2p1), but the glibc's struct file_handle
         * ends in f_handle[0]: accepted in a system header, as by gcc. */
        if (v == 0 && !(e->tok->flags & TF_SYSTEM))
            error_tok(e->tok, "zero-size array");
        op->len = v;
        return;
    }
    op->vla_len = e;
}

static int at_nested_declarator(DeclMode mode)
{
    if (mode == DECL_NAMED)
        return 1;
    if (at_punct_k(1, P_RPAREN))
        return 0; /* `()`: an empty parameter list */
    if (is_type_start(1))
        return 0; /* a parameter list */
    Keyword kw = peek_kw(1);
    switch (kw) {
    case KW_TYPEDEF: case KW_EXTERN: case KW_STATIC: case KW_AUTO: case KW_REGISTER:
    case KW_INLINE: case KW_NORETURN: case KW_THREAD_LOCAL:
        return 0;
    default:
        break;
    }
    if (mode == DECL_ABSTRACT && peek(1)->kind == TK_IDENT && kw == KW_NONE)
        return 0; /* identifier list; rejected later */
    return 1;
}

static void parse_declarator_ops(Declarator *d, DeclOpVec *out, DeclMode mode)
{
    enter_depth();
    DeclOpVec ptrs = {0}, sfx = {0}, inner = {0};
    while (at_punct(P_STAR)) {
        DeclOp op = {0};
        op.kind = TY_PTR;
        op.tok = next_tok();
        for (;;) {
            Keyword kw = peek_kw(0);
            if (kw == KW_CONST)
                op.quals |= Q_CONST;
            else if (kw == KW_VOLATILE)
                op.quals |= Q_VOLATILE;
            else if (kw == KW_RESTRICT)
                op.quals |= Q_RESTRICT;
            else if (kw == KW_ATOMIC)
                error_tok(peek(0), "'_Atomic' is not supported (__STDC_NO_ATOMICS__ is defined)");
            else if (kw == KW_ATTRIBUTE) {
                parse_attributes(&d->attrs);
                continue;
            } else
                break;
            next_tok();
        }
        vec_push(&ptrs, op);
    }
    parse_attributes(&d->attrs);
    Token *t = peek(0);
    if (at_punct(P_LPAREN) && at_nested_declarator(mode)) {
        next_tok();
        parse_attributes(&d->attrs);
        parse_declarator_ops(d, &inner, mode);
        expect_punct(P_RPAREN);
    } else if (t->kind == TK_IDENT && peek_kw(0) == KW_NONE && mode != DECL_ABSTRACT) {
        next_tok();
        d->name = t->text;
        d->tok = t;
    } else if (mode == DECL_NAMED) {
        if (t->kind == TK_IDENT && peek_kw(0) != KW_NONE)
            error_tok(t, "expected identifier before '%s'", t->text);
        error_expected("identifier or '('");
    } else if (!d->tok) {
        d->tok = t;
    }
    for (;;) {
        if (at_punct(P_LBRACKET)) {
            DeclOp op = {0};
            op.kind = TY_ARRAY;
            op.tok = next_tok();
            parse_array_suffix(&op);
            vec_push(&sfx, op);
        } else if (at_punct(P_LPAREN)) {
            DeclOp op = {0};
            op.kind = TY_FUNC;
            op.tok = next_tok();
            parse_params(&op);
            vec_push(&sfx, op);
        } else {
            break;
        }
    }
    for (size_t i = 0; i < ptrs.len; i++)
        vec_push(out, ptrs.data[i]);
    for (size_t i = sfx.len; i-- > 0;)
        vec_push(out, sfx.data[i]);
    for (size_t i = 0; i < inner.len; i++)
        vec_push(out, inner.data[i]);
    vec_free(&ptrs);
    vec_free(&sfx);
    vec_free(&inner);
    leave_depth();
}

/* The operations end up in the unit arena, like the rest of the AST, so a
 * Declarator never owns heap memory (nothing appends to d->ops later). */
static void parse_declarator(Declarator *d, DeclMode mode)
{
    DeclOpVec ops = {0};
    for (size_t i = 0; i < d->ops.len; i++)
        vec_push(&ops, d->ops.data[i]);
    parse_declarator_ops(d, &ops, mode);
    d->ops.data = arena_alloc(&tu_arena, sizeof(DeclOp) * (ops.len + 1));
    if (ops.len)
        memcpy(d->ops.data, ops.data, sizeof(DeclOp) * ops.len);
    d->ops.len = d->ops.cap = ops.len;
    vec_free(&ops);
}

/* Qualifiers and static in [] belong only to the outermost array
 * derivation of a parameter (6.7.6.2p1). */
static void check_array_quals(Declarator *d, int allow_outermost)
{
    size_t n = d->ops.len;
    for (size_t i = 0; i < n; i++) {
        DeclOp *op = &d->ops.data[i];
        if (allow_outermost && i + 1 == n)
            continue;
        if (op->kind == TY_ARRAY && (op->quals || op->array_static))
            error_tok(op->tok, "static or type qualifiers in non-parameter array declarator");
    }
}

static const char *decl_name(Declarator *d)
{
    return d->name ? d->name : "type name";
}

static Type *build_type(Type *t, Declarator *d)
{
    for (size_t i = 0; i < d->ops.len; i++) {
        DeclOp *op = &d->ops.data[i];
        switch (op->kind) {
        case TY_PTR:
            t = qualify(pointer_to(t), op->quals, op->tok);
            break;
        case TY_ARRAY:
            if (t->kind == TY_FUNC)
                error_tok(op->tok, "declaration of '%s' as array of functions", decl_name(d));
            if (!type_is_complete(t))
                error_tok(op->tok, "array type has incomplete element type '%s'", type_str(t));
            if (t->kind == TY_STRUCT && t->rec->has_flex)
                error_tok(op->tok, "array of structure with flexible array member");
            if (op->vla_star) {
                t = vla_of(t, NULL);
                t->vla_star = 1;
            } else if (op->vla_len) {
                t = vla_of(t, op->vla_len);
            } else {
                int64_t esize = type_size(t);
                if (op->len >= 0 && esize > 0 && op->len > INT64_MAX / 2 / esize)
                    error_tok(op->tok, "size of array '%s' is too large", decl_name(d));
                t = array_of(t, op->len);
            }
            break;
        case TY_FUNC:
            if (t->kind == TY_FUNC)
                error_tok(op->tok, "'%s' declared as function returning a function",
                          decl_name(d));
            if (t->kind == TY_ARRAY)
                error_tok(op->tok, "'%s' declared as function returning an array",
                          decl_name(d));
            t = func_type(t, op->params, op->nparams, op->variadic, op->has_proto);
            break;
        default:
            UNREACHABLE();
        }
    }
    return t;
}

Type *parse_type_name(void)
{
    DeclSpec ds;
    if (!parse_declspec(&ds, CTX_TYPENAME))
        error_expected("type name");
    Declarator d = {0};
    parse_declarator(&d, DECL_ABSTRACT);
    parse_attributes(&d.attrs);
    check_array_quals(&d, 0);
    for (size_t i = 0; i < d.ops.len; i++)
        if (d.ops.data[i].kind == TY_FUNC && d.ops.data[i].kr && d.ops.data[i].nparams)
            error_tok(d.ops.data[i].tok, "parameter names (without types) in a type name");
    return build_type(ds.type, &d);
}

/* ---- linkage and redeclaration (C11 6.2.2, 6.7p3-4) ---- */

static Linkage linkage_of_extern(const char *name)
{
    Obj *prior = lookup_ident(name);
    if (prior && (prior->kind == OBJ_VAR || prior->kind == OBJ_FUNC) &&
        prior->linkage != LINK_NONE)
        return prior->linkage;
    return LINK_EXTERNAL;
}

/* The entity with linkage `link` named by `d`; checks it against earlier
 * declarations and merges the types. */
static Obj *link_entity(ObjKind kind, Declarator *d, Type *t, Linkage link)
{
    Obj *here = lookup_ident_here(d->name);
    if (here && (here->kind != kind || here->linkage == LINK_NONE)) {
        if (here->kind != kind && (here->kind == OBJ_VAR || here->kind == OBJ_FUNC))
            error_tok(d->tok, "'%s' redeclared as different kind of symbol", d->name);
        if (here->kind == OBJ_VAR || here->kind == OBJ_FUNC)
            error_tok(d->tok, "redeclaration of '%s' with no linkage", d->name);
        error_tok(d->tok, "'%s' redeclared as different kind of symbol", d->name);
    }
    Obj *e = map_get(&ps.linked, d->name, strlen(d->name));
    if (!e) {
        e = new_obj(kind, d->name, d->tok, t);
        e->linkage = link;
        map_put(&ps.linked, d->name, strlen(d->name), e);
        vec_push(&ps.prog->objs, e);
        return e;
    }
    if (e->kind != kind)
        error_tok(d->tok, "'%s' redeclared as different kind of symbol", d->name);
    if (e->linkage != link) {
        if (link == LINK_INTERNAL)
            error_tok(d->tok, "static declaration of '%s' follows non-static declaration",
                      d->name);
        error_tok(d->tok, "non-static declaration of '%s' follows static declaration", d->name);
    }
    if (!type_compatible(e->type, t))
        error_tok(d->tok, "conflicting types for '%s' (was '%s', now '%s')", d->name,
                  type_str(e->type), type_str(t));
    e->type = type_composite(e->type, t);
    return e;
}

static void merge_asm_name(Obj *e, Declarator *d)
{
    if (!d->asm_name)
        return;
    if (e->asm_name && strcmp(e->asm_name, d->asm_name))
        error_tok(d->tok, "conflicting asm labels for '%s'", d->name);
    e->asm_name = d->asm_name;
}

static void merge_attrs(Obj *e, Attr *list)
{
    Attr **p = &e->attrs;
    while (*p)
        p = &(*p)->next;
    for (Attr *a = list; a; a = a->next) {
        Attr *c = arena_alloc(&tu_arena, sizeof *c);
        *c = *a;
        c->next = NULL;
        *p = c;
        p = &c->next;
    }
}

static Obj *declare_typedef(DeclSpec *ds, Declarator *d, Type *t)
{
    if (ds->is_inline || ds->is_noreturn)
        error_tok(ds->funcspec_tok, "typedef '%s' declared '%s'", d->name,
                  ds->funcspec_tok->text);
    if (ds->align)
        error_tok(ds->align_tok, "alignment specified for typedef '%s'", d->name);
    if (d->asm_name)
        error_tok(d->tok, "asm label on typedef '%s'", d->name);
    if (at_file_scope() && type_is_vm(t))
        error_tok(d->tok, "variably modified typedef '%s' at file scope", d->name);
    int align = attr_alignment(ds->attrs);
    if (attr_alignment(d->attrs) > align)
        align = attr_alignment(d->attrs);
    if (align && t->kind != TY_FUNC) {
        Type *c = arena_alloc(&tu_arena, sizeof *c);
        *c = *t;
        c->attr_align = align;
        if (c->unqual == t)
            c->unqual = c;
        t = c;
    }
    Obj *here = lookup_ident_here(d->name);
    if (here) {
        if (here->kind != OBJ_TYPEDEF)
            error_tok(d->tok, "'%s' redeclared as different kind of symbol", d->name);
        if (!type_same(here->type, t) || type_is_vm(t))
            error_tok(d->tok, "conflicting types for typedef '%s' (was '%s', now '%s')",
                      d->name, type_str(here->type), type_str(t));
        return here;
    }
    Obj *o = new_obj(OBJ_TYPEDEF, d->name, d->tok, t);
    o->storage = SC_TYPEDEF;
    o->attrs = d->attrs;
    declare_ident(d->name, o);
    if (type_is_vm(t))
        note_vm_ident(o);
    return o;
}

static Obj *declare_function(DeclSpec *ds, Declarator *d, Type *t, int is_def)
{
    int file = at_file_scope();
    if (ds->storage == SC_AUTO || ds->storage == SC_REGISTER ||
        (!file && ds->storage == SC_STATIC))
        error_tok(ds->storage_tok, "invalid storage class for function '%s'", d->name);
    if (ds->is_thread_local)
        error_tok(ds->thread_tok, "function '%s' declared '_Thread_local'", d->name);
    if (ds->align)
        error_tok(ds->align_tok, "alignment specified for function '%s'", d->name);
    if (!strcmp(d->name, "main") && (ds->is_inline || ds->is_noreturn))
        error_tok(ds->funcspec_tok, "cannot declare 'main' '%s'", ds->funcspec_tok->text);
    Linkage link = ds->storage == SC_STATIC ? LINK_INTERNAL : linkage_of_extern(d->name);
    Obj *e = link_entity(OBJ_FUNC, d, t, link);
    if (e->tok == d->tok) {
        e->storage = ds->storage;
        e->all_inline = 1;
    }
    if (file) {
        if (ds->is_inline)
            e->is_inline = 1;
        if (!ds->is_inline || ds->storage == SC_EXTERN)
            e->all_inline = 0;
    }
    if (ds->is_noreturn || find_attr(ds->attrs, "noreturn") || find_attr(d->attrs, "noreturn"))
        e->is_noreturn = 1;
    merge_asm_name(e, d);
    merge_attrs(e, ds->attrs);
    merge_attrs(e, d->attrs);
    if (is_def) {
        if (e->is_defined)
            error_tok(d->tok, "redefinition of '%s'", d->name);
        e->is_defined = 1;
        e->tok = d->tok;
    }
    declare_ident(d->name, e);
    return e;
}

static int object_alignment(DeclSpec *ds, Declarator *d, Type *t)
{
    int align = ds->align;
    if (ds->align && type_is_complete(t) && ds->align < type_align(t))
        error_tok(ds->align_tok, "'_Alignas' would reduce the alignment of '%s'", d->name);
    int aa = attr_alignment(ds->attrs);
    if (attr_alignment(d->attrs) > aa)
        aa = attr_alignment(d->attrs);
    return aa > align ? aa : align;
}

static void check_initializable(Declarator *d, Type *t, Token *eq)
{
    if (t->kind == TY_VOID)
        error_tok(d->tok, "variable '%s' has initializer but incomplete type", d->name);
    if (t->kind == TY_ARRAY && t->is_vla)
        error_tok(eq, "variable-sized object '%s' may not be initialized", d->name);
    if (!type_is_complete(t) && !(t->kind == TY_ARRAY && t->len < 0))
        error_tok(d->tok, "variable '%s' has initializer but incomplete type", d->name);
}

static void declare_variable(DeclSpec *ds, Declarator *d, Type *t, Node ***tail)
{
    int file = at_file_scope();
    StorageClass sc = ds->storage;
    if (file && (sc == SC_AUTO || sc == SC_REGISTER))
        error_tok(ds->storage_tok, "file-scope declaration of '%s' specifies '%s'", d->name,
                  ds->storage_tok->text);
    if (!file && ds->is_thread_local && sc != SC_STATIC && sc != SC_EXTERN)
        error_tok(ds->thread_tok, "'_Thread_local' in block-scope declaration of '%s' "
                                  "requires 'static' or 'extern'", d->name);
    if (ds->is_inline || ds->is_noreturn)
        error_tok(ds->funcspec_tok, "'%s' specified for variable '%s'", ds->funcspec_tok->text,
                  d->name);
    if (ds->align && sc == SC_REGISTER)
        error_tok(ds->align_tok, "alignment specified for register object '%s'", d->name);
    if (t->kind == TY_VOID && !(sc == SC_EXTERN && !at_punct(P_ASSIGN)))
        error_tok(d->tok, "variable '%s' declared void", d->name);
    int vm = type_is_vm(t);
    int has_linkage = file || sc == SC_EXTERN;
    if (vm && file)
        error_tok(d->tok, "variably modified '%s' at file scope", d->name);
    if (vm && has_linkage)
        error_tok(d->tok, "object '%s' with variably modified type must not have linkage",
                  d->name);
    if (vm && sc == SC_STATIC && t->kind == TY_ARRAY && t->is_vla)
        error_tok(d->tok, "storage size of '%s' isn't constant", d->name);
    if (ds->is_thread_local && t->kind == TY_ARRAY && t->is_vla)
        error_tok(d->tok, "storage size of '%s' isn't constant", d->name);
    int align = object_alignment(ds, d, t);

    if (has_linkage) {
        Linkage link = file && sc == SC_STATIC ? LINK_INTERNAL
                     : sc == SC_EXTERN ? linkage_of_extern(d->name) : LINK_EXTERNAL;
        Obj *e = link_entity(OBJ_VAR, d, t, link);
        int first = e->tok == d->tok;
        if (first) {
            e->storage = sc;
            e->is_thread_local = ds->is_thread_local;
            e->is_static_storage = 1;
        } else if (e->is_thread_local != ds->is_thread_local) {
            error_tok(d->tok, ds->is_thread_local
                                  ? "thread-local declaration of '%s' follows non-thread-local "
                                    "declaration"
                                  : "non-thread-local declaration of '%s' follows thread-local "
                                    "declaration", d->name);
        }
        if (align > e->align)
            e->align = align;
        merge_asm_name(e, d);
        merge_attrs(e, ds->attrs);
        merge_attrs(e, d->attrs);
        declare_ident(d->name, e);
        if (at_punct(P_ASSIGN)) {
            Token *eq = next_tok();
            if (!file)
                error_tok(eq, "'%s' has both 'extern' and initializer", d->name);
            if (e->is_defined)
                error_tok(d->tok, "redefinition of '%s'", d->name);
            check_initializable(d, e->type, eq);
            e->init = parse_initializer();
            init_resolve(e);
            e->is_defined = 1;
            e->tok = d->tok;
        } else if (file && sc != SC_EXTERN) {
            /* A tentative definition (6.9.2p2). */
            if (link == LINK_INTERNAL && !type_is_complete(e->type))
                error_tok(d->tok, "tentative definition of '%s' with internal linkage has "
                                  "incomplete type '%s'", d->name, type_str(e->type));
            if (!e->is_tentative && !e->is_defined)
                e->tok = d->tok;
            e->is_tentative = 1;
        }
        return;
    }

    /* Block scope without linkage. */
    if (d->asm_name)
        error_tok(d->tok, "asm label on local variable '%s'", d->name);
    Obj *here = lookup_ident_here(d->name);
    if (here) {
        if (here->kind == OBJ_VAR && here->linkage != LINK_NONE)
            error_tok(d->tok, "declaration of '%s' with no linkage follows extern declaration",
                      d->name);
        if (here->kind == OBJ_VAR)
            error_tok(d->tok, "redeclaration of '%s' with no linkage", d->name);
        error_tok(d->tok, "'%s' redeclared as different kind of symbol", d->name);
    }
    Obj *v = new_obj(OBJ_VAR, d->name, d->tok, t);
    v->is_local = 1;
    v->storage = sc;
    v->align = align;
    v->attrs = d->attrs;
    merge_attrs(v, ds->attrs);
    if (sc == SC_STATIC) {
        v->is_static_storage = 1;
        v->is_thread_local = ds->is_thread_local;
        vec_push(&ps.prog->objs, v);
    } else {
        add_local(v);
    }
    declare_ident(d->name, v);
    if (vm)
        note_vm_ident(v);
    if (at_punct(P_ASSIGN)) {
        Token *eq = next_tok();
        check_initializable(d, t, eq);
        v->init = parse_initializer();
        init_resolve(v);
        v->is_defined = 1;
    }
    if (!type_is_complete(v->type)) {
        if (v->type->kind == TY_ARRAY)
            error_tok(d->tok, "array size missing in '%s'", d->name);
        error_tok(d->tok, "storage size of '%s' isn't known", d->name);
    }
    if (tail) {
        Node *n = new_node(ND_DECL, d->tok);
        n->var = v;
        n->initz = v->init;
        **tail = n;
        *tail = &n->next;
    }
}

/* ---- function definitions (C11 6.9.1) ---- */

static int has_vla_star(Type *t)
{
    for (; t && (t->kind == TY_PTR || t->kind == TY_ARRAY); t = t->base)
        if (t->kind == TY_ARRAY && t->vla_star)
            return 1;
    return 0;
}

/* The declaration list of a K&R definition, up to the `{`. Fills the
 * parameter types of `op`. */
static void parse_kr_declarations(DeclOp *op)
{
    /* The parameters are visible to sizes of later declarations. */
    push_scope(SCOPE_PROTO);
    for (int i = 0; i < op->nparams; i++)
        declare_ident(op->param_objs[i]->name, op->param_objs[i]);
    while (!at_punct(P_LBRACE)) {
        if (peek(0)->kind == TK_EOF)
            error_expected("'{'");
        Token *start = peek(0);
        DeclSpec ds;
        if (!parse_declspec(&ds, CTX_PARAM))
            error_expected("declaration specifiers");
        if (at_punct(P_SEMI))
            error_tok(start, "declaration does not declare a parameter");
        for (;;) {
            Declarator d = {0};
            parse_declarator(&d, DECL_NAMED);
            parse_declarator_suffix(&d);
            Obj *p = NULL;
            for (int i = 0; i < op->nparams; i++)
                if (op->param_objs[i]->name == d.name)
                    p = op->param_objs[i];
            if (!p)
                error_tok(d.tok, "declaration for parameter '%s' but no such parameter", d.name);
            if (p->type)
                error_tok(d.tok, "redefinition of parameter '%s'", d.name);
            if (at_punct(P_ASSIGN))
                error_tok(peek(0), "parameter '%s' is initialized", d.name);
            Type *ty = build_type(ds.type, &d);
            if (ty->kind == TY_VOID)
                error_tok(d.tok, "parameter '%s' declared void", d.name);
            if (ty->kind == TY_ARRAY)
                ty = type_with_quals(pointer_to(ty->base),
                                     d.ops.len ? vec_last(&d.ops).quals : 0);
            else if (ty->kind == TY_FUNC)
                ty = pointer_to(ty);
            p->type = ty;
            p->storage = ds.storage;
            p->tok = d.tok;
            if (accept_punct(P_COMMA))
                continue;
            expect_punct(P_SEMI);
            break;
        }
    }
    pop_scope();
    for (int i = 0; i < op->nparams; i++) {
        Obj *p = op->param_objs[i];
        if (!p->type) {
            if (ps.c99 && !ps.opt->permissive)
                error_soft_tok(p->tok, "type of '%s' is not declared", p->name);
            else
                warning_tok(p->tok, "type of '%s' defaults to 'int'", p->name);
            p->type = ty_int;
        }
        op->params[i] = p->type;
    }
}

static void parse_function_definition(DeclSpec *ds, Declarator *d)
{
    DeclOp *op = &vec_last(&d->ops);
    if (op->kr && op->nparams)
        parse_kr_declarations(op);
    Type *t = build_type(ds->type, d);
    if (!op->has_proto)
        t->kr_def = 1; /* an identifier list, possibly empty (6.7.6.3p15) */
    if (ds->storage == SC_TYPEDEF)
        error_tok(d->tok, "function definition declared 'typedef'");
    Type *ret = t->base;
    if (ret->kind != TY_VOID && !type_is_complete(ret))
        error_tok(d->tok, "return type of '%s' is an incomplete type", d->name);
    for (int i = 0; i < op->nparams; i++) {
        Obj *p = op->param_objs[i];
        if (!p->name)
            error_tok(p->tok, "parameter name omitted");
        if (!type_is_complete(p->type))
            error_tok(p->tok, "parameter %d ('%s') has incomplete type", i + 1, p->name);
        if (p->param_vla_star || has_vla_star(p->type))
            error_tok(p->tok, "'[*]' not allowed in a function definition");
    }
    Obj *fn = declare_function(ds, d, t, 1);
    fn->params = op->param_objs;
    fn->nparams = op->nparams;
    parse_function_body(fn, op->param_objs, op->nparams);
}

/* ---- declarations (C11 6.7) ---- */

static void parse_init_declarators(DeclSpec *ds, Node ***tail, int for_init)
{
    int first = 1;
    for (;; first = 0) {
        Declarator d = {0};
        parse_declarator(&d, DECL_NAMED);
        DeclOp *last = d.ops.len ? &vec_last(&d.ops) : NULL;
        for (size_t i = 0; i + 1 < d.ops.len; i++) {
            DeclOp *op = &d.ops.data[i];
            if (op->kind == TY_FUNC && op->kr && op->nparams)
                error_tok(op->tok, "parameter names (without types) in function declaration");
        }
        check_array_quals(&d, 0);
        int is_func = last && last->kind == TY_FUNC;
        int kr_def = is_func && last->kr && last->nparams;
        if (first && is_func && !for_init &&
            (at_punct(P_LBRACE) || (kr_def && !at_punct(P_SEMI) && !at_punct(P_COMMA) &&
                                    !at_punct(P_ASSIGN) && peek_kw(0) != KW_ASM &&
                                    peek_kw(0) != KW_ATTRIBUTE))) {
            if (!at_file_scope())
                error_tok(peek(0), "function definition is not allowed here");
            parse_function_definition(ds, &d);
            return;
        }
        if (kr_def)
            error_tok(last->tok, "parameter names (without types) in function declaration");
        parse_declarator_suffix(&d);
        Type *t = build_type(ds->type, &d);
        if (ds->storage == SC_TYPEDEF) {
            if (for_init)
                error_tok(d.tok, "declaration of non-variable '%s' in 'for' loop initial "
                                 "declaration", d.name);
            if (at_punct(P_ASSIGN))
                error_tok(peek(0), "typedef '%s' is initialized", d.name);
            Obj *td = declare_typedef(ds, &d, t);
            if (tail && type_is_vm(t)) {
                /* The array sizes of a variably modified typedef are
                 * evaluated where it appears (C11 6.7.8p3). */
                Node *n = new_node(ND_DECL, d.tok);
                n->var = td;
                **tail = n;
                *tail = &n->next;
            }
        } else if (t->kind == TY_FUNC) {
            if (for_init)
                error_tok(d.tok, "declaration of non-variable '%s' in 'for' loop initial "
                                 "declaration", d.name);
            if (at_punct(P_ASSIGN))
                error_tok(peek(0), "function '%s' is initialized like a variable", d.name);
            if (at_punct(P_LBRACE)) {
                if (!at_file_scope())
                    error_tok(peek(0), "function definition is not allowed here");
                error_tok(peek(0), "expected ',' or ';' before '{'");
            }
            declare_function(ds, &d, t, 0);
        } else {
            declare_variable(ds, &d, t, tail);
        }
        if (accept_punct(P_COMMA))
            continue;
        if (!at_punct(P_SEMI))
            error_expected("',' or ';'");
        next_tok();
        return;
    }
}

static void parse_decl(Node ***tail, int for_init)
{
    if (peek_kw(0) == KW_STATIC_ASSERT) {
        parse_static_assert();
        return;
    }
    Token *start = peek(0);
    DeclSpec ds;
    if (!parse_declspec(&ds, CTX_DECL)) {
        /* No specifiers at all: implicit int, an error since C99. */
        Token *t = peek(0);
        if (t->kind == TK_IDENT && peek_kw(0) == KW_NONE &&
            (peek(1)->kind == TK_IDENT || at_punct_k(1, P_STAR)))
            error_tok(t, "unknown type name '%s'", t->text);
        if (ps.c99 && !ps.opt->permissive)
            error_soft_tok(t, "expected declaration specifiers before '%s'", t->text);
        else
            warning_tok(t, "type specifier missing, defaults to 'int'");
        memset(&ds, 0, sizeof ds);
        ds.tok = t;
        ds.type = ty_int;
    }
    if (for_init && ds.storage != SC_NONE && ds.storage != SC_AUTO &&
        ds.storage != SC_REGISTER && ds.storage != SC_TYPEDEF)
        error_tok(ds.storage_tok, "declaration of '%s' variable in 'for' loop initial "
                                  "declaration", ds.storage_tok->text);
    if (for_init && ds.is_thread_local)
        error_tok(ds.thread_tok, "'_Thread_local' in 'for' loop initial declaration");
    if (accept_punct(P_SEMI)) {
        /* A declaration must declare a declarator, a tag or enum members (6.7p2). */
        if (!ds.declares_tag || (ds.anon_record && ds.type->unqual == ds.anon_record->unqual))
            error_tok(start, "declaration does not declare anything");
        if (for_init)
            error_tok(start, "'for' loop initial declaration declares no object");
        return;
    }
    parse_init_declarators(&ds, tail, for_init);
}

void parse_declaration(Node ***tail)
{
    enter_depth();
    parse_decl(tail, 0);
    leave_depth();
}

void parse_for_declaration(Node ***tail)
{
    enter_depth();
    parse_decl(tail, 1);
    leave_depth();
}

/* ---- end of the translation unit ---- */

void finish_tentatives(void)
{
    for (size_t i = 0; i < ps.prog->objs.len; i++) {
        Obj *o = ps.prog->objs.data[i];
        if (o->kind != OBJ_VAR || !o->is_tentative || o->is_defined)
            continue;
        if (o->type->kind == TY_ARRAY && o->type->len < 0 && !o->type->is_vla) {
            /* `int a[];` alone becomes `int a[1];` (6.9.2p5). */
            warning_tok(o->tok, "array '%s' assumed to have one element", o->name);
            o->type = array_of(o->type->base, 1);
        }
        if (!type_is_complete(o->type))
            error_tok(o->tok, "storage size of '%s' isn't known", o->name);
        o->is_defined = 1;
    }
}
