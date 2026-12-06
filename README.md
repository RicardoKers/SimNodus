# SimNodus

**Mixed-Signal & Embedded Systems Simulator**

SimNodus is an open-source (MIT) educational desktop simulator that combines
analog circuits, digital logic and real microcontroller firmware in one
continuously running, interactive simulation. Its first target is the
STM32F103C8/Blue Pill, using SimNodus's own STM32 emulator for the
microcontroller, ngspice for the circuit and a Qt 6 interface.

**Status (2026-12-06): release 0.21.0.** Draw analog and digital circuits
(178 component types, buses, your own blocks), run them continuously
while clicking switches, holding push buttons and turning potentiometers, and
watch the signals in the Signal Analyzer, which also decodes I2C, SPI, UART and 1-Wire. A Blue Pill (STM32F103C8) runs your
firmware in SimNodus's own emulator, drives SPI, I2C and 1-Wire chips (LED
drivers, memories, sensors, an OLED, character LCDs, a WS2812B strip) and can be
debugged from STM32CubeIDE. Sensors, 74HC logic chips, motors and drivers, 24 V
automation parts and buzzers you can hear cover most student automation projects; solar panels, lithium batteries and BLDC/PMSM motors with a three-phase bridge (experimental) cover energy and motor control, and a Serial Port part connects the circuit to a real serial port of the computer; its instructions take the real chip's cycles
(calibrated on a Blue Pill). An **ESP32-C3-DevKitM-1** board, experimental until it is compared with a
real one, runs unmodified ESP-IDF, Arduino and MicroPython flash images with GPIO, PWM, ADC, I2C, SPI,
RMT (WS2812B) and its serial ports, which also reach the Arduino IDE, Thonny and esptool on the
computer (upload included), and Wi-Fi: the boards join SimNodus's virtual access point (WPA2) and,
with a gateway you allow, reach this computer and the internet (web, MQTT, NTP, ping). Bare **ATmega8** and **ATmega8A** chips run `.hex` or `.elf` firmware from
Microchip Studio, avr-gcc or the Arduino IDE with their fuses, a crystal, the EEPROM kept in the
project, ADC, PWM, USART, SPI, I2C and sleep modes, compared with a real chip. The **ATmega328P** and
**ATmega328** (the Arduino UNO's chip) run in the same emulator, and an **Arduino UNO** board with Optiboot
takes uploads from the Arduino IDE through a virtual serial port, and the **ATmega32** and **ATmega32A**
(PDIP-40) run too; experimental until compared. All the AVR chips and the UNO can be debugged
with `avr-gdb`. A bare **STM32F407VET6** (Cortex-M4F with its FPU, 168 MHz) runs firmware from
STM32CubeIDE with timers, ADC, DAC, SPI, I2C, DMA and the RTC, its instruction timing calibrated on a
real chip, and is debugged from STM32CubeIDE too. The examples are grouped in folders by subject, a
net can be highlighted on the diagram, and the diagram is exported as a PNG image or an SVG drawing.
SimNodus's own event-driven analog engine (experimental; ngspice stays the default) runs 79 of the 81
examples with exact microcontroller edges, a median of three times as fast as ngspice, and names
each approximation it makes.
English and Brazilian Portuguese interface and user guides; simulations run in a separate
engine process. AI agents (Claude Code, Codex) can build and simulate
circuits through `simnodus-cli` and its MCP server, also on screen in the
window ([automation](docs/user/AUTOMATION.md)). Download the Windows installer or the portable zip from the
[releases](https://github.com/RicardoKers/SimNodus/releases) and see the
[quick start](docs/user/QUICK_START.md) and the [user guide](docs/user/USER_GUIDE.md);
plans in the [roadmap](docs/planning/ROADMAP.md). Build instructions:
[getting started](docs/development/GETTING_STARTED.md).

## Start here

| Purpose | Document |
|---|---|
| Resume development | [Current state](docs/planning/CURRENT.md) and [agent guide](AGENTS.md) |
| Product requirements | [Requirements](docs/REQUIREMENTS.md) and [vision](docs/VISION.md) |
| User interface | [Desktop UI design](docs/architecture/DESKTOP_UX.md) |
| Code structure | [Product architecture](docs/architecture/PRODUCT_ARCHITECTURE.md) |
| Plan | [Roadmap](docs/planning/ROADMAP.md) and [backlog](docs/planning/BACKLOG.md) |
| Decisions | [ADR index](docs/decisions/README.md) |
| Backend evidence | [Experiments](docs/experiments/README.md) |
| All documentation | [Documentation index](docs/README.md) |

## Planned experience

```text
+------------+-------------------------------+------------+     +------------------+
| Components |  schematic canvas             | Properties |     | Signal Analyzer  |
|  (tree,    |  press buttons, turn pots,    |  values,   | --> |  scope, logic,   |
|  preview)  |  LEDs and meters react live   |  live V/I  |     |  UART, cursors   |
+------------+-------------------------------+------------+     +------------------+
                 ngspice (analog)  <-- lockstep -->  own emulator (STM32 firmware)
```

## Repository layout

| Path | Content |
|---|---|
| `apps/simnodus/` | Qt 6 Widgets application (editor, Signal Analyzer) |
| `src/` | Qt-free libraries (engine runtime now; model, library, netlist, I/O next) |
| `tests/` | Unit, engine, GUI and spike tests; backend experiments E-01..E-05 in `tests/experiments/` |
| `resources/` | Owned ngspice initialization, package README and license notices |
| `tools/` | Repository checker, backend fetch/verify, Windows packaging |
| `docs/` | Requirements, architecture, plans, ADRs, experiment reports |
| `legacy/` | Product code of the first development line, not built by default |
| `docs/archive/2026-10-legacy/` | Planning documents of the first development line |

All repository documentation, code and comments are in English.

## Community & Support

💬 **Join the official SimNodus Discord community!**

Connect with other users, ask questions, share circuit designs, report bugs, suggest new features, and follow the development of SimNodus.

🇬🇧 English and 🇧🇷 Portuguese are welcome!

**[Join the SimNodus Discord Server](https://discord.gg/AsjGNtMnef)**

📺 Video tutorials: **[SimNodus on YouTube](https://www.youtube.com/@SimNodus)**

You can also use [GitHub Issues](https://github.com/RicardoKers/SimNodus/issues) to report reproducible bugs, track technical issues, and contribute to development.

SimNodus is an open-source project, and community feedback and contributions are always welcome!

## License and publication

Original SimNodus code and associated documentation are licensed under the [MIT License](LICENSE). Third-party software, firmware, models, fonts, and other assets keep their own terms; see the [licensing policy](docs/development/LICENSING.md).

Created and maintained by **Ricardo Kerschbaumer** ([RicardoKers](https://github.com/RicardoKers)). Source code and documentation are public at [RicardoKers/SimNodus](https://github.com/RicardoKers/SimNodus). Follow [issues](https://github.com/RicardoKers/SimNodus/issues), [milestones](https://github.com/RicardoKers/SimNodus/milestones), and [checks](https://github.com/RicardoKers/SimNodus/actions). Releases are on the [releases page](https://github.com/RicardoKers/SimNodus/releases); development builds of the Windows zip are attached to each CI run.

STM32 and other product names identify third-party technologies, not affiliations. A preliminary GitHub name search found no matching repository before publication; formal trademark and domain clearance remain unverified.
