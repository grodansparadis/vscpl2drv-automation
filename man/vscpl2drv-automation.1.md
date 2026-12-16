% VSCPL2DRV-AUTOMATION(1) VSCP Level II driver
% Åke Hedman, Grodans Paradis AB
% December 2026

# NAME

vscpl2drv-automation - VSCP Level II driver for sun and moon events, schedules and periodic events

# SYNOPSIS

**libvscpl2drv-automation.so** (Linux), **libvscpl2drv-automation.dylib** (macOS), **vscpl2drv-automation.dll** (Windows)

A VSCP Level II driver. It is loaded by the VSCP daemon (**vscpd**(8)), VSCP Works or any other program that uses the VSCP Level II driver API, and is configured with the JSON configuration file described below. The path of the configuration file is given to the driver when it is opened (**path-config** in the daemon's driver configuration).

# DESCRIPTION

The driver calculates where the sun is for a place (**latitude**, **longitude**) and sends a CLASS1.INFORMATION event (class 20) when

* astronomical twilight begins (type 56) and ends (type 57): the sun 18 degrees below the horizon,
* nautical twilight begins (type 54) and ends (type 55): 12 degrees below,
* civil twilight begins (type 52, "sunrise-twilight") and ends (type 53, "sunset-twilight"): 6 degrees below,
* the sun rises (type 44) and sets (type 45): its upper edge on the horizon, with the refraction of the air,
* it is solar noon (type 58): the sun at its highest.

Data bytes 0-2 are **index**, **zone** and **subzone**. The event's time is the UTC time it is sent. Near the poles an event that does not happen on a day (no sunset at midsummer, no sunrise in the polar night) is not sent.

It can also send moonrise (CLASS1.INFORMATION 78), moonset (79) and the moon's phases (80, data byte 3: 0 new, 1 first quarter, 2 full, 3 last quarter); events of any class and type at times of day or relative to the sun (**schedule**) or at intervals (**periodic**), with data built from a template; the sun's and the moon's position as measurements; date and time events; and a presence simulation that turns lamps on and off at random. At start it sends the latest sun event, so nodes know whether it is day or night.

The times are planned a day ahead in the computer's time zone and written to the log, with the day length.

The driver answers CLASS2.HLO commands (JSON, to the driver's GUID): get-times, get-position, get-state, get-schedule, get-variables, get-variable, set-variable, presence, send-state, fire, recalculate and help. It reads variables from events that match a **variables** entry's **from-event**, and turns the presence simulation on and off with its **control** events.

# CONFIGURATION

```json
{
  "debug" : false,
  "latitude" : 61.7441833,
  "longitude" : 15.1604167,
  "index" : 0,
  "zone" : 0,
  "subzone" : 0,
  "enable-astronomical-sunrise-twilight" : false,
  "enable-nautical-sunrise-twilight" : false,
  "enable-sunrise-twilight" : true,
  "enable-sunrise" : true,
  "enable-noon" : true,
  "enable-sunset" : true,
  "enable-sunset-twilight" : true,
  "enable-nautical-sunset-twilight" : false,
  "enable-astronomical-sunset-twilight" : false,
  "max-queue-size" : 32000,
  "logging" : { "file-enable-log" : true, "file-path" : "/var/log/vscp/vscpl2drv-automation.log" }
}
```

**latitude**, **longitude**
:   The place in decimal degrees: north and east positive. Required in practice: without them Los, Sweden is used.

**index**, **zone**, **subzone**
:   Data bytes 0-2 of the events (0-255).

**enable-**_event_
:   true to send the event. Sunrise, sunset, civil twilight and noon are on by default; nautical and astronomical twilight, moonrise, moonset, new-moon, first-quarter, full-moon and last-quarter off.

**offsets**
:   { "sunset" : "-15m", "sunrise" : 30 }: an event earlier (negative) or later. Minutes, or "1h15m", "90s", "-00:45".

**event-types**
:   { "sunset" : { "class" : 30, "type" : 5 } }: a built-in event with another class and type.

**send-state-at-start**
:   false: do not send the latest sun event at start. Default true.

**schedule**
:   [ { "name", "time" ("06:30", "sunset-15m"), "days" ("weekdays", "sat,sun", ["mon","wed"]), "class", "type", "priority", "guid", "index", "zone", "subzone", "data", "enable" } ].

**periodic**
:   [ { "name", "interval" (seconds), "align", "at-start", "from", "to", "days", "class", "type", ... "data" } ].

**data**
:   A list of bytes (0-255) and strings. A string that is one {value} puts it in the data; other strings are text. Values: index, zone, subzone, counter, year, month, day, hour, minute, second, weekday, yearday, utc-year ... utc-second, unixtime, latitude, longitude, sun-elevation, sun-azimuth, sun-declination, is-day, moon-elevation, moon-azimuth, moon-illumination, moon-phase, moon-age, moon-distance, random, random:lo-hi, var:name, datetime, date, time. A format follows a colon (u8, i8, u16, i16, u32, i32, u64, i64, f32, f64, str) and a scale a star: {sun-elevation*10:i16}. Big-endian. Classes below 512 are cut to 8 bytes.

**variables**
:   [ { "name", "value", "from-event" : { "class", "type", "index", "offset", "format" (u8 ... f64, str, measurement) } } ].

**sun-position**, **moon-position**
:   { "enable", "interval" (300), "vscp-class" (10 or 1060), "elevation-index", "azimuth-index", "zone", "subzone", "only-above-horizon" }.

**time-broadcast**
:   { "enable", "interval" (60), "events" (datetime, date, time, weekday), "index", "zone", "subzone" }.

**presence-simulation**
:   { "enable", "from", "to", "days", "on-minutes" [min, max], "off-minutes" [min, max], "class", "on-type", "off-type", "outputs" [ { "index", "zone", "subzone" } ], "control" { "class", "on-type", "off-type", "index" } }.

**hlo**
:   false: ignore HLO commands. Default true.

**random-seed**
:   A number, to make the random choices repeat.

**debug**
:   true for debug output in the log.

**max-queue-size**
:   Events waiting to be read by the host before new ones are dropped.

**logging**
:   console-enable-log, console-log-level, console-pattern, file-enable-log, file-log-level, file-pattern, file-path, file-max-size, file-max-files.

**simulate-clock**
:   For testing: { "start" : "2026-06-21T00:00:00Z", "speed" : 3600 } runs the driver's clock from the start time (UTC), speed times faster.

# FILES

*/var/lib/vscp/drivers/level2/libvscpl2drv-automation.so*
:   The driver (Debian package).

*/usr/share/vscpl2drv-automation/automation.json*
:   A sample configuration.

# SEE ALSO

**vscpd**(8). The manual: https://grodansparadis.github.io/vscpl2drv-automation/
