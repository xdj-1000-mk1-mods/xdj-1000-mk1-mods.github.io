/* lnk.c -- colour / 3-band waveforms for tracks loaded over Pro DJ Link.
 *
 * The MK1 gets a LINK track's blue waveform and grid from the other player's
 * database service, never its colour data. But the other player's stick is a
 * drive here (models link_drive, "D:"), and the media task that opens the
 * track's audio can read any file on it (qemu, mk1/link_aopen_emu.py). Hook:
 * that task's fopen_w pool word. After the stock open of "D:/<audio path>"
 * (the second open of the same path in a row: the deck opens the loaded
 * track several times, and peeks once at the next one in the list):
 *   1. scan D:/PIONEER/rekordbox/export.pdb for the track row whose file path
 *      equals <audio path> -> its analyze path (DeviceSQL track row: subtype
 *      0x24, 21 u16 string offsets at +0x5e, [14] analyze path, [20] file path)
 *   2. read PWV4 + PWV5 from that ANLZ0000.EXT and PWV6 + PWV7 from .2EX
 *      straight into the colour slots (raw section, tag word written last)
 *   3. LINK_FLAG = 1: the snapshot code leaves the slots alone and the
 *      centre painter uses them once their length fits the loaded track
 *      (rgb_mk1.py LINK_GUARD / COPY5 patch).
 * Since 0.2.3 (bug 2b) the same is done for a track on the deck's own stick
 * (any X:/ path, pdb on that drive): the shared ANLZ context the snapshot code
 * copies from also serves the LINK server and the browse cursor. Only when the
 * own pdb has no row for it does LINK_FLAG go back to 0 (snapshot code).
 * Every address comes from mk1/models/<model>.json (-D..., lnk_mk1.py). */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#if !defined(FOPEN_W) || !defined(FREAD_C) || !defined(FCLOSE_C) || !defined(LINK_FLAG) || !defined(TRACK_LEN) || !defined(STAGE) || !defined(STAGE_END) || !defined(SLOT4) \
    || !defined(SLOT5) || !defined(SLOT6) || !defined(SLOT7) || !defined(SLOT4_MAX) || !defined(SLOT5_MAX) \
    || !defined(SLOT6_MAX) || !defined(SLOT7_MAX)
#error address defines missing (mk1/lnk_mk1.py)
#endif

#define R32(a) (*(volatile u32 *)(a))
#define TAG(a, b, c, d) ((u32)(a) | (u32)(b) << 8 | (u32)(c) << 16 | (u32)(d) << 24)
#define PATHMAX 300
#define PAGE 4096u
#define MAXPAGES 8192u                  /* 32 MB of export.pdb, then give up */

typedef u32 (*open_fn)(const u16 *, const char *, u32);
typedef u32 (*read_fn)(void *, u32, u32, u32, u32);
typedef void (*close_fn)(u32, u32);

enum { L_NONE, L_OK, L_NOPDB, L_NOROW, L_NOANLZ, L_NODATA };

struct lnk_state {
    u32 magic, opens, dopens, fetches, status, pages, got4, got5, got6, got7, same;
    u16 anlz[64];
};
struct lnk_state lnk_st = { 0x4B4E494Cu };      /* "LINK" */
static u16 last[PATHMAX];                       /* path of the previous open */
static u16 done[PATHMAX];                       /* path the slots were last filled for */
static u8 page[PAGE];

static u32 rd(void *b, u32 n, u32 fp, u32 desc)
{
    u32 r = ((read_fn)FREAD_C)(b, 1, n, fp, desc);
    return r > n ? 0 : r;
}

static u32 wlen(const u16 *s) { u32 n = 0; while (n < PATHMAX - 1 && s[n]) n++; return n; }

