/* Translation phases 1 to 3 (C11 5.1.1.2): trigraphs, line splicing,
 * comments and preprocessing tokens (C11 6.4), with the physical line and
 * column of every token for diagnostics.
 *
 * Phases 1 and 2 run once over the whole file and produce a clean buffer
 * plus a list of the places where the clean text and the file disagree
 * (removed backslash-newlines and trigraphs); positions are computed from
 * that list only when a token is made, walking forward. */
#include "cincel.h"

#include <string.h>

typedef enum EventKind {
    EV_SPLICE,  /* a backslash-newline was removed before this character */
    EV_TRIGRAPH /* this character replaces a three-character trigraph */
} EventKind;

typedef struct PosEvent {
    size_t off;
    EventKind kind;
} PosEvent;

struct Lexer {
    const char *file; /* presumed file name, interned */
    int line_delta;   /* presumed line minus physical line */
    unsigned flags;   /* LEX_* */
    int skipping;
    char *buf; /* after phases 1 and 2; ends with '\n' and then NUL */
    size_t len;
    size_t pos;
    PosEvent *events;
    size_t nevents;
    /* Position cursor: the character at cur_off is at cur_line:cur_col. */
    size_t cur_off;
    size_t cur_ev;
    int cur_line;
    int cur_col;
    int bol;   /* no token yet on this line */
    int space; /* white space since the last token */
};

/* ---- phases 1 and 2 ---- */

static char trigraph(char c)
{
    switch (c) {
    case '=': return '#';
    case '(': return '[';
    case '/': return '\\';
    case ')': return ']';
    case '\'': return '^';
    case '<': return '{';
    case '!': return '|';
    case '>': return '}';
    case '-': return '~';
    default: return 0;
    }
}

static void clean(Lexer *lx, const char *src, size_t n)
{
    char *out = xmalloc(n + 2);
    Vec(PosEvent) ev = {0};
    int trigraphs = (lx->flags & LEX_TRIGRAPHS) != 0;
    size_t o = 0;
    size_t i = 0;
    while (i < n) {
        char c = src[i];
        size_t adv = 1;
        int trig = 0;
        if (c == '?' && trigraphs && i + 2 < n && src[i + 1] == '?' && trigraph(src[i + 2])) {
            c = trigraph(src[i + 2]);
            adv = 3;
            trig = 1;
        }
        if (c == '\\') {
            size_t j = i + adv;
            size_t nl = 0;
            if (j < n && src[j] == '\n')
                nl = 1;
            else if (j + 1 < n && src[j] == '\r' && src[j + 1] == '\n')
                nl = 2;
            if (nl) {
                vec_push(&ev, ((PosEvent){o, EV_SPLICE}));
                i = j + nl;
                continue;
            }
        } else if (c == '\r') {
            if (i + 1 < n && src[i + 1] == '\n') {
                i++; /* CR LF: keep the LF */
                continue;
            }
            c = '\n';
        }
        if (trig)
            vec_push(&ev, ((PosEvent){o, EV_TRIGRAPH}));
        out[o++] = c;
        i += adv;
    }
    if (o == 0 || out[o - 1] != '\n')
        out[o++] = '\n';
    out[o] = '\0';
    lx->buf = out;
    lx->len = o;
    lx->events = ev.data;
    lx->nevents = ev.len;
}

/* ---- positions ---- */

static void apply_splices(Lexer *lx)
{
    while (lx->cur_ev < lx->nevents && lx->events[lx->cur_ev].off == lx->cur_off &&
           lx->events[lx->cur_ev].kind == EV_SPLICE) {
        lx->cur_line++;
        lx->cur_col = 1;
        lx->cur_ev++;
    }
}

static void reset_position(Lexer *lx)
{
    lx->cur_off = 0;
    lx->cur_ev = 0;
    lx->cur_line = 1;
    lx->cur_col = 1;
    apply_splices(lx);
}

/* Physical line and column of the character at `off`. */
static void position(Lexer *lx, size_t off, int *line, int *col)
{
    if (off < lx->cur_off)
        reset_position(lx);
    while (lx->cur_off < off) {
        int width = 1;
        if (lx->cur_ev < lx->nevents && lx->events[lx->cur_ev].off == lx->cur_off &&
            lx->events[lx->cur_ev].kind == EV_TRIGRAPH) {
            width = 3;
            lx->cur_ev++;
        }
        if (lx->buf[lx->cur_off] == '\n') {
            lx->cur_line++;
            lx->cur_col = 1;
        } else {
            lx->cur_col += width;
        }
        lx->cur_off++;
        apply_splices(lx);
    }
    *line = lx->cur_line;
    *col = lx->cur_col;
}

