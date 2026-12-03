# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import subprocess, time, json, re
res = {}
for f in ["empty", "rect", "buck", "buck_gear", "ring"]:
    ts = []
    for rep in range(3):
        t0 = time.perf_counter()
        p = subprocess.run(["ngspice", "-b", f + ".cir"], capture_output=True, text=True)
        ts.append(time.perf_counter() - t0)
        log = p.stdout + p.stderr
    m = re.search(r"Transient time\s*=\s*([\d.eE+-]+)", log)
    pts = re.search(r"Transient timepoints\s*=\s*(\d+)", log)
    tt = re.search(r"Total analysis time.*?=\s*([\d.eE+-]+)", log)
    res[f] = dict(wall_s=min(ts), timepoints=int(pts.group(1)) if pts else None)
    print(f, f"wall min {min(ts):.3f}s", "| lines:", [l for l in log.splitlines() if re.search(r"(?i)error|too small|timepoints|analysis time|rejected|iterations", l)][:6])
json.dump(res, open("ngspice_times.json", "w"), indent=1)
