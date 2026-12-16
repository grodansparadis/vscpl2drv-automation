# Commands (HLO)

The driver answers commands sent as VSCP HLO (High Level Object) events. With them a program, a web page or a node can ask for today's times or the sun's position, change a variable, fire a schedule entry or turn the presence simulation on and off, while the driver runs.

## The command and the answer

A command is a CLASS2.HLO (1028) event, type 1 (command):

| Data byte | Content |
|-----------|---------|
| 0-15 | The GUID of the driver (its `guid` in the daemon configuration). Commands to other GUIDs are ignored. |
| 16 | 0x20: JSON, not encrypted. |
| 17- | The command as JSON, for example `{"op":"get-times"}`. |

The answer is a CLASS2.HLO event, type 2 (response), from the driver's GUID:

| Data byte | Content |
|-----------|---------|
| 0-15 | The GUID of the event that held the command (the one who asked). |
| 16 | 0x20 |
| 17- | The answer as JSON: `{"op":"get-times","result":"ok",...}`, or `"result":"error"` with an `"error"` text. |

An answer is at most 495 bytes of JSON. A longer one is replaced by an error; ask for less (for example `get-times` with a few `events`).

`"hlo" : false` in the configuration turns the commands off.

## Commands

| Command | Answer |
|---------|--------|
| `{"op":"help"}` | The commands. |
| `{"op":"get-times"}` | Today's times of the enabled events (and always sunrise, noon and sunset), with offsets, and the day length. `"date":"2026-12-24"` gives another day; `"events":["sunrise","moonrise"]` gives just those. An event that does not happen that day is `null`. |
| `{"op":"get-position"}` | The sun's and the moon's elevation and azimuth, the moon's illumination (%) and phase (0 new, 0.5 full). |
| `{"op":"get-state"}` | `day`, `civil-twilight`, `nautical-twilight`, `astronomical-twilight` or `night`, the sun's elevation, whether it is rising, and the driver's time. |
| `{"op":"get-schedule"}` | Each schedule entry and when it is next sent. |
| `{"op":"get-variables"}` | All variables. |
| `{"op":"get-variable","name":"scene"}` | One variable. |
| `{"op":"set-variable","name":"scene","value":3}` | Sets a variable (made if it is new): a number, a string, true/false or a list of bytes. Used by the next events. |
| `{"op":"presence"}` | Whether the presence simulation is on, and whether it is active now (in its window). `"enable":true` or `false` turns it on or off. |
| `{"op":"send-state"}` | Sends the latest sun event again ([the state at start](./configure.md#the-state-at-start)). |
| `{"op":"fire","name":"wake-up"}` | Sends a schedule or periodic entry now. |
| `{"op":"recalculate"}` | Plans the days again (after the computer's clock or time zone was changed). |

## Examples

```
→ {"op":"get-times","events":["sunrise","sunset"]}
← {"date":"2026-12-16","day-length":"6:07","op":"get-times","result":"ok","sunrise":"08:39:36","sunset":"14:46:55"}

→ {"op":"get-state"}
← {"op":"get-state","result":"ok","rising":true,"state":"day","sun-elevation":5.33,"time":"2026-12-16 10:14:03"}

→ {"op":"get-position"}
← {"moon":{"azimuth":80.56,"elevation":-11.33,"illumination":41.0,"phase":0.22},"op":"get-position","result":"ok","sun":{"azimuth":159.51,"elevation":5.33}}

→ {"op":"set-variable","name":"scene","value":3}
← {"name":"scene","op":"set-variable","result":"ok","value":3}

→ {"op":"nonsense"}
← {"error":"unknown op 'nonsense': try {\"op\":\"help\"}","op":"nonsense","result":"error"}
```

These are from Stockholm on 16 December 2026 at 10:14. Times are the computer's local time.

[filename](./bottom-copyright.md ':include')
