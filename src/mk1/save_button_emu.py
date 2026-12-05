#!/usr/bin/env python3
"""qemu: can the UTILITY commit callback write the stick settings file?
(TEST ONLY: mk1/utility/ut_mk1.c built with SAVE_ROW = a third row SAVE TO
USB.) One deck (enabler v1 image), writable stick image with the current
MODS.BIN + MODS2.BIN, no settings file. After the mods are in: the test
UTILITY module replaces ours in RAM, WAVEFORM COLOR = 3-BAND and PHASE METER
= OFF are set, then UTILITY > SAVE TO USB > SAVE is pressed. Pass: the
callback returns (all stages), the deck stays responsive, and the file on
the image (read from the Mac after quitting) holds 3-BAND / OFF, file system
clean.

    save_button_emu.py
"""
import os
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
os.environ.setdefault("EMU_SLOT", "3")
import settings_emu as SE                                       # writable-stick emu (snapshot off) + helpers
import utility_mk1 as UT                                        # noqa: E402
import mods_all as MA                                           # noqa: E402
import shbuild                                                  # noqa: E402

E = SE.E
M = "xdj1000"
OUT = os.path.join(ROOT, "work", "settings")


def build_test_ut():
    import phasemeter_mk1 as PM
    pimg, ps = PM.build()
    sig_off = next(o for o in range(0, 0x40, 4) if struct.unpack_from("<I", pimg, o)[0] == ps["pm_hook"])
    FA = MA.M["file_api"]
    c = MA.cfg_defs()
    d = dict(NSTOCK=UT.NSTOCK, MODEB=int(UT.RGB["mode_addr"], 16), PM_BASE=PM.BASE + sig_off,
             PM_SIG=ps["pm_hook"], PM_MODE=ps["pm_mode"], SAVE_ROW=1,
             CFG_STATE=c["CFG_STATE"], CFG_WAVE=c["CFG_WAVE"], CFG_PM=c["CFG_PM"],
             FOPEN_W=int(FA["fopen_w"], 16), FWRITE_C=int(FA["fwrite_c"], 16), FCLOSE_C=int(FA["fclose_c"], 16),
             **{k.upper(): UT.H(k) for k in ("cb_nop", "cb_draw", "cb_begin", "cb_sel", "cb_q0", "cb_end")})
    src = os.path.join(HERE, "utility")
    out = os.path.join(OUT, "ut_save")
    os.makedirs(out, exist_ok=True)
    img, s = shbuild.build(out, "ut", [os.path.join(src, "utentry.S"), os.path.join(src, "ut_mk1.c")],
                           UT.BASE, UT.END_MAX, d, "_ut_head", keep=("_ut_", "_end"))
    assert struct.unpack_from("<I", img, 8)[0] == 3
    return img, s, c


UT_SAVE_REAL = None


