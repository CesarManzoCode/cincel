/* Preprocessor: translation phase 4 (C11 6.10), the -E printer and
 * make-style dependencies (vault/CONTRACT.md, sections 2.1 to 2.4).
 *
 * Macro expansion uses hide sets (the formulation of C11 6.10.3.4 known as
 * Prosser's algorithm): each token carries the names of the macros whose
 * replacement produced it, and a name found in its own token's hide set is
 * painted blue and never replaced. Replacement lists are pushed back onto a
 * token stack and rescanned together with the rest of the input.
 *
 * Tokens come from a stack of contexts: the main context reads the include
 * stack (and runs directives found there); macro arguments and directive
 * lines are expanded in isolated contexts that end where their tokens end. */
#include "cincel.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* Limits that turn pathological input into an error instead of a crash. */
#define MAX_INCLUDE_DEPTH 200
#define MAX_EXPANSION_DEPTH 1024 /* macro calls nested inside macro arguments */
#define MAX_IF_DEPTH 512         /* nested parentheses and unary operators in #if */
#define MARKER_GAP 8             /* -E: up to this many blank lines instead of a marker */

#define ERR(t, ...) error_at((t)->file, (t)->line, (t)->col, __VA_ARGS__)

typedef Vec(Token *) TokVec;

struct Hideset {
    const char *name;
    const Hideset *next;
};

typedef enum MacroKind {
    MK_OBJECT,
    MK_FUNCTION,
    MK_FILE,
    MK_LINE,
    MK_DATE,
    MK_TIME,
    MK_COUNTER,
    MK_INCLUDE_LEVEL,
    MK_BASE_FILE,
    MK_PRAGMA,     /* _Pragma */
    MK_HAS_INCLUDE /* __has_include and __has_include_next */
} MacroKind;

typedef struct Macro {
    const char *name;
    MacroKind kind;
    int nparams;
    const char **params;
    int variadic; /* the last parameter takes the variable arguments */
    Token **body;
    size_t nbody;
} Macro;

typedef Vec(Macro *) MacroStack;

/* What is known about a file, by identity (device and inode). */
typedef struct FileInfo {
    int once;          /* #pragma once */
    const char *guard; /* macro of a detected include guard */
} FileInfo;

typedef struct SearchDir {
    const char *dir; /* NULL for the embedded headers */
    int system;
    int standard; /* one of the fixed system directories */
} SearchDir;

enum { GUARD_START, GUARD_INSIDE, GUARD_CLOSED, GUARD_NONE };

typedef struct PPFile PPFile;
struct PPFile {
    PPFile *parent;
    Lexer *lx;
    const char *path;
    const char *dir;  /* for "..." includes; "" is the current directory; NULL: none */
    int search_index; /* entry of the <...> chain where it was found, or -1 */
    int system;
    int cmdline;      /* the virtual <command-line> file */
    size_t cond_base; /* conditionals open when the file was entered */
    FileInfo *info;
    /* Include guard detection: #ifndef X first, #endif last. */
    int guard_state;
    const char *guard_name;
    size_t guard_cond;
};

typedef struct Cond {
    Token *tok;
    int taken; /* some group of this conditional was taken */
    int else_seen;
} Cond;

typedef struct Ctx {
    TokVec stack; /* pending tokens; the next one is last */
    int files;    /* main context: reads the include stack when empty */
    int in_if;    /* #if line: handles defined and __has_include */
} Ctx;

typedef struct Arg {
    TokVec raw;
    TokVec exp;
    int expanded;
} Arg;

typedef Vec(Arg) ArgVec;

typedef struct Found {
    const char *path;
    const char *name; /* embedded header name */
    const char *key;  /* identity */
    int builtin;
    int index;
    int system;
} Found;

typedef struct PPVal {
    uint64_t v;
    int is_unsigned;
} PPVal;

typedef struct IfParser {
    Token **toks;
    size_t n;
    size_t pos;
    const Token *hash;
    int depth;
} IfParser;

static struct {
    const Options *opt;
    unsigned lexflags;
    int asm_mode;
    Map macros;
    Map pushed; /* #pragma push_macro: name -> MacroStack */
    Map files;  /* identity -> FileInfo */
    Vec(SearchDir) chain;
    Vec(Cond) conds;
    PPFile *file;
    int depth;
    Ctx main;
    int collecting;
    int expand_depth;
    int counter;
    const char *date;
    const char *time;
    const char *base_file;
    /* dependencies */
    StrVec deps;
    Map dep_set;
    int main_dep; /* deps[0] is the main file */
    /* -E printer */
    FILE *out;
    const char *out_file;
    int out_line;
    int col; /* characters on the current output line */
    const Token *prev;
    /* interned names */
    const char *n_defined;
    const char *n_va_args;
    const char *n_has_include;
    const char *n_has_include_next;
} pp;

static Token eof_tok = {.kind = TK_EOF, .file = "", .text = ""};

static void directive(Token *hash);
static Token *ctx_next(Ctx *c);
static int leave_file(void);
static void print_marker(int line, const char *file, const char *flags);

/* ---- tokens and hide sets ---- */

static int is_punct(const Token *t, int p)
{
    return t->kind == TK_PUNCT && t->punct == p;
}

static int is_directive_start(const Token *t)
{
    return (t->flags & TF_BOL) && is_punct(t, P_HASH);
}

static Token *copy_token(const Token *t)
{
    Token *c = arena_alloc(&tu_arena, sizeof *c);
    *c = *t;
    return c;
}

/* A token made by the preprocessor, placed where `at` is. */
static Token *new_token_at(TokenKind kind, const char *text, const Token *at)
{
    Token *t = arena_alloc(&tu_arena, sizeof *t);
    t->kind = kind;
    t->text = intern_cstr(text);
    t->len = strlen(text);
    t->file = at->file;
    t->line = at->line;
    t->col = at->col;
    t->flags = at->flags & TF_SPACE;
    return t;
}

static int hs_contains(const Hideset *hs, const char *name)
{
    for (; hs; hs = hs->next)
        if (hs->name == name)
            return 1;
    return 0;
}

static const Hideset *hs_add(const Hideset *hs, const char *name)
{
    if (hs_contains(hs, name))
        return hs;
    Hideset *n = arena_alloc(&tu_arena, sizeof *n);
    n->name = name;
    n->next = hs;
    return n;
}

static const Hideset *hs_union(const Hideset *a, const Hideset *b)
{
    if (!a)
        return b;
    for (; b; b = b->next)
        a = hs_add(a, b->name);
    return a;
}

static const Hideset *hs_intersect(const Hideset *a, const Hideset *b)
{
    const Hideset *r = NULL;
    for (; a; a = a->next)
        if (hs_contains(b, a->name))
            r = hs_add(r, a->name);
    return r;
}

static void push_tokens(Ctx *c, Token **v, size_t n)
{
    for (size_t i = n; i-- > 0;)
        vec_push(&c->stack, v[i]);
}

/* "..." with the characters \ and " escaped. */
static const char *quote_string(const char *s)
{
    StrBuf sb = {0};
    sb_putc(&sb, '"');
    for (; *s; s++) {
        if (*s == '"' || *s == '\\')
            sb_putc(&sb, '\\');
        sb_putc(&sb, *s);
    }
    sb_putc(&sb, '"');
    const char *r = intern(sb.data, sb.len);
    sb_free(&sb);
    return r;
}

static Macro *find_macro(const Token *t)
{
    return map_get(&pp.macros, t->text, t->len);
}

/* ---- files and search paths ---- */

static int is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static char *join_path(const char *dir, const char *name)
{
    size_t n = strlen(dir);
    if (n == 0)
        return xstrdup(name);
    if (dir[n - 1] == '/')
        return format("%s%s", dir, name);
    return format("%s/%s", dir, name);
}

/* Directory part of a path: "" for the current directory. Interned, so it
 * lives for the whole run without an owner. */
static const char *dir_of(const char *path)
{
    const char *slash = strrchr(path, '/');
    if (!slash)
        return "";
    if (slash == path)
        return "/";
    return intern(path, (size_t)(slash - path));
}

/* Interns a heap string made by format() and frees it. */
static const char *intern_owned(char *s)
{
    const char *r = intern_cstr(s);
    free(s);
    return r;
}

/* Whether `a` and `b` name the same existing directory. */
static int same_dir(const char *a, const char *b)
{
    struct stat sa, sb;
    return stat(a, &sa) == 0 && stat(b, &sb) == 0 && S_ISDIR(sa.st_mode) &&
           sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

/* As with other cc drivers, an -I directory that is also a system directory
 * (a fixed one, unless -nostdinc, or an -isystem one) is not searched as a
 * user directory: it keeps its place and its system status further down the
 * chain. Programs pass -I/usr/include through tools such as tclConfig.sh;
 * taking it as a user directory would put the glibc headers before the
 * embedded ones and make <sys/cdefs.h> a user header, whose definition of
 * __attribute__ would then stand (see find_include and the handling of
 * __attribute__ in system headers). */
static int is_system_dir(const Options *opt, const char *dir)
{
    for (size_t i = 0; i < opt->system_dirs.len; i++)
        if (same_dir(dir, opt->system_dirs.data[i]))
            return 1;
    if (opt->nostdinc)
        return 0;
    static const char *const fixed[] = {"/usr/local/include", "/usr/include/x86_64-linux-gnu",
                                        "/usr/include"};
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++)
        if (same_dir(dir, fixed[i]))
            return 1;
    return 0;
}

static void build_search_chain(const Options *opt)
{
    for (size_t i = 0; i < opt->include_dirs.len; i++)
        if (!is_system_dir(opt, opt->include_dirs.data[i]))
            vec_push(&pp.chain, ((SearchDir){opt->include_dirs.data[i], 0, 0}));
    if (!opt->nostdinc)
        vec_push(&pp.chain, ((SearchDir){NULL, 1, 0}));
    for (size_t i = 0; i < opt->system_dirs.len; i++)
        vec_push(&pp.chain, ((SearchDir){opt->system_dirs.data[i], 1, 0}));
    if (!opt->nostdinc) {
        vec_push(&pp.chain, ((SearchDir){"/usr/local/include", 1, 1}));
        if (is_dir("/usr/include/x86_64-linux-gnu"))
            vec_push(&pp.chain, ((SearchDir){"/usr/include/x86_64-linux-gnu", 1, 1}));
        vec_push(&pp.chain, ((SearchDir){"/usr/include", 1, 1}));
    }
    for (size_t i = 0; i < opt->after_dirs.len; i++)
        vec_push(&pp.chain, ((SearchDir){opt->after_dirs.data[i], 1, 0}));
}

