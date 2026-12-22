/* The machine-independent IR (vault/CONTRACT.md, section 4.2): each function
 * is a graph of basic blocks of three-address instructions over typed
 * virtual registers, with stack slots for local objects reached through
 * explicit loads and stores. Data with static storage is a byte image plus
 * relocations (symbol plus offset).
 *
 * Virtual registers are assigned exactly once. A value that flows between
 * blocks without dominating its uses goes through a stack slot, so that
 * the SSA promotion of K3 (section 4.3) only has to turn scalar slots into
 * registers and insert phi nodes; IR_PHI is reserved for that pass and the
 * verifier rejects it until the function is marked as SSA.
 *
 * Every IR object of a function lives in fn_arena, which is reset after the
 * function is emitted; globals, data and string literals live in tu_arena. */
#ifndef IR_H
#define IR_H

#include "cincel.h"

typedef enum IrType {
    IT_VOID,
    IT_I8,
    IT_I16,
    IT_I32,
    IT_I64,
    IT_PTR,
    IT_F32,
    IT_F64,
    IT_F80
} IrType;

typedef enum IrOp {
    /* values */
    IR_CONST,      /* dst = imm (integer or pointer type; imm sign-extended from its width) */
    IR_FCONST,     /* dst = fimm (f32, f64, f80; already rounded to the type) */
    IR_SLOT_ADDR,  /* dst:ptr = address of slot */
    IR_GLOBAL_ADDR,/* dst:ptr = address of sym + imm (thread-local if sym is) */
    IR_COPY,       /* dst = a */
    /* integer arithmetic, wrapping at the width of `type` */
    IR_ADD, IR_SUB, IR_MUL, IR_SDIV, IR_UDIV, IR_SREM, IR_UREM,
    IR_AND, IR_OR, IR_XOR,
    IR_SHL, IR_SAR, IR_SHR, /* count b has the same type; only its low bits count */
    IR_NEG, IR_NOT,
    IR_PADD,       /* dst:ptr = a:ptr + b:i64 (bytes) */
    /* floating arithmetic */
    IR_FADD, IR_FSUB, IR_FMUL, IR_FDIV, IR_FNEG,
    IR_FABS,       /* dst = |a| (clears the sign; NaN keeps its payload) */
    /* comparisons: operands of `type`, result i32 0 or 1. Integer and
     * pointer operands; the F forms compare floating values, ordered except
     * IR_FNE, which is true for unordered operands. */
    IR_EQ, IR_NE, IR_SLT, IR_SLE, IR_SGT, IR_SGE, IR_ULT, IR_ULE, IR_UGT, IR_UGE,
    IR_FEQ, IR_FNE, IR_FLT, IR_FLE, IR_FGT, IR_FGE,
    /* conversions: dst of `type`, operand a of `src_type` */
    IR_SEXT, IR_ZEXT, IR_TRUNC,     /* integer to wider / narrower integer */
    IR_PTOI, IR_ITOP,               /* ptr to i64, i64 to ptr */
    IR_SITOF, IR_UITOF,             /* i32 or i64 (signed / unsigned) to floating */
    IR_FTOSI, IR_FTOUI,             /* floating to i32 or i64, toward zero */
    IR_FEXT, IR_FTRUNC,             /* floating to wider / narrower floating */
    /* memory: `type` is the type loaded or stored; align and vol apply */
    IR_LOAD,       /* dst = *a */
    IR_STORE,      /* *a = b */
    IR_MEMCPY,     /* copy imm bytes from b to a (no overlap) */
    IR_MEMSET,     /* set imm bytes at a to the byte value imm2 */
    /* calls */
    IR_CALL,       /* see IrCall; dst for a scalar result, 0 otherwise */
    /* va_list (System V layout: a points to a __va_list_tag) */
    IR_VA_START,   /* va_start(a) */
    IR_VA_ARG,     /* scalar: dst = va_arg(a, ctype); aggregate: copies it to b */
    IR_VA_COPY,    /* *a = *b */
    /* dynamic stack */
    IR_ALLOCA,     /* dst:ptr = allocate a:i64 bytes aligned to imm on the stack */
    IR_SP_SAVE,    /* dst:ptr = stack pointer */
    IR_SP_RESTORE, /* stack pointer = a */
    /* SSA (K3) */
    IR_PHI,        /* dst = phi(see IrPhi) */
    /* terminators */
    IR_JMP,        /* goto target */
    IR_BR,         /* if a (integer or pointer) != 0 goto target else target2 */
    IR_SWITCH,     /* jump table, see IrSwitch */
    IR_RET,        /* return a (0: no value); an aggregate is returned from
                    * the memory at a, of type ctype */
    IR_UNREACHABLE,
    IR_NUM_OPS
} IrOp;

