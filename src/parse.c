/* Parser core: the token stream with keywords, scopes and name spaces
 * (C11 6.2.1, 6.2.3), statements (C11 6.8) and the translation unit
 * (C11 6.9). Declarations are in parse_decl.c and expressions in
 * parse_expr.c. */
#include "parse.h"

#include <string.h>

ParseState ps;

/* ---- keywords ---- */

typedef struct KeywordName {
    const char *name;
    Keyword kw;
    int when; /* 0: always; 1: C99 or a gnu mode; 2: gnu modes only */
} KeywordName;

static const KeywordName keyword_names[] = {
    {"auto", KW_AUTO, 0}, {"break", KW_BREAK, 0}, {"case", KW_CASE, 0},
    {"char", KW_CHAR, 0}, {"const", KW_CONST, 0}, {"continue", KW_CONTINUE, 0},
    {"default", KW_DEFAULT, 0}, {"do", KW_DO, 0}, {"double", KW_DOUBLE, 0},
    {"else", KW_ELSE, 0}, {"enum", KW_ENUM, 0}, {"extern", KW_EXTERN, 0},
    {"float", KW_FLOAT, 0}, {"for", KW_FOR, 0}, {"goto", KW_GOTO, 0}, {"if", KW_IF, 0},
    {"inline", KW_INLINE, 1}, {"int", KW_INT, 0}, {"long", KW_LONG, 0},
    {"register", KW_REGISTER, 0}, {"restrict", KW_RESTRICT, 1}, {"return", KW_RETURN, 0},
    {"short", KW_SHORT, 0}, {"signed", KW_SIGNED, 0}, {"sizeof", KW_SIZEOF, 0},
    {"static", KW_STATIC, 0}, {"struct", KW_STRUCT, 0}, {"switch", KW_SWITCH, 0},
    {"typedef", KW_TYPEDEF, 0}, {"union", KW_UNION, 0}, {"unsigned", KW_UNSIGNED, 0},
    {"void", KW_VOID, 0}, {"volatile", KW_VOLATILE, 0}, {"while", KW_WHILE, 0},
    {"_Alignas", KW_ALIGNAS, 0}, {"_Alignof", KW_ALIGNOF, 0}, {"_Atomic", KW_ATOMIC, 0},
    {"_Bool", KW_BOOL, 0}, {"_Complex", KW_COMPLEX, 0}, {"_Generic", KW_GENERIC, 0},
    {"_Imaginary", KW_IMAGINARY, 0}, {"_Noreturn", KW_NORETURN, 0},
    {"_Static_assert", KW_STATIC_ASSERT, 0}, {"_Thread_local", KW_THREAD_LOCAL, 0},
    /* GNU alternative spellings (CONTRACT 2.1) */
    {"__inline", KW_INLINE, 0}, {"__inline__", KW_INLINE, 0},
    {"__restrict", KW_RESTRICT, 0}, {"__restrict__", KW_RESTRICT, 0},
    {"__volatile", KW_VOLATILE, 0}, {"__volatile__", KW_VOLATILE, 0},
    {"__const", KW_CONST, 0}, {"__const__", KW_CONST, 0},
    {"__signed", KW_SIGNED, 0}, {"__signed__", KW_SIGNED, 0},
    {"__alignof", KW_GNU_ALIGNOF, 0}, {"__alignof__", KW_GNU_ALIGNOF, 0},
    {"__typeof", KW_TYPEOF, 0}, {"__typeof__", KW_TYPEOF, 0}, {"typeof", KW_TYPEOF, 2},
    {"__attribute", KW_ATTRIBUTE, 0}, {"__attribute__", KW_ATTRIBUTE, 0},
    {"__asm", KW_ASM, 0}, {"__asm__", KW_ASM, 0}, {"asm", KW_ASM, 2},
    {"__extension__", KW_EXTENSION, 0}, {"__thread", KW_THREAD_LOCAL, 0},
    {"__builtin_va_list", KW_VA_LIST, 0}, {"__builtin_offsetof", KW_OFFSETOF, 0},
    {"__builtin_va_arg", KW_VA_ARG, 0}, {"__builtin_va_start", KW_VA_START, 0},
    {"__builtin_va_end", KW_VA_END, 0}, {"__builtin_va_copy", KW_VA_COPY, 0},
    {"__builtin_types_compatible_p", KW_TYPES_COMPATIBLE_P, 0},
    {"__builtin_choose_expr", KW_CHOOSE_EXPR, 0},
    {"__builtin_constant_p", KW_CONSTANT_P, 0},
};

