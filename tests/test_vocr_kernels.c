// The ARM11 assembly of the OCR runtime against plain C, on random numbers: every routine must give the same bits.
// Only for the 3DS's CPU: tests/build_kernels_arm.sh builds it twice (KT_SPOTTER: the spotter's file, else the
// recognizer's; each is included whole, for its static functions and types) and runs both under qemu-arm.
#include <stdio.h>
#include <stdlib.h>
#ifdef KT_SPOTTER
#include "../plugin/Sources/vocr/vocr_textspot6.c"
#else
#include "../plugin/Sources/vocr/vocr.c"
#endif

static unsigned g_seed = 1, g_checks, g_bad;
static unsigned rnd(void) { return (g_seed = g_seed * 1103515245u + 12345u) >> 8; }
static int below(int n) { return (int)(rnd() % (unsigned)n); }
static void same(const void *a, const void *b, size_t n, const char *what, int x, int y) {
    g_checks++;
    if (memcmp(a, b, n) && g_bad++ < 20) printf("FAILED: %s (%d, %d)\n", what, x, y);
}

#ifdef KT_SPOTTER
#if !TS_ARM11_ASM
#error "built without the assembly"
#endif
static Chan channel(void) {  // |bias + sum| stays inside int32, a shift the assembly has
    Chan c;
    // mostly a bias the size of the sums (a big one saturates every output), now and then up to the limit
    c.b = below(16) ? below(1 << 17) - (1 << 16) : (int32_t)(((int64_t)rnd() - (1 << 23)) * (1 + below(200)));
    if (c.b > 2130706431) c.b = 2130706431;
    if (c.b < -2130706431) c.b = -2130706431;
    c.m = (int32_t)(0x40000000u + (rnd() & 0x3FFFFFu) * 200u);
    c.sh = below(4) ? 38 + below(4) : 33 + below(12);
    c.fast = 1;
    return c;
}

static void test3x3(void) {
    static int8_t in[3][64 * 160], w[64 * 9 + 8], a[64 * 40], b[64 * 40];
    static Chan ch[64];
    int round, i, k;
    for (round = 0; round < 4000; round++) {
        const unsigned S = 1u + (unsigned)below(2), d = S == 2u ? 1u : 1u << below(3);
        const unsigned cout = 1u + (unsigned)below(64), plane = 8u * S + 2u * d + (unsigned)below(80), n = 8u;
        const int dw = below(4) != 0, lo = S == 2u && below(2) ? 0 : -128;
        const size_t os = 8u + (size_t)below(24);
        const int8_t *rows[3];
        int valid[3];
        for (i = 0; i < 3; i++)
            for (k = 0; k < (int)sizeof in[0]; k++) in[i][k] = (int8_t)(round & 1 ? below(256) - 128 : below(8) ? 0 : below(2) ? 127 : -128);
        for (k = 0; k < (int)sizeof w; k++) w[k] = (int8_t)(round & 2 ? below(256) - 128 : below(2) ? 127 : -128);
        for (k = 0; k < 64; k++) ch[k] = channel();
        for (i = 0; i < 3; i++) rows[i] = in[i] + below(4), valid[i] = i == 1 || below(4);
        memset(a, 85, sizeof a);
        memset(b, 85, sizeof b);
        k3_block_one(w, ch, lo, dw ? cout : 1u, cout, dw, rows, valid, plane, d, 0, a, os, n, S, 1);
        k3_block_one(w, ch, lo, dw ? cout : 1u, cout, dw, rows, valid, plane, d, 0, b, os, n, S, 0);
        same(a, b, sizeof a, "3x3 block (stride, dilation)", (int)S, (int)d);
    }
}

static void test1x1(void) {
    static int8_t in[64 * 8] __attribute__((aligned(8))), w[64 * 64 + 16] __attribute__((aligned(8))), a[64 * 40], b[64 * 40];
    static Chan ch[64];
    int round, k;
    for (round = 0; round < 3000; round++) {
        const unsigned cin = 2u + 2u * (unsigned)below(32), cout = 8u + 8u * (unsigned)below(8), n = 1u + (unsigned)below(8);
        const int lo = below(2) ? 0 : -128;
        const size_t os = 8u + (size_t)below(24);
        for (k = 0; k < (int)sizeof in; k++) in[k] = (int8_t)(round & 1 ? below(256) - 128 : below(2) ? 127 : -128);
        for (k = 0; k < (int)sizeof w; k++) w[k] = (int8_t)(round & 2 ? below(256) - 128 : below(2) ? 127 : -128);
        for (k = 0; k < 64; k++) ch[k] = channel();
        memset(a, 85, sizeof a);
        memset(b, 85, sizeof b);
        k1_block(w, ch, lo, cin, cout, in, a, os, n, 1, 1);
        k1_block(w, ch, lo, cin, cout, in, b, os, n, 1, 0);
        same(a, b, sizeof a, "1x1 block (channels in, pixels)", (int)cin, (int)n);
    }
}