typedef struct IrBlock IrBlock;
typedef struct IrInst IrInst;
typedef struct IrSlot IrSlot;
typedef struct IrFunc IrFunc;

/* A symbol a function or datum can refer to. */
typedef struct IrGlobal {
    const char *name; /* assembler name */
    Obj *obj;         /* NULL for string literals */
    int is_func;
    int is_local;     /* not visible outside the unit */
    int is_defined;   /* defined in this unit */
    int is_tls;
    int is_weak;
    int is_alias;     /* an alias attribute names its definition */
    const char *local_alias; /* see ir_local_alias; NULL until asked */
} IrGlobal;

struct IrSlot {
    IrSlot *next;
    int id;
    int64_t size;
    int align;
    Obj *var;      /* the C object it holds, if any */
    const char *note; /* what a temporary is for, for the printer */
};

/* One argument of a call. Aggregates are passed by memory: `val` points to
 * a copy made for the call and `ctype` says how the ABI classifies it. */
typedef struct IrArg {
    int val;
    IrType type;   /* IT_PTR for an aggregate */
    Type *ctype;
    int by_mem;    /* aggregate */
} IrArg;

typedef struct IrCall {
    IrGlobal *sym; /* direct call; NULL: through the pointer in `callee` */
    int callee;
    Type *fn_type; /* the C function type called through */
    IrArg *args;
    int nargs;
    int nfixed;    /* named parameters of a prototype; nargs if none */
    int variadic;  /* the callee takes `...` or has no prototype */
    int ret_mem;   /* aggregate result: pointer to the memory that receives it */
    Type *ret_ctype;
} IrCall;

/* Jump table: if (a - lo), as an unsigned value of a's type, is below n,
 * go to targets[a - lo]; otherwise go to dflt. */
typedef struct IrSwitch {
    int64_t lo;
    int64_t n;
    IrBlock **targets;
    IrBlock *dflt;
} IrSwitch;

typedef struct IrPhi {
    int n;
    IrBlock **preds;
    int *vals;
} IrPhi;

struct IrInst {
    IrInst *prev, *next;
    IrOp op;
    IrType type;
    IrType src_type; /* conversions */
    int dst;
    int a, b;
    int64_t imm;
    int64_t imm2;
    long double fimm;
    int align;
    int vol;
    IrSlot *slot;
    IrGlobal *sym;
    IrBlock *target, *target2;
    IrCall *call;
    IrSwitch *sw;
    IrPhi *phi;
    Type *ctype;
    int mark;      /* scratch for passes */
};

struct IrBlock {
    IrBlock *next; /* in layout order */
    int id;
    IrInst *first, *last;
    int placed;
    int mark;      /* scratch for passes */
};

typedef struct IrParam {
    int vreg;      /* scalar: the incoming value */
    IrType type;
    Type *ctype;
    IrSlot *slot;  /* aggregate: where the incoming value is placed */
    int by_mem;
} IrParam;

struct IrFunc {
    IrGlobal *sym;
    Obj *obj;
    Type *type;
    IrParam *params;
    int nparams;
    int variadic;
    IrType ret_type;   /* IT_VOID, a scalar type, or IT_PTR for an aggregate */
    Type *ret_ctype;   /* the C return type */
    int ret_mem;       /* returns an aggregate */
    IrBlock *entry;
    IrBlock *blocks, *blocks_tail;
    int nblocks;
    IrSlot *slots, *slots_tail;
    int nslots;
    IrType *vreg_types; /* indexed by vreg; vreg 0 is "none" */
    int nvregs;         /* vregs 1 .. nvregs-1 exist */
    int vreg_cap;
    int is_ssa;         /* phi nodes allowed (K3) */
    int multi_def;      /* left SSA: the copies that replaced the phi
                         * nodes assign some virtual registers more than once */
};

/* ---- data ---- */

typedef enum IrSection {
    SEC_DATA,
    SEC_RODATA,
    SEC_BSS,
    SEC_TDATA,
    SEC_TBSS,
    SEC_STRING /* a string literal */
} IrSection;

typedef struct IrReloc {
    int64_t offset; /* where the 8-byte address goes */
    IrGlobal *sym;
    int64_t addend;
} IrReloc;

typedef struct IrData {
    IrGlobal *sym;
    int64_t size;
    int align;
    IrSection section;
    const char *section_name; /* section attribute; NULL if none */
    unsigned char *bytes;     /* NULL: all zero */
    IrReloc *relocs;          /* increasing offsets */
    int nrelocs;
} IrData;

/* ---- ir.c ---- */

/* A variable defined in this unit with external linkage, not weak, not
 * thread-local and not an alias, has a second label of the unit's own at
 * its definition (emit_data writes it): -O1 reaches the variable through
 * it, directly as sym(%rip), instead of through the GOT, as if it could
 * not be interposed (see the optimization limits). Returns whether g has
 * that label. */
