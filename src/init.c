/* Initializers (C11 6.7.9): the items written by parse_initializer are
 * matched against the type of the object with brace elision (p20),
 * designators (p17-19, and the GNU range `[a ... b]`), strings for
 * character arrays (p14-15) and unions (p17). The result is a tree with one
 * node per initialized subobject, where a later initializer for the same
 * subobject replaces an earlier one (p19); it is then flattened into the
 * list of InitElem of the object. Objects with static or thread storage
 * duration need constant values (p4, 6.6p7). */
#include "parse.h"

#include <string.h>

typedef struct InitNode InitNode;
struct InitNode {
    Node *expr;      /* scalar value, string literal or structure value */
    Member *member;  /* the member this node stands for, in a record */
    InitNode **kids; /* arrays: by index; records: by member position */
    int64_t nkids;   /* allocated entries of kids */
    int64_t used;    /* arrays: highest initialized index + 1 */
};

/* One designator resolved against the type it applies to. */
typedef struct Step {
    Token *tok;
    int64_t lo, hi; /* arrays: index range; records: member position */
} Step;

typedef Vec(Step) StepVec;

typedef struct InitCtx {
    Obj *var;
    int is_static;
    InitElem head;
    InitElem *tail;
} InitCtx;

static void fill(InitNode *nd, Type *t, Initializer **pos, int braced, Step *steps, int nsteps,
                 int desig_done);
static void init_element(InitNode *k, Type *kt, Initializer **pos);
static void init_braced(InitNode *k, Type *kt, Initializer *init);

static InitNode *new_init_node(void)
{
    return arena_alloc(&tu_arena, sizeof(InitNode));
}

static void clear_node(InitNode *nd)
{
    nd->expr = NULL;
    nd->kids = NULL;
    nd->nkids = 0;
    nd->used = 0;
}

/* ---- members by position ---- */

static int64_t member_count(Type *t)
{
    int64_t n = 0;
    for (Member *m = t->rec->members; m; m = m->next)
        n++;
    return n;
}

static Member *member_at(Type *t, int64_t i)
{
    Member *m = t->rec->members;
    while (m && i-- > 0)
        m = m->next;
    return m;
}

static int64_t member_index(Type *t, Member *target)
{
    int64_t i = 0;
    for (Member *m = t->rec->members; m; m = m->next, i++)
        if (m == target)
            return i;
    UNREACHABLE();
}

static int is_flexible(Type *t, Member *m)
{
    return t->kind == TY_STRUCT && t->rec->has_flex && !m->next;
}

/* Unnamed bit-fields are skipped by initialization (6.7.9p9). */
static int is_initializable(Type *t, Member *m)
{
    return !(m->is_bitfield && !m->name) && !is_flexible(t, m);
}

/* The first position at or after `i` that a positional initializer fills,
 * or -1 at the end of the aggregate. A union takes only one positional
 * item, for its first named member. */
static int64_t next_pos(Type *t, int64_t i)
{
    if (t->kind == TY_ARRAY)
        return t->len < 0 || i < t->len ? i : -1;
    if (t->kind == TY_UNION && i > 0)
        return -1;
    int64_t k = 0;
    for (Member *m = t->rec->members; m; m = m->next, k++) {
        if (k < i)
            continue;
        if (is_flexible(t, m))
            return -1;
        if (is_initializable(t, m))
            return k;
        if (t->kind == TY_UNION && m->name)
            return -1;
    }
    return -1;
}

static Type *kid_type(Type *t, int64_t i)
{
    return t->kind == TY_ARRAY ? t->base : member_at(t, i)->type;
}

static const char *aggregate_name(Type *t)
{
    return t->kind == TY_ARRAY ? "array" : t->kind == TY_UNION ? "union" : "struct";
}

/* ---- strings ---- */

/* Whether string literal `e` can initialize array `t` (6.7.9p14-15): a
 * character string for an array of character type, a wide string for an
 * array of a type compatible with its element type. */
