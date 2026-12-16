# Configure the driver

## Adding the driver to the VSCP daemon

Add the driver to the level II driver section of the VSCP daemon configuration file (default */etc/vscp/vscpd.json*):

```json
"drivers" : {
  "level2" : [
    {
      "enable" : true,
      "name" : "automation",
      "path-driver" : "/var/lib/vscp/drivers/level2/libvscpl2drv-automation.so",
      "path-config" : "/etc/vscp/automation.json",
      "guid" : "FF:FF:FF:FF:FF:FF:FF:FC:88:99:AA:BB:CC:DD:EE:03"
    }
  ]
}
```

| Option | Description |
|--------|-------------|
| `enable` | The driver is loaded if `true`. |
| `name` | A name of your choice for the driver instance. |
| `path-driver` | Path to the driver. |
| `path-config` | Path to the driver configuration file (described below). The JSON itself can also be given here. |
| `guid` | GUID of the driver instance. The events carry it. |

Several instances can run at once, each with its own configuration and GUID: for example one for the house and one for a summer place, or two with different zones.

## The configuration file

A configuration with the common settings. Everything except `latitude` and `longitude` can be left out; the defaults are shown.

```json
{
  "debug" : false,
  "latitude" : 61.7441833,
  "longitude" : 15.1604167,
  "index" : 0,
  "zone" : 0,
  "subzone" : 0,
  "enable-sunrise-twilight" : true,
  "enable-sunrise" : true,
  "enable-noon" : true,
  "enable-sunset" : true,
  "enable-sunset-twilight" : true,
  "offsets" : { "sunset" : "-15m" },
  "send-state-at-start" : true,
  "hlo" : true,
  "max-queue-size" : 32000,
  "logging" : {
    "console-enable-log" : false,
    "console-log-level" : "info",
    "console-pattern" : "[vscpl2drv-automation %c] [%^%l%$] %v",
    "file-enable-log" : true,
    "file-log-level" : "info",
    "file-pattern" : "[vscpl2drv-automation %c] [%^%l%$] %v",
    "file-path" : "/var/log/vscp/vscpl2drv-automation.log",
    "file-max-size" : 5242880,
    "file-max-files" : 7
  }
}
```

More can be added to the same file. Each has its own page:

* `schedule` (events at times of day, or relative to sunset and the other sun events) and `periodic` (events at intervals), with data that can hold the time, counters, the sun's position, variables and more: [Schedules and periodic events](./schedule.md).
* `sun-position`, `moon-position`, `time-broadcast` and `presence-simulation`: [Positions, time and presence](./extras.md).
* `hlo`: [Commands (HLO)](./hlo.md).

### The place

| Option | Description |
|--------|-------------|
| `latitude` | Degrees, north positive (-90 to 90). Stockholm is 59.3293. |
| `longitude` | Degrees, east positive (-180 to 180). Stockholm is 18.0686, New York -74.006. |

Decimal degrees, as most map services show them (in Google Maps or OpenStreetMap, right-click a place). Degrees and minutes are converted as degrees + minutes/60: 59°19.8' N is 59.33. A few hundredths of a degree change the times by less than a minute. Without a place the driver uses Los in the middle of Sweden and warns in the log. A number can also be written as a string (`"15.16"`), as in older configurations.

### The sun and moon events

| Option | Event | When | Default |
|--------|-------|------|---------|
| `enable-astronomical-sunrise-twilight` | 20/56 Astronomical sunrise twilight time | The sun 18° below the horizon, rising: the sky starts to lighten | off |
| `enable-nautical-sunrise-twilight` | 20/54 Nautical sunrise twilight time | 12° below, rising: the horizon can be seen at sea | off |
| `enable-sunrise-twilight` | 20/52 Civil sunrise twilight time | 6° below, rising: light enough to be outdoors without lights | on |
| `enable-sunrise` | 20/44 Sunrise | The upper edge of the sun on the horizon | on |
| `enable-noon` | 20/58 Calculated noon | The sun at its highest (solar noon) | on |
| `enable-sunset` | 20/45 Sunset | The upper edge of the sun on the horizon | on |
| `enable-sunset-twilight` | 20/53 Civil sunset twilight time | 6° below, setting: lights are needed | on |
| `enable-nautical-sunset-twilight` | 20/55 Nautical sunset twilight time | 12° below, setting | off |
| `enable-astronomical-sunset-twilight` | 20/57 Astronomical sunset twilight time | 18° below, setting: fully dark | off |
| `enable-moonrise` | 20/89 Moonrise | The upper edge of the moon on the horizon, rising | off |
| `enable-moonset` | 20/90 Moonset | The moon sets | off |
| `enable-new-moon` | 20/91 New moon | New moon | off |
| `enable-first-quarter` | 20/92 First quarter moon | First quarter (half moon, waxing) | off |
| `enable-full-moon` | 20/93 Full moon | Full moon | off |
| `enable-last-quarter` | 20/94 Last quarter moon | Last quarter (half moon, waning) | off |

