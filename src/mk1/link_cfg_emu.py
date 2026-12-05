#!/usr/bin/env python3
"""qemu, two linked MK1 decks: stick settings (MODSCFG.BIN) reach a deck over
LINK (mk1/lnk/lnk.c cfg_from_link). Deck A (stock image) serves a stick with
MODSX.BIN + MODSCFG.BIN = 3-BAND / PHASE METER OFF. Deck B runs enabler v2.

  linkonly  B's stick has no mod files and no settings: B installs the mods
            over LINK, then at its first LINK load takes A's settings; a change
            on B afterwards survives the next LINK load.
  own       B's own stick has MODSX.BIN + its own MODSCFG.BIN = RGB / ON: B keeps
            its own settings after LINK loads.

    link_cfg_emu.py linkonly own
"""
import os
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import link_rgb_emu as LR                                       # noqa: E402
import loaderx_cases_emu as LC                                  # noqa: E402

M = "xdj1000"


def cfg(wave, pm):
    return struct.pack("<5I", 0x4746434D, 1, wave, pm, 0x4746434D ^ 1 ^ wave ^ pm ^ 0x5A5A5A5A)


def one(case, MA, LK, x):
    d = MA.cfg_defs()
    a_img = LC.stick("cfg_a", {"MODSX.BIN": x, "MODSCFG.BIN": cfg(2, 0)})
    b_img = (LR.A_STICK if case in ("linkonly", "utility") else
             LC.stick("cfg_b", {"MODSX.BIN": x}) if case == "ownload" else
             LC.stick("cfg_b", {"MODSX.BIN": x, "MODSCFG.BIN": cfg(1, 1)}))
    procs = [LR.run(0, "dhcp", bg=True, log=os.path.join(LR.OUT, "dhcp.log")),
             LR.run(1, "boot", M, "--stick", a_img, bg=True, log=os.path.join(LR.OUT, "deckA.log"))]
    time.sleep(70)
    procs.append(LR.run(0, "boot", M, "--stick", b_img, "--kernel", LC.KX, bg=True, log=os.path.join(LR.OUT, "deckB.log")))
    os.environ["EMU_SLOT"] = "0"
    import emu_link
    E = emu_link.E
    _, ls = LK.build(d)
    u32 = lambda a: struct.unpack("<I", E.peek(M, a, 4))[0]
    u8 = lambda a: E.peek(M, a, 1)[0]
    ok = [True]

    def chk(label, good):
        print(("  ok   " if good else "  FAIL ") + label, flush=True)
        ok[0] &= bool(good)

    def steps(*ss):
        for s in ss:
            E.step(M, s) if isinstance(s, str) else time.sleep(s)

    def state(label):
        cs = struct.unpack("<8I", E.peek(M, d["CFG_STATE"], 32))
        lc = struct.unpack("<4I", E.peek(M, ls["lnk_cfg"], 16))
        print("    %s: wave %d pm %d | cfg state magic %s status %d drive %r | lnk_cfg tries %d applied %d last %d drive %r"
              % (label, u8(d["CFG_WAVE"]), u8(d["CFG_PM"]), cs[0] == 0x4746434D, cs[6], chr(cs[7]) if cs[7] else "-",
                 lc[0], lc[1], lc[2], chr(lc[3]) if lc[3] else "-"), flush=True)
        return u8(d["CFG_WAVE"]), u8(d["CFG_PM"])

    try:
        t0 = time.time()
        while time.time() - t0 < 300:
            time.sleep(5)
            try:
                if u32(MA.STATEX + 4) == 0x454E4F44:
                    break
            except Exception:
                pass
        time.sleep(10)
        s = struct.unpack("<16I", E.peek(M, MA.STATEX, 64))
        chk("mods installed on B (via %d: %s)" % (s[12], "LINK" if s[12] == 2 else "own stick"),
            s[1] == 0x454E4F44 and s[12] == (2 if case in ("linkonly", "utility") else 1))
        w0 = state("before any LINK load")
        if case in ("utility", "ownload"):
            if case == "utility":
                steps("tap 568 37 1500", 4, "rot 20", 3)
                E.shot(M, os.path.join(LR.OUT, "cfg_utility.png"))
                w = state("UTILITY open, no track loaded")
                steps("tap 568 37 300", 3, "tap 55 197 300", 6)
                E.shot(M, os.path.join(LR.OUT, "cfg_utility_after.png"))
                chk("UTILITY opened without a track: A's settings taken, 3-BAND / OFF", w == (2, 0))
            else:
                steps("key 0x13:0x04:300", 10, "rot 1", 2, "rot 1", 2, "key 0x11:0x01:300", 6, "key 0x11:0x01:300", 20)
                w = state("own-stick track loaded")
                chk("own-stick load took the linked stick's settings: 3-BAND / OFF (own stick has none)", w == (2, 0))
            chk("deck B still responds (running)", "running" in E.cmd(M, "info status"))
            raise SystemExit(0)
        steps("tap 55 197 300", 6, "rot 1", 2, "rot 1", 2, "key 0x11:0x01:300", 6, "rot 1", 2, "key 0x11:0x01:300", 25)
        w1 = state("after LINK load 1")
        E.shot(M, os.path.join(LR.OUT, "cfg_%s_link1.png" % case))
        if case == "linkonly":
            chk("B took A's settings over LINK: 3-BAND / OFF (was %s)" % (w0,), w1 == (2, 0))
            g = E.Gdb(M)                                     # the user changes WAVEFORM COLOR on B: RGB
            g.wr(d["CFG_WAVE"] & ~3, struct.pack("<I", 1))
            g.detach()
            steps("rot 1", 2, "key 0x11:0x01:300", 25)
            w2 = state("after LINK load 2")
            chk("a change on B survives the next LINK load (RGB stays)", w2[0] == 1)
        else:
            chk("B kept its own settings: RGB / ON (A's are 3-BAND / OFF)", w0 == (1, 1) and w1 == (1, 1))
        tl = u32(0x0E43C104)
        chk("LINK track loaded (len %d), deck running" % tl, tl and "running" in E.cmd(M, "info status"))
    except SystemExit:
        pass
    finally:
        for sl in (0, 1):
            LR.run(sl, "cmd", M, "quit")
        time.sleep(4)
        for q in procs:
            q.terminate()
    print("RESULT %s: %s" % (case, "PASS" if ok[0] else "FAIL"), flush=True)


def main(av):
    import mods_all as MA
    import lnk_mk1 as LK
    x, ops, info, lx, l2 = MA.cmd_build_x(stems=False)
    for case in av:
        print("== " + case, flush=True)
        one(case, MA, LK, x)


if __name__ == "__main__":
    main(sys.argv[1:])
