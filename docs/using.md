# Events and use

## The events

The sun and moon events are CLASS1.INFORMATION (class 20) with three data bytes (four for the moon phases):

| Byte | Content |
|------|---------|
| 0 | `index` |
| 1 | `zone` |
| 2 | `subzone` |

| Type | Event | The sun |
|------|-------|---------|
| 56 | Astronomical sunrise twilight time | 18° below the horizon, rising |
| 54 | Nautical sunrise twilight time | 12° below, rising |
| 52 | Civil sunrise twilight time | 6° below, rising |
| 44 | Sunrise | Upper edge on the horizon (centre 0.833° below), rising |
| 58 | Calculated noon | Highest, due south (north of the tropics) or north |
| 45 | Sunset | Upper edge on the horizon, setting |
| 53 | Civil sunset twilight time | 6° below, setting |
| 55 | Nautical sunset twilight time | 12° below, setting |
| 57 | Astronomical sunset twilight time | 18° below, setting |

| Type | Event | The moon |
|------|-------|----------|
| 89 | Moonrise | The upper edge on the horizon, rising |
| 90 | Moonset | The upper edge on the horizon, setting |
| 91 | New moon | |
| 92 | First quarter moon | Half moon, waxing |
| 93 | Full moon | |
| 94 | Last quarter moon | Half moon, waning |

The moon rises and sets about 50 minutes later each day, so some days have no moonrise or no moonset. The phases come about once a week each; on most days there is none.

The event's date and time fields hold the UTC time of the event (with its [offset](./configure.md#offsets)), and the GUID is the driver instance's GUID. [event-types](./configure.md#event-types) can give an event another class and type.

The driver can also send

* events of your own at times or intervals, with data that changes: [Schedules and periodic events](./schedule.md),
* the sun's and moon's positions, date and time events, and a presence simulation: [Positions, time and presence](./extras.md),
* answers to [commands](./hlo.md).

![The sun and the events of a day](./images/sun-day-equinox.svg)

## Days without some events

How far the sun goes down depends on the place and the season. In Stockholm at midsummer the sun is never more than about 7° below the horizon: there is civil twilight all night, and no nautical or astronomical events. Further north there is no sunset at all (the midnight sun), and in the polar night no sunrise. Events that do not happen on a day are not sent; the log shows "none" for them. Solar noon happens every day.

![Midsummer in Stockholm](./images/sun-day-midsummer.svg)

A rule that turns something on at sunset and off at sunrise should therefore not count on both events every day north of the polar circles: use civil twilight, or a time, as a fallback there.

## When the events are sent

The driver works out the events of a day ahead (the computer's time zone, with daylight saving time) and sends each one when its time comes, within a second. Events from before the driver started are not sent afterwards, with one exception: at start the latest sun event is sent, so nodes know whether it is day or night ([the state at start](./configure.md#the-state-at-start)).

## Using the events

With the VSCP daemon the events reach every client and the other drivers: a decision matrix, a VSCP Works session, an MQTT broker, Node-RED or Home Assistant through the VSCP integrations. Some examples:

* Outdoor lights: turn on at civil sunset twilight (53), off at sunrise (44) or a fixed time.
* Blinds: close at sunset (45), open at sunrise (44) or civil sunrise twilight (52).
* Garden irrigation in the evening after sunset, so less water evaporates.
* Henhouse doors: close a while after civil sunset twilight.
* A dawn simulation (light slowly up) starting at nautical sunrise twilight (54).
* Lights on 15 minutes before sunset, off at 23:30 on weekdays and 00:30 at weekends: two [schedule](./schedule.md#schedule) entries, or an [offset](./configure.md#offsets) and two entries.
* A heartbeat or a counter every minute, for a node that should notice when the system stops: a [periodic](./schedule.md#periodic-events) entry.
* Sun shading that follows the sun: [sun-position](./extras.md#sun-and-moon-position), or the shading opened when the sun is below 10° with `{sun-elevation}` in a periodic event.
* A clock display, or nodes without a clock: [time-broadcast](./extras.md#time-broadcast).
* Holidays: the [presence simulation](./extras.md#presence-simulation), turned on by the alarm system.
* A garden light that is brighter around full moon, using `{moon-illumination}`.

The zone and subzone let a node pick the events meant for it. Two driver instances with different zones can serve two places, or the same place with different events.

Received events can be watched in VSCP Works (a session window on the daemon or the driver) or in the daemon's log.

[filename](./bottom-copyright.md ':include')
