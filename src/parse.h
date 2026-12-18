/* State and helpers shared by the parser modules: parse.c (tokens, scopes,
 * statements, translation unit), parse_decl.c (declarations),
 * parse_expr.c (expressions, integer constant expressions, initializers as
 * written), init.c (initializer semantics) and const.c (constants of
 * static initializers). */
#ifndef PARSE_H
#define PARSE_H

#include "cincel.h"

/* Nesting limit of declarators, expressions and statements (CONTRACT 2.5):
 * deeper input is an error instead of a stack overflow. */
#define MAX_PARSE_DEPTH 512

/* Height limit of the left-leaning trees that loops build (a + b + c ...,
 * a, b, c, a[1][2]...): the later passes walk them recursively, so a
 * longer chain is an error instead of a stack overflow. main() makes the
 * stack room for this height. */
#define MAX_CHAIN_HEIGHT 20000

/* Longest chain of anonymous members followed by a member lookup. */
#define MAX_MEMBER_PATH 64

typedef enum Keyword {
    KW_NONE,
    KW_AUTO, KW_BREAK, KW_CASE, KW_CHAR, KW_CONST, KW_CONTINUE, KW_DEFAULT, KW_DO,
    KW_DOUBLE, KW_ELSE, KW_ENUM, KW_EXTERN, KW_FLOAT, KW_FOR, KW_GOTO, KW_IF, KW_INLINE,
    KW_INT, KW_LONG, KW_REGISTER, KW_RESTRICT, KW_RETURN, KW_SHORT, KW_SIGNED, KW_SIZEOF,
    KW_STATIC, KW_STRUCT, KW_SWITCH, KW_TYPEDEF, KW_UNION, KW_UNSIGNED, KW_VOID,
    KW_VOLATILE, KW_WHILE,
    KW_ALIGNAS, KW_ALIGNOF, KW_ATOMIC, KW_BOOL, KW_COMPLEX, KW_GENERIC, KW_IMAGINARY,
    KW_NORETURN, KW_STATIC_ASSERT, KW_THREAD_LOCAL,
    /* GNU syntax of CONTRACT 2.1 */
    KW_ATTRIBUTE, KW_ASM, KW_EXTENSION, KW_TYPEOF, KW_GNU_ALIGNOF,
    /* builtins that take type names or are needed in declarations */
    KW_VA_LIST, KW_OFFSETOF, KW_VA_ARG, KW_VA_START, KW_VA_END, KW_VA_COPY,
    KW_TYPES_COMPATIBLE_P, KW_CHOOSE_EXPR, KW_CONSTANT_P
} Keyword;

typedef enum ScopeKind {
    SCOPE_FILE,
    SCOPE_BLOCK,
    SCOPE_PROTO
} ScopeKind;

/* The identifiers of variably modified type in scope inside the current
 * function, innermost first. The lists are persistent: a label or a jump
 * keeps the list of its point, and a jump may not enter the scope of an
 * identifier that is on the label's list but not on its own (C11
 * 6.8.6.1p1, 6.8.4.2p2). */
typedef struct VmLink VmLink;
struct VmLink {
    VmLink *parent;
    Obj *var;
};

typedef struct Scope Scope;
struct Scope {
    Scope *parent;
    ScopeKind kind;
    Map idents; /* name -> Obj */
    Map tags;   /* name -> Type (struct, union or enum) */
    VmLink *vm_saved; /* ps.vm_chain when the scope was entered */
};

typedef struct LabelDef {
    Token *tok;
    VmLink *vm_chain;
} LabelDef;

typedef struct GotoRef {
    const char *label;
    Token *tok;
    VmLink *vm_chain;
} GotoRef;

typedef struct ParseState {
    const Options *opt;
    int c99; /* C99 or later */
    int gnu; /* a gnu* mode */
    Token **toks;
    unsigned char *kws; /* Keyword of each token */
    size_t ntoks;
    size_t pos;
    Scope *scope;
    Scope *file_scope;
    Map linked; /* name -> Obj, every identifier with linkage */
    Program *prog;
    int depth;
    int chain; /* links of the chains being built; see MAX_CHAIN_HEIGHT */
    /* The function being defined. */
    Obj *fn;
    Obj *locals_tail;
    Map labels; /* name -> LabelDef */
    Vec(GotoRef) gotos;
    VmLink *vm_chain;
    int loop_depth;
    int switch_depth;
    int stmt_expr_depth;
} ParseState;

