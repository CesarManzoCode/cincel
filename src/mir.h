/* The machine level (vault/CONTRACT.md, sections 2.7 and 4.2): MIR is a list
 * of real x86-64 instructions per block whose operands may still be virtual
 * registers. x86.c selects it from the IR; at -O0 x86_spill_all gives every
 * virtual register a stack slot of the %rbp frame (K3 plugs regalloc.c in
 * its place); emit.c writes AT&T text for GNU as. abi.c places arguments
 * and results by the System V AMD64 classification.
 *
 * Physical registers that an instruction reads or writes without naming
 * them (the divisor pair, the count of a string move, the registers a call
 * clobbers) are listed in its implicit use and def masks, so that a
 * register allocator sees every constraint.
 *
 * MIR lives in fn_arena with the IR of its function. */
#ifndef MIR_H
#define MIR_H

#include "ir.h"

typedef enum MReg {
    R_RAX, R_RCX, R_RDX, R_RBX, R_RSP, R_RBP, R_RSI, R_RDI,
    R_R8, R_R9, R_R10, R_R11, R_R12, R_R13, R_R14, R_R15,
    R_NUM
} MReg;

#define REG_BIT(r) (1u << (r))
/* Registers a call may change (System V AMD64, figure 3.4). */
#define CALLER_SAVED                                                            \
    (REG_BIT(R_RAX) | REG_BIT(R_RCX) | REG_BIT(R_RDX) | REG_BIT(R_RSI) |      \
     REG_BIT(R_RDI) | REG_BIT(R_R8) | REG_BIT(R_R9) | REG_BIT(R_R10) |        \
     REG_BIT(R_R11))

typedef enum MOpKind {
    MO_NONE,
    MO_VREG, /* reg: virtual register */
    MO_PREG, /* reg: MReg */
    MO_IMM,  /* imm */
    MO_MEM   /* see MBase */
} MOpKind;

typedef enum MBase {
    MB_PREG,  /* disp(%base,%index,scale); index is an MReg or -1 */
    MB_VREG,  /* disp(vreg) */
    MB_FRAME, /* frame object `base` plus disp, addressed from %rbp */
    MB_SPILL, /* the spill slot of virtual register `base` plus disp */
    MB_SYM,   /* sym+disp(%rip) */
    MB_GOT,   /* sym@GOTPCREL(%rip) */
    MB_LABEL  /* local label sym(%rip) */
} MBase;

typedef struct MOperand {
    MOpKind kind;
    int reg;
    int64_t imm;
    MBase base_kind;
    int base;
    int index;
    int scale;
    int64_t disp;
    const char *sym;
} MOperand;

typedef enum MOp {
    /* two operands, AT&T order: ops[0] is the source, ops[1] the destination */
    M_MOV,    /* a 64-bit immediate that does not fit 32 bits is movabs */
    M_MOVSX,  /* ssize to size */
    M_MOVZX,  /* ssize to size; 4 to 8 is a 32-bit mov */
    M_LEA,
    M_ADD, M_SUB, M_IMUL, M_AND, M_OR, M_XOR,
    M_SHL, M_SAR, M_SHR, /* ops[0] is an immediate or %cl */
    M_CMP, M_TEST,
    /* one operand in ops[0] */
    M_NEG, M_NOT,
    M_IDIV, M_DIV, /* %rdx:%rax by ops[0] */
    M_SETCC,  /* byte */
    M_PUSH,   /* 8 bytes */
    M_CALL_IND, M_JMP_IND,
    /* no operands */
    M_CEXT,   /* cltd or cqto by size: sign of %rax into %rdx */
    M_REP_MOVSB, M_REP_STOSB,
    M_CALL,   /* sym; through the PLT unless call_local */
    M_JMP,    /* target */
    M_JCC,    /* cc, target */
    M_RET,    /* leave; ret */
    M_UD2,
    M_NUM_OPS
} MOp;

