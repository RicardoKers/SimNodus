# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""Runs the .cir decks of this folder with the ngspice shared library (the
ngspice.dll / libngspice.so SimNodus ships) instead of the ngspice console
program, which run_ng.py and run_ng2.py expect on PATH. Writes the same
*_out.txt files (wrdata in each deck's .control block), plus
ngspice_shared_times.json and ngspice_shared_stats.json.

Usage (from this folder): python run_ng_shared.py path/to/ngspice.dll
"""
import ctypes
import json
import os
import re
import sys
import time

lib_path = os.path.abspath(sys.argv[1])
if hasattr(os, "add_dll_directory"):
    os.add_dll_directory(os.path.dirname(lib_path))
ng = ctypes.CDLL(lib_path)

lines = []
SendChar = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_void_p)
SendStat = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_void_p)
ControlledExit = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.c_bool, ctypes.c_bool, ctypes.c_int, ctypes.c_void_p)


@SendChar
def send_char(text, ident, user):
    lines.append(text.decode(errors="replace"))
    return 0


@SendStat
def send_stat(text, ident, user):
    return 0


@ControlledExit
def controlled_exit(status, unload, quit_, ident, user):
    return 0


ng.ngSpice_Init(send_char, send_stat, controlled_exit, None, None, None, None)
ng.ngSpice_Command.argtypes = [ctypes.c_char_p]

times, stats = {}, {}
for name in ["empty", "rect", "buck", "buck_gear", "ring"]:
    lines.clear()
    ng.ngSpice_Command(b"destroy all")
    ng.ngSpice_Command(b"remcirc")
    t0 = time.perf_counter()
    ng.ngSpice_Command(("source " + name + ".cir").encode())
    wall = time.perf_counter() - t0
    log = "\n".join(lines)

    def grab(pattern, cast=float):
        m = re.search(pattern, log)
        return cast(m.group(1)) if m else None

    times[name] = dict(wall_s=wall)
    stats[name] = dict(
        transient_time_s=grab(r"Transient analysis time\s*=\s*([\d.eE+-]+)"),
        timepoints=grab(r"Transient timepoints\s*=\s*(\d+)", int),
        accepted=grab(r"Accepted timepoints\s*=\s*(\d+)", int),
        rejected=grab(r"Rejected timepoints\s*=\s*(\d+)", int),
        iterations=grab(r"Transient iterations\s*=\s*(\d+)", int),
    )
    print(name, times[name], stats[name], flush=True)

m = None
ng.ngSpice_Command(b"version -s")
for line in lines:
    m = m or re.search(r"ngspice-(\d+)", line)
version = m.group(0) if m else "unknown"
with open("ngspice_shared_times.json", "w") as f:
    json.dump(dict(version=version, runs=times), f, indent=1)
    f.write("\n")
with open("ngspice_shared_stats.json", "w") as f:
    json.dump(dict(version=version, runs=stats), f, indent=1)
    f.write("\n")
