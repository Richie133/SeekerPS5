#!/usr/bin/env python3
# Checks the linked PIE (build/llvm-pie.elf) before it becomes eboot.bin, so a
# build that the console would refuse to start fails here instead.
# Adapted from fceuxs5's ps5/tools/check_imports.py (Richie133, GPL-3.0), whose
# rules come from native apps that crashed at launch on real consoles:
# - every NEEDED module must be one a native title may load (never
#   libkernel_sys / libkernel_web, which crashed Media Player Classic PS5 1.5);
# - every imported symbol must come from one of those modules' stubs;
# - no C++ runtime symbols (__cxa_* other than the C library's, _Z*, _Unwind_*,
#   __gxx_*) may be imported from the system: the app keeps its own.
#   check_imports.py <pie.elf> <sdk-lib-dir>
# SPDX-License-Identifier: GPL-3.0-or-later
import os
import shutil
import subprocess
import sys

ALLOWED = [
    "libkernel.sprx", "libSceLibcInternal.sprx", "libSceVideoOut.sprx", "libSceAudioOut.sprx",
    "libScePad.sprx", "libSceUserService.sprx", "libSceSystemService.sprx", "libSceNet.sprx",
    "libSceNetCtl.sprx", "libSceHttp2.sprx", "libSceSsl.sprx",
]
CXA_FROM_LIBC = {"__cxa_atexit", "__cxa_finalize", "__cxa_thread_atexit", "__cxa_thread_atexit_impl"}


def tool(*names):
    for n in names:
        if shutil.which(n):
            return n
    raise SystemExit("check_imports: none of %s found" % ", ".join(names))


READELF = tool("llvm-readelf-18", "llvm-readelf", "readelf")
NM = tool("llvm-nm-18", "llvm-nm", "nm")


def run(*cmd):
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout


def needed(elf):
    return [l[l.index("[") + 1:l.rindex("]")] for l in run(READELF, "-dW", elf).splitlines()
            if "(NEEDED)" in l and "[" in l]


def symbols(path, flag):
    out = set()
    for line in run(NM, "-D", flag, path).splitlines():
        parts = line.split()
        if parts:
            out.add(parts[-1].split("@")[0])
    return out


def main():
    if len(sys.argv) != 3:
        print("usage: check_imports.py <pie.elf> <sdk-lib-dir>", file=sys.stderr)
        return 2
    elf, sdk = sys.argv[1:]
    errors = []
    mods = needed(elf)
    for m in mods:
        if m not in ALLOWED:
            errors.append("NEEDED %s is not a module a native title may load" % m)
    providers = {m: symbols(os.path.join(sdk, m[:-5] + ".so"), "--defined-only")
                 for m in mods if m in ALLOWED}
    counts = {m: 0 for m in providers}
    for sym in sorted(symbols(elf, "--undefined-only")):
        found = [m for m in mods if m in providers and sym in providers[m]]
        if found:
            counts[found[0]] += 1
        else:
            errors.append("import %s is not provided by an allowed module" % sym)
        if sym.startswith(("_Z", "__gxx_", "_Unwind_")) or (sym.startswith("__cxa_") and sym not in CXA_FROM_LIBC):
            errors.append("import %s: C++ runtime symbols must not come from a system module" % sym)
    print("check_imports: NEEDED " + " ".join(mods))
    print("check_imports: imports by module: " + ", ".join("%s %d" % kv for kv in counts.items()))
    for e in errors:
        print("check_imports: ERROR: " + e)
    if errors:
        print("check_imports: FAILED - the console would refuse or crash this eboot at launch")
        return 1
    print("check_imports: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
