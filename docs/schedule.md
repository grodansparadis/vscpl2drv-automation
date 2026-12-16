# Schedules and periodic events

Besides the sun and moon events the driver can send any event you describe:

* at a time of day, or a time relative to sunset, sunrise or another sun or moon event, on the weekdays you choose (`schedule`),
* at intervals, all day or in a window such as "from sunset to 23:00" (`periodic`).

The data of these events is a template: fixed bytes, and values filled in when the event is sent, such as the time, a counter, the sun's elevation, or a variable that another node updates.

## Schedule

```json
"schedule" : [
  {
    "name" : "lights-on",
    "time" : "sunset-15m",
    "class" : 30, "type" : 5,
    "index" : 1, "zone" : 2, "subzone" : 0
  },
  {
    "name" : "lights-off",
    "time" : "23:30",
    "class" : 30, "type" : 6,
    "index" : 1, "zone" : 2, "subzone" : 0
  },
  {
    "name" : "wake-up",
    "time" : "06:30",
    "days" : "weekdays",
    "class" : 30, "type" : 5,
    "data" : [ 3, "{zone}", "{subzone}" ]
  }
]
```

| Option | Description |
|--------|-------------|
| `name` | A name for the log and for HLO commands (`fire`, `get-schedule`). |
| `time` | When: a clock time (`"06:30"`, `"23:30:15"`) in local time, or an event and an offset: `"sunset"`, `"sunset-15m"`, `"sunrise+1h15m"`, `"noon-00:45"`, `"moonrise"`. Any event name in the [event table](./configure.md#the-sun-and-moon-events) works, enabled or not. |
| `days` | Which days (default every day): `"weekdays"`, `"weekends"`, `"mon-fri"`, `"sat,sun"`, `"fri-mon"`, `["mon", "wed", "fri"]`, `"all"`. Full names (`"Monday"`) work too. |
| `class`, `type` | The VSCP class and type of the event. |
| `priority` | 0 (highest) to 7 (lowest). Default 3. |
| `guid` | The event's GUID, as `"FF:FF:FF:FF:FF:FF:FF:FE:00:00:00:00:00:00:00:01"`. Default the driver's GUID. |
| `index`, `zone`, `subzone` | Values for the `{index}`, `{zone}` and `{subzone}` of the data. Default the driver's `index`, `zone` and `subzone`. |
| `data` | The data, see [Event data](#event-data). Default `[ "{index}", "{zone}", "{subzone}" ]`. |
| `enable` | `false` turns the entry off. |

A time relative to an event that does not happen on a day (no sunset under the midnight sun) is not sent that day. A clock time that does not exist on a day (02:30 when the clocks go forward) is sent an hour later; one that happens twice (when the clocks go back) is sent once.

## Periodic events

```json
"periodic" : [
  {
    "name" : "heartbeat",
    "interval" : 60,
    "class" : 20, "type" : 9,
    "data" : [ "{index}", "{zone}", "{subzone}" ]
  },
  {
    "name" : "night-level",
    "interval" : 300,
    "align" : true,
    "from" : "sunset", "to" : "sunrise",
    "class" : 30, "type" : 22,
    "data" : [ "{var:light-level}", "{zone}", "{subzone}" ]
  },
  {
    "name" : "counter",
    "interval" : 10,
    "at-start" : true,
    "class" : 10, "type" : 1,
    "data" : [ 96, "{counter:u32}" ]
  }
]
```

| Option | Description |
|--------|-------------|
| `interval` | Seconds between the events (at least 0.1). |
| `align` | `true`: send on whole multiples of the interval counted from local midnight, so every 300 s is 10:00, 10:05, 10:10 and so on. Default `false`: counted from when the driver started. |
| `at-start` | `true`: also send one when the driver starts. |
| `from`, `to` | A window: only send between these times. Times as in the schedule (`"sunset"`, `"07:00"`, `"sunrise-30m"`). A window that ends before it begins ends the next day: `"from" : "sunset", "to" : "sunrise"` is the night. |
| `days` | The days on which the window (or, without a window, the events) start. |
| The rest | As in the schedule: `name`, `class`, `type`, `priority`, `guid`, `index`, `zone`, `subzone`, `data`, `enable`. |

If the computer sleeps or the clock jumps, the events that were missed are not all sent when it wakes up (at most ten intervals are caught up; beyond that the driver goes on from the current time).

The first sends CLASS1.INFORMATION Node Heartbeat every minute. The second sends CLASS1.CONTROL Change Level with a level from a [variable](#variables) every five minutes during the night, at 00, 05, 10 ... minutes past. The third counts: a CLASS1.MEASUREMENT Count (type 1) with an integer coding (96 is 0x60: signed integer, sensor 0) every ten seconds.

## Event data

`data` is a list. Each item is either a number 0-255 (one byte) or a string. A string that is a single `{value}` puts that value in the data; other strings are text, and the `{value}`s in them are written as text.

```json
"data" : [ 1, 2, "{hour}", "{minute}", "{counter:u16}", "{sun-elevation*10:i16}" ]
"data" : [ "Outdoor {var:temp:str} C" ]
"data" : "{datetime}"
```

A single string can also be given instead of a list.

### Values

| Value | Description |
|-------|-------------|
| `{index}`, `{zone}`, `{subzone}` | The entry's index, zone and subzone. |
| `{counter}` | 0 for the entry's first event, then 1, 2, ... |
| `{year}`, `{month}`, `{day}`, `{hour}`, `{minute}`, `{second}` | The local time when the event is sent. |
| `{weekday}` | 0 Monday ... 6 Sunday. |
| `{yearday}` | 1 to 366. |
| `{utc-year}` ... `{utc-second}` | The same in UTC. |
| `{unixtime}` | Seconds since 1970-01-01 UTC. Use with `:u32` or `:u64`. |
| `{latitude}`, `{longitude}` | The place. Use with `:f32`. |
| `{sun-elevation}`, `{sun-azimuth}`, `{sun-declination}` | Degrees. The azimuth is counted from north towards east. |
| `{is-day}` | 1 if the sun is up, else 0. |
| `{moon-elevation}`, `{moon-azimuth}` | Degrees. |
| `{moon-illumination}` | 0-100 %, the lit part of the moon. |
| `{moon-phase}` | 0 new moon, 1 waxing crescent, 2 first quarter, 3 waxing gibbous, 4 full, 5 waning gibbous, 6 last quarter, 7 waning crescent. |
| `{moon-age}` | Days since new moon (0-29.5). |
| `{moon-distance}` | km to the moon. |
| `{random}` | A random byte 0-255. `{random:10-20}` a random whole number from 10 to 20; `{random:0.5-1.5:f32}` a random decimal. |
| `{var:name}` | A [variable](#variables). |
| `{datetime}` | 5 bytes: the UTC date and time coded as in the VSCP DateTime event (year 12 bits, month 4, day 5, hour 5, minute 6, second 6). |
| `{date}` | 4 bytes: the UTC date as century, year in the century, month, day (as the VSCP Date event). |
| `{time}` | 5 bytes: the UTC hour, minute, second and milliseconds (two bytes), as the VSCP Time event. |

### Formats

A value is one byte unless a format follows a colon: `{counter:u16}`.

| Format | Bytes |
|--------|-------|
| `u8`, `i8` | 1, unsigned or signed |
| `u16`, `i16` | 2 |
| `u32`, `i32` | 4 |
| `u64`, `i64` | 8 |
| `f32` | 4, IEEE 754 single |
| `f64` | 8, IEEE 754 double |
| `str` | The number as text (`21.5`) |

Numbers are big-endian (most significant byte first), as in all VSCP events. Whole number formats round and stay in their range: 300 as `u8` is 255, -5 as `u8` is 0.

A scale multiplies the value first: `{sun-elevation*10:i16}` sends 23.4° as 234. Use it for the VSCP measurement codings that carry tenths or hundredths.

### Level I and Level II

Events with a class below 512 are Level I events and carry at most 8 data bytes: longer data is cut to 8 (with a warning in the log the first time). Level II classes carry up to 512 bytes.

### Examples

A Level I temperature measurement (CLASS1.MEASUREMENT 10, type 6, sensor 0, Celsius, float), from a variable:

```json
"data" : [ 168, "{var:temp:f32}" ]
```

168 is 0xA8: the float coding (0xA0), unit 1 (Celsius, 0x08) and sensor 0.

The sun's elevation every five minutes as a Level II float measurement (CLASS2.MEASUREMENT_FLOAT 1060, type 30 angle, unit 1 degree), which is what [sun-position](./extras.md#sun-and-moon-position) also does:

```json
{ "name" : "sun", "interval" : 300, "align" : true, "class" : 1060, "type" : 30,
  "data" : [ 0, 0, 0, 1, "{sun-elevation:f64}" ] }
```

A preset number from a variable, sent as CLASS1.CONTROL Set Pre-set (30, type 28) ten minutes after sunset on weekends:

```json
{ "name" : "evening-preset", "time" : "sunset+10m", "days" : "weekends", "class" : 30, "type" : 28,
  "data" : [ "{var:scene}", "{zone}", "{subzone}" ] }
```

## Variables

Variables are values the data can use with `{var:name}`. They are set in the configuration, with the HLO command `set-variable`, or from events that the driver receives (measurements from other nodes, for example).

```json
"variables" : [
  { "name" : "scene", "value" : 2 },
  { "name" : "greeting", "value" : "Good morning" },
  { "name" : "pattern", "value" : [ 1, 2, 3, 4 ] },
  {
    "name" : "temp",
    "value" : 0,
    "from-event" : { "class" : 10, "type" : 6, "index" : 0, "offset" : 0, "format" : "measurement" }
  }
]
```

| Option | Description |
|--------|-------------|
| `name` | The name used in `{var:name}`. |
| `value` | The value at start: a number, a string (text bytes in the data), `true`/`false` (1/0) or a list of bytes. |
| `from-event` | Update the variable from received events of this `class` and `type`. |

`from-event`:

| Option | Description |
|--------|-------------|
| `class`, `type` | The events to read. |
| `index` | Only events with this data byte 0 (leave it out for all). For a Level I measurement byte 0 is the data coding byte, so this matches the coding, unit and sensor together. |
| `offset` | Where in the data the value starts (default 0). |
| `format` | How it is coded: `u8` (default) ... `f64`, `str` (text to the end of the data), or `measurement`: a VSCP Level I measurement, where the byte at `offset` is the data coding byte and the coding (bits, byte, string, integer, normalized integer or float) is read from it. |

A number variable used with a format (`{var:temp:f32}`) is written in that format; without one it is one byte, as other values. A string variable gives its text, a list its bytes.

[filename](./bottom-copyright.md ':include')
