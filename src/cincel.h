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

#define CINCEL_VERSION "0.1.0"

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

_Noreturn void fatal(const char *fmt, ...);
void warning(const char *fmt, ...);
_Noreturn void error_at(const char *file, int line, int col, const char *fmt, ...);
void warning_at(const char *file, int line, int col, const char *fmt, ...);
_Noreturn void internal_error(const char *fmt, ...);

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
    TF_PARAM = 16    /* macro parameter in a replacement list; punct holds its index */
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

#endif
