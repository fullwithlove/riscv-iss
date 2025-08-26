#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

// Define memory sizes
#define IMEM_SIZE (1<<16)
#define DMEM_SIZE (1<<16)

// Define CPU state
static uint32_t pc = 0;
static uint32_t regs[32] = { 0 };
static uint8_t imem[IMEM_SIZE] = { 0 };
static uint8_t dmem[DMEM_SIZE] = { 0 };

// Define pipeline registers
static uint32_t IF_ID_inst, IF_ID_pc;
static uint32_t ID_EX_inst, ID_EX_pc;
static uint32_t EX_MEM_inst, EX_MEM_pc, EX_MEM_alu, EX_MEM_rs2;
static uint32_t MEM_WB_inst, MEM_WB_alu, MEM_WB_ldval;

// dynamic NOP encoding (addi x0,x0,0)
static uint32_t NOP;

// Define stall flags
static int stall = 0;
static uint64_t cycle = 0;

// sign-extention
static inline int32_t sign_ext(uint32_t v, int b) {
    uint32_t m = 1u << (b - 1);
    return (int32_t)((v ^ m) - m);
}

// bit-field extractors
#define OPCODE(i)   ((i) & 0x7F)
#define RD(i)       (((i)>>7)  & 0x1F)
#define FUNCT3(i)   (((i)>>12) & 0x07)
#define RS1(i)      (((i)>>15) & 0x1F)
#define RS2(i)      (((i)>>20) & 0x1F)
#define FUNCT7(i)   (((i)>>25) & 0x7F)

// Encode I-type (for NOP)
static inline uint32_t enc_I(int imm12, int rs1, int f3, int rd, int op) {
    return ((imm12 & 0xFFF) << 20) |
        ((rs1 & 0x1F) << 15) |
        ((f3 & 0x07) << 12) |
        ((rd & 0x1F) << 7) |
        (op & 0x7F);
}

// IF stage
static void IF_stage(void) {
    if (stall) {
        stall = 0;
        IF_ID_inst = NOP;
        // printf("IF: bubble\n");
        return;
    }
    if (pc >= IMEM_SIZE) {
        IF_ID_inst = NOP;
        // printf("IF: NOP at end\n");
        return;
    }
    uint32_t insn = *(uint32_t*)(imem + pc);
    IF_ID_inst = insn ? insn : NOP;
    IF_ID_pc = pc;
    pc += 4;
}

// ID stage
static void ID_stage(void) {
    ID_EX_inst = IF_ID_inst;
    ID_EX_pc = IF_ID_pc;
}

// EX stage
static void EX_stage(void) {
    uint32_t insn = ID_EX_inst;
    uint32_t opc = OPCODE(insn), f3 = FUNCT3(insn), f7 = FUNCT7(insn);
    int rd = RD(insn), r1 = RS1(insn), r2 = RS2(insn);
    int32_t imm_i = sign_ext(insn >> 20, 12);
    int32_t imm_s = sign_ext(((insn >> 25) << 5) | RD(insn), 12);
    int32_t imm_b = (((insn >> 31) & 1) << 12)
        | (((insn >> 7) & 1) << 11)
        | (((insn >> 25) & 0x3F) << 5)
        | (((insn >> 8) & 0x0F) << 1);
    imm_b = sign_ext(imm_b, 13);

    // Forwarding
    int exrd = RD(EX_MEM_inst), exop = OPCODE(EX_MEM_inst);
    uint32_t exv = EX_MEM_alu;
    int wbrd = RD(MEM_WB_inst);
    uint32_t wbv = (OPCODE(MEM_WB_inst) == 0x03 ? MEM_WB_ldval : MEM_WB_alu);
    uint32_t op1 = regs[r1];
    if (r1 && r1 == exrd && exop != 0x03) op1 = exv;
    else if (r1 && r1 == wbrd)         op1 = wbv;
    uint32_t op2 = regs[r2];
    if (r2 && r2 == exrd && exop != 0x03) op2 = exv;
    else if (r2 && r2 == wbrd)         op2 = wbv;

    uint32_t res = 0;
    switch (opc) {
    case 0x33: // R-type
        if (f3 == 0 && f7 == 0x20) res = op1 - op2;
        else if (f3 == 0)             res = op1 + op2;
        else if (f3 == 7)             res = op1 & op2;
        else if (f3 == 6)             res = op1 | op2;
        break;
    case 0x13: // ADDI
        res = op1 + imm_i;
        break;
    case 0x03: // LW
    case 0x23: // SW
        res = op1 + (opc == 0x03 ? imm_i : imm_s);
        break;
    case 0x63: { // Branch
        int take = (f3 == 0 ? op1 == op2 : op1 != op2);
        if (take) {
            pc = ID_EX_pc + imm_b;
            IF_ID_inst = NOP;
            ID_EX_inst = NOP;
            stall = 0;
            // printf("BRANCH taken\n");
        }
    } break;
    }
    EX_MEM_inst = insn;
    EX_MEM_pc = ID_EX_pc;
    EX_MEM_alu = res;
    EX_MEM_rs2 = op2;
}

