# Dependency inventory

Updated: 2026-09-01, through SN-015. Since [ADR 0094](../decisions/0094-remove-renode.md) (2026-10-18) Renode is no longer a SimNodus dependency: it is neither fetched, built against nor shipped; its rows below are the dated baseline. This is a **Windows x64 experiment baseline**, not a supported simulator distribution. See the [baseline report](../experiments/SN-010-results.md), [setup recipe](../development/WINDOWS_BACKENDS.md), [control report](../experiments/SN-019-results.md), [firmware/I/O report](../experiments/E-02-results.md), and [ADC report](../experiments/E-04-results.md).

For the later accepted headless composition, [ADR 0014](../decisions/0014-bounded-cooperative-debugging.md)
and the [SN-017 acceptance audit](../experiments/SN-017-acceptance.md) record the
patched Renode build, actual installed CubeIDE 2.2.0 despite its 2.1.1 path, GDB
integration and exact runtime hashes. The table below remains the dated SN-010
through SN-015 baseline; it is not the latest E-05 test status. No additional
third-party file or distribution permission is introduced by SN-017 extraction.

## Selected and observed versions

| Dependency | Exact baseline | Evidence and limits |
|---|---|---|
| Windows | Windows 11 Home Single Language, 10.0.26200, x64 | Development host only; classroom minimum OS not established |
| C++ compiler | MSVC 19.51.36246.0; toolset directory 14.51.36231; Visual Studio 18 2026 Build Tools | C++20 ngspice probe compiled and ran with `/W4 /WX /permissive-`, Debug/x64 |
| Windows SDK | 10.0.26100.0 | Selected by CMake |
| CMake | 4.2.3-msvc3 | Project minimum remains 3.24; explicit `Visual Studio 18 2026`, x64 generator tested |
| Python | 3.14.4, x64 | Repository and artifact checkers; standard library only; minimum 3.10 |
| Git | 2.53.0.windows.1 | Local development tool |
| 7-Zip | 26.02, x64 | Extracted the official ZIP and 7z packages |
| Renode | 1.16.1.19220, Release, build `d66b0c2a-202602161036` | Official Windows portable .NET package; version and headless start/quit passed |
| Renode runtime | Bundled .NET 8.0.10 | Self-contained package uses this runtime, not the host's installed 8.0.22; security/update review needed before distribution |
| Renode client/platform | Commit `d66b0c2aa3d420408eccecfd1d3bab0fd702a6db` | SN-019 control passed; E-02 passed an incomplete offline C8 firmware/GPIO profile |
| Renode infrastructure | Submodule `add012af003a0f620d3da52828262676f374d121` | Socket provider and GPIO/EXTI/NVIC/GDB paths audited; E-04 rejected the generic ADC and verified a focused `IADC` extension |
| ngspice | 47, official Windows VS x64 shared library, created Aug 11 2026 14:25:06 | [E-01 RC/lifecycle](../experiments/E-01-results.md) and restricted [E-03 coupling](../experiments/E-03-results.md) passed; general causal feedback unsupported |
| ngspice audio dependencies | libsndfile 1.2.2; libsamplerate 0.2.2 | Version functions queried; obtain DLLs from the matching official console package |
| OpenMP runtime | `libomp140.x86_64.dll`, pinned by file hash | Included in the ngspice DLL package; semantic runtime version not independently established |
| STM32CubeIDE | Installed package 2.1.1 | Installation discovered; GUI/debugger session not tested |
| ARM GCC | GNU Tools for STM32 14.3.rel1.20251027-0700; GCC 14.3.1 20250623 | E-02 built the owned ELF twice identically and booted it; compiler hash/flags recorded |
| ARM GDB | Same toolchain; 15.2.90.20241229-git | `--version` ran; no target/debugger connection |
| Qt | Local shared 6.11.1 MSVC x64 kit | Core/Gui/Widgets selected for the bounded [SN-022 experiment](../experiments/SN-022-qt-boundary.md); [module/license inventory](../development/QT_INVENTORY.md); production integration and distribution pending |
| nlohmann/json | 3.11.3 single header, vendored in `third_party/nlohmann` | Project and library files; MIT; header-only, compiled into SimNodus |
| Eigen | 3.4.0, header-only, the dense modules vendored in `third_party/eigen` (archive SHA-256 `8586084f71f9bde545ee7fa6d00288b264a2b7ac3607b974e54d13e7162c1c72`) | Experiment E-13 (SN-312): the analog engine's matrices, eigenvalues and decompositions; MPL-2.0 (file-level copyleft: the Eigen files stay as published, our files stay MIT); `EIGEN_MPL2_ONLY` defined so no LGPL part can be included |
| Khronos OpenCL headers | v2024.10.24 (`CL/cl.h`, `cl_platform.h`, `cl_version.h`) vendored in `third_party/opencl-headers` (archive `OpenCL-Headers-2024.10.24.tar.gz` of tag `v2024.10.24`, SHA-256 `159f2a550592bae49859fee83d372acd152328fdf95c0dcd8b9409f8fad5db93`) | Experiment E-13 (SN-314): the trajectory bench's GPU part, behind `SIMNODUS_BUILD_ANALOG_BENCH` (off by default); Apache-2.0; nothing is linked: the bench loads `OpenCL.dll` or `libOpenCL.so` at run time and the driver compiles the kernels. Not part of the application or its packages |
| WASM / Verilator | Deferred | No runtime selected or downloaded |