/* Whether an absolute path lies in one of the system directories. */
static int in_system_dir(const char *path)
{
    for (size_t i = 0; i < pp.chain.len; i++) {
        const char *d = pp.chain.data[i].dir;
        if (!d || !pp.chain.data[i].system)
            continue;
        size_t n = strlen(d);
        if (n && strncmp(path, d, n) == 0 && (path[n] == '/' || d[n - 1] == '/'))
            return 1;
    }
    return 0;
}

static int try_path(const char *dir, const char *name, int index, int system, Found *fd)
{
    if (!dir) {
        if (!builtin_header(name, NULL))
            return 0;
        fd->path = intern_owned(format("%s/%s", BUILTIN_INCLUDE_DIR, name));
        fd->name = name;
        fd->key = fd->path;
        fd->builtin = 1;
        fd->index = index;
        fd->system = 1;
        return 1;
    }
    char *path = join_path(dir, name);
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        free(path);
        return 0;
    }
    fd->path = intern_owned(path);
    fd->name = name;
    fd->key = intern_owned(format("%llu:%llu", (unsigned long long)st.st_dev,
                                  (unsigned long long)st.st_ino));
    fd->builtin = 0;
    fd->index = index;
    fd->system = system;
    return 1;
}

/* Search order of vault/CONTRACT.md, section 2.3. */
static int find_include(const char *name, int angled, int next, Found *fd)
{
    memset(fd, 0, sizeof *fd);
    if (name[0] == '/')
        return try_path("", name, -1, in_system_dir(name), fd);
    size_t start = 0;
    PPFile *f = pp.file;
    if (next && f->search_index >= 0) {
        start = (size_t)f->search_index + 1;
    } else if (!angled) {
        if (f->dir && try_path(f->dir, name, -1, f->system, fd))
            return 1;
        for (size_t i = 0; i < pp.opt->quote_dirs.len; i++)
            if (try_path(pp.opt->quote_dirs.data[i], name, -1, 0, fd))
                return 1;
    }
    for (size_t i = start; i < pp.chain.len; i++)
        if (try_path(pp.chain.data[i].dir, name, (int)i, pp.chain.data[i].system, fd))
            return 1;
    return 0;
}

static FileInfo *file_info(const char *key)
{
    FileInfo *info = map_get(&pp.files, key, strlen(key));
    if (!info) {
        info = xcalloc(1, sizeof *info);
        const char *k = intern_cstr(key);
        map_put(&pp.files, k, strlen(k), info);
    }
    return info;
}

static int dep_user_only(void)
{
    return pp.opt->dep_mode == DEP_ONLY_USER || pp.opt->dep_mode == DEP_SIDE_USER;
}

static void add_dep(const char *path, int system)
{
    if (pp.opt->dep_mode == DEP_NONE || (system && dep_user_only()))
        return;
    if (map_get(&pp.dep_set, path, strlen(path)))
        return;
    const char *p = intern_cstr(path);
    map_put(&pp.dep_set, p, strlen(p), (void *)p);
    vec_push(&pp.deps, p);
}

static PPFile *open_file(const char *path, const char *presumed, const char *dir,
                         const char *text, size_t len)
{
    PPFile *f = xcalloc(1, sizeof *f);
    f->parent = pp.file;
    f->path = path;
    f->dir = dir;
    f->search_index = -1;
    f->cond_base = pp.conds.len;
    f->guard_state = GUARD_START;
    f->lx = lex_open(presumed, text, len, pp.lexflags);
    pp.file = f;
    pp.depth++;
    return f;
}

static void include_file(const Token *hash, const char *name, int angled, int next)
{
    if (pp.depth >= MAX_INCLUDE_DEPTH)
        ERR(hash, "#include nested deeper than %d levels", MAX_INCLUDE_DEPTH);
    Found fd;
    if (!find_include(name, angled, next, &fd))
        ERR(hash, "%s: No such file or directory", name);
    int system = fd.system || pp.file->system;
    if (!fd.builtin)
        add_dep(fd.path, system);
    FileInfo *info = file_info(fd.key);
    if (info->once)
        return;
    if (info->guard && map_get(&pp.macros, info->guard, strlen(info->guard)))
        return;

    PPFile *f;
    if (fd.builtin) {
        size_t len;
        const char *text = builtin_header(fd.name, &len);
        f = open_file(fd.path, fd.path, NULL, text, len);
    } else {
        size_t len;
        char *text = read_file(fd.path, &len);
        if (!text)
            ERR(hash, "%s: %s", fd.path, strerror(errno));
        f = open_file(fd.path, fd.path, dir_of(fd.path), text, len);
        free(text);
    }
    f->search_index = fd.index;
    f->system = system;
    f->info = info;
    if (pp.out)
        print_marker(1, lex_file(f->lx), system ? " 1 3" : " 1");
}

/* Leaves the current file at its end; returns 0 at the end of the main file. */
static int leave_file(void)
{
    PPFile *f = pp.file;
    if (pp.conds.len > f->cond_base)
        ERR(vec_last(&pp.conds).tok, "unterminated conditional directive");
    if (f->guard_state == GUARD_CLOSED && f->info)
        f->info->guard = f->guard_name;
    if (!f->parent)
        return 0;
    PPFile *p = f->parent;
    pp.file = p;
    pp.depth--;
    if (pp.out) {
        if (f->cmdline)
            print_marker(lex_line(p->lx), lex_file(p->lx), "");
        else
            print_marker(lex_line(p->lx), lex_file(p->lx), p->system ? " 2 3" : " 2");
    }
    lex_close(f->lx);
    free(f);
    return 1;
}

/* ---- reading tokens ---- */

/* Next token of the include stack. Directives run here unless
 * `directives` is 0, in which case their '#' is returned. */
static Token *read_file_token(int directives)
{
    for (;;) {
        PPFile *f = pp.file;
        Token *t = lex_next(f->lx);
        if (t->kind == TK_EOF) {
            if (pp.collecting || !leave_file())
                return t;
            continue;
        }
        if (t->kind == TK_NEWLINE)
            return t;
        if (is_directive_start(t)) {
            if (!directives)
                return t;
            directive(t);
            /* A #pragma left a token to pass on. */
            if (pp.main.stack.len)
                return vec_pop(&pp.main.stack);
            continue;
        }
        if (f->guard_state != GUARD_INSIDE)
            f->guard_state = GUARD_NONE;
        if (f->system)
            t->flags |= TF_SYSTEM;
        return t;
    }
}

static Token *ctx_raw(Ctx *c, int directives)
{
    for (;;) {
        if (c->stack.len) {
            Token *t = vec_pop(&c->stack);
            if (c->files && directives && is_directive_start(t)) {
                directive(t);
                continue;
            }
            return t;
        }
        if (!c->files)
            return &eof_tok;
        return read_file_token(directives);
    }
}

/* ---- macro expansion ---- */

/* Looks past new-lines for the '(' of a function-like macro call. */
static int peek_lparen(Ctx *c)
{
    for (;;) {
        Token *t = ctx_raw(c, 0);
        if (t->kind == TK_NEWLINE)
            continue;
        if (is_punct(t, P_LPAREN))
            return 1;
        vec_push(&c->stack, t);
        return 0;
    }
}

/* Reads the arguments of a call up to its ')' (returned). */
static Token *collect_args(Ctx *c, const Macro *m, const Token *name, ArgVec *args)
{
    Arg cur = {0};
    int depth = 0;
    int space = 0;
    Token *t = NULL;
    if (c->files)
        pp.collecting++;
    for (;;) {
        t = ctx_raw(c, 1);
        if (t->kind == TK_EOF)
            ERR(name, "unterminated argument list invoking macro '%s'", m->name);
        if (t->kind == TK_NEWLINE) {
            space = 1;
            continue;
        }
        if (space) {
            t = copy_token(t);
            t->flags |= TF_SPACE;
            space = 0;
        }
        if (is_punct(t, P_LPAREN)) {
            depth++;
        } else if (is_punct(t, P_RPAREN)) {
            if (depth == 0)
                break;
            depth--;
        } else if (is_punct(t, P_COMMA) && depth == 0 &&
                   !(m->variadic && (int)args->len == m->nparams - 1)) {
            vec_push(args, cur);
            cur = (Arg){0};
            continue;
        }
        vec_push(&cur.raw, t);
    }
    vec_push(args, cur);
    if (c->files)
        pp.collecting--;

    int n = (int)args->len;
    if (m->nparams == 0) {
        if (n > 1 || args->data[0].raw.len)
            ERR(name, "macro '%s' passed %d arguments, but takes just 0", m->name, n);
    } else if (n < m->nparams) {
        if (m->variadic && n == m->nparams - 1)
            vec_push(args, ((Arg){0})); /* no variable arguments at all */
        else
            ERR(name, "macro '%s' requires %d arguments, but only %d given", m->name,
                m->nparams - m->variadic, n);
    } else if (n > m->nparams) {
        ERR(name, "macro '%s' passed %d arguments, but takes just %d", m->name, n, m->nparams);
    }
    return t;
}

/* An argument fully macro-expanded on its own (C11 6.10.3.1). */
static TokVec *expanded_arg(const Ctx *parent, Arg *a, const Token *at)
{
    if (a->expanded)
        return &a->exp;
    if (++pp.expand_depth > MAX_EXPANSION_DEPTH)
        ERR(at, "macro calls nested deeper than %d levels in arguments", MAX_EXPANSION_DEPTH);
    Ctx c = {0};
    c.in_if = parent->in_if;
    push_tokens(&c, a->raw.data, a->raw.len);
    for (;;) {
        Token *t = ctx_next(&c);
        if (t->kind == TK_EOF)
            break;
        vec_push(&a->exp, t);
    }
    vec_free(&c.stack);
    a->expanded = 1;
    pp.expand_depth--;
    return &a->exp;
}

