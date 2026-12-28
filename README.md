# vscpl2drv-automation

![License](https://img.shields.io/badge/license-MIT-blue.svg)
[![Linux](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-linux.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-linux.yml?query=branch%3Amaster+is%3Asuccess)
[![Raspberry Pi arm64](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-raspberry-pi-arm64.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-raspberry-pi-arm64.yml?query=branch%3Amaster+is%3Asuccess)
[![Raspberry Pi armhf](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-raspberry-pi-armhf.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-raspberry-pi-armhf.yml?query=branch%3Amaster+is%3Asuccess)
[![Windows](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-windows.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-windows.yml?query=branch%3Amaster+is%3Asuccess)
[![macOS](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-macos.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/build-macos.yml?query=branch%3Amaster+is%3Asuccess)
[![PDF manual](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/docs-pdf.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-automation/actions/workflows/docs-pdf.yml?query=branch%3Amaster+is%3Asuccess)
[![Project Status: Active](https://www.repostatus.org/badges/latest/active.svg)](https://www.repostatus.org/#active)

<img src="./logo.png" width="100">

**Documentation:** <https://grodansparadis.github.io/vscpl2drv-automation/>

  * **Available for**: Linux (also the Raspberry Pi, 32-bit and 64-bit), Windows and macOS
  * **Driver**: libvscpl2drv-automation.so (Linux), vscpl2drv-automation.dll (Windows), libvscpl2drv-automation.dylib (macOS)

## Introduction

A VSCP Level II driver for things that should happen at the right time. Give it the latitude and longitude of a place and it sends

* CLASS1.INFORMATION events when astronomical, nautical and civil twilight begin (types 56, 54, 52), the sun rises (44), it is solar noon (58), the sun sets (45) and twilight ends (53, 55, 57), each with an offset if you like ("15 minutes before sunset"),
* moonrise, moonset and the moon's phases,
* any event at times of day or relative to the sun ("sunset-15m", "06:30 on weekdays"), or at intervals, with data that can hold the time, a counter, the sun's elevation, random numbers or variables that other nodes update,
* the sun's and the moon's position as measurements, and date and time events,
* lamps on and off at random in the evening (a presence simulation),

and answers HLO commands, for example for today's times. Use it to turn on lights at dusk, close blinds at sunset, start a morning scene on weekdays or keep node clocks right.

* The sun's times are within about a minute of published times (the NOAA solar calculator's formulas), the moon's within a few minutes. They follow the local time zone and daylight saving time and are written to the log each day.
* Correct at any latitude: near the poles the events that do not happen on a day are not sent.
* No hardware, no Internet connection and no other library needed. A simulated clock lets you try a configuration in seconds.

![The sun and the events of a day](./docs/images/sun-day-equinox.svg)

## Documentation

The manual is at <https://grodansparadis.github.io/vscpl2drv-automation> and [as a PDF](https://github.com/grodansparadis/vscpl2drv-automation/releases/download/docs-latest/vscpl2drv-automation.pdf). The sources are in the [docs](./docs) folder.

## Install

Download the package for your system from the [releases](https://github.com/grodansparadis/vscpl2drv-automation/releases): Debian packages for 64-bit and 32-bit Raspberry Pi OS (arm64, armhf) and PCs (amd64), a ZIP for Windows and a tar.gz for macOS. On Debian, Ubuntu and Raspberry Pi OS:

```bash
sudo apt install ./vscpl2drv-automation_x.y.z_arm64.deb
```

Then set your place in the configuration and add the driver to the VSCP daemon, see the manual.

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build
```

CMake fetches everything that is needed. See [docs/build.md](./docs/build.md) for Windows, macOS and cross-compiling for the Raspberry Pi.

## Other sources of information

 * The VSCP site - https://www.vscp.org
 * The VSCP document site - https://docs.vscp.org/
 * VSCP discussions - https://github.com/grodansparadis/vscp/discussions

## License

The driver code is released under the [MIT license](./LICENSE). The documentation is licensed under Creative Commons BY 4.0.
