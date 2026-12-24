/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr
 *
 * Linux x86-64: every instruction form of host_fault.c's decoder, run once on
 * ordinary memory (the CPU's own answer) and once on a trapped page (the
 * decoder's answer): result, memory and flags must be the same.
 *   gcc -O2 -Ixboxrecomp/src/platform port/tests/host_fault_x64_test.c xboxrecomp/src/platform/host_fault.c -lpthread */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include "host_fault.h"
static uint8_t *trap, shadow[4096];
static bool mmio(uint32_t va, unsigned size, int wr, uint64_t *v)
{ uint32_t o = va & 0xFFF; if (wr) memcpy(shadow + o, v, size); else { *v = 0; memcpy(v, shadow + o, size); } return true; }
static int bad, runs;
#define FL 0x8C5   /* CF PF ZF SF OF */
#define ONE(txt, C, T, INS) do { for (unsigned i = 0; i < NV; i++) for (unsigned j = 0; j < NV; j++) { \
    uint64_t m = V[i], r1 = V[j], r2 = V[j], f1, f2, mt; \
    __asm__ volatile("test %%eax,%%eax\n\t" INS "\n\tpushfq\n\tpop %1" : [r] "+" C(r1), "=&r"(f1) : [m] "r"(&m) : "cc", "memory"); \
    memcpy(shadow + 16, &V[i], 8); \
    __asm__ volatile("test %%eax,%%eax\n\t" INS "\n\tpushfq\n\tpop %1" : [r] "+" C(r2), "=&r"(f2) : [m] "r"(trap + 16) : "cc", "memory"); \
    memcpy(&mt, shadow + 16, 8); runs++; \
    if (r1 != r2 || m != mt || ((f1 ^ f2) & FL)) { if (bad++ < 10) printf("BAD %s m=%llx r=%llx\n", txt, (unsigned long long)V[i], (unsigned long long)V[j]); } } } while (0)
#define SZ(op, s, mod) ONE(op s " r,m", "q", 0, op s " %" mod "[r],(%[m])"); ONE(op s " m,r", "q", 0, op s " (%[m]),%" mod "[r]")
#define ALU(op) SZ(op, "b", "b"); SZ(op, "w", "w"); SZ(op, "l", "k"); SZ(op, "q", "q"); \
    ONE(op " imm8", "q", 0, op "l $3,(%[m])"); ONE(op " -imm8", "q", 0, op "l $-7,(%[m])"); ONE(op " imm32", "q", 0, op "l $0x12345678,(%[m])"); \
    ONE(op " b imm", "q", 0, op "b $0x81,(%[m])"); ONE(op " w imm", "q", 0, op "w $0x1234,(%[m])"); ONE(op " q imm", "q", 0, op "q $-70000,(%[m])")
int main(void)
{
    static const uint64_t V[] = { 0, 1, 3, 4, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0x7FFFFFFF, 0x80000000u, 0xFFFFFFFFu, 0x7FFFFFFFFFFFFFFFull, 0x8000000000000000ull, ~0ull, 0x123456789ABCDEF0ull };
    enum { NV = sizeof V / sizeof V[0] };
    trap = mmap(0, 4096, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (trap == MAP_FAILED || !host_trap_register(trap, 0xFE820000u, 4096, mmio)) { puts("no trap"); return 2; }
    ALU("cmp"); ALU("add"); ALU("sub"); ALU("and"); ALU("or"); ALU("xor");
    ONE("testb", "q", 0, "testb %b[r],(%[m])"); ONE("testl", "q", 0, "testl %k[r],(%[m])"); ONE("testq", "q", 0, "testq %q[r],(%[m])");
    ONE("testb imm", "q", 0, "testb $0x80,(%[m])"); ONE("testl imm", "q", 0, "testl $0x80000001,(%[m])"); ONE("testw imm", "q", 0, "testw $0x8001,(%[m])");
    ONE("movl load", "q", 0, "movl (%[m]),%k[r]"); ONE("movl store", "q", 0, "movl %k[r],(%[m])"); ONE("movl imm", "q", 0, "movl $5,(%[m])");
    ONE("movzbl", "q", 0, "movzbl (%[m]),%k[r]"); ONE("movswl", "q", 0, "movswl (%[m]),%k[r]");
    printf("%d comparisons, %d bad\n", runs, bad);
    return bad != 0;
}
