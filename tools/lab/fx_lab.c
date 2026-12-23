/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Times kernels of tankg_fx, old and new, on this core with interrupts off, and compares their outputs; then single instructions
 * and pairs, 16 at a time, 200 rounds. tools/lab/build.sh puts it in a firmware of its own. */
#include <stdint.h>
#include "lab_old_nam.h"
#include "lab_old_rs.h"
#include "fx_twice.h"
struct pairs { const uint32_t *w; const uint32_t **taps; int32_t *rec; const int32_t *k; int32_t *end; };
struct run { const int16_t *k; const int32_t *s; float *out; uint32_t n, p; };
uint32_t nam_ring(int16_t *p, const int32_t *rec, uint32_t nf, uint32_t sh);
void nam_pairs6(struct pairs *j); void nam_pairs15(struct pairs *j);
void nam_head(const int32_t *s, const int32_t *k, float *y, uint32_t n);
void rs_up(struct run *j); void rs_down(struct run *j);
uint32_t fx_ticks(void);
static uint32_t seed = 1;
static uint32_t rnd(void) { seed = seed * 1664525u + 1013904223u; return seed ^ seed >> 15; }
static uint32_t buf[2400] __attribute__((aligned(8)));   /* inputs */
static uint32_t o0[240], o1[240];
#define N 32u
static uint32_t best;
#define TIME(code) do { uint32_t r_; best = ~0u; for (r_ = 0; r_ < 4u; r_++) { uint32_t t_; setup(); t_ = fx_ticks(); code; t_ = fx_ticks() - t_; if (t_ < best) best = t_; } } while (0)
static int32_t w0[80], k0[20] __attribute__((aligned(8))), k1[17];
static const uint32_t *tp[15];
static struct pairs j; static struct run r;
static uint32_t *rec; static uint32_t K;
static void setup(void)
{
    uint32_t i;
    for (i = 0; i < 15u; i++) tp[i] = &buf[(i * 41u) * 3u % 1200u];
    for (i = 0; i < 224u; i++) rec[i] = (uint32_t)((int32_t)buf[1500u + i] >> 6);
}
static uint32_t same(uint32_t n) { uint32_t i, d = 0; for (i = 0; i < n; i++) d += o0[i] != o1[i]; return d; }
#define STR_(x) #x
#define STR(x) STR_(x)
/* one instruction (or pair) 16 times, 200 rounds */
#define M(name, body) void name(uint32_t *p); \
    __asm__(".section .text." #name ",\"ax\",@progbits\n.align 4\n.globl " #name "\n.type " #name ",@function\n" #name ":\n[--sp] = {rets, r15-r4}\n r1 = 200\n r4 = r0 + 512\n r2 = 3\n r3 = 5\n r6 = 7\n r7 = 9\n r12 = 0\n r13 = 0x3F800000\n r8 = 0\n r9 = 0\n r10 = 0\n r11 = 0\n r14 = 0x3F800000\n r15 = 0x3F800000\n1:\n .rept 4\n" body ".endr\n if (--r1 != 0) goto 1b\n{pc, r15-r4} = [sp++]\n .size " #name ", .-" #name "\n.text\n");
#define X4(a) a "\n" a "\n" a "\n" a "\n"
M(m_nop, X4("nop"))
M(m_add, X4("r12 = r13 + r14"))
M(m_mac16, X4("r9_r8 += r6.l,r6.l *|* r3.h,r3.l (ssat)"))
M(m_mac16r, "r9_r8 += r6.l,r6.l *|* r3.h,r3.l (ssat)\nr11_r10 += r6.l,r6.l *|* r3.h,r3.l (ssat)\nr13_r12 += r6.l,r6.l *|* r3.h,r3.l (ssat)\nr9_r8 += r6.l,r6.l *|* r3.h,r3.l (ssat)\n")
M(m_mac16ld, X4("r9_r8 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\nr5 = [r0+8]"))
M(m_mac16st, X4("r9_r8 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\n[r4+8] = r7"))
M(m_mac16ldst, "r9_r8 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\nr5 = [r0+8]\nr11_r10 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\n[r4+8] = r7\nr9_r8 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\nr5 = [r0+12]\nr11_r10 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\n[r4+12] = r7\n")
M(m_ld, X4("r5 = [r0+8]"))
M(m_ldd, X4("r9_r8 = d[r0+8]"))
M(m_st, X4("[r4+8] = r7"))
M(m_lduse, X4("r5 = [r0+8]\nr12 = r5 + r14"))
M(m_lduse1, X4("r5 = [r0+8]\nr13 = r14 + r15\nr12 = r5 + r14"))
M(m_mac64, X4("r9_r8 += r6 * r3 (s)"))
M(m_mac64r, "r9_r8 += r6 * r3 (s)\nr11_r10 += r6 * r3 (s)\nr9_r8 += r6 * r3 (s)\nr11_r10 += r6 * r3 (s)\n")
M(m_mac64ld, X4("r9_r8 += r6 * r3 (s)  #\nr5 = [r0+8]"))
M(m_mac64use, X4("r9_r8 = r6 * r3 (s)\nr12 = r9 + r14"))
M(m_smax, X4("r12 = smax(r12, r13)"))
M(m_fadd, X4("r12 = r13 + r14 (f)"))
M(m_faddc, X4("r12 = r12 + r14 (f)"))
M(m_faddld, X4("r12 = r13 + r14 (f)  #\nr5 = [r0+8]"))
M(m_fmul, X4("r12 = r13 * r14 (f)"))
M(m_fmulc, X4("r12 = r12 * r14 (f)"))
M(m_fmac, X4("r12 += r13 * r14 (f)"))
M(m_ldh, X4("r5 = h[r0+8] (s)"))
M(m_macrld, "r9_r8 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\nr5 = [r0+8]\nr11_r10 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\nr5 = [r0+12]\nr13_r12 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\nr5 = [r0+16]\nr15_r14 += r6.l,r6.l *|* r3.h,r3.l (ssat)  #\nr5 = [r0+20]\n")
M(m_ldseq, "r5 = [r0+8]\nr5 = [r0+12]\nr5 = [r0+16]\nr5 = [r0+20]\n")
M(m_ld2add, "r5 = [r0+8]\nr12 = r13 + r14\nr5 = [r0+12]\nr12 = r13 + r14\n")
M(m_addld, X4("r12 = r13 + r14  #\nr5 = [r0+8]"))
M(m_fldst, "r12 = r13 + r14 (f)  #\nr5 = [r0+8]\nr12 = r13 + r14 (f)  #\n[r4+8] = r7\nr12 = r13 + r14 (f)  #\nr5 = [r0+12]\nr12 = r13 + r14 (f)  #\n[r4+12] = r7\n")
M(m_flduse, X4("r12 = r13 + r14 (f)  #\nr5 = [r0+8]\nr10 = r5 + r14 (f)"))
M(m_sth, X4("h[r4+8] = r7"))
M(m_insert, X4("r12 <= insert(r13, p:16, l:16)"))
M(m_umin, X4("r12 = umin(r12, r13)"))
M(m_shift, X4("r12 = r13 >>> r2"))
static void (*const micro[])(uint32_t *) = {m_nop, m_add, m_mac16, m_mac16r, m_mac16ld, m_mac16st, m_mac16ldst, m_ld, m_ldd, m_st, m_lduse, m_lduse1,
    m_mac64, m_mac64r, m_mac64ld, m_mac64use, m_smax, m_fadd, m_faddc, m_faddld, m_fmul, m_fmulc, m_ldh, m_fmac, m_macrld, m_ldseq, m_ld2add, m_addld, m_fldst, m_flduse, m_sth, m_insert, m_umin, m_shift};
static const char *const mname[] = {"nop","add","mac16 dep","mac16 rot","mac16|ld","mac16|st","mac16|ld,st","ld","ldd","st","ld use","ld x use",
    "mac64 dep","mac64 rot","mac64|ld","mac64 use","smax","fadd","fadd dep","fadd|ld","fmul","fmul dep","ldh","fmac","mac16 rot|ld","ld seq","ld,add","add|ld","fadd|ld,st","fadd|ld,use","sth","insert","umin","shift"};
#define MICROS (sizeof micro / sizeof *micro)
/* test t: its name, ticks (24 MHz) old and new, differing words; 0: no more. Called with interrupts off */
const char *lab(uint32_t t, uint32_t *a, uint32_t *b, uint32_t *bad)
{
    uint32_t i;
    *a = *b = *bad = 0;
    rec = o0;
    if (t == 0) {
        for (i = 0; i < 2400u; i++) buf[i] = rnd();
        for (i = 0; i < 80u; i++) w0[i] = (int32_t)(rnd() & 0x0FFF0FFFu);
        for (i = 0; i < 17u; i++) k1[i] = (int32_t)rnd() >> 3;
        for (i = 0; i < 14u; i++) k0[i] = k1[i];
        for (i = 0; i < 6u; i++) k0[14u + i] = k1[14u + i / 2u];
        return "start";
    }
    if (t <= 2u) {                              /* the same weights: 9 a tap, two a word; the old ones' tap is 5 words */
        static uint32_t wo[75];
        uint32_t n;
        const int16_t *h = (const int16_t *)(const void *)w0;
        K = t == 1u ? 6u : 15u;
        for (n = 0; n < K; n++) for (i = 0; i < 5u; i++) wo[n * 5u + i] = (uint16_t)h[n * 9u + 2u * i] | (i < 4u ? (uint32_t)(uint16_t)h[n * 9u + 2u * i + 1u] << 16 : 0u);
        TIME((j = (struct pairs){wo, tp, (int32_t *)rec, k1, (int32_t *)rec + 7u * N}, t == 1u ? onam_pairs6(&j) : onam_pairs15(&j)));
        *a = best; rec = o1;
        TIME((j = (struct pairs){(uint32_t *)w0, tp, (int32_t *)rec, k0, (int32_t *)rec + 7u * N}, t == 1u ? nam_pairs6(&j) : nam_pairs15(&j)));
        *b = best; *bad = same(7u * N);
        return t == 1u ? "pairs6" : "pairs15";
    }
    if (t == 3u) {
        static uint32_t q0[104], q1[104];
        uint32_t x = 0, y = 0;
        TIME(x = onam_ring((int16_t *)q0, (int32_t *)rec, N, 3)); *a = best;
        TIME(y = nam_ring((int16_t *)q1, (int32_t *)rec, N, 3)); *b = best;
        for (i = 0; i < 99u; i++) *bad += q0[i] != q1[i];
        *bad += x != y;
        return "ring";
    }
    if (t == 4u) {
        for (i = 0; i < 48u; i++) w0[i] = (int32_t)rnd() >> 5;
        for (i = 0; i < 240u; i++) buf[i] = (uint32_t)((int32_t)buf[i] >> 1);
        TIME(onam_head((int32_t *)buf, w0, (float *)o0, N / 2u)); *a = best;
        rec = &o1[0];                           /* (setup writes there: the old output stays) */
        TIME(nam_head((int32_t *)buf, w0, (float *)o1, N / 2u)); *b = best;
        *bad = same(N);
        return "head";
    }
    if (t <= 6u) {
        for (i = 0; i < 240u; i++) buf[i] = (uint32_t)((int32_t)buf[i] >> 5);
        TIME((r = (struct run){(int16_t *)&buf[300], (int32_t *)buf, (float *)o0, 128u, 5u}, t == 5u ? ors_up(&r) : ors_down(&r))); *a = best;
        for (i = 0; i < 128u; i++) o0[i] = o0[i];
        { static uint32_t keepr[128]; for (i = 0; i < 128u; i++) keepr[i] = o0[i];
        TIME((r = (struct run){(int16_t *)&buf[300], (int32_t *)buf, (float *)o1, 128u, 5u}, t == 5u ? rs_up(&r) : rs_down(&r))); *b = best;
        for (i = 0; i < 128u; i++) *bad += keepr[i] != o1[i]; }
        return t == 5u ? "rs_up x128" : "rs_down x128";
    }
    if (t == 7u) {
        float *f = (float *)buf;
        for (i = 0; i < 80u; i++) f[i] = (float)((int32_t)rnd() >> 8) * (1.0f / 8388608.0f);
        TIME({ uint32_t n; for (n = 0; n < N; n++) { float s = 0.0f; const float *p = f + n; for (i = 0; i < HB_N / 2; i++) s += hb[i] * (p[i] + p[HB_N - 1u - i]); ((float *)o0)[n] = s; } });
        *a = best;
        { static uint32_t keepr[32]; for (i = 0; i < 32u; i++) keepr[i] = o0[i];
        TIME(hb_taps(f, (float *)o1, 1, N)); *b = best;
        for (i = 0; i < 32u; i++) *bad += keepr[i] != o1[i]; }
        return "halfband";
    }
    if (t - 8u < MICROS) {
        rec = o0;
        TIME(micro[t - 8u](&buf[400]));
        *a = best;
        return mname[t - 8u];
    }
    t -= 8u + MICROS;
    if (t < 3u) {                               /* the same reads from other places */
        static uint32_t in3[64] __attribute__((section(".bss.ram3")));
        static const char *const from[] = {"ld seq ram2", "ld seq ram3", "ld seq flash"};
        TIME(m_ldseq(t == 0 ? (uint32_t *)0x01C04000 : t == 1u ? in3 : (uint32_t *)(uintptr_t)hb));
        *a = best;
        return from[t];
    }
    return 0;
}
