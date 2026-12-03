// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "gpu.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>

namespace simnodus::trajectory {

namespace {

using Clock = std::chrono::steady_clock;

double seconds(Clock::time_point from, Clock::time_point to)
{
    return std::chrono::duration<double>(to - from).count();
}

// OpenCL C 1.2. Compile-time sizes: NN unknowns, NR dynamic elements, NM_
// the scan's dimension (NR, or 2 NR for BDF2), element counts, CHUNK and
// SUPER. Per-point arrays are interleaved, [element][point], so that
// neighbouring work-items touch neighbouring addresses.
const char* const kKernels = R"CLC(
#define AT(x, i) ((i) >= 0 ? (x)[(i)] : 0.0f)

void stamp2(float* D, int a, int b, float g)
{
    if (a >= 0) D[a * NN + a] += g;
    if (b >= 0) D[b * NN + b] += g;
    if (a >= 0 && b >= 0) { D[a * NN + b] -= g; D[b * NN + a] -= g; }
}

void lu_factor(float* D, int* piv)
{
    for (int k = 0; k < NN; ++k) {
        int p = k;
        float best = fabs(D[k * NN + k]);
        for (int i = k + 1; i < NN; ++i) {
            const float v = fabs(D[i * NN + k]);
            if (v > best) { best = v; p = i; }
        }
        piv[k] = p;
        if (p != k) {
            for (int j = 0; j < NN; ++j) { const float t = D[k * NN + j]; D[k * NN + j] = D[p * NN + j]; D[p * NN + j] = t; }
        }
        const float pivot = D[k * NN + k];
        for (int i = k + 1; i < NN; ++i) {
            const float f = D[i * NN + k] / pivot;
            D[i * NN + k] = f;
            for (int j = k + 1; j < NN; ++j) D[i * NN + j] -= f * D[k * NN + j];
        }
    }
}

void lu_solve(const float* D, const int* piv, float* b)
{
    for (int k = 0; k < NN; ++k) {
        if (piv[k] != k) { const float t = b[k]; b[k] = b[piv[k]]; b[piv[k]] = t; }
    }
    for (int i = 0; i < NN; ++i) {
        float s = b[i];
        for (int j = 0; j < i; ++j) s -= D[i * NN + j] * b[j];
        b[i] = s;
    }
    for (int i = NN - 1; i >= 0; --i) {
        float s = b[i];
        for (int j = i + 1; j < NN; ++j) s -= D[i * NN + j] * b[j];
        b[i] = s / D[i * NN + i];
    }
}

void mat_mul(const float* L, const float* R, float* out)
{
    for (int a = 0; a < NM_; ++a)
        for (int j = 0; j < NM_; ++j) {
            float s = 0.0f;
            for (int q = 0; q < NM_; ++q) s += L[a * NM_ + q] * R[q * NM_ + j];
            out[a * NM_ + j] = s;
        }
}

void mat_vec_add(const float* L, const float* v, const float* add, float* out)
{
    for (int a = 0; a < NM_; ++a) {
        float s = add[a];
        for (int q = 0; q < NM_; ++q) s += L[a * NM_ + q] * v[q];
        out[a] = s;
    }
}

void identity(float* A)
{
    for (int e = 0; e < NM_ * NM_; ++e) A[e] = 0.0f;
    for (int a = 0; a < NM_; ++a) A[a * NM_ + a] = 1.0f;
}

// Jacobian (FP32), D_n = J_n + G0 P S P^T, its LU, D^-1 P, D^-1 R, M_n, c_n.
__kernel void linearize(const int N, const int B,
    __global const float* X, __global const float* R,
    __global const float* A, __global const float* S,
    __global const int* pa, __global const int* pb, __global const float* gsw,
    __global const int* sw, __global const int* dk, __global const float* dp,
    __global const int* mn, __global const float* mp, __global const int* chn, __global const float* chp,
    const float gsum,
    __global const float* G0, __global const float* G1, __global const float* G2,
    __global float* YP, __global float* YR, __global float* Mo, __global float* Co)
{
    const int gid = get_global_id(0);
    const int P = N * B;
    if (gid >= P) return;
    const int b = gid / N;
    const int i = gid - b * N;
    const int PX = B * (N + 1);
    const int px = b * (N + 1) + i + 1;
    float x[NN];
    for (int j = 0; j < NN; ++j) x[j] = X[j * PX + px];
    float D[NN * NN];
    __global const float* Ab = A + b * NN * NN;
    for (int k = 0; k < NN * NN; ++k) D[k] = Ab[k];
#if NSW > 0
    for (int s = 0; s < NSW; ++s) stamp2(D, sw[2 * s], sw[2 * s + 1], gsw[(i + 1) * NSW + s]);
#endif
#if ND > 0
    for (int d = 0; d < ND; ++d) {
        const int an = dk[2 * d];
        const int kn = dk[2 * d + 1];
        const float is = dp[2 * d];
        const float nvt = dp[2 * d + 1];
        const float v = AT(x, an) - AT(x, kn);
        const float e = exp(fmin(v, 40.0f * nvt) / nvt);
        stamp2(D, an, kn, is * e / nvt + gsum);
    }
#endif
#if NMOS > 0
    for (int q = 0; q < NMOS; ++q) {
        const int d = mn[3 * q];
        const int g = mn[3 * q + 1];
        const int s = mn[3 * q + 2];
        const float pol = mp[4 * q];
        const float beta = mp[4 * q + 1];
        const float vt = mp[4 * q + 2];
        const float lam = mp[4 * q + 3];
        const float vd = pol * AT(x, d);
        const float vg = pol * AT(x, g);
        const float vs = pol * AT(x, s);
        const float vds = vd - vs;
        const int rev = vds < 0.0f;
        const float vgs = rev ? vg - vd : vg - vs;
        const float vde = fabs(vds);
        const float vov = vgs - vt;
        const float f = 1.0f + lam * vde;
        float gm = 0.0f;
        float gds = 0.0f;
        if (vov > 0.0f) {
            if (vde >= vov) { gm = beta * vov * f; gds = 0.5f * beta * vov * vov * lam; }
            else { gm = beta * vde * f; gds = beta * (vov - vde) * f + beta * (vov * vde - 0.5f * vde * vde) * lam; }
        }
        gds += gsum;
        const float der[3] = {rev ? gm + gds : gds, rev ? -gm : gm, rev ? -gds : -gm - gds};
        const int cols[3] = {d, g, s};
        for (int k = 0; k < 3; ++k) {
            if (cols[k] < 0) continue;
            if (d >= 0) D[d * NN + cols[k]] += der[k];
            if (s >= 0) D[s * NN + cols[k]] -= der[k];
        }
    }
#endif
#if NCH > 0
    for (int q = 0; q < NCH; ++q) {
        const int an = chn[2 * q];
        const int bn = chn[2 * q + 1];
        const float ga = chp[4 * q], gb = chp[4 * q + 1], e = chp[4 * q + 2], eps = chp[4 * q + 3];
        const float v = AT(x, an) - AT(x, bn);
        const float sp = sqrt((v + e) * (v + e) + eps * eps);
        const float sm = sqrt((v - e) * (v - e) + eps * eps);
        stamp2(D, an, bn, gb + 0.5f * (ga - gb) * ((v + e) / sp - (v - e) / sm));
    }
#endif
    const float cd = G0[i];
    for (int k = 0; k < NR; ++k) stamp2(D, pa[k], pb[k], cd * S[b * NR + k]);
    int piv[NN];
    lu_factor(D, piv);
    float yp[NN * NR];
    float col[NN];
    for (int q = 0; q < NR; ++q) {
        for (int j = 0; j < NN; ++j) col[j] = 0.0f;
        if (pa[q] >= 0) col[pa[q]] += 1.0f;
        if (pb[q] >= 0) col[pb[q]] -= 1.0f;
        lu_solve(D, piv, col);
        for (int j = 0; j < NN; ++j) { yp[j * NR + q] = col[j]; YP[(j * NR + q) * P + gid] = col[j]; }
    }
    for (int j = 0; j < NN; ++j) col[j] = R[j * P + gid];
    lu_solve(D, piv, col);
    for (int j = 0; j < NN; ++j) YR[j * P + gid] = col[j];
    float z[NR];
    for (int a = 0; a < NR; ++a) z[a] = AT(col, pa[a]) - AT(col, pb[a]);
#if BDF2
    const float a1 = G1[i];
    const float a2 = G2[i];
    for (int a = 0; a < NR; ++a) {
        for (int q = 0; q < NR; ++q) {
            const float zp = (pa[a] >= 0 ? yp[pa[a] * NR + q] : 0.0f) - (pb[a] >= 0 ? yp[pb[a] * NR + q] : 0.0f);
            const float zs = zp * S[b * NR + q];
            Mo[(a * NM_ + q) * P + gid] = -a1 * zs;
            Mo[(a * NM_ + NR + q) * P + gid] = -a2 * zs;
            Mo[((NR + a) * NM_ + q) * P + gid] = a == q ? 1.0f : 0.0f;
            Mo[((NR + a) * NM_ + NR + q) * P + gid] = 0.0f;
        }
        Co[a * P + gid] = -z[a];
        Co[(NR + a) * P + gid] = 0.0f;
    }
#else
    const float coef = G1[i];
    const float bn = G2[i];
    for (int a = 0; a < NR; ++a) {
        const float sa = S[b * NR + a];
        for (int q = 0; q < NR; ++q) {
            const float zp = (pa[a] >= 0 ? yp[pa[a] * NR + q] : 0.0f) - (pb[a] >= 0 ? yp[pb[a] * NR + q] : 0.0f);
            Mo[(a * NM_ + q) * P + gid] = coef * (sa * zp) - (a == q ? bn : 0.0f);
        }
        Co[a * P + gid] = -coef * (sa * z[a]);
    }
#endif
}

// The composition of every chunk of CHUNK points.
__kernel void chunk_aggregate(const int N, const int B, const int CPI,
    __global const float* Mi, __global const float* Ci, __global float* AA, __global float* AC)
{
    const int cid = get_global_id(0);
    const int CT = B * CPI;
    if (cid >= CT) return;
    const int P = N * B;
    const int b = cid / CPI;
    const int kc = cid - b * CPI;
    const int i0 = kc * CHUNK;
    const int i1 = min(N, i0 + CHUNK);
    float A[NM_ * NM_], c[NM_], L[NM_ * NM_], l[NM_], T[NM_ * NM_], t[NM_];
    identity(A);
    for (int a = 0; a < NM_; ++a) c[a] = 0.0f;
    for (int i = i0; i < i1; ++i) {
        const int gid = b * N + i;
        for (int e = 0; e < NM_ * NM_; ++e) L[e] = Mi[e * P + gid];
        for (int a = 0; a < NM_; ++a) l[a] = Ci[a * P + gid];
        mat_mul(L, A, T);
        mat_vec_add(L, c, l, t);
        for (int e = 0; e < NM_ * NM_; ++e) A[e] = T[e];
        for (int a = 0; a < NM_; ++a) c[a] = t[a];
    }
    for (int e = 0; e < NM_ * NM_; ++e) AA[e * CT + cid] = A[e];
    for (int a = 0; a < NM_; ++a) AC[a * CT + cid] = c[a];
}

// One pass over the super-chunks with decoupled look-back: each composes
// its chunks, publishes the aggregate (flag 1, or the inclusive value with
// flag 2 for an instance's first), looks back until an inclusive value,
// publishes its own and hands every chunk its incoming w. Tickets give the
// order in which super-chunks started, so a predecessor is always running.
__kernel void superchunk(const int B, const int CPI, const int SPI,
    __global const float* AA, __global const float* AC,
    volatile __global float* SA, volatile __global float* SC, volatile __global float* SI,
    volatile __global int* flags, volatile __global int* ticket, __global float* WIN)
{
    const int ST = B * SPI;
    if (get_global_id(0) >= ST) return;
    const int sid = atomic_inc(ticket);
    const int CT = B * CPI;
    const int b = sid / SPI;
    const int ks = sid - b * SPI;
    const int c0 = ks * SUPER;
    const int c1 = min(CPI, c0 + SUPER);
    float A[NM_ * NM_], c[NM_], L[NM_ * NM_], l[NM_], T[NM_ * NM_], t[NM_], w[NM_];
    identity(A);
    for (int a = 0; a < NM_; ++a) c[a] = 0.0f;
    for (int kc = c0; kc < c1; ++kc) {
        const int g = b * CPI + kc;
        for (int e = 0; e < NM_ * NM_; ++e) L[e] = AA[e * CT + g];
        for (int a = 0; a < NM_; ++a) l[a] = AC[a * CT + g];
        mat_mul(L, A, T);
        mat_vec_add(L, c, l, t);
        for (int e = 0; e < NM_ * NM_; ++e) A[e] = T[e];
        for (int a = 0; a < NM_; ++a) c[a] = t[a];
    }
    if (ks == 0) {
        for (int a = 0; a < NM_; ++a) SI[a * ST + sid] = c[a];
        mem_fence(CLK_GLOBAL_MEM_FENCE);
        atomic_xchg(&flags[sid], 2);
    } else {
        for (int e = 0; e < NM_ * NM_; ++e) SA[e * ST + sid] = A[e];
        for (int a = 0; a < NM_; ++a) SC[a * ST + sid] = c[a];
        mem_fence(CLK_GLOBAL_MEM_FENCE);
        atomic_xchg(&flags[sid], 1);
    }
    for (int a = 0; a < NM_; ++a) w[a] = 0.0f;
    if (ks != 0) {
        float Aacc[NM_ * NM_], cacc[NM_];
        identity(Aacc);
        for (int a = 0; a < NM_; ++a) cacc[a] = 0.0f;
        int j = sid - 1;
        for (;;) {
            int f = atomic_add(&flags[j], 0);
            while (f == 0) f = atomic_add(&flags[j], 0);
            mem_fence(CLK_GLOBAL_MEM_FENCE);
            if (f == 2) {
                for (int a = 0; a < NM_; ++a) l[a] = SI[a * ST + j];
                mat_vec_add(Aacc, l, cacc, w);
                break;
            }
            for (int e = 0; e < NM_ * NM_; ++e) L[e] = SA[e * ST + j];
            for (int a = 0; a < NM_; ++a) l[a] = SC[a * ST + j];
            mat_vec_add(Aacc, l, cacc, t);
            mat_mul(Aacc, L, T);
            for (int e = 0; e < NM_ * NM_; ++e) Aacc[e] = T[e];
            for (int a = 0; a < NM_; ++a) cacc[a] = t[a];
            --j;
        }
        mat_vec_add(A, w, c, t);
        for (int a = 0; a < NM_; ++a) SI[a * ST + sid] = t[a];
        mem_fence(CLK_GLOBAL_MEM_FENCE);
        atomic_xchg(&flags[sid], 2);
    }
    for (int kc = c0; kc < c1; ++kc) {
        const int g = b * CPI + kc;
        for (int a = 0; a < NM_; ++a) WIN[a * CT + g] = w[a];
        for (int e = 0; e < NM_ * NM_; ++e) L[e] = AA[e * CT + g];
        for (int a = 0; a < NM_; ++a) l[a] = AC[a * CT + g];
        mat_vec_add(L, w, l, t);
        for (int a = 0; a < NM_; ++a) w[a] = t[a];
    }
}

// Replays each chunk from its incoming w: dx_n = D^-1 P v_n - D^-1 R_n,
// the FP32 state's update and the chunk's largest |dx| / tol.
__kernel void replay(const int N, const int B, const int CPI,
    __global const float* Mi, __global const float* Ci, __global const float* YP, __global const float* YR,
    __global const float* WIN, __global const float* S, __global const float* G1, __global const float* G2,
    __global float* X, __global float* DX, __global float* CR, __global const int* curr,
    const float reltol, const float vntol, const float abstol)
{
    const int cid = get_global_id(0);
    const int CT = B * CPI;
    if (cid >= CT) return;
    const int P = N * B;
    const int PX = B * (N + 1);
    const int b = cid / CPI;
    const int kc = cid - b * CPI;
    const int i0 = kc * CHUNK;
    const int i1 = min(N, i0 + CHUNK);
    float w[NM_], t[NM_], v[NR];
    for (int a = 0; a < NM_; ++a) w[a] = WIN[a * CT + cid];
    float ratio = 0.0f;
    for (int i = i0; i < i1; ++i) {
        const int gid = b * N + i;
#if BDF2
        for (int q = 0; q < NR; ++q) v[q] = -(G1[i] * w[q] + G2[i] * w[NR + q]) * S[b * NR + q];
#else
        for (int q = 0; q < NR; ++q) v[q] = w[q];
#endif
        const int px = b * (N + 1) + i + 1;
        for (int j = 0; j < NN; ++j) {
            float d = -YR[j * P + gid];
            for (int q = 0; q < NR; ++q) d += YP[(j * NR + q) * P + gid] * v[q];
            const float xo = X[j * PX + px];
            const float xn = xo + d;
            X[j * PX + px] = xn;
            DX[j * P + gid] = d;
            const float e = fabs(d) / (reltol * fmax(fabs(xo), fabs(xn)) + (curr[j] ? abstol : vntol));
            ratio = isnan(e) ? INFINITY : fmax(ratio, e);
        }
        for (int a = 0; a < NM_; ++a) {
            float s = Ci[a * P + gid];
            for (int q = 0; q < NM_; ++q) s += Mi[(a * NM_ + q) * P + gid] * w[q];
            t[a] = s;
        }
        for (int a = 0; a < NM_; ++a) w[a] = t[a];
    }
    CR[cid] = ratio;
}

__kernel void reduce_max(const int count, __global const float* v, __global float* out, __local float* tmp)
{
    const int l = get_local_id(0);
    const int L = get_local_size(0);
    float m = 0.0f;
    for (int k = l; k < count; k += L) m = fmax(m, v[k]);
    tmp[l] = m;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (int s = L / 2; s > 0; s >>= 1) {
        if (l < s) tmp[l] = fmax(tmp[l], tmp[l + s]);
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (l == 0) out[0] = tmp[0];
}

__kernel void noop(__global int* x)
{
    if (get_global_id(0) == 0x7fffffff) x[0] = 0;
}
)CLC";

void check(cl_int e, const char* what)
{
    if (e != CL_SUCCESS) {
        throw std::runtime_error(std::string(what) + ": " + cl::error_name(e) + " (" + std::to_string(e) + ")");
    }
}

std::size_t round_up(std::size_t v, std::size_t m)
{
    return (v + m - 1) / m * m;
}

} // namespace

struct GpuSolver::Impl {
    explicit Impl(const cl::Api& api) : a(api) {}
    ~Impl()
    {
        for (cl_mem s : statics) {
            if (s != nullptr) {
                a.clReleaseMemObject(s);
            }
        }
        for (cl_kernel k : {linearize, chunk, super, replay, reduce, noop}) {
            if (k != nullptr) {
                a.clReleaseKernel(k);
            }
        }
        if (prog != nullptr) {
            a.clReleaseProgram(prog);
        }
        if (q != nullptr) {
            a.clReleaseCommandQueue(q);
        }
        if (ctx != nullptr) {
            a.clReleaseContext(ctx);
        }
    }
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    cl_mem buffer(std::size_t bytes, const void* host = nullptr)
    {
        cl_int e = CL_SUCCESS;
        cl_mem out = a.clCreateBuffer(ctx, CL_MEM_READ_WRITE | (host != nullptr ? CL_MEM_COPY_HOST_PTR : 0),
            std::max<std::size_t>(bytes, 4), const_cast<void*>(host), &e);
        check(e, "clCreateBuffer");
        return out;
    }

