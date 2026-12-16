#!/usr/bin/env python3
"""BPM with two decimals in the BPM cell (mk1/bpm/bpm.c).

Install: module, its bss zeroed, bpm_fprev = the live flush-slot value, then
the flush slot as ONE store (chains to the phase meter / STEMS UI hook).

    bpm_mk1.py build     -> work/bpm/build/bpm.bin + bpm.syms
    bpm_mk1.py emu       qemu test from state 'perform': the cell is redrawn with
                         two decimals for a set of track BPMs (screenshots in
                         work/bpm/shots), stock above 200
"""
import json
import os
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import shbuild                                                 # noqa: E402

E_ = json.load(open(os.path.join(HERE, "models", "xdj1000_113.json")))["entries"]
MOD, B = E_["bpm_module"], E_["bpm_display"]
H = lambda v: int(v, 16)
BASE, END_MAX = H(MOD["addr"]), H(MOD["end_max"])
FLUSH, FLUSH_STOCK = H(E_["flush_hook"]["slot"]), H(E_["flush_hook"]["stock"])
OUT = os.path.join(ROOT, "work", "bpm", "build")


def build():
    d = dict(TRACK_X100=H(B["track_x100"]), PITCH=H(B["pitch"]), ENGINE_X10=H(B["engine_x10"]),
             CELL_BG0=H(B["cell_bg"][0]), CELL_BG1=H(B["cell_bg"][1]), CELL_WH=H(B["cell_wh"]),
             BIG0=H(B["big0"]), BIG_STEP=H(B["big_step"]), SMALL0=H(B["small0"]), SMALL_STEP=H(B["small_step"]))
    sl = B["slots"]
    assert (B["big_w"], B["big_h"], B["small_w"], B["small_h"]) == (24, 28, 16, 20), "bpm.c assumes these sizes"
    assert sl == {"hundreds": [5, 6], "tens": [23, 6], "ones": [41, 6], "dot": [59, 28], "decimal": [65, 14]}, \
        "bpm.c slot() assumes these offsets"
    src = os.path.join(HERE, "bpm")
    img, syms = shbuild.build(OUT, "bpm", [os.path.join(src, "bpmentry.S"), os.path.join(src, "bpm.c")],
                              BASE, END_MAX, d, "_bpm_head", keep=("_bpm_", "_end"), cwd=OUT)
    assert syms["bpm_head"] == BASE, syms
    return img, syms


def install_steps(s, live_flush):
    img = bytearray(open(os.path.join(OUT, "bpm.bin"), "rb").read())
    struct.pack_into("<I", img, s["bpm_fprev"] - BASE, live_flush)
    blob = os.path.join(OUT, "bpm_installed.bin")
    open(blob, "wb").write(img)
    n = len(img)
    return ["fill %#x %#x 0" % (BASE + n, s["end"] - BASE - n),
            "load %#x %s" % (BASE, blob),
            "poke32 %#x %#x" % (FLUSH, s["bpm_flush"])]