static _Noreturn void lex_error(Lexer *lx, size_t off, const char *fmt, ...)
{
    int line, col;
    position(lx, off, &line, &col);
    StrBuf sb = {0};
    va_list ap;
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    error_at(lx->file, line + lx->line_delta, col, "%s", sb_cstr(&sb));
}

/* ---- opening ---- */

Lexer *lex_open(const char *file, const char *text, size_t len, unsigned flags)
{
    Lexer *lx = xcalloc(1, sizeof *lx);
    lx->file = intern_cstr(file);
    lx->flags = flags;
    clean(lx, text, len);
    lx->bol = 1;
    reset_position(lx);
    return lx;
}

void lex_close(Lexer *lx)
{
    if (!lx)
        return;
    free(lx->buf);
    free(lx->events);
    free(lx);
}

void lex_set_skipping(Lexer *lx, int on)
{
    lx->skipping = on;
}

void lex_set_presumed(Lexer *lx, const char *file, int next_line)
{
    int line, col;
    position(lx, lx->pos, &line, &col);
    lx->line_delta = next_line - line;
    if (file)
        lx->file = intern_cstr(file);
}

int lex_line(Lexer *lx)
{
    int line, col;
    position(lx, lx->pos, &line, &col);
    return line + lx->line_delta;
}

const char *lex_file(const Lexer *lx)
{
    return lx->file;
}

/* ---- characters ---- */

static int is_digit(int c)
{
    return c >= '0' && c <= '9';
}