typedef enum MCond {
    CC_E, CC_NE, CC_L, CC_LE, CC_G, CC_GE, CC_B, CC_BE, CC_A, CC_AE
} MCond;

typedef struct MBlock MBlock;
typedef struct MInst MInst;
typedef struct MJumpTable MJumpTable;

struct MInst {
    MInst *prev, *next;
    MOp op;
    int size;   /* operand size in bytes: 1, 2, 4 or 8 */
    int ssize;  /* source size of M_MOVSX and M_MOVZX */
    MCond cc;
    MOperand ops[2];
    MBlock *target;
    MJumpTable *table; /* M_JMP_IND through a jump table */
    const char *sym;  /* M_CALL */
    int call_local;   /* M_CALL to a symbol of this unit not visible outside */
    unsigned uses, defs; /* implicit physical registers */
};

struct MBlock {
    MBlock *next;
    int id;
    MInst *first, *last;
};

/* An object of the frame: an IR slot, or one the selector adds. */
typedef struct MFrameObj {
    int64_t size;
    int align;
    int64_t offset; /* from %rbp, set by the frame layout */
} MFrameObj;

struct MJumpTable {
    const char *label;
    MBlock **targets;
    int64_t n;
};

typedef struct MFunc {
    IrFunc *ir;
    const char *name;
    int index;        /* functions numbered in the unit, for local labels */
    MBlock *blocks, *blocks_tail;
    int nblocks;
    int *vreg_size;   /* bytes per virtual register; 0: unused */
    int nvregs;
    int vreg_cap;
    MFrameObj *frame; /* IR slots first, by slot id */
    int nframe;
    int frame_cap;
    int64_t *spill_off; /* per virtual register, from %rbp; set by x86_spill_all */
    int64_t frame_size;   /* bytes below %rbp, a multiple of 16 */
    unsigned saved_regs;  /* callee-saved registers the body uses */
    int64_t saved_off[R_NUM]; /* where the prologue saves them, from %rbp */
    Vec(MJumpTable *) tables;
} MFunc;

/* ---- abi.c: System V AMD64 parameter passing ---- */

typedef enum AbiClass {
    AC_NONE,     /* void */
    AC_INTEGER,
    AC_SSE,
    AC_X87,
    AC_MEMORY
} AbiClass;

/* Where one argument or parameter goes. */
typedef struct AbiLoc {
    AbiClass cls;
    int reg;          /* AC_INTEGER in a register: its MReg; -1 on the stack */
    int64_t stack_off;/* on the stack: offset from the first stack argument */
} AbiLoc;

typedef struct AbiCall {
    AbiLoc *args;     /* one per argument */
    int64_t stack_bytes; /* size of the stack arguments, a multiple of 8 */
    int nsse;         /* vector registers used, for %al of variadic calls */
    AbiLoc ret;
} AbiCall;

/* The six integer argument registers, in order. */
extern const MReg abi_int_arg_regs[6];
/* Classification of a scalar or aggregate C type (ABI 3.2.3). */
AbiClass abi_classify(Type *t);
/* Places the arguments of a call or the parameters of a function. */
void abi_place_call(IrCall *c, IrType ret, AbiCall *out);
void abi_place_params(IrFunc *f, AbiCall *out);

/* ---- x86.c ---- */

/* Selects the MIR of `f`. */
MFunc *x86_select(IrFunc *f, int index);
/* -O0: every virtual register lives in a stack slot (CONTRACT 4.2). */
void x86_spill_all(MFunc *mf);
/* Assigns frame offsets; run after register assignment. */
void x86_layout_frame(MFunc *mf);

/* ---- emit.c ---- */

typedef struct Emitter Emitter;
Emitter *emit_begin(FILE *out, const char *source_name);
void emit_func(Emitter *e, MFunc *mf);
void emit_data(Emitter *e, IrData *d);
/* Symbol attributes that no function or datum of the unit carries:
 * aliases and weak references. */
void emit_symbols(Emitter *e, Program *prog);
void emit_end(Emitter *e);

#endif