def emu():
    import numpy as np
    from PIL import Image
    import emu as E
    model = "xdj1000"
    shots = os.path.join(ROOT, "work", "bpm", "shots")
    os.makedirs(shots, exist_ok=True)
    img, s = build()
    p = E.start(model, incoming=os.path.join(E.WORK, model, os.environ.get("BPM_STATE", "perform") + ".vm"))
    u32 = lambda a: struct.unpack("<I", E.peek(model, a, 4))[0]
    ok = True

    def chk(label, good):
        print(("ok   " if good else "FAIL ") + label, flush=True)
        return bool(good)

    def shot(tag):
        f = os.path.join(shots, tag + ".png")
        E.shot(model, f)
        a = np.asarray(Image.open(f).convert("RGB"))
        Image.fromarray(a[395:460, 690:795]).resize((105 * 4, 65 * 4), 0).save(os.path.join(shots, tag + "_cell.png"))
        return a

    def probes():
        return [u32(s[k]) for k in ("bpm_arms", "bpm_draws", "bpm_skips", "bpm_last")]

    try:
        for _ in range(240):
            if "running" in E.cmd(model, "info status"):
                break
            time.sleep(0.25)
        time.sleep(3)
        shot("0_stock")
        live = u32(FLUSH)
        for x in install_steps(s, live):
            E.step(model, x)
        ok &= chk("installed: flush slot %#x -> bpm %#x (prev %#x)" % (FLUSH, u32(FLUSH), live),
                  u32(FLUSH) == s["bpm_flush"])
        import threading
        tx, px = H(B["track_x100"]), H(B["pitch"])
        t0 = struct.unpack("<H", E.peek(model, tx, 2))[0]
        p0 = struct.unpack("<h", E.peek(model, px, 2))[0]
        time.sleep(3)
        print("idle: draws %d skips %d why %s in %s" % (u32(s["bpm_draws"]), u32(s["bpm_skips"]),
              struct.unpack("<3I", E.peek(model, s["bpm_why"], 12)), struct.unpack("<IiI", E.peek(model, s["bpm_in"], 12))), flush=True)
        shot("idle")
        sx = H(B["shown_x10"])
        d0 = probes()[1]
        w0 = struct.unpack("<3I", E.peek(model, s["bpm_why"], 12))[2]
        th = threading.Thread(target=E.step, args=(model, "hold %#x 0x10 5000" % (sx + 1)))
        th.start(); time.sleep(3); shot("held_shown"); th.join()
        c = [u32(s[k]) for k in ("bpm_calls", "bpm_cell", "bpm_draws")]
        why = struct.unpack("<3I", E.peek(model, s["bpm_why"], 12))
        ok &= chk("shown x10 held (painter copy ignored, 0.3.2): calls %d, cell %d, draws %d -> %d, mismatches %d"
                  % (c[0], c[1], d0, c[2], why[2] - w0), c[1] > 0 and c[2] > d0 and why[2] == w0)
        cases = [(px, m, t0, struct.unpack("<h", struct.pack("<H", (p0 & 0xFFFF) | m))[0]) for m in (0x0100, 0x1000, 0xE000, 0x2000)]
        for addr, mask, tb, pp in cases:
            v = (tb * (10000 + pp) + 5000) // 10000
            want = "stock" if v >= 20000 else "%d.%02d" % (v // 100, v % 100)
            d0 = probes()[1]
            th = threading.Thread(target=E.step, args=(model, "hold %#x %#x 6000" % (addr + 1, mask >> 8)))
            th.start()
            time.sleep(4)
            shot("bpm_%s" % want.replace(".", "_"))
            th.join()
            pr = probes()
            hist = list(struct.unpack("<8I", E.peek(model, s["bpm_hist"], 32)))
            print("    why %s in %s" % (struct.unpack("<3I", E.peek(model, s["bpm_why"], 12)),
                  struct.unpack("<IiI", E.peek(model, s["bpm_in"], 12))), flush=True)
            if want == "stock":
                ok &= chk("%d: stock while held (skips %d, %d in drawn %s)" % (v, pr[2], v, hist), v not in hist)
            else:
                ok &= chk("%d -> %s: arms %d draws %d -> %d, drawn %s" % (v, want, pr[0], d0, pr[1], hist),
                          pr[1] > d0 and v in hist)
            time.sleep(2)
    finally:
        E.cmd(model, "quit")
        p.wait(timeout=60)
    print("RESULT", "PASS" if ok else "FAIL")
    return ok


if __name__ == "__main__":
    a = sys.argv[1:] or ["build"]
    if a[0] == "build":
        img, s = build()
        print("bpm.bin %d B, end %#x, entry %#x" % (len(img), s["end"], s["bpm_flush"]))
    elif a[0] == "emu":
        sys.exit(0 if emu() else 1)