static Map keywords;

static void init_keywords(void)
{
    map_free(&keywords);
    for (size_t i = 0; i < sizeof keyword_names / sizeof keyword_names[0]; i++) {
        const KeywordName *k = &keyword_names[i];
        if (k->when == 1 && !ps.c99 && !ps.gnu)
            continue;
        if (k->when == 2 && !ps.gnu)
            continue;
        const char *name = intern_cstr(k->name);
        map_put(&keywords, name, strlen(name), (void *)(uintptr_t)k->kw);
    }
}

/* ---- tokens ---- */

static void read_tokens(void)
{
    Vec(Token *) toks = {0};
    for (;;) {
        Token *t = pp_next();
        if (t->kind == TK_PRAGMA)
            continue; /* no pragma changes the meaning of a C program here */
        vec_push(&toks, t);
        if (t->kind == TK_EOF)
            break;
    }
    ps.toks = toks.data;
    ps.ntoks = toks.len;
    ps.kws = xcalloc(toks.len, 1);
    for (size_t i = 0; i < toks.len; i++) {
        Token *t = toks.data[i];
        if (t->kind == TK_IDENT)
            ps.kws[i] = (unsigned char)(uintptr_t)map_get(&keywords, t->text, t->len);
    }
}

Token *peek(size_t k)
{
    size_t i = ps.pos + k;
    return ps.toks[i < ps.ntoks ? i : ps.ntoks - 1];
}

Keyword peek_kw(size_t k)
{
    size_t i = ps.pos + k;
    return i < ps.ntoks ? (Keyword)ps.kws[i] : KW_NONE;
}

Token *next_tok(void)
{
    Token *t = peek(0);
    if (ps.pos < ps.ntoks - 1)
        ps.pos++;
    return t;
}

int at_punct_k(size_t k, int p)
{
    Token *t = peek(k);
    return t->kind == TK_PUNCT && t->punct == p;
}

int at_punct(int p)
{
    return at_punct_k(0, p);
}

int accept_punct(int p)
{
    if (!at_punct(p))
        return 0;
    next_tok();
    return 1;
}

int accept_kw(Keyword kw)
{
    if (peek_kw(0) != kw)
        return 0;
    next_tok();
    return 1;
}

const char *punct_spelling(int p)
{
    static const char *const names[] = {
        "", "[", "]", "(", ")", "{", "}", ".", "->", "++", "--", "&", "*", "+", "-", "~", "!",
        "/", "%", "<<", ">>", "<", ">", "<=", ">=", "==", "!=", "^", "|", "&&", "||", "?",
        ":", ";", "...", "=", "*=", "/=", "%=", "+=", "-=", "<<=", ">>=", "&=", "^=", "|=",
        ",", "#", "##"};
    return p >= 0 && (size_t)p < sizeof names / sizeof names[0] ? names[p] : "?";
}

_Noreturn void error_expected(const char *what)
{
    Token *t = peek(0);
    if (t->kind == TK_EOF)
        error_tok(t, "expected %s at end of input", what);
    error_tok(t, "expected %s before '%s'", what, t->text);
}

Token *expect_punct(int p)
{
    if (!at_punct(p)) {
        char what[8];
        snprintf(what, sizeof what, "'%s'", punct_spelling(p));
        error_expected(what);
    }
    return next_tok();
}

void enter_depth(void)
{
    if (++ps.depth > MAX_PARSE_DEPTH)
        error_tok(peek(0), "nesting too deep (more than %d levels)", MAX_PARSE_DEPTH);
}

void leave_depth(void)
{
    ps.depth--;
}

void chain_link(int *n)
{
    (*n)++;
    if (++ps.chain > MAX_CHAIN_HEIGHT)
        error_tok(peek(0), "expression too complex (more than %d chained operations)",
                  MAX_CHAIN_HEIGHT);
}

void chain_end(int n)
{
    ps.chain -= n;
}

/* ---- scopes ---- */

