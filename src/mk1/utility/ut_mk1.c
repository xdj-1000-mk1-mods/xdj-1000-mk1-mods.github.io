/* ut_mk1.c -- WAVEFORM COLOR row in the MK1's own UTILITY list.
 *
 * Port of upstream tools/utility/ut.c: its WAVEFORM COLOR row (mod:
 * mk1/rgb_mk1.py) plus PHASE METER OFF/ON (pm_mode of mk1/phasemeter_mk1.py;
 * upstream switched the meter through MODS / MY SETTINGS, which MK1 lacks).
 * Same record layout (52 bytes, see ut.c), same stock callbacks, same
 * draw/commit logic. PHASE METER shows NOT INSTALLED (one value, no commit)
 * unless the meter's module is in RAM (PM_SIG = pm_hook's address, held by
 * its entry stub's literal at PM_BASE). Every address comes from mk1/models/<model>.json through
 * utility_mk1.py (-D...), none is written here.
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define R8(a)  (*(volatile u8 *)(a))

#if !defined(NSTOCK) || !defined(MODEB) || !defined(CB_NOP) || !defined(CB_DRAW) \
    || !defined(CB_BEGIN) || !defined(CB_SEL) || !defined(CB_Q0) || !defined(CB_END) \
    || !defined(PM_BASE) || !defined(PM_SIG) || !defined(PM_MODE)
#error address defines missing (mk1/utility_mk1.py)
#endif

#define R32(a) (*(volatile u32 *)(a))
#ifdef SAVE_ROW
#define NOURS 3
#else
#define NOURS 2
#endif

enum { K_WAVE, K_PM, K_SAVE };

static const u16 L_WAVE[] = u"WAVEFORM COLOR";
static const u16 L_PM[] = u"PHASE METER";
static const u16 S_BLUE[] = u"BLUE", S_RGB[] = u"RGB", S_3B[] = u"3-BAND";
static const u16 S_OFF[] = u"OFF", S_ON[] = u"ON", S_NONE[] = u"NOT INSTALLED";
static const u16 *const V_WAVE[] = {S_BLUE, S_RGB, S_3B};
static const u16 *const V_PM[] = {S_OFF, S_ON};
static const u16 *const V_NONE[] = {S_NONE};

#ifdef SAVE_ROW
/* SAVE TO USB: confirming "SAVE" writes the stick settings file (format: ldr.c
 * cfg_apply / ext2.c cfg_save) right here, from the UTILITY commit callback.
 * ut_save = test probes: calls, stage reached, handle, bytes written, result. */
static const u16 L_SAVE[] = u"SAVE TO USB";
static const u16 S_DASH[] = u"-", S_SAVE[] = u"SAVE";
static const u16 *const V_SAVE[] = {S_DASH, S_SAVE};
typedef u32 (*wopen_fn)(const u16 *, const char *, u32);
typedef u32 (*wwrite_fn)(const void *, u32, u32, u32, u32);
typedef void (*wclose_fn)(u32, u32);
struct cfg_state { u32 magic, wave, pm, loads, saves, fails, status, drive; };
#define CS ((volatile struct cfg_state *)CFG_STATE)
u32 ut_save[6];                            /* calls, stage, fp, n, result, drive */

static void save_now(void)
{
    u32 drv = CS->magic == 0x4746434Du ? CS->drive : 0;
    ut_save[0]++;
    ut_save[5] = drv;
    if (drv < 'A' || drv > 'z') { ut_save[4] = 2; return; }      /* no stick seen */
    static const char fn[] = "/MODSCFG.BIN";
    u16 w[16];
    w[0] = (u16)drv; w[1] = ':';
    for (u32 i = 0; i < sizeof(fn); i++) w[2 + i] = (u8)fn[i];
    u32 wave = R8(CFG_WAVE), pm = R8(CFG_PM);
    u32 b[5] = { 0x4746434Du, 1u, wave, pm, 0 };
    b[4] = b[0] ^ b[1] ^ b[2] ^ b[3] ^ 0x5A5A5A5Au;
    ut_save[1] = 1;
    u32 fp = ((wopen_fn)FOPEN_W)(w, "w", 0);
    ut_save[1] = 2; ut_save[2] = fp;
    if (!fp) { ut_save[4] = 3; return; }
    u32 n = ((wwrite_fn)FWRITE_C)(b, 1, sizeof b, fp, 0);
    ut_save[1] = 3; ut_save[3] = n;
    ((wclose_fn)FCLOSE_C)(fp, 0);
    ut_save[1] = 4;
    if (n != sizeof b) { ut_save[4] = 4; return; }
    CS->wave = wave; CS->pm = pm; CS->saves++;           /* the track-load save sees nothing new */
    ut_save[4] = 1;
}
#endif

int ut_draw(u32 *r, u32 ui);
int ut_commit(u32 *r);

#define REC(lbl, vals, n) {(u32)(lbl), (u32)(vals), (n), 0, 0xFFFFFFFFu, 1, \
    CB_NOP, (u32)ut_draw, CB_BEGIN, CB_SEL, (u32)ut_commit, CB_Q0, CB_END}

u32 ut_tab[NSTOCK + NOURS][13] = {
    [NSTOCK + K_WAVE] = REC(L_WAVE, V_WAVE, 3),
    [NSTOCK + K_PM]   = REC(L_PM, V_NONE, 1),
#ifdef SAVE_ROW
    [NSTOCK + K_SAVE] = REC(L_SAVE, V_SAVE, 2),
#endif
};
u32 ut_draws, ut_commits;                 /* diagnostics */

static int kind_of(u32 *r)
{
    return (int)((r - ut_tab[NSTOCK]) / 13);
}

static int pm_installed(void)
{
    return R32(PM_BASE) == PM_SIG;
}

static u32 current(int k, u32 *r)
{
#ifdef SAVE_ROW
    if (k == K_SAVE)
        return 0;                            /* always shows "-" */
#endif
    if (k == K_WAVE) {
        u32 v = R8(MODEB);
        return v < 3 ? v : 0;
    }
    if (!pm_installed()) {                   /* one value, nothing to edit */
        r[1] = (u32)V_NONE; r[2] = 1;
        return 0;
    }
    r[1] = (u32)V_PM; r[2] = 2;
    return R8(PM_MODE) == 1 ? 1 : 0;
}

typedef int (*draw_t)(u32 *, u32);

int ut_draw(u32 *r, u32 ui)
{
    int ret;
    ut_draws++;
    if (r[4] != 0xFFFFFFFFu)                 /* editing: show the choice */
        return ((draw_t)CB_DRAW)(r, ui);
    r[3] = current(kind_of(r), r);
    r[4] = r[3];                             /* stock draw skips its own */
    ret = ((draw_t)CB_DRAW)(r, ui);          /* value fetch (row 0's draw) */
    r[4] = 0xFFFFFFFFu;
    return ret;
}

int ut_commit(u32 *r)
{
    u32 v = r[4];
    if (v >= (r[2] & 0xFFFF) || v == r[3])
        return 0;
#ifdef SAVE_ROW
    if (kind_of(r) == K_SAVE) {
        if (v == 1)
            save_now();
        r[3] = 0;
        return 1;
    }
#endif
    if (kind_of(r) == K_PM) {
        if (!pm_installed())
            return 0;
        ut_commits++;
        R8(PM_MODE) = (u8)v;                 /* 0 = stock meter, 1 = Type 1 */
        r[3] = v;
        return 1;
    }
    ut_commits++;
    R8(MODEB) = (u8)v;
    r[3] = v;
    return 1;
}
