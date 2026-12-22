/* The machine level (vault/CONTRACT.md, sections 2.7 and 4.2): MIR is a list
 * of real x86-64 instructions per block whose operands may still be virtual
 * registers. x86.c selects it from the IR; at -O0 x86_spill_all gives every
 * virtual register a stack slot of the %rbp frame, and at -O1 regalloc.c
 * assigns them physical registers by graph coloring; emit.c writes AT&T
 * text for GNU as. abi.c places arguments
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
    R_XMM0, R_XMM1, R_XMM2, R_XMM3, R_XMM4, R_XMM5, R_XMM6, R_XMM7,
    R_XMM8, R_XMM9, R_XMM10, R_XMM11, R_XMM12, R_XMM13, R_XMM14, R_XMM15,
    R_NUM
} MReg;

#define R_NUM_GPR 16
#define REG_IS_XMM(r) ((r) >= R_XMM0)
#define REG_BIT(r) (1u << (r))
/* Registers a call may change (System V AMD64, figure 3.4): every vector
 * register is caller-saved. */
#define CALLER_SAVED                                                            \
    (REG_BIT(R_RAX) | REG_BIT(R_RCX) | REG_BIT(R_RDX) | REG_BIT(R_RSI) |      \
     REG_BIT(R_RDI) | REG_BIT(R_R8) | REG_BIT(R_R9) | REG_BIT(R_R10) |        \
     REG_BIT(R_R11) | 0xffff0000u)

/* The register class of a virtual register. Values of f80 never live in a
 * register: an x87 virtual register names a 16-byte home in memory, and
 * the x87 instructions take it as a memory operand (the x87 stack is empty
 * between instructions selected from different IR instructions, except for
 * a result in %st(0) right after a call or right before a return). */
typedef enum MVClass {
    VC_GPR,
    VC_XMM,
    VC_X87
} MVClass;

typedef enum MOpKind {
    MO_NONE,
    MO_VREG, /* reg: virtual register */
    MO_PREG, /* reg: MReg */
    MO_IMM,  /* imm; with sym, the link-time constant sym@tpoff plus imm */
    MO_MEM   /* see MBase */
} MOpKind;

typedef enum MBase {
    MB_PREG,  /* disp(%base,%index,scale); index is an MReg or -1 */
    MB_VREG,  /* disp(vreg) */
    MB_FRAME, /* frame object `base` plus disp, addressed from %rbp */
    MB_SPILL, /* the spill slot of virtual register `base` plus disp */
    MB_SYM,   /* sym+disp(%rip) */
    MB_GOT,   /* sym@GOTPCREL(%rip) */
    MB_LABEL, /* local label sym+disp(%rip) */
    MB_FS,    /* %fs:disp, the thread pointer block */
    MB_GOTTPOFF /* sym@GOTTPOFF(%rip): the TLS offset of sym, from the GOT */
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
    /* SSE scalar, size 4 (float) or 8 (double); the destination is a
     * vector register unless said otherwise */
    M_FMOV,   /* movss / movsd: register or memory on either side */
    M_ADDSF, M_SUBSF, M_MULSF, M_DIVSF,
    M_XORPF, M_ANDPF, /* xorps / andps: both operands vector registers */
    M_UCOMI,  /* flags of ops[1] compared with ops[0] (unordered: ZF PF CF set) */
    M_CVTSI2F,/* integer of ssize (4 or 8) to floating of size */
    M_CVTTF2SI,/* floating of ssize to integer of size, toward zero; the
                * destination is a general register */
    M_CVTF2F, /* floating of ssize to floating of size */
    /* x87 with one memory operand in ops[0] */
    M_FLD,    /* push; size 4, 8 or 16 (flds, fldl, fldt) */
    M_FSTP,   /* store and pop; size 4, 8 or 16 */
    M_FILD,   /* push an integer of size 2, 4 or 8 */
    M_FISTP,  /* store as an integer of size 2, 4 or 8 by the rounding mode, pop */
    M_FADDM, M_FSUBM, /* %st(0) op= the float (size 4) or double (size 8) in memory */
    M_FNSTCW, M_FLDCW, /* control word (2 bytes) */
    /* one operand in ops[0] */
    M_NEG, M_NOT,
    M_IDIV, M_DIV, /* %rdx:%rax by ops[0] */
    M_SETCC,  /* byte */
    M_PUSH,   /* 8 bytes */
    M_CALL_IND, M_JMP_IND,
    /* no operands */
    M_CEXT,   /* cltd or cqto by size: sign of %rax into %rdx */
    M_REP_MOVSB, M_REP_STOSB,
    /* x87 stack: %st(1) op %st(0) into %st(1), then pop */
    M_FADDP, M_FSUBP, M_FMULP, M_FDIVP,
    M_FCHS, M_FABS, M_FLDZ,
    M_FUCOMIP, /* flags of %st(0) compared with %st(1), pop */
    M_FPOP,    /* fstp %st(0) */
    M_CALL,   /* sym; through the PLT unless call_local */
    M_JMP,    /* target */
    M_JCC,    /* cc, target */
    M_RET,    /* leave; ret */
    M_UD2,
    M_NUM_OPS
} MOp;

/* The parity conditions follow the unordered result of a floating
 * comparison. */