void push_scope(ScopeKind kind)
{
    Scope *s = xcalloc(1, sizeof *s);
    s->kind = kind;
    s->parent = ps.scope;
    s->vm_saved = ps.vm_chain;
    ps.scope = s;
}

void pop_scope(void)
{
    Scope *s = ps.scope;
    ps.scope = s->parent;
    ps.vm_chain = s->vm_saved;
    map_free(&s->idents);
    map_free(&s->tags);
    free(s);
}

Obj *lookup_ident(const char *name)
{
    for (Scope *s = ps.scope; s; s = s->parent) {
        Obj *o = map_get(&s->idents, name, strlen(name));
        if (o)
            return o;
    }
    return NULL;
}

Obj *lookup_ident_here(const char *name)
{
    return map_get(&ps.scope->idents, name, strlen(name));
}

void declare_ident(const char *name, Obj *obj)
{
    map_put(&ps.scope->idents, name, strlen(name), obj);
}

Type *lookup_tag(const char *name, int here_only)
{
    for (Scope *s = ps.scope; s; s = s->parent) {
        Type *t = map_get(&s->tags, name, strlen(name));
        if (t || here_only)
            return t;
    }
    return NULL;
}

void declare_tag(const char *name, Type *t)
{
    map_put(&ps.scope->tags, name, strlen(name), t);
}

void add_local(Obj *var)
{
    if (!ps.fn)
        return;
    if (ps.locals_tail)
        ps.locals_tail->next_local = var;
    else
        ps.fn->locals_head = var;
    ps.locals_tail = var;
}

void note_vm_ident(Obj *o)
{
    if (!ps.fn)
        return;
    VmLink *l = arena_alloc(&tu_arena, sizeof *l);
    l->parent = ps.vm_chain;
    l->var = o;
    ps.vm_chain = l;
}

/* Whether every identifier of variably modified type in scope at `to` is
 * also in scope at `from`, so that a jump from `from` to `to` does not
 * enter the scope of one. */
static int vm_chain_within(VmLink *to, VmLink *from)
{
    if (!to)
        return 1;
    for (VmLink *l = from; l; l = l->parent)
        if (l == to)
            return 1;
    return 0;
}

/* ---- statements (C11 6.8) ---- */

typedef struct CaseRange {
    int64_t lo, hi;
    Token *tok;
} CaseRange;

typedef struct SwitchCtx {
    struct SwitchCtx *outer;
    Type *type; /* promoted type of the controlling expression */
    VmLink *vm_chain; /* at the switch statement */
    Vec(CaseRange) cases;
    Token *default_tok;
} SwitchCtx;

static SwitchCtx *cur_switch;

static Node *parse_stmt(void);

/* A controlling expression of if, while, do and for (C11 6.8.4.1p1,
 * 6.8.5p2): it shall have scalar type. */
static Node *parse_condition(void)
{
    Node *e = parse_expr();
    if (!type_is_scalar(e->type) && e->type->kind != TY_ARRAY && e->type->kind != TY_FUNC)
        error_tok(e->tok, "used '%s' where a scalar is required", type_str(e->type));
    return e;
}

/* A secondary block: each substatement of a selection or iteration
 * statement is a block of its own (C11 6.8.4p3, 6.8.5p5). */
static Node *parse_sub_stmt(void)
{
    push_scope(SCOPE_BLOCK);
    Node *n = parse_stmt();
    pop_scope();
    return n;
}

static int at_label(void)
{
    return peek(0)->kind == TK_IDENT && peek_kw(0) == KW_NONE && at_punct_k(1, P_COLON);
}

static Node *parse_labeled_body(Token *label_tok)
{
    if (at_punct(P_RBRACE))
        error_tok(label_tok, "label at end of compound statement");
    if (at_declaration() && !at_label())
        error_tok(peek(0), "a label can only be part of a statement and a declaration is "
                           "not a statement");
    return parse_stmt();
}

/* C11 6.8.4.2p2: a case or default label may not be in the scope of an
 * identifier of variably modified type that the switch is not in. */
static void check_switch_jump(Token *t)
{
    if (ps.vm_chain != cur_switch->vm_chain)
        error_tok(t, "switch jumps into scope of identifier with variably modified type");
}

