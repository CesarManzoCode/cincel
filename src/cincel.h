/* cincel: declarations shared by every module (vault/CONTRACT.md, section 4.1). */
#ifndef CINCEL_H
#define CINCEL_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CINCEL_VERSION "1.0.0"

#define EXIT_ERROR 1
#define EXIT_INTERNAL 70

/* ---- util.c: checked allocation ---- */

void *xmalloc(size_t n);
void *xcalloc(size_t count, size_t size);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);
/* printf into a fresh heap string. */
char *format(const char *fmt, ...);

/* ---- util.c: arenas ----
 * Bump allocators. The translation-unit arena holds tokens and the AST and
 * lives until the unit is done; the function arena holds IR and MIR and is
 * reset after each function is emitted. Memory comes back zeroed and aligned
 * to 16 bytes. */

typedef struct ArenaBlock ArenaBlock;
typedef struct Arena {
    ArenaBlock *head;
    size_t used_bytes;
} Arena;

void *arena_alloc(Arena *a, size_t n);
char *arena_strndup(Arena *a, const char *s, size_t n);
void arena_reset(Arena *a);

extern Arena tu_arena;
extern Arena fn_arena;

/* ---- util.c: dynamic arrays ----
 * A vector is any struct with `data`, `len` and `cap` members; declare one
 * with `typedef Vec(T) Name;`. Storage lives on the heap. */

#define Vec(T) struct { T *data; size_t len; size_t cap; }

void *vec_grow_(void *data, size_t *cap, size_t need, size_t elem_size);

#define vec_reserve(v, n)                                                      \
    ((n) > (v)->cap                                                            \
         ? (void)((v)->data = vec_grow_((v)->data, &(v)->cap, (n),             \
                                        sizeof *(v)->data))                    \
         : (void)0)
#define vec_push(v, x) (vec_reserve((v), (v)->len + 1), (v)->data[(v)->len++] = (x))
#define vec_pop(v) ((v)->data[--(v)->len])
#define vec_last(v) ((v)->data[(v)->len - 1])
#define vec_free(v) (free((v)->data), (v)->data = NULL, (v)->len = 0, (v)->cap = 0)

typedef Vec(const char *) StrVec;

/* ---- util.c: string builder ---- */