def main():
    global UT_SAVE_REAL
    os.makedirs(OUT, exist_ok=True)
    us = {l.split()[1]: int(l.split()[0], 16) for l in open(os.path.join(ROOT, "work", "utility", "build", "ut.syms"))
          if l.strip()}
    UT_SAVE_REAL = us.get("ut_save")
    boot, mods2, ops, info, l2 = MA.cmd_build(stems=False)
    img = SE.stick(boot, mods2)
    timg, ts, c = build_test_ut()
    ok = True

    def chk(label, good):
        nonlocal ok
        print(("  ok   " if good else "  FAIL ") + label, flush=True)
        ok &= bool(good)

    p = E.start(M, stick=img, kernel=SE.KERNEL)
    u32 = lambda a: struct.unpack("<I", E.peek(M, a, 4))[0]
    try:
        t0 = time.time()
        while time.time() - t0 < 240:
            time.sleep(4)
            try:
                if u32(MA.STATE2 + 4) == 0x454E4F44:
                    break
            except Exception:
                pass
        time.sleep(5)
        cs = struct.unpack("<8I", E.peek(M, c["CFG_STATE"], 32))
        chk("mods in, settings state: no file yet (status %d), drive %r" % (cs[6], chr(cs[7] & 0xFF)),
            cs[0] == 0x4746434D and cs[6] == 2)
        real = u32(UT.COUNT) == UT.NSTOCK + 3                 # the row came with the stick's MODS2.BIN
        print("    UTILITY rows: %d (%s)" % (u32(UT.COUNT), "save row from the stick files" if real else "test module"), flush=True)
        if real:
            ts = {"ut_save": struct.unpack("<I", E.peek(M, UT.BASE + 4, 4))[0] and UT_SAVE_REAL}
        b = bytearray(timg)
        if not real:
            stock = E.peek(M, UT.TAB, UT.NSTOCK * UT.REC)
            off = ts["ut_tab"] - UT.BASE
            b[off:off + len(stock)] = stock
        g = E.Gdb(M)
        for o in range(0, len(b) if not real else 0, 0x200):
            g.wr(UT.BASE + o, bytes(b[o:o + 0x200]))
        if not real:
            n = ts["end"] - UT.BASE - len(b)
            if n > 0:
                g.wr(UT.BASE + len(b), bytes(n))
            for a in UT.POOLS:
                g.wr(a, struct.pack("<I", ts["ut_tab"]))
            g.wr(UT.COUNT, struct.pack("<I", UT.NSTOCK + 3))
        g.wr(c["CFG_WAVE"] & ~3, struct.pack("<I", 2))                 # WAVEFORM COLOR = 3-BAND
        w = struct.unpack("<I", g.rd(c["CFG_PM"] & ~3, 4))[0] & ~(0xFF << 8 * (c["CFG_PM"] & 3))
        g.wr(c["CFG_PM"] & ~3, struct.pack("<I", w))                   # PHASE METER = OFF
        g.detach()
        for st in ("tap 568 37 1500", 3, "rot 20", 2):
            E.step(M, st) if isinstance(st, str) else time.sleep(st)
        E.shot(M, os.path.join(OUT, "save_1_row.png"))
        for st in ("key 0x11:0x01:300", 2, "rot 1", 1.5):
            E.step(M, st) if isinstance(st, str) else time.sleep(st)
        E.shot(M, os.path.join(OUT, "save_2_choice.png"))
        E.step(M, "key 0x11:0x01:300")
        time.sleep(6)
        sv = struct.unpack("<6I", E.peek(M, ts["ut_save"], 24))
        E.shot(M, os.path.join(OUT, "save_3_after.png"))
        print("    ut_save: calls %d stage %d fp %#x n %d result %d drive %r" % (sv[0], sv[1], sv[2], sv[3], sv[4],
              chr(sv[5] & 0xFF) if sv[5] else "-"), flush=True)
        chk("SAVE pressed: the write ran to the end in the UTILITY callback (stage 4, result 1, 20 B)",
            sv[0] == 1 and sv[1] == 4 and sv[4] == 1 and sv[3] == 20)
        E.step(M, "tap 568 37 300")
        time.sleep(3)
        E.shot(M, os.path.join(OUT, "save_4_left.png"))
        E.step(M, "key 0x13:0x04:300")
        time.sleep(6)
        E.shot(M, os.path.join(OUT, "save_5_browse.png"))
        chk("deck still responds (running, UTILITY left, USB browse opened)", "running" in E.cmd(M, "info status"))
    finally:
        try:
            E.cmd(M, "quit")
        except OSError:
            pass
        p.wait(timeout=60)
    f = SE.read_file(img, "MODSCFG.BIN")
    want = struct.pack("<5I", 0x4746434D, 1, 2, 0, 0x4746434D ^ 1 ^ 2 ^ 0 ^ 0x5A5A5A5A)
    chk("Mac side: MODSCFG.BIN = 3-BAND / OFF (%s)" % (f.hex() if f else f), f == want)
    r = subprocess.run(["fsck_msdos", "-n", SE.part(img)], capture_output=True, text=True)
    chk("Mac side: fsck_msdos -n clean (exit %d)" % r.returncode, r.returncode == 0)
    for n_, want_ in (("MODS.BIN", boot), ("MODS2.BIN", mods2)):
        chk("Mac side: %s unchanged" % n_, SE.read_file(img, n_) == want_)
    print("RESULT:", "PASS" if ok else "FAIL")


if __name__ == "__main__":
    main()