static Node *parse_case(Token *t)
{
    if (!cur_switch)
        error_tok(t, "case label not within a switch statement");
    check_switch_jump(t);
    Node *n = new_node(ND_CASE, t);
    int64_t lo = wrap_to_type(parse_int_const("case label"), cur_switch->type);
    int64_t hi = lo;
    if (accept_punct(P_ELLIPSIS)) {
        hi = wrap_to_type(parse_int_const("case label"), cur_switch->type);
        int empty = type_is_signed(cur_switch->type) ? hi < lo : (uint64_t)hi < (uint64_t)lo;
        if (empty)
            error_tok(t, "empty range specified");
    }
    int is_signed = type_is_signed(cur_switch->type);
    for (size_t i = 0; i < cur_switch->cases.len; i++) {
        CaseRange *c = &cur_switch->cases.data[i];
        int overlap = is_signed ? !(hi < c->lo || lo > c->hi)
                                : !((uint64_t)hi < (uint64_t)c->lo || (uint64_t)lo > (uint64_t)c->hi);
        if (overlap)
            error_tok(t, "duplicate case value");
    }
    CaseRange cr = {lo, hi, t};
    vec_push(&cur_switch->cases, cr);
    n->ival = lo;
    n->ival_hi = hi;
    expect_punct(P_COLON);
    n->body = parse_labeled_body(t);
    return n;
}

static Node *parse_return(Token *t)
{
    Node *n = new_node(ND_RETURN, t);
    Type *ret = ps.fn->type->base;
    if (accept_punct(P_SEMI)) {
        if (ret->kind != TY_VOID)
            error_tok(t, "'return' with no value, in function returning non-void");
        return n;
    }
    Node *e = parse_expr();
    expect_punct(P_SEMI);
    /* C11 6.8.6.4p1: no expression in a function returning void, not even
     * a void one; p3: the value is converted as if by assignment. */
    if (ret->kind == TY_VOID)
        error_tok(t, "'return' with a value, in function returning void");
    if (e->type->kind == TY_VOID)
        error_tok(e->tok, "void value not ignored as it ought to be");
    n->lhs = assign_conv(e, ret, t, "returning");
    return n;
}