int main(void) {
    test3x3();
    test1x1();
    printf("%u checks, %u failed (spotter)\n", g_checks, g_bad);
    return g_bad != 0;
}
#else
#ifndef VOCR_VFP_ASM
#error "built without the assembly"
#endif
void kt_vocr_prof(unsigned id) { (void)id; }

static float real(int sign) {  // an activation's size: 0 often, else 1e-4 .. 1e2
    float v = (float)(1 + below(1 << 20)) / 10000.0f;
    if (!below(3)) return 0.0f;
    return sign && below(2) ? -v : v;
}

static void sums(void) {
    static int8_t w[1024 * 16 + 64] __attribute__((aligned(16)));
    static int16_t x[1024 * 4 + 16] __attribute__((aligned(16)));
    int round, k;
    for (round = 0; round < 3000; round++) {
        const unsigned np = 1u + (unsigned)below(round % 8 ? 40 : 256);
        int32_t a[17], b[17];
        unsigned i, h;
        for (k = 0; k < (int)sizeof w; k++) w[k] = (int8_t)(round & 1 ? below(256) - 128 : below(2) ? 127 : -127);
        for (k = 0; k < (int)(sizeof x / 2); k++) x[k] = (int16_t)(round & 2 ? below(65535) - 32767 : below(2) ? 32767 : -32767);
        for (i = 0; i < 17; i++) a[i] = b[i] = 99;
        for (h = 0; h < 16; h++) b[h] = 0;
        for (i = 0; i < np; i++)
            for (h = 0; h < 8; h++) {  // [w(k, j) w(k, j + 1) w(k + 1, j) w(k + 1, j + 1)] for j = 0, 2, 4, 6
                const int w0 = w[i * 16 + (h & ~1u) * 2 + (h & 1u)], w1 = w[i * 16 + (h & ~1u) * 2 + (h & 1u) + 2];
                b[h] += w0 * x[i * 4] + w1 * x[i * 4 + 1];
                b[8 + h] += w0 * x[i * 4 + 2] + w1 * x[i * 4 + 3];
            }
        vocr__k2x8(w, x, np, a);
        same(a, b, sizeof a, "two positions' sums (pairs)", (int)np, 0);
        for (h = 0; h < 8; h++) a[h] = b[h] = 0;
        for (i = 0; i < np; i++)
            for (h = 0; h < 8; h++)
                b[h] += w[i * 16 + (h & ~1u) * 2 + (h & 1u)] * x[1 + i * 2] + w[i * 16 + (h & ~1u) * 2 + (h & 1u) + 2] * x[2 + i * 2];
        for (h = 8; h < 17; h++) a[h] = b[h] = 7;
        vocr__k1x8(w, x + 1, np, a);  // an input that starts off a word
        same(a, b, sizeof a, "one position's sums (pairs)", (int)np, 0);
    }
}

static void quantise(void) {
    static float x[512];
    static int16_t a[1024] __attribute__((aligned(8))), b[1024] __attribute__((aligned(8)));
    int round, k;
    for (round = 0; round < 4000; round++) {
        const unsigned K = 8u * (1u + (unsigned)below(32)), P = 1u + (unsigned)below(2);
        const int sign = !(round & 3), zero = !below(20);
        float sa[2], sb[2];
        unsigned p, i;
        for (k = 0; k < 512; k++) x[k] = zero ? 0.0f : real(sign);
        if (sign && below(2)) x[below((int)K)] = -0.0f;
        memset(a, 1, sizeof a);
        memset(b, 1, sizeof b);
        quant16_pairs(x, K, K, P, a, sa);
        for (p = 0; p < P; p++) {  // quant16_plain's numbers, in quant16_pairs' places
            int16_t plain[256];
            quant16_plain(x + p * K, K, K, 1, plain, sb + p);
            for (i = 0; i < K; i++) {
                if ((p | 1u) < P) b[(i & ~1u) * 2u + p * 2u + (i & 1u)] = plain[i];
                else b[p * K + i] = plain[i];
            }
        }
        same(a, b, sizeof a, "quantisation (inputs, positions)", (int)K, (int)P);
        same(sa, sb, P * 4, "quantisation's scale", (int)K, (int)P);
    }
}