static int is_string_init(Type *t, Node *e)
{
    if (t->kind != TY_ARRAY || !e || e->kind != ND_STR)
        return 0;
    Type *el = type_unqualified(t->base), *s = e->type->base;
    if (s->kind == TY_CHAR)
        return el->kind == TY_CHAR || el->kind == TY_SCHAR || el->kind == TY_UCHAR;
    return type_compatible(el, s);
}

static void set_string(InitNode *k, Type *kt, Node *e, Token *tok)
{
    int64_t units = (int64_t)e->strlen; /* with the terminating null */
    if (kt->len >= 0 && units - 1 > kt->len)
        error_tok(tok, "initializer-string for array of '%s' is too long",
                  type_str(kt->base));
    clear_node(k);
    k->expr = e;
    k->used = units;
}

/* Replaces the string of node `nd` by one node per element, so that a
 * designator can override a single character of it. */
static void explode_string(InitNode *nd, Type *t)
{
    Node *e = nd->expr;
    Type *el = type_unqualified(t->base);
    int size = (int)type_size(e->type->base);
    int64_t n = (int64_t)e->strlen;
    if (t->len >= 0 && n > t->len)
        n = t->len;
    nd->expr = NULL;
    nd->kids = arena_alloc(&tu_arena, sizeof(InitNode *) * (size_t)(n ? n : 1));
    nd->nkids = n;
    nd->used = n;
    const unsigned char *p = (const unsigned char *)e->str;
    for (int64_t i = 0; i < n; i++) {
        uint64_t u = 0;
        for (int b = size - 1; b >= 0; b--)
            u = u << 8 | p[i * size + b];
        InitNode *k = new_init_node();
        k->expr = new_int(wrap_to_type((int64_t)u, el), el, e->tok);
        nd->kids[i] = k;
    }
}

/* ---- the tree ---- */

/* The node of position `i` of aggregate node `nd` of type `t`, created if
 * needed. Choosing a member of a union discards the other one. */
static InitNode *kid_at(InitNode *nd, Type *t, int64_t i)
{
    if (t->kind == TY_ARRAY) {
        if (nd->expr)
            explode_string(nd, t);
        if (i >= nd->nkids) {
            int64_t n = nd->nkids ? nd->nkids : 4;
            while (n <= i)
                n *= 2;
            if (t->len >= 0 && n > t->len)
                n = t->len;
            InitNode **kids = arena_alloc(&tu_arena, sizeof(InitNode *) * (size_t)n);
            if (nd->nkids)
                memcpy(kids, nd->kids, sizeof(InitNode *) * (size_t)nd->nkids);
            nd->kids = kids;
            nd->nkids = n;
        }
        if (i + 1 > nd->used)
            nd->used = i + 1;
    } else {
        if (nd->expr)
            error_tok(nd->expr->tok, "overriding part of a structure initialized by a single "
                                     "expression is not supported");
        if (!nd->kids) {
            nd->nkids = member_count(t);
            nd->kids = arena_alloc(&tu_arena, sizeof(InitNode *) * (size_t)(nd->nkids + 1));
        }
        if (t->kind == TY_UNION)
            for (int64_t j = 0; j < nd->nkids; j++)
                if (j != i)
                    nd->kids[j] = NULL;
    }
    if (!nd->kids[i]) {
        nd->kids[i] = new_init_node();
        if (t->kind != TY_ARRAY)
            nd->kids[i]->member = member_at(t, i);
    }
    return nd->kids[i];
}

/* ---- designators ---- */

static int64_t designator_index(Node *e)
{
    int64_t v;
    if (!eval_int_const(e, &v))
        error_tok(e->tok, "array index in initializer is not an integer constant expression");
    if (type_is_signed(e->type) ? v < 0 : (uint64_t)v > INT64_MAX)
        error_tok(e->tok, "array index in initializer is negative");
    return v;
}

/* Resolves designator list `d`, starting at aggregate type `t`. A member of
 * an anonymous structure or union adds a step for each member on the way. */
