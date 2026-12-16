# vscpl2drv-automation

![VSCP logo](./images/logo_100.png)

* **Available for**: Linux (also the Raspberry Pi, 32-bit and 64-bit), Windows and macOS
* **Driver**: libvscpl2drv-automation.so (Linux), vscpl2drv-automation.dll (Windows), libvscpl2drv-automation.dylib (macOS)
* **Document version**: ${/var/document-version} (${/var/creation-time})

## Introduction

vscpl2drv-automation is a VSCP Level II driver for things that should happen at the right time: when the sun rises or sets, at a time of day, or at intervals. Give it the latitude and longitude of a place and it sends

* CLASS1.INFORMATION events when twilight begins (astronomical, nautical, civil), the sun rises, it is solar noon, the sun sets and twilight ends, each with an offset if you like (15 minutes before sunset),
* moonrise, moonset and the moon's phases,
* any event you describe at times of day or relative to the sun ("sunset-15m", "07:00 on weekdays"), or at intervals, with data that can hold the time, a counter, the sun's elevation, random numbers or variables that other nodes update,
* the sun's and the moon's position as measurements,
* date and time events,
* lamps on and off at random in the evening, so the house looks lived in (a presence simulation),

and answers HLO commands, for example for today's times.

Use it to turn on outdoor lights at dusk, close blinds at sunset, start a "good morning" scene on weekdays, keep node clocks right, or anything else that should follow the sun or the clock.

![The sun and the events of a day](./images/sun-day-equinox.svg)

The sun's times are calculated with the formulas of the NOAA solar calculator (from Jean Meeus, *Astronomical Algorithms*): within a minute or so of the published times. The moon's come from the low-precision formulas of the Astronomical Almanac: within a few minutes. The times are planned a day ahead, follow daylight saving time, and are written to the log. Near the poles the events that do not happen on a day (no sunset at midsummer, no sunrise in the polar night) are not sent.

The driver works anywhere the VSCP daemon or another program that loads Level II drivers runs: it needs no hardware, no Internet connection and no other library.

## Contents

* [Install the driver](./install.md)
* [Build the driver from source](./build.md)
* [Configure the driver](./configure.md)
* [Events and use](./using.md)
* [Schedules and periodic events](./schedule.md)
* [Positions, time and presence](./extras.md)
* [Commands (HLO)](./hlo.md)
* [FAQ](./faq.md)
* [Useful links](./links.md)

[filename](./bottom-copyright.md ':include')