static Node *parse_stmt(void)
{
    enter_depth();
    Token *t = peek(0);
    Node *n;
    if (at_label()) {
        next_tok();
        next_tok();
        if (map_get(&ps.labels, t->text, t->len))
            error_tok(t, "duplicate label '%s'", t->text);
        LabelDef *ld = arena_alloc(&tu_arena, sizeof *ld);
        ld->tok = t;
        ld->vm_chain = ps.vm_chain;
        map_put(&ps.labels, t->text, t->len, ld);
        n = new_node(ND_LABEL, t);
        n->label = t->text;
        /* Label attributes (unused, hot, cold) have no effect. */
        Attr *label_attrs = NULL;
        parse_attributes(&label_attrs);
        n->body = parse_labeled_body(t);
        leave_depth();
        return n;
    }
    if (at_punct(P_LBRACE)) {
        next_tok();
        push_scope(SCOPE_BLOCK);
        n = parse_compound_body(t);
        pop_scope();
        leave_depth();
        return n;
    }
    if (accept_punct(P_SEMI)) {
        leave_depth();
        return new_node(ND_NULL_STMT, t);
    }
    if (peek_kw(0) == KW_ATTRIBUTE) {
        /* An attribute statement such as __attribute__((fallthrough));
         * a null statement for cincel. */
        Attr *stmt_attrs = NULL;
        parse_attributes(&stmt_attrs);
        expect_punct(P_SEMI);
        leave_depth();
        return new_node(ND_NULL_STMT, t);
    }
    switch (peek_kw(0)) {
    case KW_IF:
        next_tok();
        push_scope(SCOPE_BLOCK);
        n = new_node(ND_IF, t);
        expect_punct(P_LPAREN);
        n->cond = parse_condition();
        expect_punct(P_RPAREN);
        n->then = parse_sub_stmt();
        if (accept_kw(KW_ELSE))
            n->els = parse_sub_stmt();
        pop_scope();
        break;
    case KW_SWITCH: {
        next_tok();
        push_scope(SCOPE_BLOCK);
        n = new_node(ND_SWITCH, t);
        expect_punct(P_LPAREN);
        Node *e = parse_expr();
        if (!type_is_integer(e->type))
            error_tok(e->tok, "switch quantity not an integer");
        n->cond = new_cast(e, int_promote(e->type));
        expect_punct(P_RPAREN);
        SwitchCtx sw = {cur_switch, n->cond->type, ps.vm_chain, {0}, NULL};
        cur_switch = &sw;
        ps.switch_depth++;
        n->body = parse_sub_stmt();
        ps.switch_depth--;
        cur_switch = sw.outer;
        vec_free(&sw.cases);
        pop_scope();
        break;
    }
    case KW_WHILE:
        next_tok();
        push_scope(SCOPE_BLOCK);
        n = new_node(ND_WHILE, t);
        expect_punct(P_LPAREN);
        n->cond = parse_condition();
        expect_punct(P_RPAREN);
        ps.loop_depth++;
        n->body = parse_sub_stmt();
        ps.loop_depth--;
        pop_scope();
        break;
    case KW_DO:
        next_tok();
        push_scope(SCOPE_BLOCK);
        n = new_node(ND_DO, t);
        ps.loop_depth++;
        n->body = parse_sub_stmt();
        ps.loop_depth--;
        if (!accept_kw(KW_WHILE))
            error_expected("'while'");
        expect_punct(P_LPAREN);
        n->cond = parse_condition();
        expect_punct(P_RPAREN);
        expect_punct(P_SEMI);
        pop_scope();
        break;
    case KW_FOR: {
        next_tok();
        push_scope(SCOPE_BLOCK);
        n = new_node(ND_FOR, t);
        expect_punct(P_LPAREN);
        if (at_declaration()) {
            Node head = {0};
            Node **tail = &head.next;
            parse_for_declaration(&tail);
            Node *b = new_node(ND_BLOCK, t);
            b->body = head.next;
            n->init = b;
        } else if (!accept_punct(P_SEMI)) {
            n->init = new_node(ND_EXPR_STMT, peek(0));
            n->init->lhs = parse_full_expr();
            expect_punct(P_SEMI);
        }
        if (!at_punct(P_SEMI))
            n->cond = parse_condition();
        expect_punct(P_SEMI);
        if (!at_punct(P_RPAREN))
            n->inc = parse_full_expr();
        expect_punct(P_RPAREN);
        ps.loop_depth++;
        n->body = parse_sub_stmt();
        ps.loop_depth--;
        pop_scope();
        break;
    }
    case KW_CASE:
        next_tok();
        n = parse_case(t);
        break;
    case KW_DEFAULT:
        next_tok();
        if (!cur_switch)
            error_tok(t, "'default' label not within a switch statement");
        check_switch_jump(t);
        if (cur_switch->default_tok)
            error_tok(t, "multiple default labels in one switch");
        cur_switch->default_tok = t;
        expect_punct(P_COLON);
        n = new_node(ND_DEFAULT, t);
        n->body = parse_labeled_body(t);
        break;
    case KW_BREAK:
        next_tok();
        if (!ps.loop_depth && !ps.switch_depth)
            error_tok(t, "break statement not within loop or switch");
        expect_punct(P_SEMI);
        n = new_node(ND_BREAK, t);
        break;
    case KW_CONTINUE:
        next_tok();
        if (!ps.loop_depth)
            error_tok(t, "continue statement not within a loop");
        expect_punct(P_SEMI);
        n = new_node(ND_CONTINUE, t);
        break;
    case KW_GOTO: {
        next_tok();
        Token *l = peek(0);
        if (l->kind != TK_IDENT || peek_kw(0) != KW_NONE)
            error_expected("identifier");
        next_tok();
        expect_punct(P_SEMI);
        n = new_node(ND_GOTO, t);
        n->label = l->text;
        GotoRef g = {l->text, l, ps.vm_chain};
        vec_push(&ps.gotos, g);
        break;
    }
    case KW_RETURN:
        next_tok();
        n = parse_return(t);
        break;
    default:
        if (at_declaration())
            error_tok(t, "expected statement before '%s'", t->text);
        n = new_node(ND_EXPR_STMT, t);
        n->lhs = parse_full_expr();
        expect_punct(P_SEMI);
        break;
    }
    leave_depth();
    return n;
}