/* The # operator (C11 6.10.3.2). */
static Token *stringize(const TokVec *arg, const Token *at)
{
    StrBuf sb = {0};
    sb_putc(&sb, '"');
    for (size_t i = 0; i < arg->len; i++) {
        const Token *t = arg->data[i];
        if (i > 0 && (t->flags & TF_SPACE))
            sb_putc(&sb, ' ');
        if (t->kind == TK_STRING || t->kind == TK_CHAR) {
            for (size_t j = 0; j < t->len; j++) {
                if (t->text[j] == '"' || t->text[j] == '\\')
                    sb_putc(&sb, '\\');
                sb_putc(&sb, t->text[j]);
            }
        } else {
            sb_append(&sb, t->text, t->len);
        }
    }
    sb_putc(&sb, '"');
    Token *r = new_token_at(TK_STRING, sb_cstr(&sb), at);
    sb_free(&sb);
    return r;
}

static Token *placemarker(const Token *at)
{
    return new_token_at(TK_PLACEMARKER, "", at);
}

/* The ## operator (C11 6.10.3.3). */
static Token *paste(const Token *lhs, const Token *rhs)
{
    if (lhs->kind == TK_PLACEMARKER) {
        Token *r = copy_token(rhs);
        r->flags = (r->flags & ~(unsigned)TF_SPACE) | (lhs->flags & TF_SPACE);
        return r;
    }
    if (rhs->kind == TK_PLACEMARKER)
        return copy_token(lhs);
    StrBuf sb = {0};
    sb_append(&sb, lhs->text, lhs->len);
    sb_append(&sb, rhs->text, rhs->len);
    Token *r = NULL;
    int comment = lhs->len && lhs->text[lhs->len - 1] == '/' && rhs->len &&
                  (rhs->text[0] == '/' || rhs->text[0] == '*');
    if (comment || !lex_single(sb.data, sb.len, pp.lexflags, &r))
        ERR(lhs, "pasting \"%s\" and \"%s\" does not give a valid preprocessing token",
            lhs->text, rhs->text);
    sb_free(&sb);
    r->file = lhs->file;
    r->line = lhs->line;
    r->col = lhs->col;
    r->flags = lhs->flags & TF_SPACE;
    r->hideset = NULL;
    return r;
}

static void push_arg_tokens(TokVec *out, const TokVec *v, const Token *param)
{
    if (v->len == 0)
        return;
    Token *first = copy_token(v->data[0]);
    first->flags = (first->flags & ~(unsigned)TF_SPACE) | (param->flags & TF_SPACE);
    vec_push(out, first);
    for (size_t k = 1; k < v->len; k++)
        vec_push(out, v->data[k]);
}

/* Replacement list of `m` with arguments substituted, # and ## applied,
 * hide set `hs` added and the location of the call (C11 6.10.3.1-3). */
static TokVec subst(const Ctx *c, const Macro *m, ArgVec *args, const Hideset *hs,
                    const Token *origin)
{
    TokVec out = {0};
    Token **body = m->body;
    size_t n = m->nbody;
    int fn = m->kind == MK_FUNCTION;
    for (size_t i = 0; i < n; i++) {
        Token *t = body[i];
        if (fn && is_punct(t, P_HASH) && i + 1 < n && (body[i + 1]->flags & TF_PARAM)) {
            vec_push(&out, stringize(&args->data[body[i + 1]->punct].raw, t));
            i++;
            continue;
        }
        if (is_punct(t, P_HASHHASH) && i + 1 < n && out.len > 0) {
            Token *u = body[++i];
            TokVec rhs = {0};
            if (fn && is_punct(u, P_HASH) && i + 1 < n && (body[i + 1]->flags & TF_PARAM)) {
                i++;
                vec_push(&rhs, stringize(&args->data[body[i]->punct].raw, u));
            } else if (u->flags & TF_PARAM) {
                Arg *a = &args->data[u->punct];
                if (m->variadic && u->punct == m->nparams - 1 && i >= 2 &&
                    is_punct(body[i - 2], P_COMMA) && !(body[i - 2]->flags & TF_PARAM)) {
                    /* GNU: `, ## __VA_ARGS__` drops the comma when there are
                     * no variable arguments. */
                    if (a->raw.len == 0)
                        out.len--;
                    else
                        push_arg_tokens(&out, &a->raw, u);
                    continue;
                }
                if (a->raw.len == 0)
                    vec_push(&rhs, placemarker(u));
                else
                    push_arg_tokens(&rhs, &a->raw, u);
            } else {
                vec_push(&rhs, u);
            }
            Token *lhs = vec_pop(&out);
            vec_push(&out, paste(lhs, rhs.data[0]));
            for (size_t k = 1; k < rhs.len; k++)
                vec_push(&out, rhs.data[k]);
            vec_free(&rhs);
            continue;
        }
        if (t->flags & TF_PARAM) {
            Arg *a = &args->data[t->punct];
            if (i + 1 < n && is_punct(body[i + 1], P_HASHHASH)) {
                if (a->raw.len == 0)
                    vec_push(&out, placemarker(t));
                else
                    push_arg_tokens(&out, &a->raw, t);
            } else {
                push_arg_tokens(&out, expanded_arg(c, a, origin), t);
            }
            continue;
        }
        vec_push(&out, t);
    }

    TokVec res = {0};
    for (size_t i = 0; i < out.len; i++) {
        if (out.data[i]->kind == TK_PLACEMARKER)
            continue;
        Token *u = copy_token(out.data[i]);
        u->hideset = hs_union(u->hideset, hs);
        u->file = origin->file;
        u->line = origin->line;
        u->col = origin->col;
        u->flags &= ~(unsigned)(TF_BOL | TF_PARAM);
        vec_push(&res, u);
    }
    if (res.len)
        res.data[0]->flags = (res.data[0]->flags & ~(unsigned)TF_SPACE) | (origin->flags & TF_SPACE);
    vec_free(&out);
    return res;
}

static Token *do_pragma(const char *text, const Token *at);

/* _Pragma ( string-literal ) (C11 6.10.9). */
static void pragma_operator(Ctx *c, const Token *t)
{
    Token *lp = ctx_next(c);
    if (!is_punct(lp, P_LPAREN))
        ERR(t, "_Pragma takes a parenthesized string literal");
    Token *s = ctx_next(c);
    if (s->kind != TK_STRING || !(s->text[0] == '"' || (s->text[0] == 'L' && s->text[1] == '"')))
        ERR(t, "_Pragma takes a parenthesized string literal");
    Token *rp = ctx_next(c);
    if (!is_punct(rp, P_RPAREN))
        ERR(t, "_Pragma takes a parenthesized string literal");
    StrBuf sb = {0};
    const char *p = s->text + (s->text[0] == 'L') + 1;
    const char *end = s->text + s->len - 1;
    for (; p < end; p++) {
        if (*p == '\\' && (p[1] == '"' || p[1] == '\\'))
            p++;
        sb_putc(&sb, *p);
    }
    Token *r = do_pragma(sb_cstr(&sb), t);
    sb_free(&sb);
    if (r)
        vec_push(&c->stack, r);
}

/* Replaces the macro name `t`; returns 0 if it is a function-like macro
 * not followed by '('. */
static int expand_macro(Ctx *c, Token *t, const Macro *m)
{
    Token *r = NULL;
    switch (m->kind) {
    case MK_OBJECT: {
        TokVec out = subst(c, m, NULL, hs_add(t->hideset, m->name), t);
        push_tokens(c, out.data, out.len);
        vec_free(&out);
        return 1;
    }
    case MK_FUNCTION: {
        if (!peek_lparen(c))
            return 0;
        ArgVec args = {0};
        Token *rparen = collect_args(c, m, t, &args);
        const Hideset *hs = hs_add(hs_intersect(t->hideset, rparen->hideset), m->name);
        TokVec out = subst(c, m, &args, hs, t);
        push_tokens(c, out.data, out.len);
        vec_free(&out);
        for (size_t i = 0; i < args.len; i++) {
            vec_free(&args.data[i].raw);
            vec_free(&args.data[i].exp);
        }
        vec_free(&args);
        return 1;
    }
    case MK_FILE:
        r = new_token_at(TK_STRING, quote_string(t->file), t);
        break;
    case MK_LINE: {
        char buf[32];
        snprintf(buf, sizeof buf, "%d", t->line);
        r = new_token_at(TK_NUMBER, buf, t);
        break;
    }
    case MK_DATE:
        r = new_token_at(TK_STRING, pp.date, t);
        break;
    case MK_TIME:
        r = new_token_at(TK_STRING, pp.time, t);
        break;
    case MK_COUNTER: {
        char buf[32];
        snprintf(buf, sizeof buf, "%d", pp.counter++);
        r = new_token_at(TK_NUMBER, buf, t);
        break;
    }
    case MK_INCLUDE_LEVEL: {
        char buf[32];
        snprintf(buf, sizeof buf, "%d", pp.depth > 0 ? pp.depth - 1 : 0);
        r = new_token_at(TK_NUMBER, buf, t);
        break;
    }
    case MK_BASE_FILE:
        r = new_token_at(TK_STRING, quote_string(pp.base_file), t);
        break;
    case MK_PRAGMA:
        pragma_operator(c, t);
        return 1;
    case MK_HAS_INCLUDE:
    default:
        ERR(t, "\"%s\" used outside of a preprocessing directive", t->text);
    }
    vec_push(&c->stack, r);
    return 1;
}

static Token *eval_defined(Ctx *c, const Token *t)
{
    Token *u = ctx_raw(c, 0);
    int paren = is_punct(u, P_LPAREN);
    if (paren)
        u = ctx_raw(c, 0);
    if (u->kind != TK_IDENT)
        ERR(t, "operator \"defined\" requires an identifier");
    if (paren && !is_punct(ctx_raw(c, 0), P_RPAREN))
        ERR(t, "missing ')' after \"defined\"");
    return new_token_at(TK_NUMBER, find_macro(u) ? "1" : "0", t);
}

