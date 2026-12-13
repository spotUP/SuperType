#!/usr/bin/env python3
"""Host check: every library call SuperType compiles against the 1.3 FD files.

The call offsets come from the NDK inline headers the build uses (inline/<lib>_protos.h); the
called names from the preprocessed source (vc -E), so comments and unused macros do not count.
A call must exist in the 1.3 FD at the same offset, or be listed in NEWER: calls that the
source reaches only behind its `v37` (exec 37) or graphics 39 branch. Exit 0 when clean.
Usage: tools/fdcheck.py [supertype.c]
"""
import os, re, subprocess, sys, tempfile
VTCON = os.environ.get('VTCON') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'UP-Term', 'vtcon')   # sibling checkout of UP-Term

NDK = os.environ.get("NDK", os.path.join(VTCON, "vendor/ndk-3.2r4-Include_H"))
CFG = os.environ.get("CFG", os.path.join(VTCON, "build/vbcc-aos68k.cfg"))
FD13 = os.environ.get("FD13", os.path.expanduser("~/opt/amiga16/m68k-amigaos/ndk/lib/fd13"))
LIBS = {"exec": "exec_lib.fd", "dos": "dos_lib.fd", "graphics": "graphics_lib.fd", "intuition": "intuition_lib.fd"}
# behind `if (v37)` / `!v37` else-branches, or graphics 39 (colour forced off below it)
NEWER = {"StackSwap": "v37", "ReadArgs": "v37", "FreeArgs": "v37", "PrintFault": "v37", "PutStr": "v37",
         "GetVar": "v37", "AllocDosObject": "v37", "FreeDosObject": "v37", "DoPkt": "v37 + gfx 39 (rbStart)",
         "GetBitMapAttr": "gfx 39", "GetRGB32": "gfx 39"}


def fd(path):
    out, off = {}, 0
    for line in open(path, encoding="latin-1"):
        line = line.strip()
        if line.startswith("##bias"):
            off = int(line.split()[1])
        elif line and not line.startswith(("*", "#")) and "(" in line:
            out[line.split("(")[0]] = off
            off += 6
    return out


def main():
    src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "supertype.c")
    with tempfile.TemporaryDirectory() as td:
        c = os.path.join(td, "st.c")
        open(c, "wb").write(open(src, "rb").read())
        # vc -E writes st.i beside the source (-I: the source's own headers, else the calls vanish), then still tries a link that fails: only st.i counts
        subprocess.run(["vc", "+" + CFG, "-I" + os.path.dirname(os.path.abspath(src)), "-I" + NDK, "-c99", "-E", c], cwd=td, capture_output=True)
        text = open(os.path.join(td, "st.i"), encoding="latin-1").read()
    bad = 0
    for lib, fdname in LIBS.items():
        hdr = open(os.path.join(NDK, "inline", lib + "_protos.h"), encoding="latin-1").read()
        ndk = {m.group(1): int(m.group(2)) for m in re.finditer(r"__(\w+)\(__reg\(\"a6\"\)[^;]*?jsr\\t-(\d+)\(a6\)", hdr)}
        old = fd(os.path.join(FD13, fdname))
        for name in sorted(ndk):
            if not re.search(r"\b__%s\s*\((?!\s*__reg)" % name, text):   # a call, not the inline declaration
                continue
            o = ndk[name]
            if name in old and old[name] == o:
                print("[OK]    %-10s %-18s -%d" % (lib, name, o))
            elif name in old:
                print("[ERROR] %-10s %-18s NDK -%d, 1.3 FD -%d" % (lib, name, o, old[name])); bad += 1
            elif name in NEWER:
                print("[OK]    %-10s %-18s -%d not in 1.3, guarded: %s" % (lib, name, o, NEWER[name]))
            else:
                print("[ERROR] %-10s %-18s -%d not in 1.3 FD and not guarded" % (lib, name, o)); bad += 1
    print("[%s] %d problem(s)" % ("OK" if not bad else "ERROR", bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