// MEM stage
static void MEM_stage(void) {
    MEM_WB_inst = EX_MEM_inst;
    MEM_WB_alu = EX_MEM_alu;
    uint32_t opc = OPCODE(EX_MEM_inst);
    if (opc == 0x03) { // LW
        uint32_t addr = EX_MEM_alu;
        MEM_WB_ldval = (addr + 3 < DMEM_SIZE) ? *(uint32_t*)(dmem + addr) : 0;
        stall = 1;
        // printf("MEM load\n");
    }
    else if (opc == 0x23) { // SW
        uint32_t addr = EX_MEM_alu;
        *(uint32_t*)(dmem + addr) = EX_MEM_rs2;
        MEM_WB_ldval = 0;
        stall = 0;
        // printf("MEM store\n");
    }
    else {
        MEM_WB_ldval = 0;
        stall = 0;
    }
}

// WB stage
static void WB_stage(void) {
    uint32_t insn = MEM_WB_inst;
    uint32_t opc = OPCODE(insn);
    uint32_t rd = RD(insn);
    if (rd && (opc == 0x33 || opc == 0x13 || opc == 0x03)) {
        regs[rd] = (opc == 0x03 ? MEM_WB_ldval : MEM_WB_alu);
        // printf("WB write\n");
    }
}

// Single cycle step
static void step_cycle(void) {
    cycle++;
    WB_stage();
    MEM_stage();
    EX_stage();
    ID_stage();
    IF_stage();
}

// Dump registers
static void dump_regs(void) {
    for (int i = 0; i < 32; i++) {
        printf("x%02d = 0x%08x%s", i, regs[i], (i % 4 == 3) ? "\n" : "  ");
    }
}

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <binary>\n", argv[0]);
        return 1;
    }
    // Compute dynamic NOP
    NOP = enc_I(0, 0, 0, 0, 0x13);

    FILE* f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 1; }
    fread(imem, 1, IMEM_SIZE, f);
    fclose(f);

    printf("RV32I ISS\n");
    printf("[Enter]=step, v+Enter=dump, e+Enter=run-to-end\n");

    int c;
    while ((c = getchar()) != EOF) {
        if (c == '\n') {
            printf("Current cycle = %llu\n", (unsigned long long)cycle);
            step_cycle();
            if (IF_ID_inst == NOP && ID_EX_inst == NOP && EX_MEM_inst == NOP && MEM_WB_inst == NOP) {
                dump_regs();
                break;
            }
        }
        else if (c == 'v') {
            printf("Current cycle = %llu", (unsigned long long)cycle);
            dump_regs(); getchar();
        }
        else if (c == 'e') {
            getchar();
            do { step_cycle(); } while (!(IF_ID_inst == NOP && ID_EX_inst == NOP && EX_MEM_inst == NOP && MEM_WB_inst == NOP));
            printf("Total cycles = %llu\n", (unsigned long long)cycle);
            dump_regs();
            break;
        }
    }
    return 0;
}