extern ParseState ps;

/* ---- parse.c: tokens ---- */

Token *peek(size_t k);
Keyword peek_kw(size_t k);
Token *next_tok(void);
int at_punct(int p);
int at_punct_k(size_t k, int p);
int accept_punct(int p);
Token *expect_punct(int p);
int accept_kw(Keyword kw);
const char *punct_spelling(int p);
_Noreturn void error_expected(const char *what);
void enter_depth(void);
void leave_depth(void);
/* One more link of a chain built by a loop; *n counts the caller's links,
 * which chain_end() gives back. */
void chain_link(int *n);
void chain_end(int n);

/* ---- parse.c: scopes ---- */

void push_scope(ScopeKind kind);
void pop_scope(void);
Obj *lookup_ident(const char *name);
Obj *lookup_ident_here(const char *name);
void declare_ident(const char *name, Obj *obj);
Type *lookup_tag(const char *name, int here_only);
void declare_tag(const char *name, Type *t);
/* Adds a local object of the current function. */
void add_local(Obj *var);
/* Notes a block-scope identifier of variably modified type. */
void note_vm_ident(Obj *o);

/* ---- parse.c: statements ---- */

Node *parse_compound_body(Token *open);
/* The body of function `fn` with its parameter objects, from its `{`. */
void parse_function_body(Obj *fn, Obj **params, int nparams);

/* ---- parse_decl.c ---- */

/* Whether the token k ahead starts a type name (specifier or qualifier). */
int is_type_start(size_t k);
/* Whether the current token starts a declaration. */
int at_declaration(void);
/* One declaration at file or block scope. At block scope, ND_DECL nodes
 * for the declared objects are appended through *tail. */
void parse_declaration(Node ***tail);
/* The declaration in the first clause of a for statement. */
void parse_for_declaration(Node ***tail);
Type *parse_type_name(void);
void parse_static_assert(void);
/* GNU attributes, appended to *list; returns whether there was one. */
int parse_attributes(Attr **list);
Attr *find_attr(Attr *list, const char *name);
/* End of the translation unit: completes tentative definitions (6.9.2). */
void finish_tentatives(void);

/* ---- parse_expr.c ---- */

Node *parse_expr(void);
Node *parse_full_expr(void);
Node *parse_assign(void);
Node *parse_cond_expr(void);
/* An integer constant expression (C11 6.6p6); `what` names it in errors. */
int64_t parse_int_const(const char *what);
/* Value of an integer constant expression; 0 if `n` is not one. */
int eval_int_const(Node *n, int64_t *val);
int eval_int_const_soft(Node *n, int64_t *val);
Node *new_node(NodeKind kind, Token *tok);
Node *new_int(int64_t v, Type *t, Token *tok);
Node *new_cast(Node *n, Type *t);
Node *new_var_node(Obj *var, Token *tok);
Initializer *parse_initializer(void);
/* Integer value of `n` converted to type `t` (wraps like the conversion). */
int64_t wrap_to_type(int64_t v, Type *t);
/* Lvalue conversion and array/function decay (C11 6.3.2.1). */
Node *rvalue(Node *n);
/* Error if `n` is a value of incomplete structure or union type. */
void check_complete_value(Node *n);
/* Converts `n` to type `to` as if by assignment, checking the constraints
 * of C11 6.5.16.1; `ctx` names the context in errors ("returning"). */
Node *assign_conv(Node *n, Type *to, Token *tok, const char *ctx);
/* Folds integer binary operator `n` on operand values `a` and `b`. */
int fold_int_binary(Node *n, int64_t a, int64_t b, int64_t *v, int doit);

/* ---- init.c ---- */

/* Checks the initializer of `var` against its type (C11 6.7.9), completes
 * an array of unknown size, and lays the values out in var->init_elems.
 * With static storage every value must be a constant (6.7.9p4). */
void init_resolve(Obj *var);

#endif
