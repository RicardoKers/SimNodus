// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 phase 3 (SN-314): the trajectory Newton on an OpenCL GPU, in mixed
// precision. Per iteration the CPU computes the FP64 residual and sends it
// as FP32; the device evaluates the Jacobian in FP32, factors every D_n
// (one work-item per point), solves D^-1 [P | R], builds M_n and c_n,
// composes chunks of CHUNK points, carries super-chunks of SUPER chunks in
// one pass with decoupled look-back, replays each chunk into the
// correction (back-substitution) and reduces the convergence norm; the
// correction comes back to update the FP64 state. Research code: not part
// of SimNodus.
#pragma once

#include "opencl.hpp"
#include "trajectory.hpp"

#include <memory>
#include <string>
#include <vector>

namespace simnodus::trajectory {

struct LatencyReport {
    int launches = 0;
    double launch_and_finish_us = 0.0;  // enqueue one empty kernel and wait, per launch
    double queued_launch_us = 0.0;      // many empty kernels back to back, per launch
    double queued_to_start_us = 0.0;    // profiling: queued -> start, mean
    double start_to_end_us = 0.0;       // profiling: an empty kernel's run
    double small_write_us = 0.0;        // 4 bytes up, blocking
    double small_read_us = 0.0;         // 4 bytes down, blocking
    double upload_GBps = 0.0;           // 64 MB
    double download_GBps = 0.0;
};

class GpuSolver {
public:
    // Compiles the kernels for the circuit and method on the chosen device;
    // nullptr with `why` when there is no usable device.
    static std::unique_ptr<GpuSolver> create(const Compiled& c, Method method, std::string& why, int chunk = 32,
        int super = 32);
    ~GpuSolver();
    GpuSolver(const GpuSolver&) = delete;
    GpuSolver& operator=(const GpuSolver&) = delete;

    const cl::DeviceInfo& device() const { return device_; }
    double build_seconds() const { return build_seconds_; }

    // Always mixed precision (options.mixed is implied); options.pool runs
    // the residual on the CPU's threads. Timings: see Timings.
    Result solve(const Grid& grid, const Instances& instances, const Options& options,
        const std::vector<double>* X_init = nullptr);
    Result solve_homotopy(const Grid& grid, const Instances& instances, const Options& options,
        const std::vector<double>& stages = {10.0, 0.1, 1e-3, 1e-6, 0.0}, Tol stage_tol = spice);

    LatencyReport measure_latency(int launches = 1000);

    // Device memory the solver needs for B instances of N steps, in bytes.
    std::size_t bytes_needed(std::size_t N, std::size_t B) const;

    struct Impl;

private:
    explicit GpuSolver(const Compiled& c);
    Result run(const Grid& grid, const Instances& instances, const Options& options, const std::vector<double>& stages,
        Tol stage_tol, const std::vector<double>* X_init);
    const Compiled& c_;
    cl::DeviceInfo device_;
    double build_seconds_ = 0.0;
    std::unique_ptr<Impl> impl_;
};

} // namespace simnodus::trajectory