static void outputs(void) {
    int round, k;
    for (round = 0; round < 4000; round++) {
        int32_t s[16];
        float scale[8], bias[8], sx[2], res[24], a[24], b[24], fs[16];
        vocr_pair j;
        for (k = 0; k < 16; k++) s[k] = (int32_t)(rnd() - (1 << 23)) * (1 + below(200)), fs[k] = (float)s[k];
        for (k = 0; k < 8; k++) scale[k] = real(0) / 1000.0f, bias[k] = real(1);
        for (k = 0; k < 24; k++) res[k] = real(0), a[k] = b[k] = 3.0f;
        sx[0] = real(0) / 30000.0f, sx[1] = real(0) / 30000.0f;
        j.is = s, j.scale = scale, j.bias = bias, j.sx = sx, j.y = a, j.ys = 16u * 4u, j.res = res, j.rs = 16u * 4u;
        k = round % 3;
        if (k == 0) vocr__out_bias(&j), pair_out(fs, NULL, scale, bias, sx, b, 16, NULL, 0, 0);
        else if (k == 1) vocr__out_relu(&j), pair_out(fs, NULL, scale, bias, sx, b, 16, NULL, 0, 1);
        else vocr__out_relu_res(&j), pair_out(fs, NULL, scale, bias, sx, b, 16, res, 16, 1);
        same(a, b, sizeof a, "a pair's outputs (kind)", k, 0);
    }
}

static void convolutions(void) {
    static float win[6 * 8 * 64], w[9 * 64], bias[64], a[4 * 8 * 64], b[4 * 8 * 64];
    int round, k;
    for (round = 0; round < 1500; round++) {
        vocr_op op;
        const int one = round & 1;
        unsigned t, y, c, dy, dx;
        memset(&op, 0, sizeof op);
        op.cout = 8u * (1u + (unsigned)below(8));
        op.cin = one ? 1u : op.cout;
        op.kh = 1u + (unsigned)below(3), op.kw = 1u + (unsigned)below(3);
        op.sh = 1u + (unsigned)below(2), op.sw = 1;
        op.h_in = op.kh + (unsigned)below(5), op.ph = (unsigned)below((int)op.kh);
        op.h_out = (op.h_in + op.ph - 1u) / op.sh;
        if (!op.h_out) op.h_out = 1;
        op.flags = F_RELU;
        op.w = w, op.bias = bias;
        for (k = 0; k < (int)(sizeof win / 4); k++) win[k] = real(1);
        for (k = 0; k < (int)(sizeof w / 4); k++) w[k] = real(1);
        for (k = 0; k < 64; k++) bias[k] = real(1);
        memset(a, 0, sizeof a);
        memset(b, 0, sizeof b);
        if (one) k_conv1(&op, win, a, 0, 3);
        else k_dw(&op, win, a, 0, 3);
        for (t = 0; t < 3; t++)
            for (y = 0; y < op.h_out; y++)
                for (c = 0; c < op.cout; c++) {
                    float v = bias[c];
                    for (dy = 0; dy < op.kh; dy++) {
                        const int r = (int)(y * op.sh) - (int)op.ph + (int)dy;
                        if (r < 0 || r >= (int)op.h_in) continue;
                        for (dx = 0; dx < op.kw; dx++) {
                            const float xv = one ? win[(t + dx) * op.h_in + (unsigned)r]
                                                 : win[((t + dx) * op.h_in + (unsigned)r) * op.cout + c];
                            v = v + w[(dy * op.kw + dx) * op.cout + c] * xv;
                        }
                    }
                    b[(t * op.h_out + y) * op.cout + c] = v > 0.0f ? v : 0.0f;
                }
        same(a, b, sizeof a, one ? "first convolution (channels, rows)" : "depthwise layer (channels, rows)", (int)op.cout, (int)op.h_out);
    }
}

static void crc(void) {
    static unsigned char p[4096];
    int round;
    size_t i, n;
    for (i = 0; i < sizeof p; i++) p[i] = (unsigned char)rnd();
    for (round = 0; round < 200; round++) {
        const size_t at = (size_t)below(8);
        uint32_t c = 0xFFFFFFFFu, got;
        int b;
        n = (size_t)below(round % 2 ? 20 : 4000);
        for (i = 0; i < n; i++)
            for (c ^= p[at + i], b = 0; b < 8; b++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        c = ~c;
        got = vocr__crc32_ieee(p + at, n);
        same(&got, &c, 4, "CRC-32 (bytes)", (int)n, 0);
    }
}

int main(void) {
    sums();
    quantise();
    outputs();
    convolutions();
    crc();
    printf("%u checks, %u failed (recognizer)\n", g_checks, g_bad);
    return g_bad != 0;
}
#endif
