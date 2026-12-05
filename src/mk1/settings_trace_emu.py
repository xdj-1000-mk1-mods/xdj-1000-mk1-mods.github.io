#!/usr/bin/env python3
"""qemu: which file operations does the firmware do when a UTILITY setting is
changed and UTILITY is left, and does anything open files periodically while
idle? (Research for saving the stick settings right after a change.)
One deck (enabler v1 image), its own stick with the current mod files. gdb
breakpoints on fopen_w, the ASCII open wrapper and fwrite_c (models file_api,
stick_loader); every hit logged with phase, pc, pr, path / size.

    settings_trace_emu.py        -> work/settings/trace.txt + summary
"""
import collections
import os
import shutil
import struct
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
os.environ.setdefault("EMU_SLOT", "4")
import emu as E                                                 # noqa: E402
import loader_mk1 as LD                                         # noqa: E402

M = "xdj1000"
OUT = os.path.join(ROOT, "work", "settings")
KERNEL = os.path.join(ROOT, "work", "mk1build", "MAIN_mk1_113_version_tag_loader.img")
FOPEN_W, OPEN_R, FWRITE_C = 0x08D8611C, 0x08B78F00, 0x08D86B1A


def stick():
    src = os.path.join(OUT, "trace_stick")
    shutil.rmtree(src, ignore_errors=True)
    shutil.copytree(os.path.join(ROOT, "work", "testusb", "device"), src)
    for n in ("MODS.BIN", "MODS2.BIN"):
        shutil.copy(os.path.join(ROOT, "work", "mods_all", n), src)
    img = os.path.join(OUT, "trace_stick.img")
    subprocess.run([os.path.join(LD.NXS2, ".venv", "bin", "python"),
                    os.path.join(LD.NXS2, "scripts", "media", "make_usb_image.py"), src, img, "64"],
                   check=True, cwd=LD.NXS2, stdout=subprocess.DEVNULL)
    return img


def main():
    os.makedirs(OUT, exist_ok=True)
    p = E.start(M, stick=stick(), kernel=KERNEL)
    out = open(os.path.join(OUT, "trace.txt"), "w")
    hits = []
    phase = ["boot"]
    seen = []
    import mods_all as MA
    d = MA.cfg_defs()
    WAVE, PM = d["CFG_WAVE"], d["CFG_PM"]
    try:
        time.sleep(110)
        g = E.Gdb(M)
        for a in (FOPEN_W, OPEN_R, FWRITE_C):
            assert g.req("Z0,%x,2" % a) == "OK"
        done = threading.Event()

        def ui():
            plan = [("idle", None, 60),
                    ("utility_open", "tap 568 37 1500", 3), ("utility_row", "rot 20", 2),
                    ("utility_edit", "key 0x11:0x01:300", 2), ("utility_change", "rot -1", 1),
                    ("utility_confirm", "key 0x11:0x01:300", 4),
                    ("utility_leave", "tap 568 37 300", 6), ("after", None, 30)]
            for name, step, wait in plan:
                phase[0] = name
                if step:
                    E.step(M, step)
                time.sleep(wait)
                if name in ("idle", "utility_change", "after"):
                    E.shot(M, os.path.join(OUT, "trace_%s.png" % name))
                    seen.append((name, E.peek(M, WAVE, 4).hex(), E.peek(M, PM, 1).hex()))
            done.set()

        th = threading.Thread(target=ui, daemon=True)
        g.cont()
        th.start()
        t0 = time.time()
        g.s.settimeout(1.0)
        while not done.is_set():
            try:
                g._read_packet()
            except (TimeoutError, OSError):
                continue
            regs = bytes.fromhex(g.req("g"))
            r = struct.unpack_from("<16I", regs, 0)
            pc, pr = struct.unpack_from("<II", regs, 64)
            if pc == FOPEN_W:
                what = g.rd(r[4], 160).decode("utf-16le", "replace").split("\0")[0]
                mode = g.rd(r[5], 4).split(b"\0")[0].decode("latin1", "replace")
            elif pc == OPEN_R:
                what, mode = g.rd(r[4], 96).split(b"\0")[0].decode("latin1", "replace"), "r(db)"
            else:
                what, mode = "fp %#x %d x %d" % (r[7], r[5], r[6]), "write"
            hits.append((phase[0], pc, pr, mode, what))
            out.write("%6.1f %-16s pc=%#010x pr=%#010x %-6s %s\n" % (time.time() - t0, phase[0], pc, pr, mode, what))
            out.flush()
            g.req("z0,%x,2" % pc)
            g.s.settimeout(10)
            g.req("s")
            g.s.settimeout(1.0)
            g.req("Z0,%x,2" % pc)
            g.cont()
        g.s.settimeout(10)
        g.stop()
        for a in (FOPEN_W, OPEN_R, FWRITE_C):
            g.req("z0,%x,2" % a)
        g.detach()
        E.shot(M, os.path.join(OUT, "trace_end.png"))
        pm = E.peek(M, 0x098C71F0, 4)
        print("deck running:", "running" in E.cmd(M, "info status"))
    finally:
        try:
            E.cmd(M, "quit")
        except OSError:
            pass
        p.wait(timeout=60)
    print("settings (wave word, pm byte):", seen)
    print("%d file calls" % len(hits))
    c = collections.Counter((h[0], h[1], h[2], h[3], h[4][:70]) for h in hits)
    for (ph, pc, pr, mode, what), n in sorted(c.items(), key=lambda x: x[0][0]):
        print("  %-16s %3d x pc=%#010x pr=%#010x %-6s %s" % (ph, n, pc, pr, mode, what))


if __name__ == "__main__":
    main()