/* The name of a header from tokens: "..." or < ... >. */
static int header_from_tokens(Token **v, size_t n, const char **name, int *angled)
{
    if (n == 1 && (v[0]->kind == TK_HEADER_NAME ||
                   (v[0]->kind == TK_STRING && v[0]->text[0] == '"'))) {
        *name = intern(v[0]->text + 1, v[0]->len - 2);
        *angled = v[0]->text[0] == '<';
        return 1;
    }
    if (n >= 2 && is_punct(v[0], P_LT) && is_punct(v[n - 1], P_GT)) {
        StrBuf sb = {0};
        for (size_t i = 1; i + 1 < n; i++) {
            if (i > 1 && (v[i]->flags & TF_SPACE))
                sb_putc(&sb, ' ');
            sb_append(&sb, v[i]->text, v[i]->len);
        }
        *name = intern(sb.data ? sb.data : "", sb.len);
        *angled = 1;
        sb_free(&sb);
        return 1;
    }
    return 0;
}

static Token *eval_has_include(Ctx *c, const Token *t)
{
    int next = t->text == pp.n_has_include_next;
    if (!is_punct(ctx_raw(c, 0), P_LPAREN))
        ERR(t, "missing '(' after \"%s\"", t->text);
    TokVec v = {0};
    Token *h = ctx_raw(c, 0);
    if (h->kind == TK_HEADER_NAME || (h->kind == TK_STRING && h->text[0] == '"')) {
        vec_push(&v, h);
    } else {
        vec_push(&c->stack, h);
        Token *u = ctx_next(c);
        vec_push(&v, u);
        if (is_punct(u, P_LT)) {
            do {
                u = ctx_next(c);
                if (u->kind == TK_EOF)
                    ERR(t, "missing '>' in the operand of \"%s\"", t->text);
                vec_push(&v, u);
            } while (!is_punct(u, P_GT));
        }
    }
    const char *name = "";
    int angled = 0;
    if (!header_from_tokens(v.data, v.len, &name, &angled) || !*name)
        ERR(t, "operator \"%s\" requires a header name", t->text);
    vec_free(&v);
    if (!is_punct(ctx_next(c), P_RPAREN))
        ERR(t, "missing ')' after the operand of \"%s\"", t->text);
    Found fd;
    return new_token_at(TK_NUMBER, find_include(name, angled, next, &fd) ? "1" : "0", t);
}

/* Next token of `c` after macro expansion. */
static Token *ctx_next(Ctx *c)
{
    for (;;) {
        Token *t = ctx_raw(c, 1);
        if (t->kind == TK_NEWLINE)
            continue;
        if (t->kind != TK_IDENT || (t->flags & TF_NOEXPAND))
            return t;
        if (c->in_if) {
            if (t->text == pp.n_defined)
                return eval_defined(c, t);
            if (t->text == pp.n_has_include || t->text == pp.n_has_include_next)
                return eval_has_include(c, t);
        }
        Macro *m = find_macro(t);
        if (!m)
            return t;
        if (hs_contains(t->hideset, m->name)) {
            Token *u = copy_token(t);
            u->flags |= TF_NOEXPAND;
            return u;
        }
        if (!expand_macro(c, t, m))
            return t;
    }
}

/* ---- directives ---- */

/* Tokens up to the end of the directive line. With `has_include`, a header
 * name is read after `__has_include (`. */
static TokVec read_line(Lexer *lx, int has_include)
{
    TokVec v = {0};
    for (;;) {
        Token *t = lex_next(lx);
        if (t->kind == TK_NEWLINE || t->kind == TK_EOF)
            break;
        vec_push(&v, t);
        if (has_include && is_punct(t, P_LPAREN) && v.len >= 2) {
            Token *p = v.data[v.len - 2];
            if (p->text == pp.n_has_include || p->text == pp.n_has_include_next) {
                Token *h = lex_header_name(lx);
                if (h)
                    vec_push(&v, h);
            }
        }
    }
    return v;
}

static TokVec expand_line(TokVec *line, int in_if)
{
    Ctx c = {0};
    c.in_if = in_if;
    push_tokens(&c, line->data, line->len);
    TokVec out = {0};
    for (;;) {
        Token *t = ctx_next(&c);
        if (t->kind == TK_EOF)
            break;
        vec_push(&out, t);
    }
    vec_free(&c.stack);
    return out;
}

static void expect_end(Lexer *lx, const char *what)
{
    Token *t = lex_next(lx);
    if (t->kind != TK_NEWLINE && t->kind != TK_EOF)
        ERR(t, "extra tokens at end of #%s directive", what);
}

static void check_macro_name(const Token *t, const char *what)
{
    if (t->kind == TK_NEWLINE || t->kind == TK_EOF)
        ERR(t, "no macro name given in #%s directive", what);
    if (t->kind != TK_IDENT)
        ERR(t, "macro names must be identifiers");
    if (t->text == pp.n_defined)
        ERR(t, "\"defined\" cannot be used as a macro name");
    if (t->text == pp.n_va_args)
        ERR(t, "__VA_ARGS__ can only appear in the expansion of a variadic macro");
}

static int param_index(const Macro *m, const Token *t)
{
    if (t->kind != TK_IDENT)
        return -1;
    for (int i = 0; i < m->nparams; i++)
        if (m->params[i] == t->text)
            return i;
    return -1;
}

static void parse_params(Lexer *lx, Macro *m)
{
    Vec(const char *) params = {0};
    for (;;) {
        Token *p = lex_next(lx);
        if (params.len == 0 && !m->variadic && is_punct(p, P_RPAREN))
            break;
        if (is_punct(p, P_ELLIPSIS)) {
            vec_push(&params, pp.n_va_args);
            m->variadic = 1;
            if (!is_punct(lex_next(lx), P_RPAREN))
                ERR(p, "missing ')' after \"...\" in macro parameter list");
            break;
        }
        if (p->kind == TK_NEWLINE || p->kind == TK_EOF)
            ERR(p, "missing ')' in macro parameter list");
        if (p->kind != TK_IDENT)
            ERR(p, "expected parameter name, found \"%s\"", p->text);
        if (p->text == pp.n_va_args)
            ERR(p, "__VA_ARGS__ can not be used as a parameter name");
        for (size_t i = 0; i < params.len; i++)
            if (params.data[i] == p->text)
                ERR(p, "duplicate macro parameter \"%s\"", p->text);
        vec_push(&params, p->text);
        Token *q = lex_next(lx);
        if (is_punct(q, P_ELLIPSIS)) {
            m->variadic = 1; /* GNU named variable arguments: `name...` */
            if (!is_punct(lex_next(lx), P_RPAREN))
                ERR(q, "missing ')' after \"...\" in macro parameter list");
            break;
        }
        if (is_punct(q, P_RPAREN))
            break;
        if (q->kind == TK_NEWLINE || q->kind == TK_EOF)
            ERR(q, "missing ')' in macro parameter list");
        if (!is_punct(q, P_COMMA))
            ERR(q, "expected ',' or ')' in macro parameter list, found \"%s\"", q->text);
    }
    m->params = params.data;
    m->nparams = (int)params.len;
}

/* Same definition in the sense of C11 6.10.3p2. */
static int macro_equal(const Macro *a, const Macro *b)
{
    if (a->kind != b->kind || a->nparams != b->nparams || a->variadic != b->variadic ||
        a->nbody != b->nbody)
        return 0;
    for (int i = 0; i < a->nparams; i++)
        if (a->params[i] != b->params[i])
            return 0;
    for (size_t i = 0; i < a->nbody; i++) {
        const Token *x = a->body[i], *y = b->body[i];
        if (x->text != y->text)
            return 0;
        if (i > 0 && (x->flags & TF_SPACE) != (y->flags & TF_SPACE))
            return 0;
    }
    return 1;
}

static void do_define(Lexer *lx)
{
    Token *name = lex_next(lx);
    check_macro_name(name, "define");
    Macro *m = arena_alloc(&tu_arena, sizeof *m);
    m->name = name->text;
    Token *t = lex_next(lx);
    if (is_punct(t, P_LPAREN) && !(t->flags & TF_SPACE)) {
        m->kind = MK_FUNCTION;
        parse_params(lx, m);
        t = lex_next(lx);
    } else {
        m->kind = MK_OBJECT;
        if (t->kind != TK_NEWLINE && t->kind != TK_EOF && !(t->flags & TF_SPACE))
            ERR(t, "missing whitespace after the macro name");
    }
    int va_ok = m->variadic && m->params[m->nparams - 1] == pp.n_va_args;
    TokVec body = {0};
    for (; t->kind != TK_NEWLINE && t->kind != TK_EOF; t = lex_next(lx)) {
        int idx = m->kind == MK_FUNCTION ? param_index(m, t) : -1;
        if (t->kind == TK_IDENT && t->text == pp.n_va_args && !va_ok)
            ERR(t, "__VA_ARGS__ can only appear in the expansion of a variadic macro");
        if (idx >= 0) {
            t = copy_token(t);
            t->flags |= TF_PARAM;
            t->punct = idx;
        }
        vec_push(&body, t);
    }
    if (body.len) {
        Token *first = copy_token(body.data[0]);
        first->flags &= ~(unsigned)TF_SPACE;
        body.data[0] = first;
        if (is_punct(body.data[0], P_HASHHASH))
            ERR(body.data[0], "'##' cannot appear at either end of a macro expansion");
        if (is_punct(vec_last(&body), P_HASHHASH))
            ERR(vec_last(&body), "'##' cannot appear at either end of a macro expansion");
    }
    if (m->kind == MK_FUNCTION && !pp.asm_mode) {
        for (size_t i = 0; i < body.len; i++)
            if (is_punct(body.data[i], P_HASH) &&
                !(i + 1 < body.len && (body.data[i + 1]->flags & TF_PARAM)))
                ERR(body.data[i], "'#' is not followed by a macro parameter");
    }
    m->body = body.data;
    m->nbody = body.len;

    /* Without __GNUC__, the glibc's <sys/cdefs.h> defines __attribute__(x)
     * and __extension__ away. cincel keeps both as keywords (CONTRACT 2.1),
     * so the attributes of the system headers (such as the packed struct
     * epoll_event) and of the program after them keep their effect. The
     * names are reserved (C11 7.1.3), so ignoring the definition is
     * allowed; a program's own definition outside system headers stands. */
    if (pp.file->system &&
        (!strcmp(name->text, "__attribute__") || !strcmp(name->text, "__extension__")))
        return;

    Macro *old = find_macro(name);
    if (old) {
        if (old->kind != MK_OBJECT && old->kind != MK_FUNCTION)
            warning_at(name->file, name->line, name->col, "redefining builtin macro \"%s\"",
                       name->text);
        else if (!macro_equal(old, m) && !pp.file->system)
            /* In a system header the new definition replaces the old one
             * without a word, as in gcc: <readline/chardefs.h> defines
             * CHAR_MAX as 127 when <limits.h> has not been read yet. */
            ERR(name, "\"%s\" redefined with a different definition", name->text);
    }
    map_put(&pp.macros, m->name, name->len, m);
}

