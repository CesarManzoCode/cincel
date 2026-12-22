/* Copy propagation in SSA (vault/CONTRACT.md, section 4.3, step 3): the
 * uses of the result of IR_COPY read its operand instead, and a phi node
 * whose operands are all one value (or the phi itself, around a loop)
 * becomes that value; the copy or phi node goes away. In SSA a value has
 * one definition, so a copy can be bypassed everywhere: its operand is
 * defined before the copy, which dominates every use of the result. For a
 * phi node whose only other value is x, x reaches the phi on every
 * incoming edge, so its definition dominates the phi's block.
 *
 * The scan repeats until nothing changes (removing one phi node can make
 * another one trivial), and visits blocks and instructions in layout
 * order. */
#include "opt.h"

#include <string.h>

typedef struct Copies {
    int *to; /* by vreg: replacement, or 0 */
    int n;
} Copies;

static int resolve(const Copies *c, int v)
{
    while (v > 0 && v < c->n && c->to[v])
        v = c->to[v];
    return v;
}

static void resolve_use(int *use, void *ctx)
{
    *use = resolve(ctx, *use);
}

int opt_copy_prop(IrFunc *f)
{
    if (!f->is_ssa)
        internal_error("function '%s': copy propagation outside SSA", f->sym->name);
    Copies c;
    c.n = f->nvregs;
    c.to = arena_alloc(&fn_arena, sizeof(int) * (size_t)(c.n + 1));
    int any = 0;
    for (int changed = 1; changed;) {
        changed = 0;
        for (IrBlock *b = f->blocks; b; b = b->next) {
            IrInst *next;
            for (IrInst *i = b->first; i; i = next) {
                next = i->next;
                ir_map_uses(i, resolve_use, &c);
                if (i->op == IR_COPY && i->a > 0 && i->dst != i->a &&
                    f->vreg_types[i->a] == f->vreg_types[i->dst]) {
                    c.to[i->dst] = i->a;
                    opt_unlink(b, i);
                    changed = 1;
                    continue;
                }
                if (i->op != IR_PHI)
                    continue;
                int x = 0, trivial = 1;
                for (int k = 0; k < i->phi->n && trivial; k++) {
                    int v = i->phi->vals[k];
                    if (v == i->dst)
                        continue;
                    if (!x)
                        x = v;
                    else if (x != v)
                        trivial = 0;
                }
                if (trivial && x > 0) {
                    c.to[i->dst] = x;
                    opt_unlink(b, i);
                    changed = 1;
                }
            }
        }
        any |= changed;
    }
    if (any)
        for (IrBlock *b = f->blocks; b; b = b->next)
            for (IrInst *i = b->first; i; i = i->next)
                ir_map_uses(i, resolve_use, &c);
    return any;
}
