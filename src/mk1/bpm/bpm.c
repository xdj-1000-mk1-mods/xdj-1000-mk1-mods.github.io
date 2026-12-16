/* bpm.c -- the BPM cell with two decimals (MK1 v1.13).
 *
 * Stock shows the BPM at the current pitch with one decimal, rounded from
 * x10 = (track_x100 * (10000 + pitch) + 50000) / 100000 (pitch engine,
 * FUN_08cf4888). We take the same inputs at x100 and redraw the digits.
 *
 * The cell is painted as one flush request per image: the 88x53 background,
 * then hundreds / tens / ones (big 24x28), the dot (8x6) and the decimal
 * (small 16x20), each a 37-word 2DG list {.. SET 0x4C src, SET 0x58 pitch,
 * .. BLIT}. The display-flush hook sees each list before it runs:
 *   background      -> arm: compute x100 and check it against the engine's
 *                      own x10 (0x0e0c4060, same inputs, same tick). Off by
 *                      more than 1 with a new track BPM: inputs mid-update
 *                      (track load), use engine*10. With the same track BPM
 *                      the pitch moved since the engine's tick: ours is the
 *                      newer value, keep it. Stock at 200.00 and above.
 *                      (0.3.1 checked against shown_x10, the painter's copy,
 *                      which lags while the fader moves: the cell kept falling
 *                      back to x.x0 between real values, so it moved in jerks.)
 *   hundreds        -> '1' moved 6 px left, or NOP (below 100)
 *   tens / ones     -> our digit, moved 8 px left
 *   dot             -> moved 9 px left
 *   decimal         -> a 29x20 image of both decimals (rendered here from
 *                      the firmware's own small digits) in its place
 * The colour (white / orange MASTER) is the one stock chose: the parity of
 * the stock digit image. A request that is not where we expect it, or any
 * other list, is left alone and disarms. NOP = 0x08000000 words (as the
 * phase meter strips the stock meter); the call itself goes through.
 * Layout (cell at x0): big digits at x0-1 ('1' only)/+15/+33 (18 px apart as stock),
 * dot at +50, decimals at +55 and +68: the ink ends at x0+80, inside the
 * frame. A wide hundreds digit (200+) would cross the frame: stock there. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef short s16;

#define R32(a) (*(volatile u32 *)(a))
#define R16(a) (*(volatile u16 *)(a))
#define UNCACHED(p) (((u32)(p) & 0x1FFFFFFFu) | 0xA0000000u)
#define PHYS(p) ((u32)(p) & 0x1FFFFFFFu)
#define NOPW 0x08000000u
#define KEY 0xF81Fu
#define BUF_W 32                                    /* pitch of our decimals image (8-px steps) */
#define DEC_W 29                                    /* two 13-px decimals + 3 keyed columns */

volatile u32 bpm_on = 1;                            /* 0 = stock cell (a later switch) */
u32 bpm_arms, bpm_draws, bpm_skips, bpm_last;       /* test probes: armed cells, rewritten cells, stock, last x100 */
u32 bpm_hist[8], bpm_calls, bpm_cell;               /* test probes: last 8 x100 drawn (ring), flush calls, cell backgrounds */
u32 bpm_why[3], bpm_in[3];                          /* test probes: skips by reason (inputs, range, mismatch), last inputs */
static u32 armed, ax, ay, x100, col, flip, lastb;
static u16 decbuf[2][20 * BUF_W] __attribute__((aligned(32)));

static int slot(u32 dx, u32 dy)
{
    if (dx == 5 && dy == 6) return 0;               /* hundreds */
    if (dx == 23 && dy == 6) return 1;
    if (dx == 41 && dy == 6) return 2;
    if (dx == 59 && dy == 28) return 3;             /* dot */
    if (dx == 65 && dy == 14) return 4;             /* decimal */
    return -1;
}

static void arm(u32 x, u32 y)
{
    armed = 0;
    if (!bpm_on) return;
    u32 b = R16(TRACK_X100);
    int p = (s16)R16(PITCH), eng = (int)R16(ENGINE_X10);
    bpm_in[0] = b; bpm_in[1] = (u32)p; bpm_in[2] = (u32)eng;
    if (!b || b == 0xFFFFu || p < -10000 || p > 10000 || eng <= 0) { bpm_skips++; bpm_why[0]++; return; }
    u32 v = (b * (u32)(10000 + p) + 5000u) / 10000u;
    int d = (int)((v + 5u) / 10u) - eng;
    if ((d > 1 || d < -1) && b != lastb) { v = (u32)eng * 10u; bpm_why[2]++; }   /* track load: the engine's value, our layout */
    lastb = b;
    if (v >= 20000u || v < 1000u) { bpm_skips++; bpm_why[1]++; return; }
    x100 = v;
    ax = x;
    ay = y;
    col = 2;                                        /* not known yet */
    armed = 1;
    bpm_arms++;
    bpm_last = v;
}