static void do_undef(Lexer *lx)
{
    Token *name = lex_next(lx);
    check_macro_name(name, "undef");
    expect_end(lx, "undef");
    Macro *m = find_macro(name);
    if (m && m->kind != MK_OBJECT && m->kind != MK_FUNCTION)
        warning_at(name->file, name->line, name->col, "undefining builtin macro \"%s\"",
                   name->text);
    map_remove(&pp.macros, name->text, name->len);
}

static void include_directive(Token *hash, Lexer *lx, int next)
{
    const char *what = next ? "include_next" : "include";
    const char *name = "";
    int angled = 0;
    Token *h = lex_header_name(lx);
    if (h) {
        expect_end(lx, what);
        header_from_tokens(&h, 1, &name, &angled);
    } else {
        TokVec line = read_line(lx, 0);
        TokVec ex = expand_line(&line, 0);
        if (!header_from_tokens(ex.data, ex.len, &name, &angled))
            ERR(hash, "#%s expects \"FILENAME\" or <FILENAME>", what);
        vec_free(&line);
        vec_free(&ex);
    }
    if (!*name)
        ERR(hash, "empty filename in #%s", what);
    include_file(hash, name, angled, next);
}

/* ---- #if expressions (C11 6.10.1) ---- */

static int64_t to_signed(uint64_t x)
{
    return x <= (uint64_t)INT64_MAX ? (int64_t)x : -(int64_t)(~x) - 1;
}

static int digit_value(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static PPVal number_value(const Token *t)
{
    const char *s = t->text;
    const char *p = s;
    int base = 10;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    } else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) {
        base = 2;
        p += 2;
    } else if (p[0] == '0') {
        base = 8;
    }
    int is_float = strchr(s, '.') != NULL;
    for (const char *q = p; *q; q++) {
        if (base == 16 && (*q == 'p' || *q == 'P'))
            is_float = 1;
        if (base == 10 && (*q == 'e' || *q == 'E'))
            is_float = 1;
    }
    if (is_float)
        ERR(t, "floating constant in preprocessor expression");

    const char *digits = p;
    uint64_t v = 0;
    int overflow = 0;
    for (;; p++) {
        int d = digit_value((unsigned char)*p);
        if (d < 0 || d >= base)
            break;
        if (v > (UINT64_MAX - (uint64_t)d) / (uint64_t)base)
            overflow = 1;
        v = v * (uint64_t)base + (uint64_t)d;
    }
    if (base == 8 && (*p == '8' || *p == '9'))
        ERR(t, "invalid digit \"%c\" in octal constant", *p);
    if (p == digits)
        ERR(t, "invalid integer constant \"%s\"", s);

    int u = 0, l = 0;
    const char *q = p;
    for (;;) {
        if ((*q == 'u' || *q == 'U') && !u) {
            u = 1;
            q++;
        } else if ((*q == 'l' || *q == 'L') && !l) {
            l = 1;
            q += q[1] == q[0] ? 2 : 1;
        } else {
            break;
        }
    }
    if (*q)
        ERR(t, "invalid suffix \"%s\" on integer constant", p);
    if (overflow)
        ERR(t, "integer constant is too large for its type");
    return (PPVal){v, u || v > (uint64_t)INT64_MAX};
}

static Token *ip_peek(const IfParser *p)
{
    return p->pos < p->n ? p->toks[p->pos] : NULL;
}

static const Token *ip_where(const IfParser *p)
{
    Token *t = ip_peek(p);
    return t ? t : p->hash;
}

static int ip_accept(IfParser *p, int punct)
{
    Token *t = ip_peek(p);
    if (t && is_punct(t, punct)) {
        p->pos++;
        return 1;
    }
    return 0;
}

static PPVal if_cond(IfParser *p, int eval);
static PPVal if_unary(IfParser *p, int eval);

static PPVal if_expr(IfParser *p, int eval)
{
    PPVal v = if_cond(p, eval);
    while (ip_accept(p, P_COMMA))
        v = if_cond(p, eval);
    return v;
}

static PPVal if_primary(IfParser *p, int eval)
{
    Token *t = ip_peek(p);
    if (!t)
        ERR(p->hash, "expected value in expression");
    p->pos++;
    if (is_punct(t, P_LPAREN)) {
        PPVal v = if_expr(p, eval);
        if (!ip_accept(p, P_RPAREN))
            ERR(ip_where(p), "missing ')' in expression");
        return v;
    }
    if (t->kind == TK_NUMBER)
        return number_value(t);
    if (t->kind == TK_CHAR) {
        int uns;
        int64_t v = lex_char_value(t, &uns);
        return (PPVal){(uint64_t)v, uns};
    }
    if (t->kind == TK_IDENT)
        return (PPVal){0, 0}; /* C11 6.10.1p4: remaining identifiers are 0 */
    ERR(t, "token \"%s\" is not valid in preprocessor expressions", t->text);
}

static PPVal if_unary(IfParser *p, int eval)
{
    Token *t = ip_peek(p);
    if (!t)
        ERR(p->hash, "expected value in expression");
    if (++p->depth > MAX_IF_DEPTH)
        ERR(t, "#if expression nested deeper than %d levels", MAX_IF_DEPTH);
    PPVal r;
    if (t->kind == TK_PUNCT && (t->punct == P_PLUS || t->punct == P_MINUS ||
                                t->punct == P_TILDE || t->punct == P_NOT)) {
        p->pos++;
        PPVal v = if_unary(p, eval);
        switch (t->punct) {
        case P_PLUS: r = v; break;
        case P_MINUS: r = (PPVal){0 - v.v, v.is_unsigned}; break;
        case P_TILDE: r = (PPVal){~v.v, v.is_unsigned}; break;
        default: r = (PPVal){v.v == 0, 0}; break;
        }
    } else {
        r = if_primary(p, eval);
    }
    p->depth--;
    return r;
}

static int binary_prec(const Token *t)
{
    if (!t || t->kind != TK_PUNCT)
        return -1;
    switch (t->punct) {
    case P_OROR: return 1;
    case P_ANDAND: return 2;
    case P_OR: return 3;
    case P_XOR: return 4;
    case P_AMP: return 5;
    case P_EQ: case P_NE: return 6;
    case P_LT: case P_GT: case P_LE: case P_GE: return 7;
    case P_SHL: case P_SHR: return 8;
    case P_PLUS: case P_MINUS: return 9;
    case P_STAR: case P_SLASH: case P_PERCENT: return 10;
    default: return -1;
    }
}

static PPVal shift(int left, PPVal a, PPVal b)
{
    int64_t cnt;
    if (b.is_unsigned)
        cnt = b.v > 64 ? 64 : (int64_t)b.v;
    else
        cnt = to_signed(b.v);
    if (cnt < 0) {
        left = !left;
        cnt = cnt < -64 ? 64 : -cnt;
    }
    uint64_t v;
    if (left)
        v = cnt >= 64 ? 0 : a.v << cnt;
    else if (a.is_unsigned || to_signed(a.v) >= 0)
        v = cnt >= 64 ? 0 : a.v >> cnt;
    else
        v = cnt >= 64 ? UINT64_MAX : ~(~a.v >> cnt); /* arithmetic shift */
    return (PPVal){v, a.is_unsigned};
}

static PPVal binary_op(const Token *op, PPVal a, PPVal b, int eval)
{
    int u = a.is_unsigned || b.is_unsigned;
    uint64_t x = a.v, y = b.v;
    int64_t sx = to_signed(x), sy = to_signed(y);
    switch (op->punct) {
    case P_STAR: return (PPVal){x * y, u};
    case P_SLASH:
    case P_PERCENT: {
        int div = op->punct == P_SLASH;
        if (y == 0) {
            if (eval)
                ERR(op, "division by zero in #if");
            return (PPVal){0, u};
        }
        if (u)
            return (PPVal){div ? x / y : x % y, 1};
        if (sx == INT64_MIN && sy == -1)
            return (PPVal){div ? x : 0, 0};
        return (PPVal){(uint64_t)(div ? sx / sy : sx % sy), 0};
    }
    case P_PLUS: return (PPVal){x + y, u};
    case P_MINUS: return (PPVal){x - y, u};
    case P_SHL: return shift(1, a, b);
    case P_SHR: return shift(0, a, b);
    case P_LT: return (PPVal){u ? x < y : sx < sy, 0};
    case P_GT: return (PPVal){u ? x > y : sx > sy, 0};
    case P_LE: return (PPVal){u ? x <= y : sx <= sy, 0};
    case P_GE: return (PPVal){u ? x >= y : sx >= sy, 0};
    case P_EQ: return (PPVal){x == y, 0};
    case P_NE: return (PPVal){x != y, 0};
    case P_AMP: return (PPVal){x & y, u};
    case P_XOR: return (PPVal){x ^ y, u};
    case P_OR: return (PPVal){x | y, u};
    default: UNREACHABLE();
    }
}

static PPVal if_binary(IfParser *p, int eval, int min_prec)
{
    PPVal lhs = if_unary(p, eval);
    for (;;) {
        Token *op = ip_peek(p);
        int prec = binary_prec(op);
        if (prec < 0 || prec < min_prec)
            return lhs;
        p->pos++;
        if (op->punct == P_OROR) {
            PPVal r = if_binary(p, eval && !lhs.v, prec + 1);
            lhs = (PPVal){lhs.v || r.v, 0};
        } else if (op->punct == P_ANDAND) {
            PPVal r = if_binary(p, eval && lhs.v, prec + 1);
            lhs = (PPVal){lhs.v && r.v, 0};
        } else {
            PPVal r = if_binary(p, eval, prec + 1);
            lhs = binary_op(op, lhs, r, eval);
        }
    }
}

