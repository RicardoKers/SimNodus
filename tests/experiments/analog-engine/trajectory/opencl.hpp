// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 phase 3 (SN-314): OpenCL loaded at run time (OpenCL.dll or
// libOpenCL.so.1); nothing is linked. Only the bench uses it.
#pragma once

#ifndef CL_TARGET_OPENCL_VERSION
#define CL_TARGET_OPENCL_VERSION 120
#endif
#include <CL/cl.h>

#include <string>
#include <vector>

namespace simnodus::trajectory::cl {

struct Api {
#define SN_CL_FUNCTION(name) decltype(&::name) name = nullptr;
    SN_CL_FUNCTION(clGetPlatformIDs)
    SN_CL_FUNCTION(clGetPlatformInfo)
    SN_CL_FUNCTION(clGetDeviceIDs)
    SN_CL_FUNCTION(clGetDeviceInfo)
    SN_CL_FUNCTION(clCreateContext)
    SN_CL_FUNCTION(clReleaseContext)
    SN_CL_FUNCTION(clCreateCommandQueue)
    SN_CL_FUNCTION(clReleaseCommandQueue)
    SN_CL_FUNCTION(clCreateBuffer)
    SN_CL_FUNCTION(clReleaseMemObject)
    SN_CL_FUNCTION(clCreateProgramWithSource)
    SN_CL_FUNCTION(clBuildProgram)
    SN_CL_FUNCTION(clGetProgramBuildInfo)
    SN_CL_FUNCTION(clReleaseProgram)
    SN_CL_FUNCTION(clCreateKernel)
    SN_CL_FUNCTION(clReleaseKernel)
    SN_CL_FUNCTION(clSetKernelArg)
    SN_CL_FUNCTION(clEnqueueNDRangeKernel)
    SN_CL_FUNCTION(clEnqueueWriteBuffer)
    SN_CL_FUNCTION(clEnqueueReadBuffer)
    SN_CL_FUNCTION(clEnqueueFillBuffer)
    SN_CL_FUNCTION(clFinish)
    SN_CL_FUNCTION(clFlush)
    SN_CL_FUNCTION(clWaitForEvents)
    SN_CL_FUNCTION(clGetEventProfilingInfo)
    SN_CL_FUNCTION(clReleaseEvent)
#undef SN_CL_FUNCTION
    bool loaded = false;
    std::string library; // the file that was loaded, or why none was
};

// Loads the OpenCL library once; api().loaded tells whether it worked.
const Api& api();

struct DeviceInfo {
    cl_platform_id platform = nullptr;
    cl_device_id device = nullptr;
    std::string platform_name;
    std::string platform_version;
    std::string name;
    std::string vendor;
    std::string version;        // CL_DEVICE_VERSION
    std::string driver;         // CL_DRIVER_VERSION
    std::string c_version;      // CL_DEVICE_OPENCL_C_VERSION
    bool gpu = false;
    bool fp64 = false;          // cl_khr_fp64
    bool unified_memory = false; // an integrated GPU
    unsigned compute_units = 0;
    unsigned clock_mhz = 0;
    unsigned long long global_memory = 0;
    unsigned long long max_allocation = 0;
};

// Every device of every platform.
std::vector<DeviceInfo> devices();

// The device the bench uses: the first discrete GPU, else the first GPU;
// SIMNODUS_OPENCL_DEVICE=<index into devices()> chooses another.
bool choose_device(DeviceInfo& out, std::string& why);

const char* error_name(cl_int code);

} // namespace simnodus::trajectory::cl