static void nop(volatile u32 *b)
{
    for (int k = 0; k < 8; k++) b[k] = NOPW;
}

static void move(volatile u32 *b, u32 x, u32 w)
{
    u32 y0 = b[4] & 0xFFFFu, y1 = b[7] & 0xFFFFu, x1 = x + w - 1;
    b[4] = x << 16 | y0;
    b[5] = x1 << 16 | y0;
    b[6] = x1 << 16 | y1;
    b[7] = x << 16 | y1;
}

static u32 render_decimals(void)
{
    u16 *dst = (u16 *)UNCACHED(decbuf[flip]);
    u32 dg[2] = { (x100 / 10u) % 10u, x100 % 10u };
    for (int i = 0; i < 20 * BUF_W; i++) dst[i] = KEY;
    for (int k = 0; k < 2; k++) {
        const u16 *s = (const u16 *)(SMALL0 + (2u * dg[k] + col) * SMALL_STEP);
        for (int y = 0; y < 20; y++)
            for (int x = 0; x < 13; x++) {
                u16 c = s[y * 16 + x];
                if (c != KEY) dst[y * BUF_W + k * 13 + x] = c;
            }
    }
    u32 a = PHYS(decbuf[flip]);
    flip ^= 1;
    return a;
}

void bpm_on_flush(u32 dev, u32 req)
{
    (void)dev;
    bpm_calls++;
    u32 l = R32(req), end = R32(req - 4);
    if ((l >> 29) != 5 || end <= l || end - l > 0x100 || ((end - l) & 3))
        return;
    volatile u32 *w = (volatile u32 *)l;
    u32 n = (end - l) >> 2, i = 0, nb = 0;
    volatile u32 *src = 0, *pit = 0, *b = 0;
    while (i < n) {
        u32 op = w[i] >> 24, len;
        switch (op) {
        case 0x18: len = 3; break;
        case 0x40: case 0x48: len = 2; break;
        case 0x08: case 0x12: len = 1; break;
        case 0xA0: case 0xA2: case 0x80: len = 6; break;
        case 0x82: len = 8; break;
        default: len = 0; break;
        }
        if (!len || i + len > n) break;
        if (op == 0x18 && (w[i + 1] & 0xFFFu) == 0x4C) src = &w[i + 2];
        if (op == 0x18 && (w[i + 1] & 0xFFFu) == 0x58) pit = &w[i + 2];
        if (op == 0x82) { b = &w[i]; nb++; }
        if (op == 0x12) break;
        i += len;
    }
    if (nb != 1 || !src || !pit) return;
    u32 s = PHYS(*src), x = b[4] >> 16, y = b[4] & 0xFFFFu;
    if (b[2] == CELL_WH && (s == PHYS(CELL_BG0) || s == PHYS(CELL_BG1))) {
        bpm_cell++;
        arm(x, y);
        return;
    }
    if (!armed) return;
    int k = slot(x - ax, y - ay);
    if (k < 0) { armed = 0; return; }
    if (k <= 2 && col == 2) {                       /* colour of the stock digit image */
        u32 o = s - PHYS(BIG0);
        if (o < 20u * BIG_STEP && !(o % BIG_STEP)) col = (o / BIG_STEP) & 1u;
    }
    if (k == 3 || k == 4) {
        if (col == 2) {
            u32 o = s - PHYS(SMALL0);
            if (k == 4 && o < 20u * SMALL_STEP && !(o % SMALL_STEP)) col = (o / SMALL_STEP) & 1u;
        }
    }
    if (k == 0 && col == 2) {                       /* stock blank (below 100.0): ours is below 100 too */
        if (x100 < 10000u) nop(b); else armed = 0;
        return;
    }
    if (col == 2 && k != 3) { armed = 0; return; }  /* unknown image: leave stock */
    switch (k) {
    case 0:
        if (x100 < 10000u) { nop(b); break; }
        *src = BIG0 + (2u + col) * BIG_STEP;
        move(b, ax - 1, 24);
        break;
    case 1: case 2: {
        u32 d = k == 1 ? (x100 / 1000u) % 10u : (x100 / 100u) % 10u;
        if (k == 1 && x100 < 1000u) { nop(b); break; }
        *src = BIG0 + (2u * d + col) * BIG_STEP;
        move(b, ax + (k == 1 ? 15 : 33), 24);
        break;
    }
    case 3:
        move(b, ax + 50, 8);
        break;
    case 4:
        *src = render_decimals();
        *pit = BUF_W;
        b[1] = 0;
        b[2] = (u32)DEC_W << 16 | 20u;
        move(b, ax + 55, DEC_W);
        armed = 0;
        bpm_hist[bpm_draws & 7] = x100;
        bpm_draws++;
        break;
    }
}
