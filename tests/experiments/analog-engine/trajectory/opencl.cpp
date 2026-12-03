// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "opencl.hpp"

#include <cstdlib>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace simnodus::trajectory::cl {

namespace {

void* open_library(std::string& name)
{
#ifdef _WIN32
    name = "OpenCL.dll";
    return reinterpret_cast<void*>(LoadLibraryA("OpenCL.dll"));
#else
    for (const char* candidate : {"libOpenCL.so.1", "libOpenCL.so"}) {
        if (void* h = dlopen(candidate, RTLD_NOW | RTLD_LOCAL)) {
            name = candidate;
            return h;
        }
    }
    name = "libOpenCL.so.1";
    return nullptr;
#endif
}

void* symbol(void* library, const char* name)
{
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name));
#else
    return dlsym(library, name);
#endif
}

Api load()
{
    Api a;
    std::string name;
    void* library = open_library(name);
    if (library == nullptr) {
        a.library = name + " not found";
        return a;
    }
    bool all = true;
#define SN_CL_LOAD(fn)                                                                                      \
    a.fn = reinterpret_cast<decltype(a.fn)>(symbol(library, #fn));                                         \
    all = all && a.fn != nullptr;
    SN_CL_LOAD(clGetPlatformIDs)
    SN_CL_LOAD(clGetPlatformInfo)
    SN_CL_LOAD(clGetDeviceIDs)
    SN_CL_LOAD(clGetDeviceInfo)
    SN_CL_LOAD(clCreateContext)
    SN_CL_LOAD(clReleaseContext)
    SN_CL_LOAD(clCreateCommandQueue)
    SN_CL_LOAD(clReleaseCommandQueue)
    SN_CL_LOAD(clCreateBuffer)
    SN_CL_LOAD(clReleaseMemObject)
    SN_CL_LOAD(clCreateProgramWithSource)
    SN_CL_LOAD(clBuildProgram)
    SN_CL_LOAD(clGetProgramBuildInfo)
    SN_CL_LOAD(clReleaseProgram)
    SN_CL_LOAD(clCreateKernel)
    SN_CL_LOAD(clReleaseKernel)
    SN_CL_LOAD(clSetKernelArg)
    SN_CL_LOAD(clEnqueueNDRangeKernel)
    SN_CL_LOAD(clEnqueueWriteBuffer)
    SN_CL_LOAD(clEnqueueReadBuffer)
    SN_CL_LOAD(clEnqueueFillBuffer)
    SN_CL_LOAD(clFinish)
    SN_CL_LOAD(clFlush)
    SN_CL_LOAD(clWaitForEvents)
    SN_CL_LOAD(clGetEventProfilingInfo)
    SN_CL_LOAD(clReleaseEvent)
#undef SN_CL_LOAD
    a.loaded = all;
    a.library = all ? name : name + " lacks OpenCL 1.2 entry points";
    return a;
}

std::string platform_string(const Api& a, cl_platform_id p, cl_platform_info what)
{
    size_t size = 0;
    a.clGetPlatformInfo(p, what, 0, nullptr, &size);
    std::string s(size, '\0');
    a.clGetPlatformInfo(p, what, size, s.data(), nullptr);
    while (!s.empty() && s.back() == '\0') {
        s.pop_back();
    }
    return s;
}

std::string device_string(const Api& a, cl_device_id d, cl_device_info what)
{
    size_t size = 0;
    a.clGetDeviceInfo(d, what, 0, nullptr, &size);
    std::string s(size, '\0');
    a.clGetDeviceInfo(d, what, size, s.data(), nullptr);
    while (!s.empty() && s.back() == '\0') {
        s.pop_back();
    }
    return s;
}

template <typename T>
T device_value(const Api& a, cl_device_id d, cl_device_info what)
{
    T v{};
    a.clGetDeviceInfo(d, what, sizeof(T), &v, nullptr);
    return v;
}

} // namespace

const Api& api()
{
    static const Api a = load();
    return a;
}

std::vector<DeviceInfo> devices()
{
    std::vector<DeviceInfo> out;
    const Api& a = api();
    if (!a.loaded) {
        return out;
    }
    cl_uint np = 0;
    if (a.clGetPlatformIDs(0, nullptr, &np) != CL_SUCCESS || np == 0) {
        return out;
    }
    std::vector<cl_platform_id> platforms(np);
    a.clGetPlatformIDs(np, platforms.data(), nullptr);
    for (cl_platform_id p : platforms) {
        cl_uint nd = 0;
        if (a.clGetDeviceIDs(p, CL_DEVICE_TYPE_ALL, 0, nullptr, &nd) != CL_SUCCESS || nd == 0) {
            continue;
        }
        std::vector<cl_device_id> ds(nd);
        a.clGetDeviceIDs(p, CL_DEVICE_TYPE_ALL, nd, ds.data(), nullptr);
        for (cl_device_id d : ds) {
            DeviceInfo info;
            info.platform = p;
            info.device = d;
            info.platform_name = platform_string(a, p, CL_PLATFORM_NAME);
            info.platform_version = platform_string(a, p, CL_PLATFORM_VERSION);
            info.name = device_string(a, d, CL_DEVICE_NAME);
            info.vendor = device_string(a, d, CL_DEVICE_VENDOR);
            info.version = device_string(a, d, CL_DEVICE_VERSION);
            info.driver = device_string(a, d, CL_DRIVER_VERSION);
            info.c_version = device_string(a, d, CL_DEVICE_OPENCL_C_VERSION);
            info.gpu = (device_value<cl_device_type>(a, d, CL_DEVICE_TYPE) & CL_DEVICE_TYPE_GPU) != 0;
            info.fp64 = device_string(a, d, CL_DEVICE_EXTENSIONS).find("cl_khr_fp64") != std::string::npos;
            info.unified_memory = device_value<cl_bool>(a, d, CL_DEVICE_HOST_UNIFIED_MEMORY) != 0;
            info.compute_units = device_value<cl_uint>(a, d, CL_DEVICE_MAX_COMPUTE_UNITS);
            info.clock_mhz = device_value<cl_uint>(a, d, CL_DEVICE_MAX_CLOCK_FREQUENCY);
            info.global_memory = device_value<cl_ulong>(a, d, CL_DEVICE_GLOBAL_MEM_SIZE);
            info.max_allocation = device_value<cl_ulong>(a, d, CL_DEVICE_MAX_MEM_ALLOC_SIZE);
            out.push_back(info);
        }
    }
    return out;
}

bool choose_device(DeviceInfo& out, std::string& why)
{
    const Api& a = api();
    if (!a.loaded) {
        why = a.library;
        return false;
    }
    const auto all = devices();
    if (all.empty()) {
        why = "no OpenCL platform or device";
        return false;
    }
    std::string chosen;
#ifdef _MSC_VER
    char* value = nullptr;
    size_t length = 0;
    if (_dupenv_s(&value, &length, "SIMNODUS_OPENCL_DEVICE") == 0 && value != nullptr) {
        chosen = value;
        std::free(value);
    }
#else
    if (const char* value = std::getenv("SIMNODUS_OPENCL_DEVICE")) {
        chosen = value;
    }
#endif
    if (!chosen.empty()) {
        const auto k = static_cast<std::size_t>(std::strtoul(chosen.c_str(), nullptr, 10));
        if (k < all.size()) {
            out = all[k];
            return true;
        }
        why = "SIMNODUS_OPENCL_DEVICE is out of range";
        return false;
    }
    for (const auto& d : all) {
        if (d.gpu && !d.unified_memory) {
            out = d;
            return true;
        }
    }
    for (const auto& d : all) {
        if (d.gpu) {
            out = d;
            return true;
        }
    }
    why = "no OpenCL GPU";
    return false;
}

const char* error_name(cl_int code)
{
    switch (code) {
    case CL_SUCCESS: return "CL_SUCCESS";
    case CL_DEVICE_NOT_FOUND: return "CL_DEVICE_NOT_FOUND";
    case CL_MEM_OBJECT_ALLOCATION_FAILURE: return "CL_MEM_OBJECT_ALLOCATION_FAILURE";
    case CL_OUT_OF_RESOURCES: return "CL_OUT_OF_RESOURCES";
    case CL_OUT_OF_HOST_MEMORY: return "CL_OUT_OF_HOST_MEMORY";
    case CL_BUILD_PROGRAM_FAILURE: return "CL_BUILD_PROGRAM_FAILURE";
    case CL_INVALID_VALUE: return "CL_INVALID_VALUE";
    case CL_INVALID_BUFFER_SIZE: return "CL_INVALID_BUFFER_SIZE";
    case CL_INVALID_KERNEL_ARGS: return "CL_INVALID_KERNEL_ARGS";
    case CL_INVALID_WORK_GROUP_SIZE: return "CL_INVALID_WORK_GROUP_SIZE";
    case CL_INVALID_ARG_SIZE: return "CL_INVALID_ARG_SIZE";
    case CL_INVALID_ARG_VALUE: return "CL_INVALID_ARG_VALUE";
    case CL_INVALID_MEM_OBJECT: return "CL_INVALID_MEM_OBJECT";
    case CL_INVALID_KERNEL_NAME: return "CL_INVALID_KERNEL_NAME";
    case CL_INVALID_COMMAND_QUEUE: return "CL_INVALID_COMMAND_QUEUE";
    default: return "CL error";
    }
}

} // namespace simnodus::trajectory::cl
