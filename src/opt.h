/* Pieces shared by the IR optimization passes of -O1 (opt_*.c,
 * vault/CONTRACT.md, section 4.3): instruction list editing, the table of
 * definitions, constants made in place, and the memory model the passes
 * that look at loads and stores agree on.
 *
 * Memory model. An address is decomposed into a base and a constant byte
 * offset by following IR_PADD with a constant operand and IR_COPY back to
 * an IR_SLOT_ADDR (base: the slot), an IR_GLOBAL_ADDR (base: the symbol,
 * offset plus its addend) or any other value (base: that pointer). A slot
 * escapes when an address derived from it is used for anything but the
 * address of a load or store, the operands of a memcpy, the destination
 * of a memset, or a constant offset whose result does not escape either:
 * an escaped slot may be reached through any pointer and by any call.
 * Two accesses may overlap unless their bases are known to be different
 * objects (two slots, a slot and a symbol, a slot that does not escape and
 * a pointer, two symbols when neither is an alias and one is defined here
 * and not weak) or the same base with disjoint byte ranges. */
#ifndef OPT_H
#define OPT_H

#include "ir.h"

void opt_unlink(IrBlock *b, IrInst *i);
/* Inserts i before `at` (at the end when at is NULL). */
void opt_insert_before(IrBlock *b, IrInst *at, IrInst *i);
/* The defining instruction of each virtual register 0 .. f->nvregs-1
 * (NULL for parameters), in fn_arena. */
IrInst **opt_defs(IrFunc *f);
/* Turns i in place into a constant of type t (IR_CONST with imm for an
 * integer or pointer type, IR_FCONST with fimm for a floating type),
 * keeping its destination. */
void opt_make_const(IrInst *i, IrType t, int64_t imm, long double fimm);
/* Whether i has an effect besides its result: a terminator, a store or
 * copy to memory, a call, va_list work, the stack pointer, a volatile
 * load. */
int opt_has_side_effect(IrInst *i);

typedef enum LocKind {
    LOC_SLOT,
    LOC_GLOBAL,
    LOC_PTR
} LocKind;

typedef struct Loc {
    LocKind kind;
    int slot;       /* LOC_SLOT: slot id */
    IrGlobal *sym;  /* LOC_GLOBAL */
    int ptr;        /* LOC_PTR: the base pointer value */
    int64_t off;
} Loc;

/* The location at address value `addr`; defs from opt_defs, ndefs its
 * length. */
Loc opt_loc(IrInst **defs, int ndefs, int addr);
/* Escaped slots by slot id (1: escaped), in fn_arena. */
unsigned char *opt_escaped_slots(IrFunc *f, IrInst **defs, int ndefs);
int opt_same_base(const Loc *a, const Loc *b);
/* Whether bytes [a, a+na) and [b, b+nb) may overlap. */
int opt_may_alias(const Loc *a, int64_t na, const Loc *b, int64_t nb,
                  const unsigned char *escaped);
/* Whether [in, in+nin) lies inside [out, out+nout) (same base). */
int opt_contains(const Loc *out, int64_t nout, const Loc *in, int64_t nin);

#endif