int ir_has_local_alias(IrGlobal *g);
/* The name of that label: .Llocal. followed by the symbol name. */
const char *ir_local_alias(IrGlobal *g);

int ir_type_size(IrType t);
int ir_type_is_int(IrType t);   /* i8 .. i64 */
int ir_type_is_float(IrType t);
const char *ir_type_name(IrType t);
const char *ir_op_name(IrOp op);
int ir_is_terminator(IrOp op);
/* `v` truncated to the width of integer type `t` and sign-extended back. */
int64_t ir_wrap(IrType t, int64_t v);
/* The bytes of `x` as floating type `t` (f32 and f64 in IEEE 754 binary32
 * and binary64, f80 in the x87 extended format, 10 bytes): f80 is computed
 * by exact scaling so that it does not depend on how the host stores long
 * double. A NaN of f80 becomes the canonical quiet NaN. */
void ir_encode_float(unsigned char *p, IrType t, long double x);

IrFunc *ir_new_func(IrGlobal *sym, Obj *obj);
int ir_new_vreg(IrFunc *f, IrType t);
IrSlot *ir_new_slot(IrFunc *f, int64_t size, int align, Obj *var, const char *note);
/* A block not yet in the layout; ir_place_block appends it. */
IrBlock *ir_new_block(IrFunc *f);
void ir_place_block(IrFunc *f, IrBlock *b);
IrInst *ir_new_inst(IrOp op, IrType type);
void ir_append(IrBlock *b, IrInst *i);
/* Successors of the terminator of `b` into out (at most max); returns how
 * many it has. */
int ir_successors(IrBlock *b, IrBlock **out, int max);
/* Drops the blocks that cannot be reached from the entry and renumbers the
 * rest in layout order. */
void ir_remove_unreachable(IrFunc *f);
/* Calls fn on each virtual register operand that `i` reads (a, b, the
 * callee, arguments and result memory of a call, phi operands), in that
 * order; fn may rewrite it. */
void ir_map_uses(IrInst *i, void (*fn)(int *use, void *ctx), void *ctx);
/* Whether `name` is a function that may return twice (setjmp and its
 * relatives, with or without leading underscores: _setjmp, __sigsetjmp). */
int ir_returns_twice(const char *name);
/* Whether `f` calls one of them directly. */
int ir_calls_returns_twice(IrFunc *f);

void ir_print_func(FILE *out, IrFunc *f);
void ir_print_data(FILE *out, IrData *d);
/* Structural checks; an internal error names the first problem. */
void ir_verify_func(IrFunc *f);
void ir_verify_data(IrData *d);

/* ---- ssa.c: the SSA passes of -O1 (vault/CONTRACT.md, section 4.3) ---- */

/* Promotes the scalar slots whose address does not escape and that are
 * not volatile to SSA registers with pruned phi nodes; marks f as SSA.
 * May run again on a function in SSA, for slots that later passes freed.
 * Returns how many slots it promoted. */
int ssa_build(IrFunc *f);
/* Mark-and-sweep removal of instructions whose results are never used and
 * that have no side effect; drops the slots nothing refers to. Returns
 * whether it removed anything. */
int ssa_dce(IrFunc *f);
/* Folds branches whose outcome is known, removes unreachable blocks,
 * threads jumps through empty blocks and merges a block into its only
 * predecessor. Returns whether it changed anything. */
int ssa_simplify_cfg(IrFunc *f);
/* Replaces the phi nodes by copies on the incoming edges (critical edges
 * are split), sequentialized from parallel copies; f leaves SSA. */
void ssa_destroy(IrFunc *f);
/* ir_verify_func plus the SSA properties: one phi operand per predecessor
 * and every use dominated by its definition. */
void ssa_verify(IrFunc *f);

/* ---- opt_*.c: the other SSA passes of -O1 (section 4.3); each returns
 * whether it changed f ---- */

/* Sparse conditional constant propagation with folding; removes the
 * branches and blocks it proves unreachable (opt_sccp.c). */
int opt_sccp(IrFunc *f);
/* Copy propagation and trivial phi nodes (opt_copy.c). */
int opt_copy_prop(IrFunc *f);
/* Value numbering inside each block: common subexpressions and loads
 * whose value is known (opt_vn.c). */
int opt_value_number(IrFunc *f);
/* Removes stores, memsets and memcpys whose bytes are never read
 * (opt_dse.c). */
int opt_dead_stores(IrFunc *f);

/* ---- lower.c ---- */

/* Receives the lowered unit in source order (CONTRACT 2.8). A function is
 * valid only during the call: fn_arena is reset after it returns. */
typedef struct IrSink {
    void (*func)(IrFunc *f, void *ctx);
    void (*data)(IrData *d, void *ctx);
    void *ctx;
} IrSink;

void lower_program(Program *prog, const IrSink *sink);

#endif