static void build_steps(Type *t, Designator *d, StepVec *out)
{
    for (; d; d = d->next) {
        Step s = {d->tok, 0, 0};
        if (d->index) {
            if (t->kind != TY_ARRAY)
                error_tok(d->tok, "array index in non-array initializer");
            s.lo = s.hi = designator_index(d->index);
            if (d->index_hi)
                s.hi = designator_index(d->index_hi);
            if (s.hi < s.lo)
                error_tok(d->tok, "empty index range in initializer");
            if (t->len >= 0 && s.hi >= t->len)
                error_tok(d->tok, "array index in initializer exceeds array bounds");
            vec_push(out, s);
            t = t->base;
            continue;
        }
        if (!type_is_record(t))
            error_tok(d->tok, "field name not in record or union initializer");
        Member *path[MAX_MEMBER_PATH];
        int n = record_find(t, d->field, path, MAX_MEMBER_PATH);
        if (!n)
            error_tok(d->tok, "unknown field '%s' specified in initializer", d->field);
        for (int i = 0; i < n; i++) {
            if (is_flexible(t, path[i]))
                error_tok(d->tok, "initialization of flexible array member '%s'", d->field);
            s.lo = s.hi = member_index(t, path[i]);
            vec_push(out, s);
            t = path[i]->type;
        }
    }
}

/* ---- filling ---- */

static int is_aggregate(Type *t)
{
    return t->kind == TY_ARRAY || type_is_record(t);
}

static void set_scalar(InitNode *k, Type *kt, Node *e, Token *tok)
{
    clear_node(k);
    k->expr = assign_conv(e, kt, tok, "initializing");
}

/* Initializes the subobject of node `k` (type `kt`) from the items at
 * *pos: a braced list, a single expression, or the first of the items that
 * fill `kt` with its braces elided (6.7.9p20). */
static void init_element(InitNode *k, Type *kt, Initializer **pos)
{
    Initializer *it = *pos;
    if (!it->expr) {
        clear_node(k);
        init_braced(k, kt, it);
        *pos = it->next;
        return;
    }
    Node *e = it->expr;
    if (type_is_scalar(kt)) {
        set_scalar(k, kt, e, it->tok);
        *pos = it->next;
        return;
    }
    if (is_string_init(kt, e)) {
        set_string(k, kt, e, it->tok);
        *pos = it->next;
        return;
    }
    if (type_is_record(kt) && type_is_record(e->type) &&
        type_compatible(type_unqualified(kt), type_unqualified(e->type))) {
        clear_node(k);
        k->expr = rvalue(e);
        *pos = it->next;
        return;
    }
    if (is_aggregate(kt)) {
        fill(k, kt, pos, 0, NULL, 0, 1);
        if (*pos == it)
            error_tok(it->tok, "invalid initializer for an object of type '%s'", type_str(kt));
        return;
    }
    error_tok(it->tok, "invalid initializer for an object of type '%s'", type_str(kt));
}

/* Fills aggregate node `nd` of type `t` from the items at *pos and leaves
 * *pos after the last one used. In its own braces (`braced`) the list must
 * end inside the aggregate; with braces elided, filling stops at the end of
 * the aggregate or at an item with designators, which belongs to an
 * enclosing list. `steps` are designators still to apply to the first item;
 * with `desig_done`, the designators of the first item were applied by an
 * enclosing list already. */
static void fill(InitNode *nd, Type *t, Initializer **pos, int braced, Step *steps, int nsteps,
                 int desig_done)
{
    int64_t cur = 0;
    for (int first = 1; *pos; first = 0) {
        Initializer *it = *pos;
        Step *s = NULL;
        int ns = 0;
        StepVec built = {0};
        if (first && nsteps) {
            s = steps;
            ns = nsteps;
        } else if (it->designators && !(first && desig_done)) {
            if (!braced)
                return;
            build_steps(t, it->designators, &built);
            s = built.data;
            ns = (int)built.len;
        }
        if (s) {
            Initializer *start = *pos;
            for (int64_t i = s->lo; i <= s->hi; i++) {
                *pos = start;
                InitNode *k = kid_at(nd, t, i);
                Type *kt = kid_type(t, i);
                if (ns > 1) {
                    if (!is_aggregate(kt))
                        error_tok(s[1].tok, "designator into an object of type '%s'",
                                  type_str(kt));
                    fill(k, kt, pos, 0, s + 1, ns - 1, 1);
                } else {
                    init_element(k, kt, pos);
                }
            }
            cur = s->hi + 1;
            vec_free(&built);
            continue;
        }
        int64_t p = next_pos(t, cur);
        if (p < 0) {
            if (braced)
                error_tok(it->tok, "excess elements in %s initializer", aggregate_name(t));
            return;
        }
        init_element(kid_at(nd, t, p), kid_type(t, p), pos);
        cur = p + 1;
    }
}