/* The items of a compound statement after its `{`, in the current scope. */
Node *parse_compound_body(Token *open)
{
    Node *block = new_node(ND_BLOCK, open);
    Node head = {0};
    Node **tail = &head.next;
    while (!accept_punct(P_RBRACE)) {
        if (peek(0)->kind == TK_EOF)
            error_tok(open, "expected '}' at end of input");
        if (!at_label() && at_declaration()) {
            parse_declaration(&tail);
            continue;
        }
        *tail = parse_stmt();
        tail = &(*tail)->next;
    }
    block->body = head.next;
    return block;
}

/* ---- function bodies ---- */

void parse_function_body(Obj *fn, Obj **params, int nparams)
{
    ps.fn = fn;
    ps.locals_tail = NULL;
    map_free(&ps.labels);
    vec_free(&ps.gotos);
    Token *open = expect_punct(P_LBRACE);
    /* Parameters belong to the outermost block of the body (C11 6.2.1p4). */
    push_scope(SCOPE_BLOCK);
    for (int i = 0; i < nparams; i++) {
        Obj *p = params[i];
        if (!p->name)
            continue;
        declare_ident(p->name, p);
        add_local(p);
    }
    /* __func__ (C11 6.4.2.2). */
    Obj *func = arena_alloc(&tu_arena, sizeof *func);
    func->kind = OBJ_VAR;
    func->name = intern_cstr("__func__");
    func->tok = open;
    func->type = array_of(type_qualified(ty_char, Q_CONST), (int64_t)strlen(fn->name) + 1);
    func->is_local = 1;
    func->is_static_storage = 1;
    func->storage = SC_STATIC;
    Initializer *init = arena_alloc(&tu_arena, sizeof *init);
    init->tok = open;
    init->expr = new_node(ND_STR, open);
    init->expr->str = fn->name;
    init->expr->strlen = strlen(fn->name) + 1;
    init->expr->type = array_of(ty_char, (int64_t)strlen(fn->name) + 1);
    func->init = init;
    init_resolve(func);
    func->is_defined = 1;
    declare_ident(func->name, func);
    vec_push(&ps.prog->objs, func);

    fn->body = parse_compound_body(open);
    pop_scope();

    for (size_t i = 0; i < ps.gotos.len; i++) {
        GotoRef *g = &ps.gotos.data[i];
        LabelDef *ld = map_get(&ps.labels, g->label, strlen(g->label));
        if (!ld)
            error_tok(g->tok, "label '%s' used but not defined", g->label);
        if (!vm_chain_within(ld->vm_chain, g->vm_chain))
            error_tok(g->tok, "jump into scope of identifier with variably modified type");
    }
    ps.fn = NULL;
    ps.vm_chain = NULL;
}

/* ---- translation unit (C11 6.9) ---- */

Program *parse_program(const Options *opt)
{
    /* Heap state of the previous translation unit of this run, if any. */
    while (ps.scope)
        pop_scope();
    free(ps.toks);
    free(ps.kws);
    map_free(&ps.linked);
    map_free(&ps.labels);
    vec_free(&ps.gotos);
    memset(&ps, 0, sizeof ps);
    ps.opt = opt;
    ps.gnu = opt->std == STD_GNU89 || opt->std == STD_GNU99 || opt->std == STD_GNU11 ||
             opt->std == STD_GNU17;
    ps.c99 = opt->std != STD_C89 && opt->std != STD_GNU89;
    ps.prog = arena_alloc(&tu_arena, sizeof *ps.prog);
    init_keywords();
    read_tokens();
    push_scope(SCOPE_FILE);
    ps.file_scope = ps.scope;

    while (peek(0)->kind != TK_EOF) {
        if (at_punct(P_SEMI)) {
            /* A syntax error (C11 6.9p1); with -fpermissive only a warning,
             * for code such as SQLite's `SQLITE_EXTENSION_INIT1;`, whose
             * macro expands to nothing when the extension is built in. */
            if (!ps.opt->permissive)
                error_tok(peek(0), "ISO C does not allow extra ';' outside of a function");
            warning_tok(peek(0), "ISO C does not allow extra ';' outside of a function");
            next_tok();
            continue;
        }
        if (!at_declaration() && !(peek(0)->kind == TK_IDENT && peek_kw(0) == KW_NONE))
            error_tok(peek(0), "expected declaration before '%s'", peek(0)->text);
        parse_declaration(NULL);
    }
    finish_tentatives();
    return ps.prog;
}