typedef enum MCond {
    CC_E, CC_NE, CC_L, CC_LE, CC_G, CC_GE, CC_B, CC_BE, CC_A, CC_AE, CC_P, CC_NP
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
    int vol;          /* a volatile load or store */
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

/* A constant of .rodata that the code reads (floating constants, masks). */
typedef struct MConst {
    const char *label;
    unsigned char bytes[16];
    int size;
    int align;
} MConst;

typedef struct MFunc {
    IrFunc *ir;
    const char *name;
    int index;        /* functions numbered in the unit, for local labels */
    MBlock *blocks, *blocks_tail;
    int nblocks;
    int *vreg_size;   /* bytes per virtual register; 0: unused */
    unsigned char *vreg_cls; /* MVClass per virtual register */
    int nvregs;
    int vreg_cap;
    MFrameObj *frame; /* IR slots first, by slot id */
    int nframe;
    int frame_cap;
    int64_t *spill_off; /* per virtual register, from %rbp; set by x86_layout_frame,
                         * shared by registers whose lives do not overlap */
    int64_t frame_size;   /* bytes below %rbp; with the pushed registers, a
                           * multiple of 16 */
    unsigned saved_regs;  /* callee-saved registers the body uses, pushed by
                           * the prologue in register order */
    int64_t saved_off[R_NUM]; /* where the prologue pushes them, from %rbp */
    int dynamic_sp;       /* the body moves %rsp beyond the call areas (alloca,
                           * VLAs): returns recompute it before popping */
    Vec(MJumpTable *) tables;
    Vec(MConst *) consts;
} MFunc;

/* ---- abi.c: System V AMD64 parameter passing ---- */

/* Classes of the ABI (3.2.3). AC_NONE is NO_CLASS; SSEUP and the complex
 * classes do not occur (no vector or complex types). AC_REGS is not a
 * class of the ABI: abi_classify returns it for a value that goes in
 * registers eightbyte by eightbyte. */
typedef enum AbiClass {
    AC_NONE,
    AC_INTEGER,
    AC_SSE,
    AC_X87,
    AC_X87UP,
    AC_MEMORY,
    AC_REGS
} AbiClass;

/* One eightbyte of a value that travels in a register. */
typedef struct AbiPart {
    AbiClass cls;     /* AC_INTEGER or AC_SSE */
    int reg;          /* MReg */
    int offset;       /* byte offset in the value: 0 or 8 */
    int size;         /* bytes of the value it holds, 1 to 8 */
} AbiPart;

/* Where one argument, parameter or result goes. */
typedef struct AbiLoc {
    AbiClass cls;     /* what abi_classify said */
    int nparts;       /* > 0: in registers */
    AbiPart parts[2];
    int on_stack;     /* argument: in memory at stack_off from the first stack argument */
    int64_t stack_off;
    int64_t size;     /* bytes of the value */
    int align;
} AbiLoc;

typedef struct AbiCall {
    AbiLoc *args;     /* one per argument */
    int64_t stack_bytes; /* size of the stack arguments, a multiple of 8 */
    int nint;         /* general registers used, the hidden result pointer included */
    int nsse;         /* vector registers used, for %al of variadic calls */
    AbiLoc ret;       /* AC_NONE, AC_REGS (parts), AC_X87 (%st(0)) or
                       * AC_MEMORY (hidden pointer in %rdi, returned in %rax) */
} AbiCall;

/* The six integer argument registers, in order. */
extern const MReg abi_int_arg_regs[6];
/* Classification of a C type (ABI 3.2.3): AC_NONE (void, or a record with
 * nothing to pass), AC_REGS with the class of each of the *neb eightbytes
 * in eb (AC_INTEGER, AC_SSE or AC_NONE for one that holds only padding),
 * AC_X87 (long double, or a record that is exactly one), or AC_MEMORY. */
AbiClass abi_classify(Type *t, AbiClass eb[2], int *neb);
/* Places the arguments of a call or the parameters of a function. */
void abi_place_call(IrCall *c, IrType ret, AbiCall *out);
void abi_place_params(IrFunc *f, AbiCall *out);

/* ---- x86.c ---- */

/* Selects the MIR of `f`. */
MFunc *x86_select(IrFunc *f, int index, int optimize);
/* -O0: every virtual register lives in a stack slot (CONTRACT 4.2). */
void x86_spill_all(MFunc *mf);
/* Assigns frame offsets; run after register assignment. */
void x86_layout_frame(MFunc *mf);

/* Pieces of the MIR shared by x86.c and regalloc.c. */
int mir_new_vreg(MFunc *mf, int size, MVClass cls);
MInst *mir_new_inst(MOp op, int size);
void mir_insert_before(MBlock *b, MInst *at, MInst *i);
void mir_insert_after(MBlock *b, MInst *at, MInst *i);
/* Whether operand `pos` of i is read and whether it is written (the base
 * and index of a memory operand are always read). */
void mir_operand_roles(MInst *i, int pos, int *use, int *def);
/* Whether operand `pos` of i may be a memory operand, the other one not
 * being one. */
int mir_memory_allowed(MInst *i, int pos);

/* ---- mir_fold.c ---- */

/* -O1, before regalloc: constants and addresses of local symbols and frame
 * objects become immediates and memory operands where an instruction
 * takes them, and their definitions go when nothing reads them. */
void mir_fold_operands(MFunc *mf);

/* ---- regalloc.c ---- */

/* -O1: assigns every general and vector virtual register a physical
 * register, spilling to %rbp slots where it must, and records the
 * callee-saved registers used in saved_regs (CONTRACT 4.3, step 7). */
void regalloc(MFunc *mf);

/* ---- opt_peep.c ---- */

/* -O1, after regalloc: redundant moves and repeated loads of frame
 * locations, cmp $0 into test, jumps to the next block and through blocks
 * that only jump (CONTRACT 4.3, step 8). */
void mir_peephole(MFunc *mf);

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