static PPVal if_cond(IfParser *p, int eval)
{
    PPVal c = if_binary(p, eval, 1);
    if (!ip_accept(p, P_QUESTION))
        return c;
    int take = c.v != 0;
    PPVal a = if_expr(p, eval && take);
    if (!ip_accept(p, P_COLON))
        ERR(ip_where(p), "'?' without following ':'");
    PPVal b = if_cond(p, eval && !take);
    PPVal r = take ? a : b;
    r.is_unsigned = a.is_unsigned || b.is_unsigned;
    return r;
}

static int eval_if(const Token *hash, Lexer *lx, const char *what)
{
    TokVec line = read_line(lx, 1);
    if (line.len == 0)
        ERR(hash, "#%s with no expression", what);
    TokVec ex = expand_line(&line, 1);
    if (ex.len == 0)
        ERR(hash, "#%s with no expression", what);
    IfParser ip = {ex.data, ex.len, 0, hash, 0};
    PPVal v = if_cond(&ip, 1);
    if (ip.pos < ip.n)
        ERR(ip.toks[ip.pos], "missing binary operator before token \"%s\"", ip.toks[ip.pos]->text);
    vec_free(&line);
    vec_free(&ex);
    return v.v != 0;
}

/* ---- conditional inclusion ---- */

static void pop_cond(void)
{
    PPFile *f = pp.file;
    if (f->guard_state == GUARD_INSIDE && pp.conds.len - 1 == f->guard_cond)
        f->guard_state = GUARD_CLOSED;
    pp.conds.len--;
}

/* #else or #elif on the include guard's conditional: not a guard after all. */
static void guard_branch(void)
{
    PPFile *f = pp.file;
    if (f->guard_state == GUARD_INSIDE && pp.conds.len - 1 == f->guard_cond)
        f->guard_state = GUARD_NONE;
}

/* Skips the groups of the innermost conditional until one is taken or
 * its #endif is reached. */
static void skip_group(void)
{
    Lexer *lx = pp.file->lx;
    size_t idx = pp.conds.len - 1;
    int depth = 0;
    lex_set_skipping(lx, 1);
    for (;;) {
        Token *t = lex_next(lx);
        if (t->kind == TK_EOF)
            ERR(pp.conds.data[idx].tok, "unterminated conditional directive");
        if (t->kind == TK_NEWLINE)
            continue;
        if (!is_directive_start(t)) {
            lex_skip_line(lx);
            continue;
        }
        Token *d = lex_next(lx);
        if (d->kind == TK_NEWLINE)
            continue;
        if (d->kind != TK_IDENT) {
            lex_skip_line(lx);
            continue;
        }
        const char *s = d->text;
        if (!strcmp(s, "if") || !strcmp(s, "ifdef") || !strcmp(s, "ifndef")) {
            depth++;
            lex_skip_line(lx);
            continue;
        }
        if (!strcmp(s, "endif")) {
            if (depth > 0) {
                depth--;
                lex_skip_line(lx);
                continue;
            }
            lex_set_skipping(lx, 0);
            expect_end(lx, "endif");
            pop_cond();
            return;
        }
        int is_else = !strcmp(s, "else");
        if (depth > 0 || (!is_else && strcmp(s, "elif") != 0)) {
            lex_skip_line(lx);
            continue;
        }
        if (pp.conds.data[idx].else_seen)
            ERR(t, "#%s after #else", s);
        guard_branch();
        if (is_else) {
            lex_set_skipping(lx, 0);
            expect_end(lx, "else");
            pp.conds.data[idx].else_seen = 1;
            if (!pp.conds.data[idx].taken) {
                pp.conds.data[idx].taken = 1;
                return;
            }
            lex_set_skipping(lx, 1);
            continue;
        }
        if (pp.conds.data[idx].taken) {
            lex_skip_line(lx);
            continue;
        }
        lex_set_skipping(lx, 0);
        if (eval_if(t, lx, "elif")) {
            pp.conds.data[idx].taken = 1;
            return;
        }
        lex_set_skipping(lx, 1);
    }
}

static void push_cond(Token *hash, int value)
{
    vec_push(&pp.conds, ((Cond){hash, value, 0}));
    if (!value)
        skip_group();
}

static void do_ifdef(Token *hash, Lexer *lx, int negate, int guard_first)
{
    const char *what = negate ? "ifndef" : "ifdef";
    Token *name = lex_next(lx);
    check_macro_name(name, what);
    expect_end(lx, what);
    int value = (find_macro(name) != NULL) != negate;
    if (negate && guard_first) {
        PPFile *f = pp.file;
        f->guard_state = GUARD_INSIDE;
        f->guard_name = name->text;
        f->guard_cond = pp.conds.len;
    }
    push_cond(hash, value);
}

/* #elif or #else reached in a group that was taken. */
static void do_else(Token *hash, Lexer *lx, int is_else)
{
    const char *what = is_else ? "else" : "elif";
    if (pp.conds.len <= pp.file->cond_base)
        ERR(hash, "#%s without #if", what);
    Cond *c = &vec_last(&pp.conds);
    if (c->else_seen)
        ERR(hash, "#%s after #else", what);
    if (is_else) {
        expect_end(lx, what);
        c->else_seen = 1;
    } else {
        lex_skip_line(lx); /* not evaluated: a group was already taken */
    }
    guard_branch();
    c->taken = 1;
    skip_group();
}

static void do_endif(Token *hash, Lexer *lx)
{
    if (pp.conds.len <= pp.file->cond_base)
        ERR(hash, "#endif without #if");
    expect_end(lx, "endif");
    pop_cond();
}

/* ---- #line ---- */

static void line_directive(Token *hash, Token *num)
{
    Lexer *lx = pp.file->lx;
    TokVec toks = {0};
    int marker = num != NULL; /* GNU form: # 33 "file" flags */
    if (marker) {
        TokVec rest = read_line(lx, 0);
        vec_push(&toks, num);
        for (size_t i = 0; i < rest.len; i++)
            vec_push(&toks, rest.data[i]);
        vec_free(&rest);
    } else {
        TokVec line = read_line(lx, 0);
        toks = expand_line(&line, 0);
        vec_free(&line);
    }
    if (toks.len == 0)
        ERR(hash, "#line directive requires a simple digit sequence");
    Token *n = toks.data[0];
    long long v = 0;
    for (size_t i = 0; i < n->len; i++) {
        if (n->kind != TK_NUMBER || n->text[i] < '0' || n->text[i] > '9')
            ERR(n, "\"%s\" after #line is not a positive integer", n->text);
        v = v * 10 + (n->text[i] - '0');
        if (v > 2147483647)
            ERR(n, "line number out of range");
    }
    const char *file = NULL;
    if (toks.len >= 2) {
        Token *s = toks.data[1];
        if (s->kind != TK_STRING || s->text[0] != '"')
            ERR(s, "invalid filename \"%s\"", s->text);
        StrBuf sb = {0};
        for (size_t i = 1; i + 1 < s->len; i++) {
            if (s->text[i] == '\\' && i + 2 < s->len)
                i++;
            sb_putc(&sb, s->text[i]);
        }
        file = intern(sb.data ? sb.data : "", sb.len);
        sb_free(&sb);
        if (toks.len > 2 && !marker)
            ERR(toks.data[2], "extra tokens at end of #line directive");
    }
    vec_free(&toks);
    lex_set_presumed(lx, file, (int)v);
}

/* ---- #pragma ---- */

static void push_pop_macro(Lexer *lx, int push)
{
    Token *lp = lex_next(lx), *s = lex_next(lx), *rp = lex_next(lx);
    if (!is_punct(lp, P_LPAREN) || s->kind != TK_STRING || s->text[0] != '"' ||
        !is_punct(rp, P_RPAREN))
        return;
    const char *name = intern(s->text + 1, s->len - 2);
    size_t len = s->len - 2;
    MacroStack *st = map_get(&pp.pushed, name, len);
    if (!st) {
        st = xcalloc(1, sizeof *st);
        map_put(&pp.pushed, name, len, st);
    }
    if (push) {
        vec_push(st, (Macro *)map_get(&pp.macros, name, len));
    } else if (st->len) {
        Macro *m = vec_pop(st);
        if (m)
            map_put(&pp.macros, name, len, m);
        else
            map_remove(&pp.macros, name, len);
    }
}

/* Runs a pragma; returns the token to pass on, or NULL if it is consumed. */
static Token *do_pragma(const char *text, const Token *at)
{
    Lexer *lx = lex_open(at->file, text, strlen(text), pp.lexflags);
    lex_set_skipping(lx, 1);
    Token *a = lex_next(lx);
    int keep = 1;
    if (a->kind == TK_IDENT && !strcmp(a->text, "once")) {
        if (pp.file->info)
            pp.file->info->once = 1;
        keep = 0;
    } else if (a->kind == TK_IDENT && !strcmp(a->text, "GCC")) {
        Token *b = lex_next(lx);
        if (b->kind == TK_IDENT && !strcmp(b->text, "system_header")) {
            pp.file->system = 1;
            keep = 0;
        }
    } else if (a->kind == TK_IDENT &&
               (!strcmp(a->text, "push_macro") || !strcmp(a->text, "pop_macro"))) {
        push_pop_macro(lx, a->text[1] == 'u');
    }
    lex_close(lx);
    if (!keep)
        return NULL;
    Token *p = new_token_at(TK_PRAGMA, text, at);
    p->flags = 0;
    return p;
}

/* ---- directive dispatch ---- */

