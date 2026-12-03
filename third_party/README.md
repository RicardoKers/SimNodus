# Third-party material

| Folder | Content | Version | License |
|---|---|---|---|
| `nlohmann/` | `json.hpp`, single-header JSON library, unmodified | 3.11.3 (release asset, SHA-256 `9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6`) | MIT, [LICENSE.MIT](nlohmann/LICENSE.MIT) |
| `optiboot/` | `optiboot_atmega328.hex`, the Arduino UNO's bootloader, and its complete source, unmodified; the emulated UNO runs it (SN-261), nothing links it | Optiboot 4.4 from the Arduino AVR core 1.8.8, SHA-256 `3fe5f1e25110ba20ca8ec7b520c1146417bcf864c80ebd960edeb16efa5b9a61` | GPL-2.0-or-later, [COPYING](optiboot/COPYING); see [README](optiboot/README.md) |
| `lwip/` | The core of the lwIP TCP/IP stack (`src/core`, `src/include`), unmodified; the ESP32-C3's Wi-Fi gateway ends the stations' TCP with it (SN-268); the options and port glue are ours in `src/emu/lwip_port` | 2.2.1 (tag `STABLE-2_2_1_RELEASE`, archive SHA-256 `ce0b7461c0ad9602c376f0bf07c5eb7253b48c7bf66f011c6bf3e2a96731c539`) | BSD-3-Clause, [COPYING](lwip/COPYING); see [README](lwip/README.md) |
| `eigen/` | Eigen's dense modules (`Core`, `LU`, `Cholesky`, `Jacobi`, `Householder`, `QR`, `SVD`, `Geometry`, `Eigenvalues`; the x86 and NEON packet code), unmodified; header-only, used by the analog engine of experiment E-13 (`src/analog`, SN-312) with `EIGEN_MPL2_ONLY` defined | 3.4.0 (release archive `eigen-3.4.0.tar.gz`, SHA-256 `8586084f71f9bde545ee7fa6d00288b264a2b7ac3607b974e54d13e7162c1c72`) | MPL-2.0, [COPYING.MPL2](eigen/COPYING.MPL2) |
| `opencl-headers/` | The Khronos OpenCL API headers `CL/cl.h`, `CL/cl_platform.h`, `CL/cl_version.h`, unmodified; used only by the E-13 trajectory bench (`tests/experiments/analog-engine/trajectory`, SN-314), which loads the OpenCL library at run time; not built into SimNodus or its packages | v2024.10.24 (archive `OpenCL-Headers-2024.10.24.tar.gz`, SHA-256 `159f2a550592bae49859fee83d372acd152328fdf95c0dcd8b9409f8fad5db93`) | Apache-2.0, [LICENSE](opencl-headers/LICENSE); Copyright (c) 2008-2020 The Khronos Group Inc. |
| `esp-rom-elfs/` | `esp32c3_rev3_rom.elf`, Espressif's ESP32-C3 ROM ELF (chip revisions v0.3 and v0.4), unmodified; the emulator rebuilds the 384 KiB mask ROM from it (`src/emu/esp32c3_rom.hpp`) | espressif/esp-rom-elfs release `20260528` (commit `37b4a88f`), SHA-256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c` | Apache-2.0 including the compiled form, [LICENSE](esp-rom-elfs/LICENSE); Copyright (c) 2015-2022 Espressif Systems (Shanghai) Co. Ltd.; the ROM contains newlib (BSD), listed on ESP-IDF's copyright page |

No simulation engine binaries, vendor models, firmware packages, or visual
assets are vendored here, except the ESP32-C3 ROM ELF above (owner's decision
DE0 of 2026-10-28, experiment E-08), the Arduino UNO's Optiboot (owner's
decision of 2026-11-02 to ship it with the UNO) and lwIP (decision DE9b, the
owner's go to download it of 2026-11-06). (The Renode client that lived here was removed with
Renode, ADR 0094.)

Before adding anything, record origin, immutable revision/hash, license,
copyright notices, modifications, and redistribution obligations in the
[dependency inventory](../docs/research/DEPENDENCIES.md). Preserve upstream
license files. The root MIT license applies to original SimNodus material, not
automatically to external assets.
