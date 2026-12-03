# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import subprocess, time, json, re
res = {}
for f in ["rect", "buck", "buck_gear", "ring"]:
    p = subprocess.run(["ngspice", "-b", f + ".cir"], capture_output=True, text=True)
    log = p.stdout + p.stderr
    def g(pat, cast=float):
        m = re.search(pat, log)
        return cast(m.group(1)) if m else None
    res[f] = dict(transient_time_s=g(r"Transient time\s*=\s*([\d.eE+-]+)"),
                  timepoints=g(r"Transient timepoints\s*=\s*(\d+)", int),
                  accepted=g(r"Transient accepted timepoints\s*=\s*(\d+)", int) or g(r"Accepted timepoints\s*=\s*(\d+)", int),
                  rejected=g(r"Rejected timepoints\s*=\s*(\d+)", int),
                  iterations=g(r"Transient iterations\s*=\s*(\d+)", int),
                  load_time=g(r"Load time\s*=\s*([\d.eE+-]+)"),
                  lu_time=g(r"Matrix reordering time.*|LU decomposition time\s*=\s*([\d.eE+-]+)"))
    print(f, res[f])
    if f == "buck":
        print("\n".join([l for l in log.splitlines() if re.search(r"(?i)time|iterations|points", l)][:30]))
json.dump(res, open("ngspice_stats.json", "w"), indent=1)