typedef struct StrBuf {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

void sb_reserve(StrBuf *sb, size_t extra);
void sb_putc(StrBuf *sb, int c);
void sb_append(StrBuf *sb, const char *s, size_t n);
void sb_puts(StrBuf *sb, const char *s);
void sb_printf(StrBuf *sb, const char *fmt, ...);
void sb_vprintf(StrBuf *sb, const char *fmt, va_list ap);
/* NUL-terminated view of the contents; valid until the next change. */
const char *sb_cstr(StrBuf *sb);
/* Hands the heap string to the caller and empties the builder. */
char *sb_take(StrBuf *sb);
void sb_clear(StrBuf *sb);
void sb_free(StrBuf *sb);

/* ---- util.c: hashing, interning, ordered map ---- */

uint64_t hash_bytes(const void *p, size_t n);

/* Interned strings are unique per contents, NUL-terminated and live for the
 * whole run, so they compare with ==. */
const char *intern(const char *s, size_t n);
const char *intern_cstr(const char *s);

/* Hash map with byte-string keys that iterates in insertion order:
 *     for (size_t i = 0; i < m.len; i++)
 *         if (m.entries[i].live) ... m.entries[i].key ...
 * The map keeps the key pointer, so the key must outlive the entry
 * (interned strings or arena memory). Replacing a value keeps its position;
 * removing and reinserting a key moves it to the end. */

typedef struct MapEntry {
    const char *key;
    size_t keylen;
    uint64_t hash;
    void *value;
    int live;
} MapEntry;

typedef struct Map {
    MapEntry *entries;
    size_t len;
    size_t cap;
    size_t *slots; /* entry index + 1; 0 marks an empty slot */
    size_t nslots;
    size_t count; /* live entries */
} Map;

MapEntry *map_find(const Map *m, const char *key, size_t keylen);
void *map_get(const Map *m, const char *key, size_t keylen);
void map_put(Map *m, const char *key, size_t keylen, void *value);
int map_remove(Map *m, const char *key, size_t keylen);
void map_free(Map *m);

/* ---- util.c: files ---- */

/* Reads a whole file ("-" is standard input) into a NUL-terminated heap
 * buffer. Returns NULL and leaves errno set on failure. */
char *read_file(const char *path, size_t *len);

/* ---- util.c: diagnostics (vault/CONTRACT.md, section 2.5) ----
 * Errors print `file:line:col: error: ...` and exit with 1; internal errors
 * print `internal error` and exit with 70. No signal handlers are installed. */

extern int diag_no_warnings; /* -w */
/* Errors reported by error_soft_at; the unit fails once it is parsed. */
extern int diag_soft_errors;

/* Called once by die() before the process exits. The driver removes its
 * temporaries here; atexit is not used because it lives in libc_nonshared.a
 * and needs __dso_handle from crtbegin.o, which cincel does not link (2.3). */
extern void (*exit_hook)(void);

/* Runs exit_hook and exits with `status`. Every exit of cincel goes here. */
_Noreturn void die(int status);

_Noreturn void fatal(const char *fmt, ...);
void warning(const char *fmt, ...);
_Noreturn void error_at(const char *file, int line, int col, const char *fmt, ...);
void warning_at(const char *file, int line, int col, const char *fmt, ...);
/* An error after which parsing goes on as if it were a warning, so that the
 * diagnostics that follow are reported too (as gcc does for implicit int). */
void error_soft_at(const char *file, int line, int col, const char *fmt, ...);
_Noreturn void internal_error(const char *fmt, ...);

/* Diagnostics at a token. */
#define error_tok(t, ...) error_at((t)->file, (t)->line, (t)->col, __VA_ARGS__)
#define warning_tok(t, ...) warning_at((t)->file, (t)->line, (t)->col, __VA_ARGS__)
#define error_soft_tok(t, ...) error_soft_at((t)->file, (t)->line, (t)->col, __VA_ARGS__)

#define UNREACHABLE() internal_error("unreachable code reached at %s:%d", __FILE__, __LINE__)

/* ---- headers.c: embedded headers (vault/CONTRACT.md, section 2.3) ---- */

/* Name of the virtual directory that holds the embedded headers. */
#define BUILTIN_INCLUDE_DIR "<cincel>"

/* Text of the embedded header `name` (for example "stddef.h"), or NULL. */
const char *builtin_header(const char *name, size_t *len);

/* ---- driver options shared with the compiler ---- */

typedef enum LangStd {
    STD_C89,
    STD_GNU89,
    STD_C99,
    STD_GNU99,
    STD_C11,
    STD_GNU11,
    STD_C17,
    STD_GNU17
} LangStd;

typedef enum InputLang {
    LANG_NONE, /* decide by file extension */
    LANG_C,
    LANG_CPP_OUTPUT, /* .i: already preprocessed C */
    LANG_ASM,
    LANG_ASM_CPP, /* .S: preprocess, then assemble */
    LANG_LINKER   /* objects, archives, shared objects */
} InputLang;

typedef enum CompileStage {
    STAGE_PREPROCESS, /* -E output, or the preprocessed text of a .S file */
    STAGE_ASSEMBLY    /* assembly text (.s) */
} CompileStage;

typedef enum DepMode {
    DEP_NONE,
    DEP_ONLY_ALL,    /* -M */
    DEP_ONLY_USER,   /* -MM */
    DEP_SIDE_ALL,    /* -MD */
    DEP_SIDE_USER    /* -MMD */
} DepMode;

typedef struct MacroArg {
    char op;          /* 'D' or 'U' */
    const char *text; /* "name", "name=value" */
} MacroArg;

typedef struct DepTarget {
    const char *name;
    int quote; /* -MQ: quote characters special to make */
} DepTarget;

typedef Vec(MacroArg) MacroArgVec;
typedef Vec(DepTarget) DepTargetVec;

typedef struct Options {
    LangStd std;
    int opt_level; /* 0 for -O0; any other level enables the pipeline */
    int permissive;
    int dump_ir; /* -fdump-ir: with -S, write the IR text instead of assembly */
    int dump_ssa; /* -fdump-ssa: with -S and -O1, write the IR in SSA form, after
                   * the last SSA pass, instead of assembly */
    int verify_ssa; /* -fverify-ssa: run the IR and SSA verifiers between the
                     * passes of -O1 (an internal debugging option) */
    int pthread;
    int verbose;
    int nostdinc;
    StrVec include_dirs; /* -I */
    StrVec quote_dirs;   /* -iquote */
    StrVec system_dirs;  /* -isystem */
    StrVec after_dirs;   /* -idirafter */
    StrVec preincludes;  /* -include, in order */
    MacroArgVec macros;  /* -D and -U, in order */
    DepMode dep_mode;
    const char *dep_file; /* -MF */
    DepTargetVec dep_targets; /* -MT and -MQ */
    int dep_phony;            /* -MP */
} Options;

typedef struct CompileJob {
    const char *input;      /* path, or "-" for standard input */
    InputLang lang;         /* LANG_C, LANG_CPP_OUTPUT or LANG_ASM_CPP */
    CompileStage stage;
    const char *output;     /* NULL writes to standard output */
    const char *dep_file;   /* where -M/-MD rules go; NULL: standard output */
    const char *dep_target; /* default rule target when no -MT/-MQ */
} CompileJob;

/* Preprocesses or compiles one input. Returns 0 on success; on error it
 * reports a diagnostic and returns nonzero (or exits through fatal). */
int compile_c(const Options *opt, const CompileJob *job);

/* ---- lex.c: translation phases 1 to 3 (C11 5.1.1.2) ---- */

typedef enum TokenKind {
    TK_IDENT,
    TK_NUMBER, /* pp-number */
    TK_CHAR,   /* character constant, with its prefix */
    TK_STRING, /* string literal, with its prefix */
    TK_PUNCT,
    TK_OTHER,       /* any other single character (or UTF-8 sequence) */
    TK_HEADER_NAME, /* <...> or "..." after #include or __has_include */
    TK_NEWLINE,
    TK_PRAGMA,      /* a #pragma or _Pragma passed on; text is its body */
    TK_PLACEMARKER, /* C11 6.10.3.3; never leaves the preprocessor */
    TK_EOF
} TokenKind;

/* Punctuators of C11 6.4.6; digraphs map to the token they stand for. */
typedef enum Punct {
    P_NONE,
    P_LBRACKET, P_RBRACKET, P_LPAREN, P_RPAREN, P_LBRACE, P_RBRACE,
    P_DOT, P_ARROW, P_INC, P_DEC, P_AMP, P_STAR, P_PLUS, P_MINUS, P_TILDE, P_NOT,
    P_SLASH, P_PERCENT, P_SHL, P_SHR, P_LT, P_GT, P_LE, P_GE, P_EQ, P_NE,
    P_XOR, P_OR, P_ANDAND, P_OROR, P_QUESTION, P_COLON, P_SEMI, P_ELLIPSIS,
    P_ASSIGN, P_MUL_ASSIGN, P_DIV_ASSIGN, P_MOD_ASSIGN, P_ADD_ASSIGN, P_SUB_ASSIGN,
    P_SHL_ASSIGN, P_SHR_ASSIGN, P_AND_ASSIGN, P_XOR_ASSIGN, P_OR_ASSIGN,
    P_COMMA, P_HASH, P_HASHHASH
} Punct;

enum {
    TF_SPACE = 1,    /* white space (or a comment) before the token */
    TF_BOL = 2,      /* first token of a source line (only from the lexer) */
    TF_NOEXPAND = 4, /* painted blue: never macro-expanded again */
    TF_DIGRAPH = 8,  /* spelled as a digraph */
    TF_PARAM = 16,   /* macro parameter in a replacement list; punct holds its index */
    TF_SYSTEM = 32   /* read from a system header (pp.c) */
};

typedef struct Hideset Hideset;

typedef struct Token {
    TokenKind kind;
    int punct;    /* Punct for TK_PUNCT */
    unsigned flags;
    int line;     /* presumed line (after #line), 1-based */
    int col;      /* physical column in bytes, 1-based */
    const char *file; /* presumed file name, interned */
    const char *text; /* spelling, interned and NUL-terminated */
    size_t len;
    const Hideset *hideset; /* macros this token came from (pp.c) */
} Token;

enum {
    LEX_TRIGRAPHS = 1,    /* -std=c89/c99/c11/c17, not gnu* */
    LEX_UTF_PREFIXES = 2, /* u, U and u8 literal prefixes (C11) */
    LEX_ASM = 4           /* assembler-with-cpp: no '$' in names, lone quotes allowed */
};

typedef struct Lexer Lexer;

/* Copies `text` and applies phases 1 and 2; `file` names it in diagnostics. */
Lexer *lex_open(const char *file, const char *text, size_t len, unsigned flags);
void lex_close(Lexer *lx);
/* Next preprocessing token; TK_NEWLINE at each end of line, then TK_EOF. */
Token *lex_next(Lexer *lx);
/* A header name if the rest of the line starts with one, else NULL. */
Token *lex_header_name(Lexer *lx);
/* Rest of the current line without comments, trimmed; consumes the new-line. */
const char *lex_rest_of_line(Lexer *lx);
/* Skips to the start of the next line (comments may span lines). */
void lex_skip_line(Lexer *lx);
/* In skipped groups lone quotes and bad characters are not errors. */
void lex_set_skipping(Lexer *lx, int on);
/* #line: the next line is `next_line` of `file` (NULL keeps the name). */
void lex_set_presumed(Lexer *lx, const char *file, int next_line);
/* Presumed line and file at the current position. */
int lex_line(Lexer *lx);
const char *lex_file(const Lexer *lx);
/* Lexes `text` as exactly one token (for ##); returns 0 if it is not one. */
int lex_single(const char *text, size_t len, unsigned flags, Token **out);
/* Length of the longest punctuator at `s` (0 if none) and its Punct. */
size_t lex_punct(const char *s, int *punct);
/* Rejects unknown escapes, out-of-range escapes and empty constants. */
void lex_check_literal(const Token *t);
/* Value of a character constant as #if sees it (C11 6.10.1p4). */
int64_t lex_char_value(const Token *t, int *is_unsigned);
/* Encoding prefix of a character constant or string literal: 0, '8' (u8),
 * 'u', 'U' or 'L'. */
int lex_literal_prefix(const Token *t);
/* Appends the code units of string literal `t`, read with encoding prefix
 * `prefix` (the prefix of the whole concatenated literal), to `out` as
 * little-endian units of 1, 2 or 4 bytes; returns how many units it added. */
size_t lex_string_units(const Token *t, int prefix, StrBuf *out);

/* ---- pp.c: translation phase 4 (C11 6.10) ---- */

/* Starts preprocessing `input` ("-" is standard input). With `out`, the
 * -E text is written there as tokens are read. */
void pp_begin(const Options *opt, const char *input, int asm_mode, FILE *out);
/* Next token after macro expansion, checked for translation phase 7
 * (stray characters, bad escapes); TK_EOF at the end. */
Token *pp_next(void);
/* Reads every token: prints them when pp_begin got `out`, else discards them. */
void pp_run(void);
/* Writes the make rule of -M/-MD to job->dep_file (NULL: standard output). */
void pp_write_deps(const CompileJob *job);

/* ---- type.c: C11 types with the System V x86-64 layout ----
 * Types are immutable once built, except that a struct, union or enum is
 * completed in place through its shared Record. Qualified versions are
 * copies that keep `unqual` pointing at the unqualified type. */

typedef struct Type Type;
typedef struct Member Member;
typedef struct Record Record;
typedef struct Node Node;
typedef struct Obj Obj;
typedef struct Attr Attr;
typedef struct Initializer Initializer;

typedef enum TypeKind {
    TY_VOID,
    TY_BOOL,
    TY_CHAR, /* plain char: signed, but a distinct type */
    TY_SCHAR,
    TY_UCHAR,
    TY_SHORT,
    TY_USHORT,
    TY_INT,
    TY_UINT,
    TY_LONG,
    TY_ULONG,
    TY_LLONG,
    TY_ULLONG,
    TY_FLOAT,
    TY_DOUBLE,
    TY_LDOUBLE, /* x87 80-bit, 16 bytes aligned to 16 */
    TY_ENUM,
    TY_PTR,
    TY_ARRAY,
    TY_FUNC,
    TY_STRUCT,
    TY_UNION
} TypeKind;

enum { Q_CONST = 1, Q_VOLATILE = 2, Q_RESTRICT = 4 };

/* A GNU attribute as written: `aligned` and `packed` act on layout; the
 * others are kept for code generation. Names are stored without the
 * surrounding double underscores. */
struct Attr {
    Attr *next;
    const char *name;
    Token *tok;
    int64_t value;      /* aligned(n), constructor(n), ...: -1 if absent */
    const char *string; /* section("x"), alias("x"), visibility("x") */
    Token **args;       /* raw argument tokens, without the parentheses */
    size_t nargs;
};

/* Struct, union and enum types share one record per tag declaration. */
struct Record {
    TypeKind kind; /* TY_STRUCT, TY_UNION or TY_ENUM */
    const char *tag; /* NULL if the type has no tag */
    Token *tok;
    int complete;
    int being_defined; /* between `{` and `}` */
    int packed;
    int attr_align;  /* from aligned attributes; 0 if none */
    int has_flex;    /* the last member is a flexible array */
    int64_t size;
    int align;
    Member *members; /* struct and union */
    Type *enum_base; /* enum: compatible integer type */
    Attr *attrs;
};

struct Member {
    Member *next;
    const char *name; /* NULL: unnamed bit-field or anonymous struct/union */
    Token *tok;
    Type *type;
    int64_t offset;   /* bytes from the start of the record */
    int align;        /* alignment used for this member */
    int explicit_align; /* _Alignas or aligned attribute; 0 if none */
    int packed;
    int is_bitfield;
    int bit_width;
    /* Bit-fields: `offset` is the first byte of the storage unit (of the
     * declared type's size) that holds the field, and bit_offset counts from
     * its least significant bit. In a packed record a field may cross the
     * unit; then `offset` is the byte of its first bit. */
    int bit_offset;
};

struct Type {
    TypeKind kind;
    unsigned quals;  /* Q_* */
    int attr_align;  /* aligned attribute on a typedef; 0: natural alignment */
    Type *unqual;    /* the unqualified type (itself if unqualified) */
    Type *base;      /* pointee, element or return type */
    Record *rec;     /* struct, union, enum */
    /* Arrays. len is -1 for an unknown size; a variable length array has
     * vla_len, evaluated at run time where the declarator appears. */
    int64_t len;
    Node *vla_len;
    int is_vla;
    int vla_star;    /* [*] in a prototype */
    /* Functions. Parameter types are already adjusted (C11 6.7.6.3p7-8). */
    Type **params;
    int nparams;
    int variadic;
    int has_proto;
    int kr_def;      /* comes from a K&R definition: params hold its types */
};

extern Type *ty_void, *ty_bool, *ty_char, *ty_schar, *ty_uchar, *ty_short, *ty_ushort,
    *ty_int, *ty_uint, *ty_long, *ty_ulong, *ty_llong, *ty_ullong, *ty_float, *ty_double,
    *ty_ldouble;
/* size_t, ptrdiff_t, wchar_t, char16_t and char32_t of the x86-64 ABI. */
#define ty_size_t ty_ulong
#define ty_ptrdiff_t ty_long
#define ty_wchar_t ty_int
#define ty_char16_t ty_ushort
#define ty_char32_t ty_uint

/* The maximum alignment of `aligned` without an argument. */
#define BIGGEST_ALIGNMENT 16

Type *type_qualified(Type *t, unsigned quals); /* adds quals */
Type *type_unqualified(Type *t);
Type *type_with_quals(Type *t, unsigned quals); /* replaces quals */
Type *pointer_to(Type *base);
Type *array_of(Type *base, int64_t len);
Type *vla_of(Type *base, Node *len);
Type *func_type(Type *ret, Type **params, int nparams, int variadic, int has_proto);
Type *record_type(TypeKind kind, const char *tag, Token *tok);
Type *va_list_type(void);

int64_t type_size(Type *t);   /* -1 if incomplete, void or a function */
int type_align(Type *t);      /* 0 if it has no alignment */
int type_is_integer(Type *t); /* includes _Bool, char and enums */
int type_is_signed(Type *t);
int type_is_float(Type *t);
int type_is_arith(Type *t);
int type_is_scalar(Type *t);
int type_is_record(Type *t);  /* struct or union */
int type_is_complete(Type *t);
int type_is_object(Type *t);  /* not a function type */
int type_is_vm(Type *t);      /* variably modified */
int type_is_void_ptr(Type *t);
int type_int_rank(Type *t);

Type *int_promote(Type *t);
Type *arith_conv(Type *a, Type *b); /* C11 6.3.1.8 */
Type *default_arg_promote(Type *t); /* C11 6.5.2.2p6 */
Type *decay(Type *t);               /* array to pointer, function to pointer */

int type_compatible(Type *a, Type *b); /* C11 6.2.7 */
Type *type_composite(Type *a, Type *b);
int type_same(Type *a, Type *b); /* the same type (typedef redefinition) */

/* Layout of a struct or union whose members are set (C11 6.7.2.1 and the
 * System V ABI 3.1.2); also checks the member constraints. */
void record_layout(Record *r);
/* Finds `name` in a struct or union, through anonymous members. Writes the
 * path of members from the outermost (at most `max` entries) and returns
 * its length; 0 if there is no such member. */
int record_find(Type *t, const char *name, Member **path, int max);

/* Appends a readable spelling of `t` ("int *", "struct s [3]"). */
void type_print(StrBuf *sb, Type *t);
/* The same as a fresh string in the translation-unit arena. */
const char *type_str(Type *t);

/* ---- parse*.c: syntax and semantics to a typed AST ---- */

typedef enum NodeKind {
    /* expressions */
    ND_NUM,      /* integer constant: ival */
    ND_FNUM,     /* floating constant: fval */
    ND_STR,      /* string literal: str, strlen (units, with the NUL) */
    ND_VAR,      /* object or function: var */
    ND_ADD, ND_SUB, ND_MUL, ND_DIV, ND_MOD, ND_SHL, ND_SHR,
    ND_BITAND, ND_BITOR, ND_BITXOR,
    ND_EQ, ND_NE, ND_LT, ND_LE, ND_GT, ND_GE,
    ND_LOGAND, ND_LOGOR,
    ND_NEG, ND_BITNOT, ND_NOT,
    ND_ADDR, ND_DEREF,
    ND_CAST,     /* explicit or implicit conversion to `type` */
    ND_MEMBER,   /* lhs.member */
    ND_ASSIGN,
    ND_COMPOUND_ASSIGN, /* lhs op= rhs; `op` holds the NodeKind */
    ND_PRE_INC, ND_PRE_DEC, ND_POST_INC, ND_POST_DEC,
    ND_COND,     /* cond ? then : els */
    ND_COMMA,
    ND_CALL,     /* lhs(args) */
    ND_SIZEOF_VLA, /* sizeof of a variably modified type: sizeof_type */
    ND_COMPOUND_LIT, /* (type){...}: var holds the unnamed object */
    ND_STMT_EXPR,    /* ({ ... }): body */
    ND_VA_START, ND_VA_ARG, ND_VA_END, ND_VA_COPY,
    ND_BUILTIN,  /* a builtin of CONTRACT 2.6 computed inline: op (BuiltinOp), args */
    /* statements */
    ND_BLOCK,    /* body: list of items */
    ND_DECL,     /* declaration of var, with its initializer; var may also be
                  * a typedef of variably modified type, whose sizes are
                  * evaluated here (C11 6.7.8p3) */
    ND_EXPR_STMT,
    ND_NULL_STMT,
    ND_IF, ND_WHILE, ND_DO, ND_FOR, ND_SWITCH,
    ND_CASE,     /* ival..ival_hi, then body */
    ND_DEFAULT,
    ND_BREAK, ND_CONTINUE,
    ND_GOTO,     /* label name */
    ND_LABEL,    /* label name, then body */
    ND_RETURN
} NodeKind;

/* The builtins of CONTRACT 2.6 that ND_BUILTIN computes in place. The
 * operands in `args` are already converted to the parameter type (the bit
 * operations take the unsigned type of their width; ffs the signed one),
 * except for the overflow builtins, whose operands keep their own types and
 * whose third operand points to the result. */
typedef enum BuiltinOp {
    BI_TRAP,      /* __builtin_trap, __builtin_unreachable */
    BI_BSWAP,     /* bswap16/32/64 */
    BI_CLZ, BI_CTZ, BI_POPCOUNT, BI_FFS,
    BI_FABS,      /* fabs, fabsf, fabsl */
    BI_COPYSIGN,  /* copysign, copysignf, copysignl */
    BI_ISNAN, BI_ISINF, BI_SIGNBIT, /* any floating type; int result */
    BI_ADD_OVERFLOW, BI_SUB_OVERFLOW, BI_MUL_OVERFLOW
} BuiltinOp;

struct Node {
    NodeKind kind;
    Token *tok;
    Type *type;   /* expressions */
    Node *next;   /* next argument or block item */
    Node *lhs, *rhs;
    Node *cond, *then, *els, *init, *inc, *body;
    Node *args;
    int op;
    int64_t ival, ival_hi;
    long double fval;
    const char *str;
    size_t strlen;
    Obj *var;
    Member *member;
    Type *sizeof_type;
    Initializer *initz;
    const char *label;
};

/* Initializers as written (C11 6.7.9); init.c checks them against the
 * object's type and lays them out in Obj.init_elems. */
typedef struct Designator Designator;
struct Designator {
    Designator *next;
    Token *tok;
    const char *field; /* .field */
    Node *index;       /* [index] */
    Node *index_hi;    /* [index ... index_hi] (GNU range) */
};

struct Initializer {
    Token *tok;
    Node *expr;               /* a single expression, or NULL for { ... } */
    Initializer *items;       /* { ... }: first item */
    Initializer *next;        /* next item in the enclosing list */
    Designator *designators;  /* of this item */
};

/* An initializer laid out over its object (init.c): one element per
 * scalar, per string literal that initializes a character array, and per
 * structure or union initialized by a single expression, in increasing
 * offset order. Bytes not covered by any element are zero (6.7.9p10, p21). */
typedef struct InitElem InitElem;
struct InitElem {
    InitElem *next;
    int64_t offset; /* bytes from the start of the object */
    Type *type;     /* the subobject's type, unqualified */
    Node *expr;     /* converted to `type`; ND_STR for a character array */
    Member *bitfield; /* the bit-field member this element stores, or NULL */
};

typedef enum ObjKind {
    OBJ_VAR,
    OBJ_FUNC,
    OBJ_TYPEDEF,
    OBJ_ENUM_CONST
} ObjKind;

typedef enum Linkage {
    LINK_NONE,
    LINK_INTERNAL,
    LINK_EXTERNAL
} Linkage;

typedef enum StorageClass {
    SC_NONE,
    SC_TYPEDEF,
    SC_EXTERN,
    SC_STATIC,
    SC_AUTO,
    SC_REGISTER
} StorageClass;

/* One entity. Declarations of the same entity with linkage share one Obj,
 * whose type is the composite of all of them. */
struct Obj {
    ObjKind kind;
    const char *name;
    Token *tok;        /* first declaration */
    Type *type;
    Linkage linkage;
    StorageClass storage; /* as written in the first declaration */
    int is_local;      /* block or prototype scope, no linkage */
    int is_param;
    int param_vla_star; /* a parameter declared with [*] before adjustment */
    int is_static_storage; /* static or thread storage duration */
    int is_thread_local;
    int is_inline;     /* some file-scope declaration says inline */
    int all_inline;    /* every file-scope declaration says inline, none extern */
    int is_noreturn;
    int is_defined;    /* has an initializer or a body */
    int is_tentative;  /* file-scope declaration without initializer nor extern */
    int is_used;
    int align;         /* _Alignas or aligned attribute; 0: the type's */
    int64_t enum_value;
    const char *asm_name; /* __asm__("name"); NULL if none */
    Attr *attrs;
    Initializer *init;
    InitElem *init_elems; /* the layout of `init` (init.c) */
    /* Functions with a body. */
    Obj **params;
    int nparams;
    Node *body;
    Obj *locals_head; /* every local object of the function, in order */
    Obj *next_local;
    /* lower.c: the IrSlot of an automatic object while its function is
     * lowered, or the IrGlobal of an object or function with static
     * storage. */
    void *ir;
};

typedef Vec(Obj *) ObjVec;

/* The result of parsing one translation unit: file-scope entities with
 * linkage or static storage duration, in order of first declaration. */
typedef struct Program {
    ObjVec objs;
} Program;

/* Parses the whole preprocessed input started by pp_begin. */
Program *parse_program(const Options *opt);

/* ---- const.c: constant expressions (C11 6.6) ----
 * Arithmetic constant expressions and address constants. Floating-point
 * folding uses only operations that IEEE 754 defines exactly (+, -, *, /
 * and conversions, each rounded to the type of the expression), so the
 * result does not depend on the compiler that built cincel. */

typedef enum ConstKind {
    CONST_INT,   /* integer, or a pointer with a plain integer value */
    CONST_FLOAT,
    CONST_ADDR   /* address of `sym` or of string literal `str`, plus ival */
} ConstKind;

typedef struct ConstVal {
    ConstKind kind;
    int64_t ival;     /* CONST_INT: the value; CONST_ADDR: byte offset */
    long double fval; /* CONST_FLOAT: already rounded to the type */
    Obj *sym;         /* CONST_ADDR: object or function with static storage */
    Node *str;        /* CONST_ADDR: string literal (ND_STR) when sym is NULL */
} ConstVal;

/* Evaluates `n` as a constant expression of the kind allowed in
 * initializers of static storage (6.6p7); returns 0 if it is not one. */
int eval_const(Node *n, ConstVal *out);

#endif
