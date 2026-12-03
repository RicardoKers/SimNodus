# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""Cost model (estimate, NOT a measurement) of trajectory Newton on a GPU.
Explicit assumptions: heavy algebra in FP32, state/residual in FP64,
batched dense LU per step, work-efficient scan (Blelloch/chunked)."""
import json, math
gpus = {  # source: StorageReview (RTX 4090/5090)
    "RTX 4090": dict(bw=1.01e12, f32=82.6e12, f64=1.29e12),
    "RTX 5090": dict(bw=1.79e12, f32=104.8e12, f64=1.64e12),
}
EFF_BW, EFF_F32, EFF_F64 = 0.5, 0.25, 0.5          # fractions of peak (assumption)
LAUNCH = {"optimistic": 5e-6, "conservative": 30e-6}  # per iteration: fused kernels+graphs vs ~6 launches of 5 us
def per_step_bytes(n, r):
    return 8*n*n + 8*n*(r+1) + 16*r*r + 24*r + 32*n
def per_step_flops(n, r, ndev):
    return (2/3)*n**3 + 2*n*n*(r+1) + 4*r**3 + 2*n*r + 60*ndev
def t_iter(N, n, r, ndev, gpu, launch, fp64=False):
    g = gpus[gpu]
    tb = N*per_step_bytes(n, r)/(EFF_BW*g["bw"])
    tf = N*per_step_flops(n, r, ndev)/((EFF_F64*g["f64"]) if fp64 else (EFF_F32*g["f32"]))
    return max(tb, tf) + launch
cases = [
  # name, N, n, r, ndev, measured iterations, cpu numba (s, measured), ngspice (s, measured)
  ("buck sync 2 ms (20 ns)", 100000, 5, 2, 3, 3, 0.031, None),
  ("buck diode 2 ms, cold start (homotopy)", 100000, 5, 2, 3, 86, 0.037, 0.23),
  ("buck diode 2 ms, warm start (Vin 12->13 V)", 100000, 5, 2, 3, 18, 0.037, 0.23),
  ("rectifier 0.1 s (5 us)", 20000, 4, 1, 3, 32, 0.006, 0.053),
  ("CMOS ring 5 ns (2 ps)", 2500, 7, 5, 11, 32, 0.002, 0.012),
  ("co-simulation window 100 us, periodic steady state", 5000, 5, 2, 3, 2, 0.037*0.05, None),
  ("hypothetical medium circuit: n=50, r=20, 30 iterations", 100000, 50, 20, 60, 30, None, None),
]
rows = []
for (name, N, n, r, ndev, it, cpu, ng) in cases:
    row = dict(case=name, N=N, n=n, r=r, iters=it, cpu_numba_s=cpu, ngspice_s=ng,
               depth_scan=it*math.ceil(math.log2(N)))
    for gpu in gpus:
        for lab, L in LAUNCH.items():
            row[f"{gpu} {lab} (s)"] = it*t_iter(N, n, r, ndev, gpu, L)
        row[f"{gpu} FP64 native (s)"] = it*t_iter(N, n, r, ndev, gpu, LAUNCH["optimistic"], fp64=True)
    rows.append(row)
    print(f"{name}: iters {it}, depth {row['depth_scan']}, CPU {cpu}, ngspice {ng}, "
          f"4090 {row['RTX 4090 optimistic (s)']*1e3:.2f}-{row['RTX 4090 conservative (s)']*1e3:.2f} ms, FP64 {row['RTX 4090 FP64 native (s)']*1e3:.2f} ms")
json.dump(rows, open("results_gpu_model.json", "w"), indent=1)