static int hex_value(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Decodes one UTF-8 sequence; returns its length, or 0 if it is invalid. */
static size_t utf8_decode(const char *s, uint32_t *cp)
{
    static const uint32_t min_value[] = {0, 0, 0x80, 0x800, 0x10000};
    const unsigned char *u = (const unsigned char *)s;
    size_t n;
    uint32_t c;
    if (u[0] < 0x80) {
        *cp = u[0];
        return 1;
    } else if ((u[0] & 0xE0) == 0xC0) {
        n = 2;
        c = u[0] & 0x1F;
    } else if ((u[0] & 0xF0) == 0xE0) {
        n = 3;
        c = u[0] & 0x0F;
    } else if ((u[0] & 0xF8) == 0xF0) {
        n = 4;
        c = u[0] & 0x07;
    } else {
        return 0;
    }
    for (size_t i = 1; i < n; i++) {
        if ((u[i] & 0xC0) != 0x80)
            return 0;
        c = (c << 6) | (u[i] & 0x3F);
    }
    if (c < min_value[n] || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
        return 0;
    *cp = c;
    return n;
}

static size_t utf8_encode(uint32_t c, char *out)
{
    if (c < 0x80) {
        out[0] = (char)c;
        return 1;
    }
    if (c < 0x800) {
        out[0] = (char)(0xC0 | (c >> 6));
        out[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }
    if (c < 0x10000) {
        out[0] = (char)(0xE0 | (c >> 12));
        out[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (c >> 18));
    out[1] = (char)(0x80 | ((c >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((c >> 6) & 0x3F));
    out[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

/* Characters allowed in identifiers (C11 Annex D). */
static int ucn_allowed(uint32_t c, int first)
{
    static const uint32_t allowed[][2] = {
        {0x00A8, 0x00A8}, {0x00AA, 0x00AA}, {0x00AD, 0x00AD}, {0x00AF, 0x00AF},
        {0x00B2, 0x00B5}, {0x00B7, 0x00BA}, {0x00BC, 0x00BE}, {0x00C0, 0x00D6},
        {0x00D8, 0x00F6}, {0x00F8, 0x00FF}, {0x0100, 0x167F}, {0x1681, 0x180D},
        {0x180F, 0x1FFF}, {0x200B, 0x200D}, {0x202A, 0x202E}, {0x203F, 0x2040},
        {0x2054, 0x2054}, {0x2060, 0x206F}, {0x2070, 0x218F}, {0x2460, 0x24FF},
        {0x2776, 0x2793}, {0x2C00, 0x2DFF}, {0x2E80, 0x2FFF}, {0x3004, 0x3007},
        {0x3021, 0x302F}, {0x3031, 0x303F}, {0x3040, 0xD7FF}, {0xF900, 0xFD3D},
        {0xFD40, 0xFDCF}, {0xFDF0, 0xFE44}, {0xFE47, 0xFFFD},
    };
    static const uint32_t not_initial[][2] = {
        {0x0300, 0x036F}, {0x1DC0, 0x1DFF}, {0x20D0, 0x20FF}, {0xFE20, 0xFE2F},
    };
    int ok = 0;
    if (c >= 0x10000)
        ok = c <= 0xEFFFD && (c & 0xFFFF) <= 0xFFFD;
    for (size_t i = 0; !ok && i < sizeof allowed / sizeof allowed[0]; i++)
        ok = c >= allowed[i][0] && c <= allowed[i][1];
    if (!ok)
        return 0;
    if (first)
        for (size_t i = 0; i < sizeof not_initial / sizeof not_initial[0]; i++)
            if (c >= not_initial[i][0] && c <= not_initial[i][1])
                return 0;
    return 1;
}

static int ident_ascii(const Lexer *lx, int c, int first)
{
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_')
        return 1;
    if (c == '$')
        return !(lx->flags & LEX_ASM);
    return !first && is_digit(c);
}

/* Length of the identifier character at `p` (a letter, digit, universal
 * character name or UTF-8 sequence), or 0. */
static size_t ident_char_len(Lexer *lx, size_t p, int first)
{
    const char *b = lx->buf;
    unsigned char c = (unsigned char)b[p];
    if (c < 0x80) {
        if (ident_ascii(lx, c, first))
            return 1;
        if (c != '\\' || (b[p + 1] != 'u' && b[p + 1] != 'U'))
            return 0;
        int nd = b[p + 1] == 'u' ? 4 : 8;
        uint32_t v = 0;
        for (int i = 0; i < nd; i++) {
            int h = hex_value((unsigned char)b[p + 2 + (size_t)i]);
            if (h < 0)
                return 0;
            v = v * 16 + (uint32_t)h;
        }
        if (!ucn_allowed(v, first)) {
            if (!lx->skipping)
                lex_error(lx, p, "universal character %.*s is not valid %s an identifier", nd + 2,
                          b + p, first ? "at the start of" : "in");
            return 0;
        }
        return (size_t)nd + 2;
    }
    uint32_t cp;
    size_t n = utf8_decode(b + p, &cp);
    return n && ucn_allowed(cp, first) ? n : 0;
}

/* ---- tokens ---- */

static Token *new_token(Lexer *lx, TokenKind kind, size_t start, size_t end)
{
    Token *t = arena_alloc(&tu_arena, sizeof *t);
    int line, col;
    position(lx, start, &line, &col);
    t->kind = kind;
    t->text = intern(lx->buf + start, end - start);
    t->len = end - start;
    t->file = lx->file;
    t->line = line + lx->line_delta;
    t->col = col;
    t->flags = (lx->space ? TF_SPACE : 0u) | (lx->bol ? TF_BOL : 0u);
    lx->space = 0;
    lx->bol = 0;
    return t;
}

/* Skips white space other than new-line, and comments. */
static void skip_blank(Lexer *lx)
{
    const char *b = lx->buf;
    size_t p = lx->pos;
    while (p < lx->len) {
        char c = b[p];
        if (c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\r' || c == '\0') {
            p++;
            lx->space = 1;
        } else if (c == '/' && b[p + 1] == '*') {
            size_t q = p + 2;
            while (q + 1 < lx->len && !(b[q] == '*' && b[q + 1] == '/'))
                q++;
            if (q + 1 >= lx->len)
                lex_error(lx, p, "unterminated comment");
            p = q + 2;
            lx->space = 1;
        } else if (c == '/' && b[p + 1] == '/') {
            while (b[p] != '\n')
                p++;
            lx->space = 1;
        } else {
            break;
        }
    }
    lx->pos = p;
}

/* End of the character constant or string literal whose opening quote is
 * at `q`, or 0 if the line ends first. */
static size_t scan_quoted(const char *b, size_t q)
{
    char quote = b[q];
    size_t p = q + 1;
    while (b[p] != quote) {
        if (b[p] == '\n')
            return 0;
        if (b[p] == '\\' && b[p + 1] != '\n')
            p++;
        p++;
    }
    return p + 1;
}

static Token *lex_ident(Lexer *lx, size_t start)
{
    size_t p = start;
    size_t n;
    int has_ucn = 0;
    int first = 1;
    while ((n = ident_char_len(lx, p, first)) > 0) {
        if (lx->buf[p] == '\\')
            has_ucn = 1;
        p += n;
        first = 0;
    }
    Token *t = new_token(lx, TK_IDENT, start, p);
    lx->pos = p;
    if (has_ucn) {
        /* é and é name the same identifier: keep the UTF-8 form. */
        StrBuf sb = {0};
        for (size_t i = start; i < p;) {
            if (lx->buf[i] == '\\') {
                int nd = lx->buf[i + 1] == 'u' ? 4 : 8;
                uint32_t v = 0;
                for (int k = 0; k < nd; k++)
                    v = v * 16 + (uint32_t)hex_value((unsigned char)lx->buf[i + 2 + (size_t)k]);
                char enc[4];
                sb_append(&sb, enc, utf8_encode(v, enc));
                i += (size_t)nd + 2;
            } else {
                sb_putc(&sb, lx->buf[i++]);
            }
        }
        t->text = intern(sb.data, sb.len);
        t->len = sb.len;
        sb_free(&sb);
    }
    return t;
}

static size_t scan_number(Lexer *lx, size_t p)
{
    const char *b = lx->buf;
    p++;
    for (;;) {
        char c = b[p];
        char prev = b[p - 1];
        if ((c == '+' || c == '-') &&
            (prev == 'e' || prev == 'E' || prev == 'p' || prev == 'P')) {
            p++;
        } else if (c == '.' || is_digit(c)) {
            p++;
        } else {
            size_t n = ident_char_len(lx, p, 0);
            if (!n)
                break;
            p += n;
        }
    }
    return p;
}

typedef struct PunctDef {
    const char *s;
    int id;
    int digraph;
} PunctDef;

/* Longest first, so the first match is the longest. */
static const PunctDef punct_defs[] = {
    {"%:%:", P_HASHHASH, 1},
    {"...", P_ELLIPSIS, 0}, {"<<=", P_SHL_ASSIGN, 0}, {">>=", P_SHR_ASSIGN, 0},
    {"->", P_ARROW, 0}, {"++", P_INC, 0}, {"--", P_DEC, 0}, {"<<", P_SHL, 0},
    {">>", P_SHR, 0}, {"<=", P_LE, 0}, {">=", P_GE, 0}, {"==", P_EQ, 0},
    {"!=", P_NE, 0}, {"&&", P_ANDAND, 0}, {"||", P_OROR, 0}, {"*=", P_MUL_ASSIGN, 0},
    {"/=", P_DIV_ASSIGN, 0}, {"%=", P_MOD_ASSIGN, 0}, {"+=", P_ADD_ASSIGN, 0},
    {"-=", P_SUB_ASSIGN, 0}, {"&=", P_AND_ASSIGN, 0}, {"^=", P_XOR_ASSIGN, 0},
    {"|=", P_OR_ASSIGN, 0}, {"##", P_HASHHASH, 0},
    {"<:", P_LBRACKET, 1}, {":>", P_RBRACKET, 1}, {"<%", P_LBRACE, 1},
    {"%>", P_RBRACE, 1}, {"%:", P_HASH, 1},
    {"[", P_LBRACKET, 0}, {"]", P_RBRACKET, 0}, {"(", P_LPAREN, 0}, {")", P_RPAREN, 0},
    {"{", P_LBRACE, 0}, {"}", P_RBRACE, 0}, {".", P_DOT, 0}, {"&", P_AMP, 0},
    {"*", P_STAR, 0}, {"+", P_PLUS, 0}, {"-", P_MINUS, 0}, {"~", P_TILDE, 0},
    {"!", P_NOT, 0}, {"/", P_SLASH, 0}, {"%", P_PERCENT, 0}, {"<", P_LT, 0},
    {">", P_GT, 0}, {"^", P_XOR, 0}, {"|", P_OR, 0}, {"?", P_QUESTION, 0},
    {":", P_COLON, 0}, {";", P_SEMI, 0}, {"=", P_ASSIGN, 0}, {",", P_COMMA, 0},
    {"#", P_HASH, 0},
};

static const PunctDef *match_punct(const char *s)
{
    for (size_t i = 0; i < sizeof punct_defs / sizeof punct_defs[0]; i++) {
        const char *p = punct_defs[i].s;
        size_t n = strlen(p);
        if (strncmp(s, p, n) == 0)
            return &punct_defs[i];
    }
    return NULL;
}

size_t lex_punct(const char *s, int *punct)
{
    const PunctDef *d = match_punct(s);
    if (!d)
        return 0;
    if (punct)
        *punct = d->id;
    return strlen(d->s);
}

static int tolerant(const Lexer *lx)
{
    return lx->skipping || (lx->flags & LEX_ASM);
}

Token *lex_next(Lexer *lx)
{
    skip_blank(lx);
    const char *b = lx->buf;
    size_t p = lx->pos;
    if (p >= lx->len)
        return new_token(lx, TK_EOF, lx->len, lx->len);
    unsigned char c = (unsigned char)b[p];

    if (c == '\n') {
        Token *t = new_token(lx, TK_NEWLINE, p, p + 1);
        lx->pos = p + 1;
        lx->bol = 1;
        return t;
    }

    /* Character constants and string literals, with their prefixes. */
    size_t q = p;
    if (c == 'L') {
        q = p + 1;
    } else if ((lx->flags & LEX_UTF_PREFIXES) && (c == 'u' || c == 'U')) {
        q = p + 1;
        if (c == 'u' && b[q] == '8')
            q++;
    }
    if (b[q] == '"' || (b[q] == '\'' && q <= p + 1)) {
        size_t end = scan_quoted(b, q);
        if (end) {
            Token *t = new_token(lx, b[q] == '"' ? TK_STRING : TK_CHAR, p, end);
            lx->pos = end;
            return t;
        }
        if (!tolerant(lx))
            lex_error(lx, q, "missing terminating %c character", b[q]);
        if (q == p) {
            Token *t = new_token(lx, TK_OTHER, p, p + 1);
            lx->pos = p + 1;
            return t;
        }
        /* An unterminated literal with a prefix: the prefix is a name. */
    }

    if (is_digit(c) || (c == '.' && is_digit(b[p + 1]))) {
        size_t end = scan_number(lx, p);
        Token *t = new_token(lx, TK_NUMBER, p, end);
        lx->pos = end;
        return t;
    }

    if (ident_char_len(lx, p, 1))
        return lex_ident(lx, p);

    const PunctDef *d = match_punct(b + p);
    if (d) {
        size_t n = strlen(d->s);
        Token *t = new_token(lx, TK_PUNCT, p, p + n);
        t->punct = d->id;
        if (d->digraph)
            t->flags |= TF_DIGRAPH;
        lx->pos = p + n;
        return t;
    }

    /* Any other character: one byte, or a whole UTF-8 sequence. */
    uint32_t cp;
    size_t n = c >= 0x80 ? utf8_decode(b + p, &cp) : 1;
    if (n == 0)
        n = 1;
    Token *t = new_token(lx, TK_OTHER, p, p + n);
    lx->pos = p + n;
    return t;
}

Token *lex_header_name(Lexer *lx)
{
    skip_blank(lx);
    const char *b = lx->buf;
    size_t p = lx->pos;
    char open = b[p];
    if (open != '<' && open != '"')
        return NULL;
    char close = open == '<' ? '>' : '"';
    size_t q = p + 1;
    while (b[q] != close && b[q] != '\n')
        q++;
    if (b[q] != close)
        return NULL;
    Token *t = new_token(lx, TK_HEADER_NAME, p, q + 1);
    lx->pos = q + 1;
    return t;
}

/* Scans to the end of the line, copying it to `sb` (if any) with comments
 * replaced by a space, and consumes the new-line. */
static void scan_line(Lexer *lx, StrBuf *sb)
{
    const char *b = lx->buf;
    size_t p = lx->pos;
    while (p < lx->len && b[p] != '\n') {
        if (b[p] == '/' && b[p + 1] == '*') {
            size_t q = p + 2;
            while (q + 1 < lx->len && !(b[q] == '*' && b[q + 1] == '/'))
                q++;
            if (q + 1 >= lx->len)
                lex_error(lx, p, "unterminated comment");
            if (sb)
                sb_putc(sb, ' ');
            p = q + 2;
            continue;
        }
        if (b[p] == '/' && b[p + 1] == '/') {
            while (b[p] != '\n')
                p++;
            break;
        }
        if (b[p] == '"' || b[p] == '\'') {
            size_t end = scan_quoted(b, p);
            if (end) {
                if (sb)
                    sb_append(sb, b + p, end - p);
                p = end;
                continue;
            }
        }
        if (sb)
            sb_putc(sb, b[p]);
        p++;
    }
    if (p < lx->len)
        p++;
    lx->pos = p;
    lx->bol = 1;
    lx->space = 0;
}

const char *lex_rest_of_line(Lexer *lx)
{
    StrBuf sb = {0};
    scan_line(lx, &sb);
    const char *s = sb.data ? sb.data : "";
    size_t n = sb.len;
    while (n > 0 && (*s == ' ' || *s == '\t' || *s == '\v' || *s == '\f' || *s == '\r')) {
        s++;
        n--;
    }
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\v' ||
                     s[n - 1] == '\f' || s[n - 1] == '\r'))
        n--;
    const char *r = intern(s, n);
    sb_free(&sb);
    return r;
}

void lex_skip_line(Lexer *lx)
{
    scan_line(lx, NULL);
}

int lex_single(const char *text, size_t len, unsigned flags, Token **out)
{
    Lexer *lx = lex_open("", text, len, flags & ~(unsigned)LEX_TRIGRAPHS);
    lx->skipping = 1;
    Token *t = lex_next(lx);
    int ok = t->kind != TK_NEWLINE && t->kind != TK_EOF && !(t->flags & TF_SPACE);
    if (ok) {
        Token *u = lex_next(lx);
        ok = u->kind == TK_NEWLINE && !(u->flags & TF_SPACE) && lx->pos == lx->len;
    }
    lex_close(lx);
    *out = ok ? t : NULL;
    return ok;
}

/* ---- literals ---- */

#define TOK_ERROR(t, ...) error_at((t)->file, (t)->line, (t)->col, __VA_ARGS__)

/* Prefix of a literal: 0, 'L', 'u', 'U' or '8' (u8); sets the body bounds. */
static int literal_prefix(const Token *t, const char **body, const char **end)
{
    const char *s = t->text;
    int prefix = 0;
    if (s[0] == 'L' || s[0] == 'U') {
        prefix = s[0];
        s++;
    } else if (s[0] == 'u') {
        if (s[1] == '8') {
            prefix = '8';
            s += 2;
        } else {
            prefix = 'u';
            s++;
        }
    }
    *body = s + 1;
    *end = t->text + t->len - 1;
    return prefix;
}

/* Decodes one source character or escape sequence of a literal body.
 * *is_cp tells whether the value is a code point (from a universal
 * character name or a multibyte character of a wide literal) rather than
 * a single code unit. */
static uint32_t decode_char(const Token *t, const char **pp, int prefix, int *is_cp)
{
    const unsigned char *p = (const unsigned char *)*pp;
    int wide = prefix != 0 && prefix != '8';
    *is_cp = 0;
    if (*p != '\\') {
        if (*p >= 0x80 && wide) {
            uint32_t cp;
            size_t n = utf8_decode((const char *)p, &cp);
            if (n) {
                *pp += n;
                *is_cp = 1;
                return cp;
            }
        }
        *pp += 1;
        return *p;
    }
    p++;
    uint64_t limit = !wide ? 0xFF : prefix == 'u' ? 0xFFFF : 0xFFFFFFFF;
    uint64_t v = 0;
    switch (*p) {
    case '\'': case '"': case '?': case '\\':
        *pp += 2;
        return *p;
    case 'a': *pp += 2; return 7;
    case 'b': *pp += 2; return 8;
    case 'f': *pp += 2; return 12;
    case 'n': *pp += 2; return 10;
    case 'r': *pp += 2; return 13;
    case 't': *pp += 2; return 9;
    case 'v': *pp += 2; return 11;
    case 'x': {
        p++;
        if (hex_value(*p) < 0)
            TOK_ERROR(t, "\\x used with no following hex digits");
        int over = 0;
        while (hex_value(*p) >= 0) {
            v = v * 16 + (uint64_t)hex_value(*p);
            if (v > limit) {
                over = 1;
                v = limit;
            }
            p++;
        }
        if (over)
            TOK_ERROR(t, "hex escape sequence out of range");
        *pp = (const char *)p;
        return (uint32_t)v;
    }
    case 'u': case 'U': {
        int nd = *p == 'u' ? 4 : 8;
        const unsigned char *start = p - 1;
        p++;
        for (int i = 0; i < nd; i++, p++) {
            if (hex_value(*p) < 0)
                TOK_ERROR(t, "incomplete universal character name %.*s",
                          (int)(p - start), (const char *)start);
            v = v * 16 + (uint64_t)hex_value(*p);
        }
        if ((v < 0xA0 && v != 0x24 && v != 0x40 && v != 0x60) || (v >= 0xD800 && v <= 0xDFFF) ||
            v > 0x10FFFF)
            TOK_ERROR(t, "%.*s is not a valid universal character", nd + 2, (const char *)start);
        *pp = (const char *)p;
        *is_cp = 1;
        return (uint32_t)v;
    }
    default:
        if (*p >= '0' && *p <= '7') {
            for (int i = 0; i < 3 && *p >= '0' && *p <= '7'; i++, p++)
                v = v * 8 + (uint64_t)(*p - '0');
            if (v > limit)
                TOK_ERROR(t, "octal escape sequence out of range");
            *pp = (const char *)p;
            return (uint32_t)v;
        }
        if (*p >= 0x20 && *p < 0x7F)
            TOK_ERROR(t, "unknown escape sequence '\\%c'", *p);
        TOK_ERROR(t, "unknown escape sequence '\\%03o'", *p);
    }
}

void lex_check_literal(const Token *t)
{
    const char *p, *end;
    int prefix = literal_prefix(t, &p, &end);
    int count = 0;
    while (p < end) {
        int is_cp;
        uint32_t v = decode_char(t, &p, prefix, &is_cp);
        if (t->kind == TK_CHAR && prefix == 'u' && v > 0xFFFF)
            TOK_ERROR(t, "character not encodable in a single code unit");
        count++;
    }
    if (t->kind == TK_CHAR && count == 0)
        TOK_ERROR(t, "empty character constant");
}

int64_t lex_char_value(const Token *t, int *is_unsigned)
{
    const char *p, *end;
    int prefix = literal_prefix(t, &p, &end);
    uint32_t value = 0;
    int count = 0;
    *is_unsigned = prefix == 'u' || prefix == 'U';
    lex_check_literal(t);
    while (p < end) {
        int is_cp;
        uint32_t v = decode_char(t, &p, prefix, &is_cp);
        if (prefix == 0 && is_cp) {
            /* A universal character name in a plain constant: its UTF-8 bytes. */
            char enc[4];
            size_t n = utf8_encode(v, enc);
            for (size_t i = 0; i < n; i++) {
                value = (value << 8) | (unsigned char)enc[i];
                count++;
            }
            continue;
        }
        if (prefix == 0) {
            value = (value << 8) | (v & 0xFF);
            count++;
        } else {
            value = v; /* wide constants keep the last character */
            count++;
        }
    }
    switch (prefix) {
    case 0:
        if (count == 1)
            return value >= 0x80 ? (int64_t)value - 0x100 : (int64_t)value; /* char is signed */
        return value >= 0x80000000u ? (int64_t)value - 0x100000000 : (int64_t)value;
    case 'L':
        return value >= 0x80000000u ? (int64_t)value - 0x100000000 : (int64_t)value;
    case 'u':
        return (int64_t)(value & 0xFFFF);
    default:
        return (int64_t)value;
    }
}

int lex_literal_prefix(const Token *t)
{
    const char *p, *end;
    return literal_prefix(t, &p, &end);
}

static void put_unit(StrBuf *out, uint32_t v, int size)
{
    for (int i = 0; i < size; i++)
        sb_putc(out, (int)((v >> (8 * i)) & 0xFF));
}

size_t lex_string_units(const Token *t, int prefix, StrBuf *out)
{
    const char *p, *end;
    literal_prefix(t, &p, &end);
    int size = prefix == 'u' ? 2 : (prefix == 'U' || prefix == 'L') ? 4 : 1;
    size_t count = 0;
    while (p < end) {
        int is_cp;
        uint32_t v = decode_char(t, &p, prefix, &is_cp);
        if (size == 1) {
            if (is_cp) {
                char enc[4];
                size_t n = utf8_encode(v, enc);
                sb_append(out, enc, n);
                count += n;
            } else {
                sb_putc(out, (int)(v & 0xFF));
                count++;
            }
        } else if (size == 2 && is_cp && v > 0xFFFF) {
            v -= 0x10000;
            put_unit(out, 0xD800 | (v >> 10), 2);
            put_unit(out, 0xDC00 | (v & 0x3FF), 2);
            count += 2;
        } else {
            put_unit(out, v, size);
            count++;
        }
    }
    return count;
}