static int weq(const u16 *a, const u16 *b)
{
    for (u32 i = 0; i < PATHMAX; i++) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

static void wcpy(u16 *d, const u16 *s)
{
    u32 i = 0;
    for (; i < PATHMAX - 1 && s[i]; i++) d[i] = s[i];
    d[i] = 0;
}

static u32 u16at(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8; }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

/* DeviceSQL string at s (inside [.., end)): chars into out (max), 0 = none */
static u32 dstr(const u8 *s, const u8 *end, u16 *out, u32 max)
{
    if (s >= end) return 0;
    u32 h = s[0], n, wide = 0;
    const u8 *c;
    if (h & 1) {                                    /* short ASCII: length incl. this byte */
        n = h >> 1;
        if (n < 2) return 0;
        n -= 1; c = s + 1;
    } else {
        if (s + 4 > end || (h != 0x40 && h != 0x90)) return 0;
        n = u16at(s + 1);
        if (n < 5) return 0;
        n -= 4; c = s + 4;
        if (h == 0x90) { wide = 1; n >>= 1; }
    }
    if (n > max || c + (wide ? 2 * n : n) > end) return 0;
    for (u32 i = 0; i < n; i++) out[i] = wide ? (u16)u16at(c + 2 * i) : c[i];
    return n;
}

/* the analyze path of the track whose file path is t (tn chars); 0 = not found */
static u32 pdb_lookup(u16 drive, const u16 *t, u32 tn, u32 desc, u16 *out, u32 max)
{
    static u16 pdb[] = { 'D', ':', '/', 'P', 'I', 'O', 'N', 'E', 'E', 'R', '/', 'r', 'e', 'k', 'o', 'r', 'd',
                               'b', 'o', 'x', '/', 'e', 'x', 'p', 'o', 'r', 't', '.', 'p', 'd', 'b', 0 };
    static u16 tmp[PATHMAX];
    pdb[0] = drive;                                 /* the stick the track is on */
    u32 fp = ((open_fn)FOPEN_W)(pdb, "r", desc), found = 0;
    if (!fp) { lnk_st.status = L_NOPDB; return 0; }
    for (u32 pg = 0; pg < MAXPAGES && !found; pg++) {
        if (rd(page, PAGE, fp, desc) != PAGE) break;
        lnk_st.pages = pg + 1;
        if (!pg || be32(page + 8) != 0) continue;   /* file header / not a tracks page (type 0, LE = BE) */
        for (u32 r = 0x28; r + 0x5e + 42 <= PAGE; r += 2) {
            if (u16at(page + r) != 0x24) continue;
            u32 sf = r + u16at(page + r + 0x5e + 40);
            if (sf >= PAGE) continue;
            u32 n = dstr(page + sf, page + PAGE, tmp, PATHMAX - 1);
            if (n != tn) continue;
            u32 i = 0;
            while (i < n && tmp[i] == t[i]) i++;
            if (i != n) continue;
            found = dstr(page + r + u16at(page + r + 0x5e + 28), page + PAGE, out, max);
            if (found) break;
        }
    }
    ((close_fn)FCLOSE_C)(fp, desc);
    if (!found) lnk_st.status = L_NOROW;
    return found;
}

/* read up to two sections of one ANLZ file into their slots; returns a bit per section */
static u32 fetch(const u16 *path, u32 desc, u32 tag_a, u32 slot_a, u32 max_a, u32 tag_b, u32 slot_b, u32 max_b)
{
    u8 h[12];
    u32 fp = ((open_fn)FOPEN_W)(path, "r", desc), got = 0;
    if (!fp) return 0;
    if (rd(h, 12, fp, desc) == 12 && h[0] == 'P' && h[1] == 'M' && h[2] == 'A' && h[3] == 'I') {
        u32 skip = be32(h + 4);
        skip = skip >= 12 ? skip - 12 : 0;
        for (;;) {
            while (skip) {                          /* no seek on this path: read past it */
                u32 n = skip < PAGE ? skip : PAGE;
                if (rd(page, n, fp, desc) != n) goto out;
                skip -= n;
            }
            if (got == 3 || rd(h, 12, fp, desc) != 12) break;
            u32 tag = TAG(h[0], h[1], h[2], h[3]), tl = be32(h + 8), slot = 0, bit = 0;
            if (tl < 12) break;
            if (tag == tag_a && tl <= max_a) { slot = slot_a; bit = 1; }
            if (tag == tag_b && tl <= max_b) { slot = slot_b; bit = 2; }
            if (!slot || (got & bit)) { skip = tl - 12; continue; }
            u8 *d = (u8 *)slot;
            R32(slot) = 0;                          /* not valid while it is written */
            for (u32 i = 4; i < 12; i++) d[i] = h[i];
            u32 body = tl - 12, at = 12;
            while (body) {
                u32 n = body < 0x4000u ? body : 0x4000u;
                if (rd(d + at, n, fp, desc) != n) goto out;
                at += n; body -= n;
            }
            R32(slot) = tag;                        /* publish */
            got |= bit;
        }
    }
out:
    ((close_fn)FCLOSE_C)(fp, desc);
    return got;
}

/* own = 1: a track on this deck's own stick. Its slots are only taken over (flag 2,
 * cleared) once the pdb row is found; returns 0 when it is not, the snapshot code
 * then stays in charge. */
static u32 fill(const u16 *path, u32 desc, int own)
{
    static u16 w[PATHMAX];
    u16 *ap = w + 2;
    u32 n = pdb_lookup(path[0], path + 2, wlen(path + 2), desc, ap, PATHMAX - 8);
    lnk_st.got4 = lnk_st.got5 = lnk_st.got6 = lnk_st.got7 = 0;
    if (!n) return 0;
    if (own) {
        R32(LINK_FLAG) = 2;
        R32(SLOT4) = 0; R32(SLOT5) = 0; R32(SLOT6) = 0; R32(SLOT7) = 0;
    }
    ap[n] = 0;
    for (u32 i = 0; i < 63; i++) lnk_st.anlz[i] = i < n ? ap[i] : 0;
    if (n < 5 || ap[n - 4] != '.') { lnk_st.status = L_NOANLZ; return 1; }
    w[0] = path[0]; w[1] = ':';
    ap[n - 3] = 'E'; ap[n - 2] = 'X'; ap[n - 1] = 'T';
    u32 g = fetch(w, desc, TAG('P', 'W', 'V', '4'), SLOT4, SLOT4_MAX, TAG('P', 'W', 'V', '5'), SLOT5, SLOT5_MAX);
    lnk_st.got4 = g & 1; lnk_st.got5 = g >> 1;
    ap[n - 3] = '2'; ap[n - 2] = 'E'; ap[n - 1] = 'X';
    u32 g2 = fetch(w, desc, TAG('P', 'W', 'V', '6'), SLOT6, SLOT6_MAX, TAG('P', 'W', 'V', '7'), SLOT7, SLOT7_MAX);
    lnk_st.got6 = g2 & 1; lnk_st.got7 = g2 >> 1;
    lnk_st.status = (g | g2) ? L_OK : L_NODATA;
    return 1;
}

/* Staging (0.2.3, bug 2b): the auto-continue preload comes ~30 s before the end, while
 * the slots still serve the playing track. The next track's four sections go to ext2's
 * .2EX buffer (STAGE: only our snapshot path reads it, and ext2 leaves it alone while
 * LINK_FLAG is 4); at the switch the centre code (rgb_mk1.py stage_take) checks the sum
 * and copies them into the slots. Layout: header {magic, sum, end, at5, at7}, PWV4 at
 * +0x40, PWV6 at +0x2040, PWV5 at +0x3040, PWV7 after PWV5. Tracks that don't fit
 * (~11 min) or lack a section are not staged (flag 3: snapshot at the switch). */
#define STG_MAGIC 0x31475453u                       /* "STG1" */
#define STG4 (STAGE + 0x40)
#define STG6 (STAGE + 0x2040)
#define STG5 (STAGE + 0x3040)

static u32 stage(const u16 *path, u32 desc)
{
    static u16 w[PATHMAX];
    volatile u32 *sd = (volatile u32 *)STAGE;
    u16 *ap = w + 2;
    sd[0] = 0;
    u32 n = pdb_lookup(path[0], path + 2, wlen(path + 2), desc, ap, PATHMAX - 8);
    if (n < 5 || ap[n - 4] != '.') return 0;
    ap[n] = 0;
    w[0] = path[0]; w[1] = ':';
    u32 m5 = STAGE_END - STG5 < SLOT5_MAX ? STAGE_END - STG5 : SLOT5_MAX;
    ap[n - 3] = 'E'; ap[n - 2] = 'X'; ap[n - 1] = 'T';
    if (fetch(w, desc, TAG('P', 'W', 'V', '4'), STG4, SLOT4_MAX, TAG('P', 'W', 'V', '5'), STG5, m5) != 3) return 0;
    u32 at7 = (STG5 + be32((const u8 *)STG5 + 8) + 15) & ~15u;
    if (at7 + 0x100 >= STAGE_END) return 0;
    u32 m7 = STAGE_END - at7 < SLOT7_MAX ? STAGE_END - at7 : SLOT7_MAX;
    ap[n - 3] = '2'; ap[n - 2] = 'E'; ap[n - 1] = 'X';
    if (fetch(w, desc, TAG('P', 'W', 'V', '6'), STG6, SLOT6_MAX, TAG('P', 'W', 'V', '7'), at7, m7) != 3) return 0;
    u32 end = (at7 + be32((const u8 *)at7 + 8) + 3) & ~3u, sum = 0;
    for (u32 a = STG4; a < end; a += 4) sum += R32(a);
    sd[1] = sum; sd[2] = end; sd[3] = STG5; sd[4] = at7;
    sd[0] = STG_MAGIC;                              /* publish */
    return 1;
}

#ifdef CFG_STATE
/* Stick settings from the LINKED stick (format: ldr.c cfg_apply). A deck that has
 * no settings of its own this power-on (no own stick, or its stick has no valid
 * MODSCFG.BIN: loader2's state says NOFILE / BAD / nothing) takes the linked
 * stick's file at its first LINK load where one is found, once per power-on, so
 * changes made on this deck afterwards stay. Saving still goes to the deck's own
 * stick only (ext2.c cfg_save, UTILITY SAVE TO USB). */
struct cfg_state { u32 magic, wave, pm, loads, saves, fails, status, drive; };
#define CS ((volatile struct cfg_state *)CFG_STATE)
#define CFG_MAGIC 0x4746434Du
enum { C_NONE, C_LOADED, C_NOFILE, C_BAD, C_SAVED, C_WFAIL, C_LINKED };
u32 lnk_cfg[4];                                 /* tries, applied, last result, linked drive */

/* the drive letter the LINK code registered for a linked player's stick (models
 * link_drive: 12-byte entries at DRV_TAB + (letter|0x20)*12, u16 type 5), or 0 */
static u16 link_letter(void)
{
    for (u32 c = 'd'; c <= 'z'; c++)
        if (*(volatile u16 *)(DRV_TAB + c * 12) == 5)
            return (u16)(c - 0x20);
    return 0;
}

static void cfg_from_link(u16 drive, u32 desc)
{
    if (lnk_cfg[1])
        return;                                 /* already taken this power-on */
    if (CS->magic == CFG_MAGIC && CS->status != C_NONE && CS->status != C_NOFILE && CS->status != C_BAD)
        return;                                 /* this deck has its own settings */
    static const char fn[] = "/MODSCFG.BIN";
    u16 w[16];
    u32 b[6] = { 0 };                           /* 20 B, or 24 B with the tempo range (ldr.c) */
    w[0] = drive; w[1] = ':';
    for (u32 i = 0; i < sizeof(fn); i++) w[2 + i] = (u8)fn[i];
    lnk_cfg[0]++;
    lnk_cfg[3] = drive;
    u32 fp = ((open_fn)FOPEN_W)(w, "r", desc);
    if (!fp) { lnk_cfg[2] = C_NOFILE; return; }
    u32 n = rd(b, sizeof b, fp, desc);
    ((close_fn)FCLOSE_C)(fp, desc);
    if ((n != 20u && n != 24u) || b[0] != CFG_MAGIC || b[1] != 1u || b[2] > 2u || b[3] > 1u
        || b[4] != (b[0] ^ b[1] ^ b[2] ^ b[3] ^ 0x5A5A5A5Au)) {
        lnk_cfg[2] = n ? C_BAD : C_NOFILE;      /* a missing file may only read empty here */
        return;
    }
    R32(CFG_WAVE) = b[2];
    *(volatile u8 *)CFG_PM = (u8)b[3];
    if (CS->magic != CFG_MAGIC) {               /* no own stick seen: start the state, no drive to save to */
        for (u32 i = 0; i < sizeof(struct cfg_state) / 4u; i++)
            ((volatile u32 *)CFG_STATE)[i] = 0;
        CS->magic = CFG_MAGIC;
    }
    CS->wave = b[2];                            /* what the deck holds now: no needless own-stick write */
    CS->pm = b[3];
#ifdef TEMPO_RANGE
    if (n == 24u && (b[5] & 0xFFFFFF00u) == 0x474E5200u && (b[5] & 0xFFu) <= 3u)
        R32(TEMPO_RANGE) = b[5] & 0xFFu;
    if (R32(TEMPO_RANGE) <= 3u)                 /* what the deck holds now, as above */
        CS->pm |= (R32(TEMPO_RANGE) + 1u) << 8;
#endif
    CS->loads++;
    CS->status = C_LINKED;
    lnk_cfg[1] = 1;
    lnk_cfg[2] = C_LINKED;
}
#endif

/* LINK_FLAG: 0 = own-stick track (the snapshot code owns the slots), 1 = LINK track,
 * slots hold its data (or nothing: stock blue), 2 = LINK track, its data being
 * fetched, 3 = own track whose successor is preloaded but not staged (cw.c hands
 * back to the snapshot at the switch), 4 = successor staged in STAGE (cw.c copies it
 * in at the switch). Never 0 between two LINK tracks: with 0 the snapshot code would copy the
 * stale own-stick data into the slots in the middle of the fetch (bug report
 * 2026-12: overview right, centre wrong). */
static u32 busy, pfp, last_fp;
u32 lnk_busy_hits;
u32 lnk_own[4];                                 /* own-stick fetches tried, pdb row found, preloads staged, not staged */

#ifdef LNK_LOG
struct { u32 seq, ret, fp, flag; u16 tail[24]; } lnk_log[16];
#endif

u32 lnk_open(const u16 *path, const char *mode, u32 desc)
{
    u32 fp = ((open_fn)FOPEN_W)(path, mode, desc);
    lnk_st.opens++;
#ifdef LNK_LOG
    {
        u32 k = lnk_st.opens & 15, n = wlen(path), o = n > 23 ? n - 23 : 0;
        lnk_log[k].seq = lnk_st.opens;
        lnk_log[k].ret = (R32(PLAY_POS) << 16) | (R32(TRACK_LEN) & 0xffff);   /* position | track length, 1/150 s */
        lnk_log[k].fp = fp;
        lnk_log[k].flag = R32(LINK_FLAG) | (busy << 8) | ((u32)path[0] << 16);
        for (u32 i = 0; i < 24; i++) lnk_log[k].tail[i] = i + o < n ? path[i + o] : 0;
    }
#endif
    if (busy) {                                     /* another task is inside: leave it all to that one */
        lnk_busy_hits++;
        return fp;
    }
    busy = 1;
    int drv = fp && path[0] >= 'A' && path[0] <= 'Z' && path[1] == ':' && path[2] == '/';
    int link = drv && path[0] == 'D';
    int again = weq(path, last);
    wcpy(last, path);
    if (again) pfp = last_fp;                        /* a load opens the track twice: the first is the player's handle */
    last_fp = fp;
#ifdef CFG_STATE
    if (fp && !link) {                              /* a track from the own stick: settings may still come from the link */
        u16 l = link_letter();
        if (l)
            cfg_from_link(l, desc);
    }
#endif
    if (!link) {
        /* An own-stick track (bug 2b, 2026-12-09): the shared ANLZ context the
         * snapshot code copies from is also used by the LINK server and the browse
         * cursor, so it may hold another track's data. Fetch from the stick like a
         * LINK track; only when the pdb has no row does the snapshot take over. */
        u32 f = R32(LINK_FLAG);
        if (drv && !again && fp == pfp && R32(TRACK_LEN) && f != 2 && !weq(path, done)
            && (f == 0 || (done[0] && done[0] != 'D'))) {
            /* the player's handle opens another own track once: the auto-continue preload,
             * about 30 s before the end. The playing track keeps its data; at the switch
             * the centre code (rgb_mk1.py, flag 3) hands the slots back to the snapshot.
             * A manual load's first open looks the same, but the deck is unloaded then
             * (TRACK_LEN 0, emulator 2026-12-09). Flag 4 first: ext2 keeps out of the
             * buffer while it is filled (a parse already inside: the sum catches it). */
            R32(LINK_FLAG) = 4;
            if (stage(path, desc)) {
                wcpy(done, path);                   /* the slots get it at the switch */
                lnk_own[2]++;
            } else {
                R32(LINK_FLAG) = 3;                 /* not staged: snapshot at the switch */
                done[0] = 0;
                lnk_own[3]++;
            }
        } else if (drv && again && (!weq(path, done) || !f)) {
            lnk_own[0]++;
            lnk_st.status = L_NONE;
            if (fill(path, desc, 1)) {
                lnk_own[1]++;
                wcpy(done, path);
                R32(LINK_FLAG) = 1;
            } else if (R32(LINK_FLAG)) {
                R32(LINK_FLAG) = 0;
                done[0] = 0;
            }
        }
        busy = 0;
        return fp;
    }
    lnk_st.dopens++;
#ifdef CFG_STATE
    cfg_from_link(path[0], desc);
#endif
    if (!again || weq(path, done)) {                /* first open (maybe the next-track peek) / same track */
        if (again) lnk_st.same++;
        busy = 0;
        return fp;
    }
    R32(LINK_FLAG) = 2;                             /* LINK, fetching: snapshot code stays out */
    R32(SLOT4) = 0; R32(SLOT5) = 0; R32(SLOT6) = 0; R32(SLOT7) = 0;
    lnk_st.fetches++;
    lnk_st.status = L_NONE;
    fill(path, desc, 0);
    wcpy(done, path);
    R32(LINK_FLAG) = 1;                             /* data or, on failure, empty slots (stock blue) */
    busy = 0;
    return fp;
}
