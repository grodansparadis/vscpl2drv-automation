# Build the driver from source

The driver is built with CMake 3.16 or later and a C++20 compiler. [spdlog](https://github.com/gabime/spdlog), [nlohmann/json](https://github.com/nlohmann/json) and the VSCP headers are fetched by CMake (`FetchContent`): no other library is needed, on any system. pandoc makes the man page (Linux, macOS); without it the man page is skipped.

## Linux and the Raspberry Pi

```bash
sudo apt install build-essential cmake git pandoc
git clone https://github.com/grodansparadis/vscpl2drv-automation.git
cd vscpl2drv-automation
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build
sudo cmake --install build
```

`./build-unix.sh` does the same as a debug build. Packages: `cd build && cpack -G DEB` (or `TGZ`).

### Cross-compiling for the Raspberry Pi

On a Debian bookworm PC (the base of Raspberry Pi OS 12), for 64-bit Raspberry Pi OS (arm64):

```bash
sudo apt install cmake pandoc g++-aarch64-linux-gnu
cmake -S . -B build-arm64 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
  -DCPACK_DEBIAN_PACKAGE_ARCHITECTURE=arm64
cmake --build build-arm64 --parallel
cpack --config build-arm64/CPackConfig.cmake -G DEB -B build-arm64/packages
```

For 32-bit Raspberry Pi OS (armhf) use `g++-arm-linux-gnueabihf`, `arm-linux-gnueabihf` and `CMAKE_SYSTEM_PROCESSOR=armv7l`. The tests run on the PC with QEMU (`qemu-user-static`): `qemu-aarch64-static -L /usr/aarch64-linux-gnu build-arm64/test-automation build-arm64/libvscpl2drv-automation.so`. The CI builds both this way.

## Windows

With Visual Studio 2022 (the "Desktop development with C++" workload) and CMake:

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release
cd build && cpack -G ZIP -C Release
```

## macOS

With the Xcode command line tools (`xcode-select --install`) and CMake (`brew install cmake`):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"
cmake --build build --parallel
ctest --test-dir build
```

## The tests

The build makes *test-automation*. It checks the solar calculation against published sunrise and sunset times (London, Stockholm, the equator, Sydney, and the polar night and midnight sun in Tromsø), the moon against PyEphem, and the event data templates, time expressions, offsets and weekday lists. Then it loads the driver through the Level II driver API with a simulated clock and checks that the sun and moon events come at their times with the right content, and the offsets, the schedule, periodic events with counters and variables, variables from received events, sun and moon positions, time broadcasts, the presence simulation, the state at start and the HLO commands. It also checks a read with a long timeout and that bad configurations are refused. It takes about a minute:

```bash
build/test-automation build/libvscpl2drv-automation.so
```

[filename](./bottom-copyright.md ':include')