## Origins and integrity

[backend-baseline.json](../../tools/backend-baseline.json) records four exact archive URLs and SHA-256 hashes, plus ten important extracted files. All 14 matched locally. Since ADR 0094 the manifest lists only the ngspice packages (three archives, six files). Archive hashes match the GitHub asset digest or SourceForge download page; extracted hashes were computed locally from those archives. This is content integrity evidence, not a malware scan or a full dependency/security attestation.

- [Renode v1.16.1 release](https://github.com/renode/renode/releases/tag/v1.16.1): executable, client, platforms, and bundled notices.
- [Pinned client header](https://github.com/renode/renode/blob/d66b0c2aa3d420408eccecfd1d3bab0fd702a6db/tools/external_control_client/include/renode_api.h): microsecond base units and `timestamp_us`. Do not substitute the changing `latest` API documentation.
- [Pinned STM32F103 platform](https://github.com/renode/renode/blob/d66b0c2aa3d420408eccecfd1d3bab0fd702a6db/platforms/cpus/stm32f103.repl): generic starting point, not a verified Blue Pill profile.
- [ngspice 47 release directory](https://sourceforge.net/projects/ngspice/files/ng-spice-rework/47/): DLL archive, console archive, and source tarball. The source/header and binary/header hashes match exactly.
- SourceForge publishes hashes on the [DLL](https://sourceforge.net/projects/ngspice/files/ng-spice-rework/47/ngspice-47_dll_64.7z/download), [console](https://sourceforge.net/projects/ngspice/files/ng-spice-rework/47/ngspice-47_64.7z/download), and [source](https://sourceforge.net/projects/ngspice/files/ng-spice-rework/47/ngspice-47.tar.gz/download) download pages.

Complete upstream sources, headers, DLLs, models, firmware, and packages stay under ignored build output. CMake does not download them. SN-019 commits a reviewed transformation recipe, source/hash manifest, and upstream MIT terms; generated client/server variants and copied headers remain outside Git.

E-04 additionally pins the exact Renode `STM32_ADC`, `IADC`, and channel sources plus official ST CMSIS device commit `c8e9a4a4f16b6d2cb2a2083cbe5161025280fb22` and HAL driver commit `baeff0a8dcb23c72012170a0978254a238f1f980`. The audit downloads and verifies those read-only source inputs; they are not copied into the repository or a distribution.

[SN-019's additional manifest](../../tests/experiments/renode-client/upstream.json) pins 13 official source/license files from these same revisions. The generated server changes namespace and binding address, preserving the command handlers. The client uses native Winsock plus reviewed packing, cleanup, frame/error, and size-validation changes. Renode's bundled C# compiler loads the trusted generated extension explicitly; no separate .NET SDK was installed.

## Build and runtime boundaries

ngspice was **not rebuilt**. The actual `version -f` output reports KLU, CIDER, XSPICE, OpenMP, predictor support, no X11, and shared-library mode. The source's `visualc/sharedspice.vcxproj` uses the v143 toolset and static C runtime configurations, with audio-library links. That source inspection does not recover the producer's exact compiler patch or every build flag; bit-for-bit source reproduction remains unverified.

The DLL imports `sndfile.dll`, `samplerate.dll`, the bundled OpenMP DLL, and Windows system libraries. The first two are missing from the DLL archive and are supplied by `ngspice-47_64.7z`. The probe uses a process-local DLL search directory; no PATH or global installation changes are required.

The probe does not load XSPICE `.cm`, OSDI, VPI, or optional models. The upstream `spinit` contains fixed `C:/Spice64` paths and model loads; do not use it for this experiment. A one-line owned `spinit` disables user initialization. A call to the documented pre-initialization function `ngSpice_nospinit()` crashed this binary; see the report before changing the startup sequence.

## License and redistribution review

Original SimNodus material remains MIT. Development use and selecting an experiment dependency do not approve a future binary bundle. Preserve upstream notices and complete the [distribution checklist](../development/LICENSING.md) before packaging.

| Material | Observed terms / required follow-up |
|---|---|
| Renode original code/client | MIT, Antmicro; root license and source notice inspected |
| Renode bundled dependencies | Reviewed 2026-10-14 for the Windows zip ([ADR 0082](../decisions/0082-renode-engine-integration.md)): MIT core and .NET runtime, LGPL-2.1 tlib, LGPL-3.0 NetMQ/Packet.Net, LGPL-2.0 GTK#, LGPL MinGW runtime, MPL-2.0 AsyncIO, permissive others; no GPL-only part. Shipped in release 0.2.0; no longer shipped since [ADR 0094](../decisions/0094-remove-renode.md) |
| ngspice source and binary | Source `COPYING` describes modified BSD plus exceptions: KLU/numparam LGPL, OSDI MPL 2.0, optional XSPICE table GPL v2 or later; do not label the complete archive simply MIT/BSD |
| Optional `.cm`/OSDI/VPI assets | Not loaded or approved for redistribution; per-file provenance and terms still required |
| libsndfile | [Upstream LGPL terms](https://libsndfile.github.io/libsndfile/); source and bundled codec obligations require a distribution audit |
| libsamplerate | [Upstream BSD-2-Clause terms](https://libsndfile.github.io/libsamplerate/license.html); retain applicable notices |
| OpenMP/native runtimes | Preserve exact runtime provenance/notices; redistributable packaging not approved by this experiment |
| ngspice manual / COPYING document | Source declares CC-BY-SA 4.0 for these documents; not copied into SimNodus |
| CubeIDE / GNU Tools for STM32 | Existing local installation only; GDB reports GPLv3+; toolchain/runtime and ST package terms require review before redistribution. No ST firmware copied; E-02 links no toolchain runtime |
| Visual Studio / SDK / 7-Zip | External development tools, not shipped as SimNodus artifacts |
| Optiboot 4.4 (Arduino AVR core 1.8.8) | Vendored in `third_party/optiboot` with its complete source (owner's decision 2026-11-02; SN-261) and installed as `roms/optiboot_atmega328.hex`, the source under `licenses/optiboot`. GPL-2.0-or-later: firmware the emulated Arduino UNO runs, not linked into SimNodus (mere aggregation); ship the licence text and the source with the binary |
| lwIP 2.2.1 | Vendored in `third_party/lwip` (decision DE9b; the owner's go of 2026-11-06; SN-268): the unmodified core, compiled into the emulator library and so into the engine; BSD-3-Clause: keep the notice in the source and reproduce it with binaries (`licenses/lwip-BSD-3-Clause.txt`, `THIRD-PARTY-NOTICES.txt`); version and archive hash in [its README](../../third_party/lwip/README.md) |
| ESP32-C3 ROM ELF (esp-rom-elfs `20260528`) | Vendored in `third_party/esp-rom-elfs` (owner's decision DE0, 2026-10-28; SN-244); not yet in the Windows package (with the integration, SN-246). Apache-2.0 including the compiled form (README of espressif/esp-rom-elfs); the ROM is closed source and contains newlib (BSD); ship the Apache licence text and Espressif's notice with the file; hashes in [E-08-plan.md](../experiments/E-08-plan.md) |
| MicroPython ESP32-C3 image v1.29.0 | Test material for E-08, committed in `tests/experiments/esp32c3/firmware` (SHA-256 there), not shipped; MicroPython MIT, ESP-IDF and Espressif's Wi-Fi libraries Apache-2.0 |
| Arduino-ESP32 core 3.3.12, arduino-cli 1.5.1 | Core LGPL-2.1, arduino-cli GPL-3.0; development tools under the ignored `build/tools` and `build/arduino15`; one test image built with them is committed in `tests/experiments/esp32c3/firmware` with the sketch and the rebuild command (LGPL-2.1 section 6: the core's source is its public tag); never linked into SimNodus or shipped |
| ESP-IDF v5.5.2 | Apache-2.0; development tool for the E-08 test firmware (shallow clone and its tools under the ignored `build/esp-idf` and `build/espressif`); the `hello_world` image built with it is committed in `tests/experiments/esp32c3/firmware`; register headers and HAL read for the peripheral models |
| Espressif QEMU esp_develop_9.2.2_20250817 | GPL; a test-only oracle in a separate process (E-08 differential test), never linked, copied or shipped; Windows build, SHA-256 `9474015f24d27acb7516955ec932e5307226bd9d6652cdc870793ed36010ab73`, unpacked under the ignored `build/tools` |
| Espressif GCC riscv32-esp-elf esp-14.2.0_20251107 | GPL toolchain; builds the E-08 test programs; the ELF files built from our sources are MIT; Windows build, SHA-256 `373abecd1cdfd480b09b8659e319e636064f99fec46f635a05c5413e5f009c05`, under `build/tools`, not shipped |
| riscv-arch-test 2.7.4 (`96e3589a`) | BSD-3-Clause test sources (RISC-V International); 90 ELF files built from them and their reference signatures committed in `tests/experiments/riscv-arch-test/corpus` with `COPYING.BSD`; test material, not shipped |

These are engineering inventory findings, not a guarantee of legal or security compliance. Do not distribute the entire downloaded directories as a shortcut.