static void directive(Token *hash)
{
    PPFile *f = pp.file;
    Lexer *lx = f->lx;
    int guard_first = f->guard_state == GUARD_START && pp.conds.len == f->cond_base;
    if (f->guard_state != GUARD_INSIDE)
        f->guard_state = GUARD_NONE;

    Token *t = lex_next(lx);
    if (t->kind == TK_NEWLINE || t->kind == TK_EOF)
        return; /* null directive */
    if (t->kind == TK_NUMBER) {
        line_directive(hash, t);
        return;
    }
    const char *d = t->kind == TK_IDENT ? t->text : "";
    if (!strcmp(d, "define")) {
        do_define(lx);
    } else if (!strcmp(d, "undef")) {
        do_undef(lx);
    } else if (!strcmp(d, "include")) {
        include_directive(hash, lx, 0);
    } else if (!strcmp(d, "include_next")) {
        include_directive(hash, lx, 1);
    } else if (!strcmp(d, "if")) {
        push_cond(hash, eval_if(hash, lx, "if"));
    } else if (!strcmp(d, "ifdef")) {
        do_ifdef(hash, lx, 0, 0);
    } else if (!strcmp(d, "ifndef")) {
        do_ifdef(hash, lx, 1, guard_first);
    } else if (!strcmp(d, "elif")) {
        do_else(hash, lx, 0);
    } else if (!strcmp(d, "else")) {
        do_else(hash, lx, 1);
    } else if (!strcmp(d, "endif")) {
        do_endif(hash, lx);
    } else if (!strcmp(d, "line")) {
        line_directive(hash, NULL);
    } else if (!strcmp(d, "error")) {
        ERR(hash, "#error %s", lex_rest_of_line(lx));
    } else if (!strcmp(d, "warning")) {
        const char *msg = lex_rest_of_line(lx);
        warning_at(hash->file, hash->line, hash->col, "#warning %s", msg);
    } else if (!strcmp(d, "pragma")) {
        Token *p = do_pragma(lex_rest_of_line(lx), hash);
        if (p)
            vec_push(&pp.main.stack, p);
    } else if (!strcmp(d, "ident") || !strcmp(d, "sccs")) {
        lex_skip_line(lx);
    } else if (pp.asm_mode) {
        lex_skip_line(lx); /* an assembler comment such as `# text` */
    } else {
        ERR(t, "invalid preprocessing directive #%s", t->text);
    }
}

/* ---- -E printer ---- */

static void put_file_name(FILE *f, const char *s)
{
    for (; *s; s++) {
        if (*s == '"' || *s == '\\')
            putc('\\', f);
        putc(*s, f);
    }
}

static void print_marker(int line, const char *file, const char *flags)
{
    if (pp.col)
        putc('\n', pp.out);
    fprintf(pp.out, "# %d \"", line);
    put_file_name(pp.out, file);
    fprintf(pp.out, "\"%s\n", flags);
    pp.out_file = file;
    pp.out_line = line;
    pp.col = 0;
    pp.prev = NULL;
}

static int is_idchar(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '$' || c >= 0x80;
}

/* Whether printing `b` right after `a` would lex differently. */
static int needs_space(const Token *a, const Token *b)
{
    if (!a->len || !b->len)
        return 0;
    unsigned char x = (unsigned char)a->text[a->len - 1];
    unsigned char y = (unsigned char)b->text[0];
    if (a->kind == TK_IDENT || a->kind == TK_NUMBER) {
        if (is_idchar(y) || b->kind == TK_STRING || b->kind == TK_CHAR)
            return 1;
        return a->kind == TK_NUMBER &&
               (y == '.' || ((y == '+' || y == '-') &&
                             (x == 'e' || x == 'E' || x == 'p' || x == 'P')));
    }
    if (x == '.' && (y == '.' || (y >= '0' && y <= '9')))
        return 1;
    if (x == '/' && (y == '/' || y == '*'))
        return 1;
    if (a->kind == TK_PUNCT && b->kind == TK_PUNCT) {
        char buf[8];
        size_t m = b->len < 3 ? b->len : 3;
        memcpy(buf, a->text, a->len);
        memcpy(buf + a->len, b->text, m);
        buf[a->len + m] = '\0';
        return lex_punct(buf, NULL) > a->len;
    }
    return a->kind == TK_OTHER && x == '\\' && (y == 'u' || y == 'U');
}

static void print_token(const Token *t)
{
    if (t->file != pp.out_file || t->line < pp.out_line || t->line > pp.out_line + MARKER_GAP) {
        print_marker(t->line, t->file, "");
    } else {
        while (pp.out_line < t->line) {
            putc('\n', pp.out);
            pp.out_line++;
            pp.col = 0;
            pp.prev = NULL;
        }
    }
    if (t->kind == TK_PRAGMA) {
        if (pp.col) {
            putc('\n', pp.out);
            pp.out_line++;
        }
        fprintf(pp.out, "#pragma %s\n", t->text);
        pp.out_line++;
        pp.col = 0;
        pp.prev = NULL;
        return;
    }
    if (pp.col && ((t->flags & TF_SPACE) || (pp.prev && needs_space(pp.prev, t)))) {
        putc(' ', pp.out);
        pp.col++;
    }
    fwrite(t->text, 1, t->len, pp.out);
    pp.col += (int)t->len + 1;
    pp.prev = t;
}

/* ---- set-up ---- */

static void add_builtin(const char *name, MacroKind kind)
{
    Macro *m = arena_alloc(&tu_arena, sizeof *m);
    m->name = intern_cstr(name);
    m->kind = kind;
    map_put(&pp.macros, m->name, strlen(m->name), m);
}

/* vault/CONTRACT.md, section 2.2. */
static void predefine(StrBuf *sb, LangStd std)
{
    static const char *const fixed[] = {
        "__STDC__ 1",
        "__STDC_HOSTED__ 1",
        "__STDC_NO_ATOMICS__ 1",
        "__STDC_NO_COMPLEX__ 1",
        "__STDC_UTF_16__ 1",
        "__STDC_UTF_32__ 1",
        "__x86_64__ 1",
        "__x86_64 1",
        "__amd64__ 1",
        "__amd64 1",
        "__linux__ 1",
        "__linux 1",
        "__unix__ 1",
        "__unix 1",
        "__gnu_linux__ 1",
        "__ELF__ 1",
        "__LP64__ 1",
        "_LP64 1",
        "__CHAR_BIT__ 8",
        "__SIZEOF_SHORT__ 2",
        "__SIZEOF_INT__ 4",
        "__SIZEOF_LONG__ 8",
        "__SIZEOF_LONG_LONG__ 8",
        "__SIZEOF_POINTER__ 8",
        "__SIZEOF_FLOAT__ 4",
        "__SIZEOF_DOUBLE__ 8",
        "__SIZEOF_LONG_DOUBLE__ 16",
        "__SIZEOF_SIZE_T__ 8",
        "__SIZEOF_WCHAR_T__ 4",
        "__SIZEOF_WINT_T__ 4",
        "__SIZEOF_PTRDIFF_T__ 8",
        /* Beyond the list of 2.2, the types and limits that gcc and clang
         * predefine: the glibc 2.44 headers name __SIZE_TYPE__ directly
         * (openat2 in <bits/fcntl-linux.h>, <glob.h>), and so do
         * gcc.c-torture and other programs. */
        "__SIZE_TYPE__ unsigned long",
        "__PTRDIFF_TYPE__ long",
        "__WCHAR_TYPE__ int",
        "__WINT_TYPE__ unsigned int",
        "__INTMAX_TYPE__ long",
        "__UINTMAX_TYPE__ unsigned long",
        "__INTPTR_TYPE__ long",
        "__UINTPTR_TYPE__ unsigned long",
        "__CHAR16_TYPE__ unsigned short",
        "__CHAR32_TYPE__ unsigned int",
        "__INT8_TYPE__ signed char",
        "__INT16_TYPE__ short",
        "__INT32_TYPE__ int",
        "__INT64_TYPE__ long",
        "__UINT8_TYPE__ unsigned char",
        "__UINT16_TYPE__ unsigned short",
        "__UINT32_TYPE__ unsigned int",
        "__UINT64_TYPE__ unsigned long",
        "__SCHAR_MAX__ 0x7f",
        "__SHRT_MAX__ 0x7fff",
        "__INT_MAX__ 0x7fffffff",
        "__LONG_MAX__ 0x7fffffffffffffffL",
        "__LONG_LONG_MAX__ 0x7fffffffffffffffLL",
        "__WCHAR_MAX__ 0x7fffffff",
        "__WCHAR_MIN__ (-0x7fffffff - 1)",
        "__SIZE_MAX__ 0xffffffffffffffffUL",
        "__PTRDIFF_MAX__ 0x7fffffffffffffffL",
        "__INTMAX_MAX__ 0x7fffffffffffffffL",
        "__UINTMAX_MAX__ 0xffffffffffffffffUL",
        "__INTPTR_MAX__ 0x7fffffffffffffffL",
        "__UINTPTR_MAX__ 0xffffffffffffffffUL",
        "__FLT_RADIX__ 2",
        "__FLT_MANT_DIG__ 24",
        "__DBL_MANT_DIG__ 53",
        "__LDBL_MANT_DIG__ 64",
        "__FLT_DIG__ 6",
        "__DBL_DIG__ 15",
        "__LDBL_DIG__ 18",
        "__FLT_MIN_EXP__ (-125)",
        "__DBL_MIN_EXP__ (-1021)",
        "__LDBL_MIN_EXP__ (-16381)",
        "__FLT_MAX_EXP__ 128",
        "__DBL_MAX_EXP__ 1024",
        "__LDBL_MAX_EXP__ 16384",
        "__FLT_MAX__ 3.40282346638528859811704183484516925e+38F",
        "__DBL_MAX__ ((double)1.79769313486231570814527423731704357e+308L)",
        "__LDBL_MAX__ 1.18973149535723176502126385303097021e+4932L",
        "__FLT_MIN__ 1.17549435082228750796873653722224568e-38F",
        "__DBL_MIN__ ((double)2.22507385850720138309023271733240406e-308L)",
        "__LDBL_MIN__ 3.36210314311209350626267781732175260e-4932L",
        "__FLT_EPSILON__ 1.19209289550781250000000000000000000e-7F",
        "__DBL_EPSILON__ ((double)2.22044604925031308084726333618164062e-16L)",
        "__LDBL_EPSILON__ 1.08420217248550443400745280086994171e-19L",
        "__FLT_DENORM_MIN__ 1.40129846432481707092372958328991613e-45F",
        "__DBL_DENORM_MIN__ ((double)4.94065645841246544176568792868221372e-324L)",
        "__LDBL_DENORM_MIN__ 3.64519953188247460252840593361941982e-4951L",
        "__ORDER_LITTLE_ENDIAN__ 1234",
        "__ORDER_BIG_ENDIAN__ 4321",
        "__BYTE_ORDER__ __ORDER_LITTLE_ENDIAN__",
        "__CINCEL__ 1",
        "__GCC_IEC_559 2",
        "__GCC_IEC_559_COMPLEX 0",
    };
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++)
        sb_printf(sb, "#define %s\n", fixed[i]);
    switch (std) {
    case STD_C99:
    case STD_GNU99:
        sb_puts(sb, "#define __STDC_VERSION__ 199901L\n");
        break;
    case STD_C11:
    case STD_GNU11:
        sb_puts(sb, "#define __STDC_VERSION__ 201112L\n");
        break;
    case STD_C17:
    case STD_GNU17:
        sb_puts(sb, "#define __STDC_VERSION__ 201710L\n");
        break;
    default:
        break; /* C89 and C90 have no __STDC_VERSION__ */
    }
}

