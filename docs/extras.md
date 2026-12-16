# Positions, time and presence

## Sun and moon position

The driver can send where the sun and the moon are, as measurements: the elevation (degrees above the horizon, negative below) and the azimuth (degrees from north towards east: 90 east, 180 south). Use them for sun shading that follows the sun, a solar panel tracker, or a dashboard.

```json
"sun-position" : {
  "enable" : true,
  "interval" : 300,
  "vscp-class" : 10,
  "elevation-index" : 0,
  "azimuth-index" : 1,
  "only-above-horizon" : false
},
"moon-position" : {
  "interval" : 600,
  "vscp-class" : 1060,
  "elevation-index" : 2,
  "azimuth-index" : 3,
  "zone" : 0,
  "subzone" : 0
}
```

| Option | Description |
|--------|-------------|
| `enable` | Default `true` when the section is there. |
| `interval` | Seconds between the measurements, on whole multiples from local midnight (300: 10:00, 10:05 ...). Default 300. |
| `vscp-class` | 10: CLASS1.MEASUREMENT, type 30 (angle), float coding, unit 1 (degree); the index is the sensor index (0-7). 1060: CLASS2.MEASUREMENT_FLOAT, type 30: index, zone, subzone, unit 1 and the value as a double. |
| `elevation-index`, `azimuth-index` | The sensor index of each. Defaults 0 and 1 for the sun, 2 and 3 for the moon. |
| `zone`, `subzone` | For class 1060. Default the driver's. |
| `only-above-horizon` | `true`: send nothing while it is below the horizon. |

Each measurement is two events, the elevation and the azimuth. The positions are within about 0.1° (the moon's elevation includes its parallax: seen from the place, not the centre of the earth).

The [event data](./schedule.md#values) values `{sun-elevation}`, `{moon-illumination}` and so on can send the same and more in events of your own.

## Time broadcast

Date and time events for nodes without a clock of their own, or to keep their clocks right:

```json
"time-broadcast" : {
  "enable" : true,
  "interval" : 60,
  "events" : [ "datetime", "weekday" ],
  "index" : 0,
  "zone" : 0,
  "subzone" : 0
}
```

| Option | Description |
|--------|-------------|
| `interval` | Seconds between broadcasts, on whole multiples from local midnight: 60 is on every whole minute, 3600 every hour. Default 60. |
| `events` | Which events: `datetime` (CLASS1.INFORMATION 77, date and time in five bytes), `date` (72), `time` (73) and `weekday` (74). Default `[ "datetime" ]`. |
| `index`, `zone`, `subzone` | Data bytes 0-2. Default the driver's. |

Date, time and DateTime are UTC, as the specification says. The weekday is the local weekday (0 Monday ... 6 Sunday).

## Presence simulation

Makes the house look lived in when nobody is home: lamps go on and off at random times in the evening.

```json
"presence-simulation" : {
  "enable" : false,
  "from" : "sunset-15m",
  "to" : "23:30",
  "days" : "all",
  "on-minutes" : [ 20, 90 ],
  "off-minutes" : [ 10, 45 ],
  "class" : 30,
  "on-type" : 5,
  "off-type" : 6,
  "outputs" : [
    { "index" : 1, "zone" : 2, "subzone" : 0 },
    { "index" : 4, "zone" : 2, "subzone" : 0 },
    { "index" : 7, "zone" : 3, "subzone" : 0 }
  ],
  "control" : { "class" : 30, "on-type" : 5, "off-type" : 6, "index" : 250 }
}
```

| Option | Description |
|--------|-------------|
| `enable` | Whether it runs. It can also be turned on and off with `control` events or the HLO command `presence`. |
| `from`, `to` | The window, as [schedule times](./schedule.md#schedule): a clock time or an event with an offset. A window that ends before it begins ends the next day. |
| `days` | The days the window starts. |
| `on-minutes` | [shortest, longest] time a lamp stays on, in minutes. |
| `off-minutes` | [shortest, longest] time a lamp stays off. |
| `class`, `on-type`, `off-type` | The events that turn a lamp on and off. Default CLASS1.CONTROL TurnOn (30/5) and TurnOff (30/6). The data is the output's index, zone and subzone. |
| `outputs` | The lamps. |
| `control` | Optional: events from your system that turn the simulation on and off, for example from an alarm system or a "leaving home" button. With `index` only events with that data byte 0 count. |

Each lamp is handled by itself: in the window it waits a random off time (so they do not all start at once), turns on, stays on a random on time, turns off, and so on. At the end of the window, or when the simulation is turned off, all lamps it turned on are turned off. The choices are random each day; `random-seed` in the configuration makes them repeat, for tests.

[filename](./bottom-copyright.md ':include')