    template <typename T>
    cl_mem constant(const std::vector<T>& v)
    {
        if (v.empty()) {
            const T zero{};
            cl_mem out = buffer(sizeof(T), &zero);
            statics.push_back(out);
            return out;
        }
        cl_mem out = buffer(v.size() * sizeof(T), v.data());
        statics.push_back(out);
        return out;
    }

    template <typename T>
    void arg(cl_kernel k, cl_uint index, const T& value)
    {
        check(a.clSetKernelArg(k, index, sizeof(T), &value), "clSetKernelArg");
    }

    const cl::Api& a;
    cl_context ctx = nullptr;
    cl_command_queue q = nullptr;
    cl_program prog = nullptr;
    cl_kernel linearize = nullptr;
    cl_kernel chunk = nullptr;
    cl_kernel super = nullptr;
    cl_kernel replay = nullptr;
    cl_kernel reduce = nullptr;
    cl_kernel noop = nullptr;
    Method method = Method::trapezoidal;
    int n = 0;
    int r = 0;
    int m = 0;
    int chunk_len = 32;
    int super_len = 32;
    std::vector<cl_mem> statics;
    cl_mem pa = nullptr, pb = nullptr, sw = nullptr, dk = nullptr, dp = nullptr, mn = nullptr, mp = nullptr,
           chn = nullptr, chp = nullptr, curr = nullptr;
};

GpuSolver::GpuSolver(const Compiled& c) : c_(c) {}

GpuSolver::~GpuSolver() = default;

std::unique_ptr<GpuSolver> GpuSolver::create(const Compiled& c, Method method, std::string& why, int chunk, int super)
{
    cl::DeviceInfo device;
    if (!cl::choose_device(device, why)) {
        return nullptr;
    }
    if (c.r < 1) {
        why = "the circuit has no dynamic element";
        return nullptr;
    }
    std::unique_ptr<GpuSolver> s(new GpuSolver(c));
    s->device_ = device;
    s->impl_ = std::make_unique<Impl>(cl::api());
    Impl& I = *s->impl_;
    const cl::Api& a = I.a;
    I.method = method;
    I.n = c.n;
    I.r = c.r;
    I.m = method == Method::bdf2 ? 2 * c.r : c.r;
    I.chunk_len = chunk;
    I.super_len = super;
    cl_int e = CL_SUCCESS;
    const cl_context_properties props[] = {
        CL_CONTEXT_PLATFORM, reinterpret_cast<cl_context_properties>(device.platform), 0};
    I.ctx = a.clCreateContext(props, 1, &device.device, nullptr, nullptr, &e);
    if (e != CL_SUCCESS) {
        why = std::string("clCreateContext: ") + cl::error_name(e);
        return nullptr;
    }
    I.q = a.clCreateCommandQueue(I.ctx, device.device, CL_QUEUE_PROFILING_ENABLE, &e);
    if (e != CL_SUCCESS) {
        why = std::string("clCreateCommandQueue: ") + cl::error_name(e);
        return nullptr;
    }
    const auto t0 = Clock::now();
    const char* src = kKernels;
    I.prog = a.clCreateProgramWithSource(I.ctx, 1, &src, nullptr, &e);
    if (e != CL_SUCCESS) {
        why = std::string("clCreateProgramWithSource: ") + cl::error_name(e);
        return nullptr;
    }
    char options[512];
    std::snprintf(options, sizeof options,
        "-cl-std=CL1.2 -D NN=%d -D NR=%d -D NM_=%d -D BDF2=%d -D NSW=%zu -D ND=%zu -D NMOS=%zu -D NCH=%zu "
        "-D CHUNK=%d -D SUPER=%d",
        c.n, c.r, I.m, method == Method::bdf2 ? 1 : 0, c.switches.size(), c.diodes.size(), c.mosfets.size(),
        c.chuas.size(), chunk, super);
    e = a.clBuildProgram(I.prog, 1, &device.device, options, nullptr, nullptr);
    if (e != CL_SUCCESS) {
        size_t size = 0;
        a.clGetProgramBuildInfo(I.prog, device.device, CL_PROGRAM_BUILD_LOG, 0, nullptr, &size);
        std::string log(size, '\0');
        a.clGetProgramBuildInfo(I.prog, device.device, CL_PROGRAM_BUILD_LOG, size, log.data(), nullptr);
        why = std::string("clBuildProgram: ") + cl::error_name(e) + "\n" + log;
        return nullptr;
    }
    s->build_seconds_ = seconds(t0, Clock::now());
    auto kernel = [&](const char* name) {
        cl_int err = CL_SUCCESS;
        cl_kernel k = a.clCreateKernel(I.prog, name, &err);
        check(err, name);
        return k;
    };
    I.linearize = kernel("linearize");
    I.chunk = kernel("chunk_aggregate");
    I.super = kernel("superchunk");
    I.replay = kernel("replay");
    I.reduce = kernel("reduce_max");
    I.noop = kernel("noop");
    // The circuit's tables.
    I.pa = I.constant(c.pa);
    I.pb = I.constant(c.pb);
    std::vector<int> sw, dk, mn, chn, curr;
    std::vector<float> dp, mp, chp;
    for (const auto& x : c.switches) {
        sw.insert(sw.end(), {x.a, x.b});
    }
    for (const auto& d : c.diodes) {
        dk.insert(dk.end(), {d.a, d.k});
        dp.insert(dp.end(), {static_cast<float>(d.is), static_cast<float>(d.nvt)});
    }
    for (const auto& q : c.mosfets) {
        mn.insert(mn.end(), {q.d, q.g, q.s});
        mp.insert(mp.end(), {static_cast<float>(q.polarity), static_cast<float>(q.beta), static_cast<float>(q.vt),
                                static_cast<float>(q.lambda)});
    }
    for (const auto& ch : c.chuas) {
        chn.insert(chn.end(), {ch.a, ch.b});
        chp.insert(chp.end(), {static_cast<float>(ch.ga), static_cast<float>(ch.gb), static_cast<float>(ch.e),
                                  static_cast<float>(ch.eps)});
    }
    for (const char k : c.is_current) {
        curr.push_back(k != 0 ? 1 : 0);
    }
    I.sw = I.constant(sw);
    I.dk = I.constant(dk);
    I.dp = I.constant(dp);
    I.mn = I.constant(mn);
    I.mp = I.constant(mp);
    I.chn = I.constant(chn);
    I.chp = I.constant(chp);
    I.curr = I.constant(curr);
    return s;
}

std::size_t GpuSolver::bytes_needed(std::size_t N, std::size_t B) const
{
    const Impl& I = *impl_;
    const auto n = static_cast<std::size_t>(I.n);
    const auto r = static_cast<std::size_t>(I.r);
    const auto m = static_cast<std::size_t>(I.m);
    const std::size_t P = N * B;
    const std::size_t cpi = (N + static_cast<std::size_t>(I.chunk_len) - 1) / static_cast<std::size_t>(I.chunk_len);
    const std::size_t spi = (cpi + static_cast<std::size_t>(I.super_len) - 1) / static_cast<std::size_t>(I.super_len);
    const std::size_t floats = n * B * (N + 1) + 3 * n * P + n * r * P + m * m * P + m * P
        + (m * m + 2 * m + 1) * B * cpi + (m * m + 2 * m + 1) * B * spi + B * n * n + B * r
        + (N + 1) * c_.switches.size() + 3 * N;
    return floats * 4;
}

namespace {

struct Device {
    const cl::Api& a;
    std::vector<cl_mem> mems;
    explicit Device(const cl::Api& api) : a(api) {}
    ~Device()
    {
        for (cl_mem m : mems) {
            a.clReleaseMemObject(m);
        }
    }
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
};

double event_seconds(const cl::Api& a, cl_event ev)
{
    cl_ulong start = 0;
    cl_ulong end = 0;
    a.clGetEventProfilingInfo(ev, CL_PROFILING_COMMAND_START, sizeof start, &start, nullptr);
    a.clGetEventProfilingInfo(ev, CL_PROFILING_COMMAND_END, sizeof end, &end, nullptr);
    a.clReleaseEvent(ev);
    return end > start ? static_cast<double>(end - start) * 1e-9 : 0.0;
}

} // namespace

Result GpuSolver::solve(const Grid& grid, const Instances& instances, const Options& options,
    const std::vector<double>* X_init)
{
    return run(grid, instances, options, {options.gshunt}, options.tol, X_init);
}

Result GpuSolver::solve_homotopy(const Grid& grid, const Instances& instances, const Options& options,
    const std::vector<double>& stages, Tol stage_tol)
{
    return run(grid, instances, options, stages, stage_tol, nullptr);
}

namespace {

// fn(begin, end) over [0, count), split on the pool when there is one.
void parallel_range(ThreadPool* pool, std::size_t count, const std::function<void(std::size_t, std::size_t)>& fn)
{
    const std::size_t parts = pool != nullptr ? std::min<std::size_t>(4 * pool->size(), std::max<std::size_t>(1, count / 4096)) : 1;
    if (parts <= 1) {
        fn(0, count);
        return;
    }
    const std::size_t length = (count + parts - 1) / parts;
    pool->run(parts, [&](std::size_t k, unsigned) { fn(k * length, std::min(count, (k + 1) * length)); });
}

} // namespace

Result GpuSolver::run(const Grid& grid, const Instances& in, const Options& o, const std::vector<double>& stages,
    Tol stage_tol, const std::vector<double>* X_init)
{
    Impl& I = *impl_;
    const cl::Api& a = I.a;
    const auto wall0 = Clock::now();
    const std::size_t N = grid.steps();
    const std::size_t B = in.count;
    const auto n = static_cast<std::size_t>(I.n);
    const auto r = static_cast<std::size_t>(I.r);
    const auto m = static_cast<std::size_t>(I.m);
    const std::size_t P = N * B;
    const std::size_t PX = B * (N + 1);
    const auto chunk = static_cast<std::size_t>(I.chunk_len);
    const auto super = static_cast<std::size_t>(I.super_len);
    const std::size_t CPI = (N + chunk - 1) / chunk;
    const std::size_t CT = B * CPI;
    const std::size_t SPI = (CPI + super - 1) / super;
    const std::size_t ST = B * SPI;
    if (P * std::max({n * r, m * m, n}) >= (std::size_t{1} << 31)) {
        throw std::runtime_error("too many points for the kernels' 32-bit indices");
    }
    if (P * std::max(n * r, m * m) * 4 > device_.max_allocation) {
        throw std::runtime_error("a buffer exceeds the device's largest allocation");
    }
    const std::size_t nsw = c_.switches.size();
    const Samples samples = sample(c_, grid.t);

    Result res;
    res.points = N + 1;
    res.n = I.n;
    res.X.resize(PX * n);
    for (std::size_t b = 0; b < B; ++b) {
        for (std::size_t p = 0; p <= N; ++p) {
            const double* src = p == 0 || X_init == nullptr ? &in.x0[b * n] : &(*X_init)[(b * N + p - 1) * n];
            std::copy(src, src + n, &res.X[(b * (N + 1) + p) * n]);
        }
    }

    // Per-solve device memory.
    Device dev(a);
    auto buf = [&](std::size_t bytes, const void* host = nullptr) {
        cl_mem mm = I.buffer(bytes, host);
        dev.mems.push_back(mm);
        return mm;
    };
    std::vector<float> A32(B * n * n), S32(B * r), gsw32(std::max<std::size_t>(1, (N + 1) * nsw)), G0(N), G1(N), G2(N);
    for (std::size_t b = 0; b < B; ++b) {
        for (std::size_t k = 0; k < n * n; ++k) {
            A32[b * n * n + k] = static_cast<float>(in.A.empty() ? c_.A[k] : in.A[b * n * n + k]);
        }
        for (std::size_t k = 0; k < r; ++k) {
            S32[b * r + k] = static_cast<float>(in.S.empty() ? c_.S[k] : in.S[b * r + k]);
        }
    }
    for (std::size_t k = 0; k < samples.g.size(); ++k) {
        gsw32[k] = static_cast<float>(samples.g[k]);
    }
    for (std::size_t i = 0; i < N; ++i) {
        if (I.method == Method::bdf2) {
            G0[i] = static_cast<float>(grid.a0[i]);
            G1[i] = static_cast<float>(grid.a1[i]);
            G2[i] = static_cast<float>(grid.a2[i]);
        } else {
            const bool last = i + 1 == N;
            const double an = last ? 0.0 : grid.alpha[i + 1];
            const double bn = last ? 0.0 : grid.beta[i + 1];
            G0[i] = static_cast<float>(grid.alpha[i]);
            G1[i] = static_cast<float>(an + bn * grid.alpha[i]);
            G2[i] = static_cast<float>(bn);
        }
    }
    cl_mem dA = buf(A32.size() * 4, A32.data());
    cl_mem dS = buf(S32.size() * 4, S32.data());
    cl_mem dG = buf(gsw32.size() * 4, gsw32.data());
    cl_mem dG0 = buf(N * 4, G0.data());
    cl_mem dG1 = buf(N * 4, G1.data());
    cl_mem dG2 = buf(N * 4, G2.data());
    cl_mem dX = buf(PX * n * 4);
    cl_mem dR = buf(P * n * 4);
    cl_mem dDX = buf(P * n * 4);
    cl_mem dYP = buf(P * n * r * 4);
    cl_mem dYR = buf(P * n * 4);
    cl_mem dM = buf(P * m * m * 4);
    cl_mem dC = buf(P * m * 4);
    cl_mem dAA = buf(CT * m * m * 4);
    cl_mem dAC = buf(CT * m * 4);
    cl_mem dWIN = buf(CT * m * 4);
    cl_mem dCR = buf(CT * 4);
    cl_mem dSA = buf(ST * m * m * 4);
    cl_mem dSC = buf(ST * m * 4);
    cl_mem dSI = buf(ST * m * 4);
    cl_mem dFlags = buf(ST * 4);
    cl_mem dTicket = buf(4);
    cl_mem dRatio = buf(4);
    std::vector<float> Xf(PX * n), Rf(P * n), DXf(P * n);
    std::vector<double> R64;

    const int Ni = static_cast<int>(N);
    const int Bi = static_cast<int>(B);
    const int CPIi = static_cast<int>(CPI);
    const int SPIi = static_cast<int>(SPI);
    const int CTi = static_cast<int>(CT);
    {
        cl_kernel k = I.linearize;
        const cl_mem args[] = {dX, dR, dA, dS, I.pa, I.pb, dG, I.sw, I.dk, I.dp, I.mn, I.mp, I.chn, I.chp};
        I.arg(k, 0, Ni);
        I.arg(k, 1, Bi);
        for (cl_uint j = 0; j < 14; ++j) {
            I.arg(k, 2 + j, args[j]);
        }
        const cl_mem out[] = {dG0, dG1, dG2, dYP, dYR, dM, dC};
        for (cl_uint j = 0; j < 7; ++j) {
            I.arg(k, 17 + j, out[j]);
        }
    }
    {
        cl_kernel k = I.chunk;
        I.arg(k, 0, Ni);
        I.arg(k, 1, Bi);
        I.arg(k, 2, CPIi);
        I.arg(k, 3, dM);
        I.arg(k, 4, dC);
        I.arg(k, 5, dAA);
        I.arg(k, 6, dAC);
    }
    {
        cl_kernel k = I.super;
        I.arg(k, 0, Bi);
        I.arg(k, 1, CPIi);
        I.arg(k, 2, SPIi);
        const cl_mem args[] = {dAA, dAC, dSA, dSC, dSI, dFlags, dTicket, dWIN};
        for (cl_uint j = 0; j < 8; ++j) {
            I.arg(k, 3 + j, args[j]);
        }
    }
    {
        cl_kernel k = I.replay;
        I.arg(k, 0, Ni);
        I.arg(k, 1, Bi);
        I.arg(k, 2, CPIi);
        const cl_mem args[] = {dM, dC, dYP, dYR, dWIN, dS, dG1, dG2, dX, dDX, dCR, I.curr};
        for (cl_uint j = 0; j < 12; ++j) {
            I.arg(k, 3 + j, args[j]);
        }
    }
    {
        cl_kernel k = I.reduce;
        I.arg(k, 0, CTi);
        I.arg(k, 1, dCR);
        I.arg(k, 2, dRatio);
        check(a.clSetKernelArg(k, 3, 256 * sizeof(float), nullptr), "clSetKernelArg");
    }

    auto upload_X = [&] {
        parallel_range(o.pool, PX, [&](std::size_t p0, std::size_t p1) {
            for (std::size_t p = p0; p < p1; ++p) {
                for (std::size_t j = 0; j < n; ++j) {
                    Xf[j * PX + p] = static_cast<float>(res.X[p * n + j]);
                }
            }
        });
        check(a.clEnqueueWriteBuffer(I.q, dX, CL_TRUE, 0, Xf.size() * 4, Xf.data(), 0, nullptr, nullptr),
            "clEnqueueWriteBuffer");
    };
    auto launch = [&](cl_kernel k, std::size_t items, std::size_t local, cl_event* ev) {
        const std::size_t global = round_up(items, local);
        check(a.clEnqueueNDRangeKernel(I.q, k, 1, nullptr, &global, &local, 0, nullptr, ev), "clEnqueueNDRangeKernel");
    };

    int total = 0;
    for (std::size_t stage = 0; stage < stages.size(); ++stage) {
        const double gshunt = stages[stage];
        const Tol tol = stage + 1 == stages.size() ? o.tol : stage_tol;
        I.arg(I.linearize, 16, static_cast<float>(c_.gmin + gshunt));
        I.arg(I.replay, 15, static_cast<float>(tol.reltol));
        I.arg(I.replay, 16, static_cast<float>(tol.vntol));
        I.arg(I.replay, 17, static_cast<float>(tol.abstol));
        {
            const auto t0 = Clock::now();
            upload_X();
            res.timings.transfers += seconds(t0, Clock::now());
        }
        int its = 0;
        res.converged = false;
        for (int it = 1; it <= o.max_it; ++it) {
            ++its;
            auto t0 = Clock::now();
            residual(c_, grid, in, samples, res.X, gshunt, R64, o.pool);
            parallel_range(o.pool, P, [&](std::size_t g0, std::size_t g1) {
                for (std::size_t g = g0; g < g1; ++g) {
                    for (std::size_t j = 0; j < n; ++j) {
                        Rf[j * P + g] = static_cast<float>(R64[g * n + j]);
                    }
                }
            });
            res.timings.evaluation += seconds(t0, Clock::now());
            cl_event ev[10];
            const int zero = 0;
            check(a.clEnqueueWriteBuffer(I.q, dR, CL_FALSE, 0, Rf.size() * 4, Rf.data(), 0, nullptr, &ev[0]),
                "clEnqueueWriteBuffer");
            launch(I.linearize, P, 64, &ev[1]);
            launch(I.chunk, CT, 64, &ev[2]);
            check(a.clEnqueueFillBuffer(I.q, dFlags, &zero, sizeof zero, 0, ST * 4, 0, nullptr, &ev[3]),
                "clEnqueueFillBuffer");
            check(a.clEnqueueFillBuffer(I.q, dTicket, &zero, sizeof zero, 0, 4, 0, nullptr, &ev[4]),
                "clEnqueueFillBuffer");
            launch(I.super, ST, 64, &ev[5]);
            launch(I.replay, CT, 64, &ev[6]);
            launch(I.reduce, 256, 256, &ev[7]);
            float ratio = 0.0f;
            check(a.clEnqueueReadBuffer(I.q, dRatio, CL_FALSE, 0, 4, &ratio, 0, nullptr, &ev[8]), "clEnqueueReadBuffer");
            check(a.clEnqueueReadBuffer(I.q, dDX, CL_FALSE, 0, DXf.size() * 4, DXf.data(), 0, nullptr, &ev[9]),
                "clEnqueueReadBuffer");
            check(a.clFinish(I.q), "clFinish");
            res.timings.transfers += event_seconds(a, ev[0]) + event_seconds(a, ev[8]) + event_seconds(a, ev[9]);
            res.timings.lu += event_seconds(a, ev[1]);
            res.timings.scan += event_seconds(a, ev[2]) + event_seconds(a, ev[3]) + event_seconds(a, ev[4])
                + event_seconds(a, ev[5]);
            res.timings.back_substitution += event_seconds(a, ev[6]) + event_seconds(a, ev[7]);
            t0 = Clock::now();
            parallel_range(o.pool, B * N, [&](std::size_t g0, std::size_t g1) {
                for (std::size_t g = g0; g < g1; ++g) {
                    const std::size_t b = g / N;
                    const std::size_t i = g - b * N;
                    double* x = &res.X[(b * (N + 1) + i + 1) * n];
                    for (std::size_t j = 0; j < n; ++j) {
                        x[j] += static_cast<double>(DXf[j * P + g]);
                    }
                }
            });
            res.timings.back_substitution += seconds(t0, Clock::now());
            const double rv = static_cast<double>(ratio);
            res.ratios.push_back(rv);
            if (!std::isfinite(rv)) {
                res.diverged = true;
                break;
            }
            if (rv <= 1.0) {
                res.converged = true;
                break;
            }
        }
        total += its;
        res.per_stage.push_back(its);
        if (res.diverged) {
            break;
        }
    }
    res.iterations = total;
    if (stages.size() == 1) {
        res.per_stage.clear();
    }
    res.timings.wall = seconds(wall0, Clock::now());
    return res;
}

LatencyReport GpuSolver::measure_latency(int launches)
{
    Impl& I = *impl_;
    const cl::Api& a = I.a;
    LatencyReport rep;
    rep.launches = launches;
    Device dev(a);
    cl_mem dummy = I.buffer(4096);
    dev.mems.push_back(dummy);
    I.arg(I.noop, 0, dummy);
    const std::size_t one = 1;
    auto enqueue = [&](cl_event* ev) {
        check(a.clEnqueueNDRangeKernel(I.q, I.noop, 1, nullptr, &one, nullptr, 0, nullptr, ev), "noop");
    };
    for (int k = 0; k < 20; ++k) {
        enqueue(nullptr);
    }
    check(a.clFinish(I.q), "clFinish");
    auto t0 = Clock::now();
    for (int k = 0; k < launches; ++k) {
        enqueue(nullptr);
        a.clFinish(I.q);
    }
    rep.launch_and_finish_us = seconds(t0, Clock::now()) / launches * 1e6;
    t0 = Clock::now();
    for (int k = 0; k < launches; ++k) {
        enqueue(nullptr);
    }
    a.clFinish(I.q);
    rep.queued_launch_us = seconds(t0, Clock::now()) / launches * 1e6;
    const int profiled = std::min(launches, 200);
    double qs = 0;
    double se = 0;
    for (int k = 0; k < profiled; ++k) {
        cl_event ev = nullptr;
        enqueue(&ev);
        a.clFinish(I.q);
        cl_ulong queued = 0;
        cl_ulong start = 0;
        cl_ulong end = 0;
        a.clGetEventProfilingInfo(ev, CL_PROFILING_COMMAND_QUEUED, sizeof queued, &queued, nullptr);
        a.clGetEventProfilingInfo(ev, CL_PROFILING_COMMAND_START, sizeof start, &start, nullptr);
        a.clGetEventProfilingInfo(ev, CL_PROFILING_COMMAND_END, sizeof end, &end, nullptr);
        a.clReleaseEvent(ev);
        qs += static_cast<double>(start - queued) * 1e-3;
        se += static_cast<double>(end - start) * 1e-3;
    }
    rep.queued_to_start_us = qs / profiled;
    rep.start_to_end_us = se / profiled;
    int word = 0;
    t0 = Clock::now();
    for (int k = 0; k < launches; ++k) {
        a.clEnqueueWriteBuffer(I.q, dummy, CL_TRUE, 0, 4, &word, 0, nullptr, nullptr);
    }
    rep.small_write_us = seconds(t0, Clock::now()) / launches * 1e6;
    t0 = Clock::now();
    for (int k = 0; k < launches; ++k) {
        a.clEnqueueReadBuffer(I.q, dummy, CL_TRUE, 0, 4, &word, 0, nullptr, nullptr);
    }
    rep.small_read_us = seconds(t0, Clock::now()) / launches * 1e6;
    const std::size_t big = std::size_t{64} << 20;
    std::vector<char> host(big, 1);
    cl_mem large = I.buffer(big);
    dev.mems.push_back(large);
    double up = 1e9;
    double down = 1e9;
    for (int k = 0; k < 3; ++k) {
        t0 = Clock::now();
        a.clEnqueueWriteBuffer(I.q, large, CL_TRUE, 0, big, host.data(), 0, nullptr, nullptr);
        up = std::min(up, seconds(t0, Clock::now()));
        t0 = Clock::now();
        a.clEnqueueReadBuffer(I.q, large, CL_TRUE, 0, big, host.data(), 0, nullptr, nullptr);
        down = std::min(down, seconds(t0, Clock::now()));
    }
    rep.upload_GBps = static_cast<double>(big) / up / 1e9;
    rep.download_GBps = static_cast<double>(big) / down / 1e9;
    return rep;
}

} // namespace simnodus::trajectory