static void set_date_time(void)
{
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    pp.date = "\"Jan  1 1970\"";
    pp.time = "\"00:00:00\"";
    const char *env = getenv("SOURCE_DATE_EPOCH");
    if (!env || !*env)
        return;
    char *end;
    errno = 0;
    long long v = strtoll(env, &end, 10);
    if (errno || *end || v < 0)
        fatal("environment variable SOURCE_DATE_EPOCH must be a non-negative integer");
    time_t tt = (time_t)v;
    struct tm tm;
    if (!gmtime_r(&tt, &tm))
        fatal("environment variable SOURCE_DATE_EPOCH is out of range");
    char *d = format("\"%s %2d %d\"", months[tm.tm_mon], tm.tm_mday, tm.tm_year + 1900);
    char *t = format("\"%02d:%02d:%02d\"", tm.tm_hour, tm.tm_min, tm.tm_sec);
    pp.date = intern_cstr(d);
    pp.time = intern_cstr(t);
    free(d);
    free(t);
}

/* Text of the virtual <command-line> file: predefined macros, -D and -U in
 * order, then stdc-predef.h and the -include files. */
static char *command_line_text(const Options *opt, size_t *len)
{
    StrBuf sb = {0};
    predefine(&sb, opt->std);
    for (size_t i = 0; i < opt->macros.len; i++) {
        const MacroArg *a = &opt->macros.data[i];
        if (a->op == 'U') {
            sb_printf(&sb, "#undef %s\n", a->text);
            continue;
        }
        const char *eq = strchr(a->text, '=');
        if (eq)
            sb_printf(&sb, "#define %.*s %s\n", (int)(eq - a->text), a->text, eq + 1);
        else
            sb_printf(&sb, "#define %s 1\n", a->text);
    }
    if (!opt->nostdinc) {
        for (size_t i = 0; i < pp.chain.len; i++) {
            if (!pp.chain.data[i].standard)
                continue;
            char *path = join_path(pp.chain.data[i].dir, "stdc-predef.h");
            struct stat st;
            int found = stat(path, &st) == 0 && S_ISREG(st.st_mode);
            if (found)
                sb_printf(&sb, "#include \"%s\"\n", path);
            free(path);
            if (found)
                break;
        }
    }
    for (size_t i = 0; i < opt->preincludes.len; i++)
        sb_printf(&sb, "#include \"%s\"\n", opt->preincludes.data[i]);
    *len = sb.len;
    return sb_take(&sb);
}

/* Frees the heap state of the previous translation unit (none on the first
 * call), so that compiling several inputs in one run loses no memory. */
static void pp_release(void)
{
    while (pp.file) {
        PPFile *f = pp.file;
        pp.file = f->parent;
        lex_close(f->lx);
        free(f);
    }
    for (size_t i = 0; i < pp.pushed.len; i++)
        if (pp.pushed.entries[i].live) {
            MacroStack *st = pp.pushed.entries[i].value;
            vec_free(st);
            free(st);
        }
    for (size_t i = 0; i < pp.files.len; i++)
        if (pp.files.entries[i].live)
            free(pp.files.entries[i].value);
    map_free(&pp.macros);
    map_free(&pp.pushed);
    map_free(&pp.files);
    map_free(&pp.dep_set);
    vec_free(&pp.chain);
    vec_free(&pp.conds);
    vec_free(&pp.deps);
    vec_free(&pp.main.stack);
}

void pp_begin(const Options *opt, const char *input, int asm_mode, FILE *out)
{
    pp_release();
    memset(&pp, 0, sizeof pp);
    pp.opt = opt;
    pp.asm_mode = asm_mode;
    LangStd std = opt->std;
    if (std == STD_C89 || std == STD_C99 || std == STD_C11 || std == STD_C17)
        pp.lexflags |= LEX_TRIGRAPHS;
    if (std >= STD_C11)
        pp.lexflags |= LEX_UTF_PREFIXES;
    if (asm_mode)
        pp.lexflags |= LEX_ASM;
    pp.n_defined = intern_cstr("defined");
    pp.n_va_args = intern_cstr("__VA_ARGS__");
    pp.n_has_include = intern_cstr("__has_include");
    pp.n_has_include_next = intern_cstr("__has_include_next");
    pp.main.files = 1;
    pp.out = out;

    build_search_chain(opt);
    set_date_time();
    add_builtin("__FILE__", MK_FILE);
    add_builtin("__LINE__", MK_LINE);
    add_builtin("__DATE__", MK_DATE);
    add_builtin("__TIME__", MK_TIME);
    add_builtin("__COUNTER__", MK_COUNTER);
    add_builtin("__INCLUDE_LEVEL__", MK_INCLUDE_LEVEL);
    add_builtin("__BASE_FILE__", MK_BASE_FILE);
    add_builtin("_Pragma", MK_PRAGMA);
    add_builtin("__has_include", MK_HAS_INCLUDE);
    add_builtin("__has_include_next", MK_HAS_INCLUDE);

    /* The main file. */
    int is_stdin = strcmp(input, "-") == 0;
    const char *presumed = is_stdin ? "<stdin>" : input;
    size_t len;
    char *text = read_file(input, &len);
    if (!text)
        fatal("%s: %s", input, strerror(errno));
    PPFile *f = open_file(input, presumed, is_stdin ? "" : dir_of(input), text, len);
    free(text);
    pp.base_file = lex_file(f->lx);
    if (!is_stdin) {
        struct stat st;
        if (stat(input, &st) == 0)
            f->info = file_info(intern_owned(format("%llu:%llu", (unsigned long long)st.st_dev,
                                                    (unsigned long long)st.st_ino)));
        add_dep(input, 0);
        pp.main_dep = pp.deps.len == 1;
    }
    if (out)
        print_marker(1, pp.base_file, "");

    /* The virtual <command-line> file runs first. */
    text = command_line_text(opt, &len);
    PPFile *cl = open_file("<command-line>", "<command-line>", "", text, len);
    free(text);
    cl->cmdline = 1;
    if (out)
        print_marker(1, lex_file(cl->lx), "");
}

Token *pp_next(void)
{
    Token *t = ctx_next(&pp.main);
    if (!pp.asm_mode) {
        if (t->kind == TK_OTHER) {
            unsigned char c = (unsigned char)t->text[0];
            if (c >= 0x20 && c < 0x7F)
                ERR(t, "stray '%s' in program", t->text);
            ERR(t, "stray '\\%03o' in program", c);
        }
        if (t->kind == TK_CHAR || t->kind == TK_STRING)
            lex_check_literal(t);
    }
    return t;
}

void pp_run(void)
{
    for (;;) {
        Token *t = ctx_next(&pp.main);
        if (t->kind == TK_EOF)
            break;
        if (pp.out)
            print_token(t);
    }
    if (pp.out && pp.col)
        putc('\n', pp.out);
}

/* ---- dependencies ---- */

/* Quotes characters special to make, as -MQ does. */
static void make_quote(StrBuf *sb, const char *s)
{
    for (; *s; s++) {
        if (*s == '$')
            sb_putc(sb, '$');
        else if (*s == ' ' || *s == '\t' || *s == '#')
            sb_putc(sb, '\\');
        sb_putc(sb, *s);
    }
}

void pp_write_deps(const CompileJob *job)
{
    const Options *opt = pp.opt;
    StrBuf sb = {0};
    if (opt->dep_targets.len) {
        for (size_t i = 0; i < opt->dep_targets.len; i++) {
            if (i)
                sb_putc(&sb, ' ');
            if (opt->dep_targets.data[i].quote)
                make_quote(&sb, opt->dep_targets.data[i].name);
            else
                sb_puts(&sb, opt->dep_targets.data[i].name);
        }
    } else {
        make_quote(&sb, job->dep_target ? job->dep_target : "-");
    }
    sb_putc(&sb, ':');
    size_t col = sb.len;
    for (size_t i = 0; i < pp.deps.len; i++) {
        StrBuf q = {0};
        make_quote(&q, pp.deps.data[i]);
        if (col + 1 + q.len > 78 && col > 1) {
            sb_puts(&sb, " \\\n ");
            col = 1;
        } else {
            sb_putc(&sb, ' ');
            col++;
        }
        sb_append(&sb, q.data, q.len);
        col += q.len;
        sb_free(&q);
    }
    sb_putc(&sb, '\n');
    if (opt->dep_phony) {
        for (size_t i = pp.main_dep ? 1 : 0; i < pp.deps.len; i++) {
            sb_putc(&sb, '\n');
            make_quote(&sb, pp.deps.data[i]);
            sb_puts(&sb, ":\n");
        }
    }

    int to_stdout = !job->dep_file || strcmp(job->dep_file, "-") == 0;
    FILE *f = to_stdout ? stdout : fopen(job->dep_file, "w");
    if (!f)
        fatal("cannot open '%s': %s", job->dep_file, strerror(errno));
    fwrite(sb.data, 1, sb.len, f);
    if (to_stdout ? fflush(f) != 0 : fclose(f) != 0)
        fatal("cannot write '%s': %s", to_stdout ? "standard output" : job->dep_file,
              strerror(errno));
    sb_free(&sb);
}