20 is CLASS1.INFORMATION. The older names (`sunrise-enable` and so on) are also read. All events carry index, zone and subzone in data bytes 0-2. Up to version 2026.12.3 the moon events were the general Rising (78), Falling (79) and Updated (80, with the phase in data byte 3); `event-types` can give them those types again if nodes expect them (the phase byte is no longer sent).

### Offsets

`offsets` moves an event earlier or later: the lights on 15 minutes before sunset, the morning scene 30 minutes after civil sunrise twilight.

```json
"offsets" : {
  "sunset" : "-15m",
  "sunrise-twilight" : 30,
  "moonrise" : "1h15m"
}
```

An offset is a number of minutes (negative is earlier), or a string: `"-15m"`, `"1h15m"`, `"90s"`, `"-00:45"` (hours:minutes). The event's time fields hold the time it is sent, with the offset. An event moved past midnight is still sent: the driver plans three days at a time.

### Event types

`event-types` sends a built-in event with another class and type, for nodes that expect something else:

```json
"event-types" : {
  "sunset" : { "class" : 30, "type" : 5 },
  "sunrise" : { "class" : 30, "type" : 6 }
}
```

Here sunset is sent as CLASS1.CONTROL TurnOn and sunrise as TurnOff, with index, zone and subzone in the data. To send anything else at sunset, use a [schedule](./schedule.md) entry with the time `"sunset"`.

### Event content

| Option | Description |
|--------|-------------|
| `index` | Data byte 0 of the events (0-255). Also the default index of the other events. |
| `zone` | Data byte 1 (0-255). |
| `subzone` | Data byte 2 (0-255). |

### The state at start

When the driver starts it sends the latest sun event that has already happened (with its time), so a node that starts with the daemon knows whether it is day or night: started at 10:00 it sends that morning's sunrise, started at 23:00 the evening's civil sunset twilight. `"send-state-at-start" : false` turns this off. The HLO command `send-state` sends it again.

### Other options

| Option | Description |
|--------|-------------|
| `debug` | `true` gives debug output in the log. |
| `hlo` | `false` makes the driver ignore [HLO commands](./hlo.md). Default `true`. |
| `max-queue-size` | Events waiting to be read by the host. When it is full new events are dropped (with a warning in the log). |
| `random-seed` | A number: the presence simulation and `{random}` then make the same choices every time (for tests). |
| `simulate-clock` | For testing a configuration: `{ "start" : "2026-12-21T00:00:00Z", "speed" : 3600 }` runs the driver's clock from the start time (UTC, or a Unix time), `speed` times faster, so a day passes in 24 seconds. Leave it out for normal use. |

### Logging

| Option | Description |
|--------|-------------|
| `console-enable-log` | Log to the console (standard output). |
| `console-log-level` | `off`, `critical`, `error`, `warn`, `info`, `debug` or `trace`. |
| `console-pattern` | [spdlog pattern](https://github.com/gabime/spdlog/wiki/3.-Custom-formatting) of the console lines. |
| `file-enable-log` | Log to a file. |
| `file-log-level` | Level of the file log. |
| `file-pattern` | Pattern of the file lines. |
| `file-path` | The log file. Its folder must exist. |
| `file-max-size` | Bytes in a log file before a new one is started. |
| `file-max-files` | Log files kept. |

When it starts and each midnight the driver writes the day's times to the log, for example in Stockholm:

```
[info] Latitude 59.3293, longitude 18.0686. Events: sunrise-twilight, sunrise, noon, sunset -0:15:00, sunset-twilight, moonrise, moonset. 2 scheduled, 0 periodic.
[info] 2026-12-16: astronomical-sunrise-twilight 05:58:34, nautical-sunrise-twilight 06:48:56, sunrise-twilight 07:44:11, sunrise 08:39:36, noon 11:43:19, sunset 14:46:55, sunset-twilight 15:42:20, nautical-sunset-twilight 16:37:34, astronomical-sunset-twilight 17:27:56, moonrise 11:36:58, moonset 23:21:56. Day length 6:07, sun at most 7.3 degrees up, moon 41% lit.
[info] Scheduled today: wake-up 06:30:00, lights-on 14:31:55.
[info] Presence simulation window 14:46:55 - 23:30:00 (off).
[info] State at start: sunrise (2026-12-16 08:39:36)
[info] sunset (2026-12-16 14:31:55)
```

The day's line has the times of all sun and moon events, enabled or not, without offsets. The line for each event sent shows the time it was sent: here sunset with its offset of -15 minutes.

[filename](./bottom-copyright.md ':include')
