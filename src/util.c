/* Allocation, arenas, vectors, strings, interning, ordered map, files and
 * diagnostics. */
#include "cincel.h"

#include <errno.h>
#include <string.h>

void (*exit_hook)(void);

_Noreturn void die(int status)
{
    void (*hook)(void) = exit_hook;
    exit_hook = NULL; /* a failure inside the hook does not run it again */
    if (hook)
        hook();
    exit(status);
}

/* ---- checked allocation ---- */

static _Noreturn void out_of_memory(void)
{
    fputs("cincel: error: out of memory\n", stderr);
    die(EXIT_ERROR);
}

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p)
        out_of_memory();
    return p;
}

void *xcalloc(size_t count, size_t size)
{
    void *p = calloc(count ? count : 1, size ? size : 1);
    if (!p)
        out_of_memory();
    return p;
}

void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q)
        out_of_memory();
    return q;
}

char *xstrndup(const char *s, size_t n)
{
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

char *xstrdup(const char *s)
{
    return xstrndup(s, strlen(s));
}

char *format(const char *fmt, ...)
{
    StrBuf sb = {0};
    va_list ap;
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    return sb_take(&sb);
}

/* ---- arenas ---- */

#define ARENA_ALIGN 16
#define ARENA_BLOCK_SIZE ((size_t)1 << 20)

struct ArenaBlock {
    ArenaBlock *next;
    size_t size;
    size_t used;
    /* Payload follows, aligned by the header size below. */
};

/* Header size rounded up so that payloads start 16-byte aligned. */
#define ARENA_HEADER (((sizeof(ArenaBlock)) + ARENA_ALIGN - 1) & ~(size_t)(ARENA_ALIGN - 1))

Arena tu_arena;
Arena fn_arena;

void *arena_alloc(Arena *a, size_t n)
{
    n = (n + ARENA_ALIGN - 1) & ~(size_t)(ARENA_ALIGN - 1);
    if (n == 0)
        n = ARENA_ALIGN;
    ArenaBlock *b = a->head;
    if (!b || b->size - b->used < n) {
        size_t size = n > ARENA_BLOCK_SIZE ? n : ARENA_BLOCK_SIZE;
        b = xmalloc(ARENA_HEADER + size);
        b->size = size;
        b->used = 0;
        b->next = a->head;
        a->head = b;
    }
    char *p = (char *)b + ARENA_HEADER + b->used;
    b->used += n;
    a->used_bytes += n;
    memset(p, 0, n);
    return p;
}

char *arena_strndup(Arena *a, const char *s, size_t n)
{
    char *p = arena_alloc(a, n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

void arena_reset(Arena *a)
{
    ArenaBlock *b = a->head;
    while (b) {
        ArenaBlock *next = b->next;
        free(b);
        b = next;
    }
    a->head = NULL;
    a->used_bytes = 0;
}

/* ---- dynamic arrays ---- */

void *vec_grow_(void *data, size_t *cap, size_t need, size_t elem_size)
{
    size_t n = *cap ? *cap : 8;
    while (n < need)
        n *= 2;
    if (n > (size_t)-1 / elem_size)
        out_of_memory();
    *cap = n;
    return xrealloc(data, n * elem_size);
}

/* ---- string builder ---- */

void sb_reserve(StrBuf *sb, size_t extra)
{
    size_t need = sb->len + extra + 1;
    if (need <= sb->cap)
        return;
    size_t n = sb->cap ? sb->cap : 64;
    while (n < need)
        n *= 2;
    sb->data = xrealloc(sb->data, n);
    sb->cap = n;
}

void sb_putc(StrBuf *sb, int c)
{
    sb_reserve(sb, 1);
    sb->data[sb->len++] = (char)c;
    sb->data[sb->len] = '\0';
}

void sb_append(StrBuf *sb, const char *s, size_t n)
{
    sb_reserve(sb, n);
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

void sb_puts(StrBuf *sb, const char *s)
{
    sb_append(sb, s, strlen(s));
}

void sb_vprintf(StrBuf *sb, const char *fmt, va_list ap)
{
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap2);
    va_end(ap2);
    if (n < 0)
        internal_error("invalid format string '%s'", fmt);
    sb_reserve(sb, (size_t)n);
    vsnprintf(sb->data + sb->len, (size_t)n + 1, fmt, ap);
    sb->len += (size_t)n;
}

void sb_printf(StrBuf *sb, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sb_vprintf(sb, fmt, ap);
    va_end(ap);
}

const char *sb_cstr(StrBuf *sb)
{
    sb_reserve(sb, 0);
    sb->data[sb->len] = '\0';
    return sb->data;
}

char *sb_take(StrBuf *sb)
{
    sb_reserve(sb, 0);
    sb->data[sb->len] = '\0';
    char *p = sb->data;
    sb->data = NULL;
    sb->len = sb->cap = 0;
    return p;
}

void sb_clear(StrBuf *sb)
{
    sb->len = 0;
    if (sb->data)
        sb->data[0] = '\0';
}

void sb_free(StrBuf *sb)
{
    free(sb->data);
    sb->data = NULL;
    sb->len = sb->cap = 0;
}

/* ---- hashing ---- */

/* 64-bit FNV-1a. */
uint64_t hash_bytes(const void *p, size_t n)
{
    const unsigned char *s = p;
    uint64_t h = 0xcbf29ce484222325u;
    for (size_t i = 0; i < n; i++) {
        h ^= s[i];
        h *= 0x100000001b3u;
    }
    return h;
}

/* ---- ordered map ---- */

static int entry_matches(const MapEntry *e, const char *key, size_t keylen, uint64_t h)
{
    return e->live && e->hash == h && e->keylen == keylen &&
           (keylen == 0 || memcmp(e->key, key, keylen) == 0);
}

static void map_rehash(Map *m, size_t nslots)
{
    /* Drop removed entries, keeping the order of the live ones. */
    size_t j = 0;
    for (size_t i = 0; i < m->len; i++)
        if (m->entries[i].live)
            m->entries[j++] = m->entries[i];
    m->len = j;

    free(m->slots);
    m->slots = xcalloc(nslots, sizeof *m->slots);
    m->nslots = nslots;
    for (size_t i = 0; i < m->len; i++) {
        size_t s = (size_t)m->entries[i].hash & (nslots - 1);
        while (m->slots[s])
            s = (s + 1) & (nslots - 1);
        m->slots[s] = i + 1;
    }
}

MapEntry *map_find(const Map *m, const char *key, size_t keylen)
{
    if (!m->nslots)
        return NULL;
    uint64_t h = hash_bytes(key, keylen);
    size_t s = (size_t)h & (m->nslots - 1);
    while (m->slots[s]) {
        MapEntry *e = &m->entries[m->slots[s] - 1];
        if (entry_matches(e, key, keylen, h))
            return e;
        s = (s + 1) & (m->nslots - 1);
    }
    return NULL;
}

void *map_get(const Map *m, const char *key, size_t keylen)
{
    MapEntry *e = map_find(m, key, keylen);
    return e ? e->value : NULL;
}

void map_put(Map *m, const char *key, size_t keylen, void *value)
{
    MapEntry *e = map_find(m, key, keylen);
    if (e) {
        e->value = value;
        return;
    }
    /* Keep the table at most half full, counting removed entries too. */
    if ((m->len + 1) * 2 > m->nslots) {
        size_t n = m->nslots ? m->nslots : 16;
        while ((m->count + 1) * 2 > n / 2)
            n *= 2;
        map_rehash(m, n);
    }
    uint64_t h = hash_bytes(key, keylen);
    if (m->len == m->cap)
        m->entries = vec_grow_(m->entries, &m->cap, m->len + 1, sizeof *m->entries);
    m->entries[m->len++] = (MapEntry){key, keylen, h, value, 1};
    size_t s = (size_t)h & (m->nslots - 1);
    while (m->slots[s] && m->entries[m->slots[s] - 1].live)
        s = (s + 1) & (m->nslots - 1);
    m->slots[s] = m->len;
    m->count++;
}

int map_remove(Map *m, const char *key, size_t keylen)
{
    MapEntry *e = map_find(m, key, keylen);
    if (!e)
        return 0;
    /* The slot keeps pointing at the dead entry so probe chains stay intact;
     * the next rehash drops it. */
    e->live = 0;
    m->count--;
    return 1;
}

void map_free(Map *m)
{
    free(m->entries);
    free(m->slots);
    memset(m, 0, sizeof *m);
}

/* ---- interning ---- */

static Map intern_map;
static Arena intern_arena;

const char *intern(const char *s, size_t n)
{
    MapEntry *e = map_find(&intern_map, s, n);
    if (e)
        return e->key;
    char *p = arena_strndup(&intern_arena, s, n);
    map_put(&intern_map, p, n, p);
    return p;
}

const char *intern_cstr(const char *s)
{
    return intern(s, strlen(s));
}

/* ---- files ---- */

char *read_file(const char *path, size_t *len)
{
    int is_stdin = strcmp(path, "-") == 0;
    FILE *f = is_stdin ? stdin : fopen(path, "rb");
    if (!f)
        return NULL;
    StrBuf sb = {0};
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        sb_append(&sb, buf, n);
    int failed = ferror(f);
    int saved = errno;
    if (!is_stdin)
        fclose(f);
    if (failed) {
        sb_free(&sb);
        errno = saved ? saved : EIO;
        return NULL;
    }
    if (len)
        *len = sb.len;
    return sb_take(&sb);
}

/* ---- diagnostics ---- */

int diag_no_warnings;
int diag_soft_errors;

static void vreport(const char *file, int line, int col, const char *kind,
                    const char *fmt, va_list ap)
{
    fflush(stdout);
    if (file && line > 0)
        fprintf(stderr, "%s:%d:%d: %s: ", file, line, col, kind);
    else if (file)
        fprintf(stderr, "%s: %s: ", file, kind);
    else
        fprintf(stderr, "cincel: %s: ", kind);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
}

_Noreturn void fatal(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vreport(NULL, 0, 0, "error", fmt, ap);
    va_end(ap);
    die(EXIT_ERROR);
}

void warning(const char *fmt, ...)
{
    if (diag_no_warnings)
        return;
    va_list ap;
    va_start(ap, fmt);
    vreport(NULL, 0, 0, "warning", fmt, ap);
    va_end(ap);
}

_Noreturn void error_at(const char *file, int line, int col, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vreport(file, line, col, "error", fmt, ap);
    va_end(ap);
    die(EXIT_ERROR);
}

void warning_at(const char *file, int line, int col, const char *fmt, ...)
{
    if (diag_no_warnings)
        return;
    va_list ap;
    va_start(ap, fmt);
    vreport(file, line, col, "warning", fmt, ap);
    va_end(ap);
}

void error_soft_at(const char *file, int line, int col, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vreport(file, line, col, "error", fmt, ap);
    va_end(ap);
    diag_soft_errors++;
}

_Noreturn void internal_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vreport(NULL, 0, 0, "internal error", fmt, ap);
    va_end(ap);
    die(EXIT_INTERNAL);
}
