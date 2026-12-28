# Changes in vscpl2drv-automation

Every change that goes into a release is listed here, newest release first.
Add each change under **Unreleased** when it is made. When a release is
tagged, rename **Unreleased** to the version and date, and start a new
**Unreleased** section above it.

## Unreleased

- Docs: link to the documentation at the top of the README
- vscp library b77097bc: VSCP event dates read from JSON and XML were one month late, and the legacy JSON key `vscpObId` is read
- Docs: install with apt from the VSCP apt repository, https://apt.vscp.org

## v2026.12.5-alpha - 2026-12-16

- The moon events have their own CLASS1.INFORMATION types: 89 Moonrise,
  90 Moonset, 91 New moon, 92 First quarter moon, 93 Full moon and 94 Last
  quarter moon (they were 78 Rising, 79 Falling and 80 Updated with the phase
  in data byte 3). Data is index, zone and subzone, as for the sun events.
- Normalized integer measurements read by the driver used only five bits of
  the exponent (mask 0x1F); the exponent has seven (0x7F).

## v2026.12.3 - 2026-12-16

First release of the rewritten driver, for Linux, the Raspberry Pi (32-bit and 64-bit), Windows and macOS.

- The driver is rewritten and builds with CMake on Linux (also the Raspberry Pi, 32-bit and 64-bit), Windows and macOS (one library for Apple silicon and Intel), with packages for each from the CI: Debian packages for amd64, arm64 and armhf, a tar.gz for Linux, a ZIP for Windows and a tar.gz for macOS.
- New solar calculation (the NOAA formulas): sunrise, sunset and noon within about a minute, and correct near the poles (no sunrise in the polar night, no sunset under the midnight sun: those events are not sent). The old calculation was off by up to several minutes and wrong in some time zones.
- New events: nautical and astronomical twilight, morning and evening (CLASS1.INFORMATION 54-57), off by default.
- The day's times are calculated at local midnight, follow daylight saving time and are written to the log with the day length and the sun's highest altitude.
- The configuration file is read correctly: the old code read "zone", "subzone", "longitude" and "latitude" into the wrong settings, and the "enable" settings had other names than the documentation. Both "enable-sunrise" and the older "sunrise-enable" are read, and numbers can be strings as in old configurations. A bad latitude or longitude makes the driver refuse to start.
- Logging with spdlog to the console and a rotating file, as in the other drivers.
- A simulated clock ("simulate-clock") to try a configuration without waiting a day.
- Offsets: any sun or moon event earlier or later ("offsets" : { "sunset" : "-15m" }), and "event-types" to send one with another class and type.
- Moon events: moonrise, moonset, new moon, first quarter, full moon and last quarter (CLASS1.INFORMATION 78, 79 and 80), off by default.
- A schedule: any event at a time of day or relative to a sun or moon event ("06:30", "sunset-15m"), on chosen weekdays, with its own class, type, priority, GUID and data.
- Periodic events: any event at an interval, aligned to the clock or not, all day or in a window ("from sunset to 23:00").
- Event data templates: fixed bytes and values filled in when the event is sent (the local or UTC time, a counter, the sun's and moon's position, the moon phase, random numbers, variables), in any width, signed or float, or as text.
- Variables, set in the configuration, by HLO, or from events the driver receives (any format, or a VSCP Level I measurement).
- Sun and moon position as measurements (CLASS1.MEASUREMENT or CLASS2.MEASUREMENT_FLOAT, angle in degrees) at an interval.
- Time broadcasts: CLASS1.INFORMATION DateTime, Date, Time and Weekday at an interval.
- A presence simulation: lamps on and off at random times in an evening window, turned on and off by events or HLO.
- The state at start: the latest sun event is sent when the driver starts, so nodes know whether it is day or night.
- HLO commands (JSON over CLASS2.HLO): get-times, get-position, get-state, get-schedule, get-variables, get-variable, set-variable, presence, send-state, fire, recalculate and help.
- The driver no longer needs OpenSSL, expat or the vscp submodule: the VSCP headers are fetched by CMake.
- Removed: the old remote variables over HLO (the old code parsed no HLO commands; the new HLO commands replace them) and the "new calculation" event at midnight (it used CLASS2.VSCPD type 12, which is another event).
- Tests: the solar and lunar calculations against published times and PyEphem, the data templates, and the driver through the Level II API with a simulated clock (sun and moon events, offsets, schedule, periodic events, variables, positions, time broadcasts, presence simulation, HLO).
- A manual (docsify, on GitHub Pages and as a PDF) with diagrams of the sun and the events, a man page and CI badges.
- Replaced the external README logo with a locally included VSCP logo.
- The vscp submodule (vscp) points to the latest vscp master (d75d4f5c6)
- Updated copyright (ae5ecf4)
- Changed config file to JSON (5887aad)
- Fixed semwait problem (3ca1e13)
- Added asan (9c43746)
- Added conf to install (ab0395f)
- Update  fundings (ac69ba5)
- Added new HLO class codes (9564ea4)
- Changed install folder (8b0258f)
- Chenged copyright year (4414f7b)
- Fixed spelling (45cb016)
- Change (b1b172f)
- Applied vscp chnages (91eaed9)
- Adopted changed helper paramter order (bf011da)
- Renamed remote variable constants (6ee80fa)
- Added info about --prefix (9ce3b6c)
- Eliminated some warnings (2827d8f)
- Moved installation first in readme (a157bbd)
- modified package build script (a5c5c9b)
- Added bit check for raspian (7cb7e09)
- Added arch tests (d8bca3a)
- Added missing link (9961cc6)
- Debinized distro (10bf948)
- PAckage is built inti dist folder (4252cd6)
- Now installs to /usr/lib (016e87d)
- Variables in place (564b970)
- Read variables in place (52f5f90)
- Updated docs (1532539)
- Add install section (d7ecb4a)
- Fixed spelling (588c178)
- Added data to readme (2b8d468)
- removed ssl dependency (aa38710)
- First  code in place (3569dfb)
- pulled down ipdate to submodule dirt (41520c7)
- Initialized (ce4e59e)
- Added submdoule for main repository (05ac59b)
- Initial checkin (6b13057)
- Initial commit (7932c39)

No release has been tagged yet.
