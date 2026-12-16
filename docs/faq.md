# FAQ

## The times are an hour wrong

The events carry UTC time; the log shows the computer's local time. If the log is wrong, the computer's time zone is wrong: check it with `timedatectl` on Linux. Also check the sign of the longitude: west of Greenwich it is negative (New York is -74.006).

## The times differ a minute or two from my weather app

Sunrise and sunset depend on the air's refraction, which changes with the weather, and on the height of the horizon. Calculators use slightly different conventions; the driver uses the common one (the sun's upper edge on a flat horizon with standard refraction, 0.833°). The result is within about a minute of the NOAA solar calculator and timeanddate.com.

## No sunrise event today

Check the log: the day's times are written at midnight and when the driver starts. Near and north of the polar circles there are days without a sunrise or sunset. An event from before the driver started is not sent afterwards.

## No nautical or astronomical twilight events

They are off by default: enable them with `enable-nautical-sunrise-twilight` and so on. In summer at high latitudes the sun does not go far enough down for them (in Stockholm there is no astronomical twilight from late April to late August, and no nautical twilight from late May to late July).

## Can I try a configuration without waiting a day?

Yes: add `"simulate-clock" : { "start" : "2026-06-21T00:00:00Z", "speed" : 3600 }` and `"console-enable-log" : true` in `logging`, and the driver runs through a day in 24 seconds. Remove it again for normal use.

## Does it need the Internet or a GPS?

No. The times are calculated from the place, the date and the computer's clock. Keep the clock right (NTP; Raspberry Pi OS does it by default).

## Can I get the events a while before or after sunset?

Yes: `"offsets" : { "sunset" : "-30m" }` sends the sunset event 30 minutes early. To get both, or to send something else then, add a schedule entry with `"time" : "sunset-30m"`. See [Offsets](./configure.md#offsets) and [Schedule](./schedule.md#schedule).

## A Level I event gets only 8 bytes of my data

Classes below 512 are Level I classes, which carry 8 data bytes. Use a Level II class (1024 and up, for example CLASS2.MEASUREMENT_FLOAT 1060 or CLASS2.MEASUREMENT_STR 1040) for longer data. Classes 512-1023 are Level I events sent over Level II, with the GUID of the receiving node in the first 16 data bytes: they also carry only 8 bytes of event data.

## The moon times differ a few minutes from an almanac

The moon moves fast and its parallax is large, so small differences in the formulas give minutes. The driver's moonrise and moonset are within about two minutes of precise calculations (PyEphem), and the phases within half an hour.

## Do the events come at the right time when the clocks change?

Yes. Each day is planned with the day's own time zone offset: clock times follow the new time, and sun times are what the sun does. A clock time that does not exist that day (02:30 when the clocks go forward) is sent an hour later.

## How do I test my schedule?

Use `simulate-clock` with a start just before the times you want to see, `"console-enable-log" : true` and `"debug" : true`: the log shows each event sent, and with `debug` its class, type and data size. VSCP Works shows the data.

[filename](./bottom-copyright.md ':include')