/* A braced initializer `init` for an object of type `kt`. */
static void init_braced(InitNode *k, Type *kt, Initializer *init)
{
    Initializer *items = init->items;
    if (type_is_scalar(kt)) {
        /* 6.7.9p11: a single expression, optionally enclosed in braces. */
        if (items->designators)
            error_tok(items->tok, "designator in initializer for scalar type '%s'",
                      type_str(kt));
        if (items->next)
            error_tok(items->next->tok, "excess elements in scalar initializer");
        if (!items->expr) {
            warning_tok(items->tok, "braces around scalar initializer");
            init_braced(k, kt, items);
            return;
        }
        set_scalar(k, kt, items->expr, items->tok);
        return;
    }
    if (!items->designators && is_string_init(kt, items->expr)) {
        if (items->next)
            error_tok(items->next->tok, "excess elements in char array initializer");
        set_string(k, kt, items->expr, items->tok);
        return;
    }
    if (!is_aggregate(kt))
        error_tok(init->tok, "invalid initializer for an object of type '%s'", type_str(kt));
    Initializer *pos = items;
    fill(k, kt, &pos, 1, NULL, 0, 0);
}

/* ---- layout ---- */

static void check_constant(InitCtx *c, InitElem *e)
{
    if (!c->is_static || e->expr->kind == ND_STR)
        return;
    ConstVal v;
    if (type_is_record(e->type) || !eval_const(e->expr, &v) ||
        (e->bitfield && v.kind == CONST_ADDR))
        error_tok(e->expr->tok, "initializer element is not constant");
}

static void flatten(InitCtx *c, InitNode *nd, Type *t, int64_t offset)
{
    if (nd->expr) {
        InitElem *e = arena_alloc(&tu_arena, sizeof *e);
        e->offset = offset;
        e->type = type_unqualified(t);
        e->expr = nd->expr;
        if (nd->member && nd->member->is_bitfield)
            e->bitfield = nd->member;
        check_constant(c, e);
        c->tail = c->tail->next = e;
        return;
    }
    if (t->kind == TY_ARRAY) {
        int64_t size = type_size(t->base);
        for (int64_t i = 0; i < nd->nkids; i++)
            if (nd->kids[i])
                flatten(c, nd->kids[i], t->base, offset + i * size);
        return;
    }
    if (type_is_record(t)) {
        for (int64_t i = 0; i < nd->nkids; i++)
            if (nd->kids[i])
                flatten(c, nd->kids[i], nd->kids[i]->member->type,
                        offset + nd->kids[i]->member->offset);
    }
}

void init_resolve(Obj *var)
{
    Initializer *init = var->init;
    Type *t = var->type;
    InitNode *root = new_init_node();
    if (init->expr) {
        Node *e = init->expr;
        if (t->kind == TY_ARRAY) {
            if (!is_string_init(t, e))
                error_tok(init->tok, "array must be initialized with a brace-enclosed "
                                     "initializer");
            set_string(root, t, e, init->tok);
        } else {
            set_scalar(root, t, e, init->tok);
        }
    } else {
        init_braced(root, t, init);
    }
    if (t->kind == TY_ARRAY && t->len < 0) {
        if (root->used <= 0)
            error_tok(init->tok, "zero-size array '%s'", var->name ? var->name : "");
        t = array_of(t->base, root->used);
        var->type = t;
    }
    InitCtx c = {0};
    c.var = var;
    c.is_static = var->is_static_storage;
    c.tail = &c.head;
    flatten(&c, root, t, 0);
    var->init_elems = c.head.next;
}
