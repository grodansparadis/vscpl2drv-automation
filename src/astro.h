// astro.h
//
// The positions of the sun and the moon, the times they pass an altitude and
// the moon's phases, for any place and time.
//
// The sun: the NOAA solar calculator's formulas (from Jean Meeus,
// Astronomical Algorithms), within a minute or so. The moon: the low
// precision formulas of the Astronomical Almanac (0.3 degrees), so moonrise
// and moonset within a few minutes and the phases within an hour.
//
// The MIT License (MIT)
//
// Copyright (C) 2000-2026 Ake Hedman and contributors, the VSCP project
// <info@vscp.org>
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//

#ifndef VSCPL2DRV_AUTOMATION_ASTRO_H
#define VSCPL2DRV_AUTOMATION_ASTRO_H

#include <functional>
#include <vector>

// Altitudes of the centre of the sun (degrees) that define the events.
// Sunrise and sunset: the upper edge on the horizon, with the refraction of
// the air (34') and the radius of the sun (16').
#define SUN_ALT_SUNRISE      (-0.833)
#define SUN_ALT_CIVIL        (-6.0)
#define SUN_ALT_NAUTICAL     (-12.0)
#define SUN_ALT_ASTRONOMICAL (-18.0)

// The sun's position at one moment
struct sunPosition {
  double elevation;   // Degrees above the horizon (no refraction)
  double azimuth;     // Degrees clockwise from north
  double declination; // Degrees
  double hourAngle;   // Degrees, 0 at solar noon, -180..180
  double eqOfTime;    // Equation of time in minutes
  double longitude;   // Apparent ecliptic longitude, degrees
};

// The moon's position at one moment
struct moonPosition {
  double elevation;    // Degrees above the horizon, seen from the place (no refraction)
  double azimuth;      // Degrees clockwise from north
  double distance;     // km from the centre of the earth
  double illumination; // Lit part of the disc, 0-1
  double phase;        // 0 new, 0.25 first quarter, 0.5 full, 0.75 last quarter
  double longitude;    // Ecliptic longitude, degrees
  double h0;           // Geocentric altitude of the centre at moonrise/moonset
  double geoElevation; // Geocentric altitude of the centre
};

/*!
  The sun's position
  @param t Unix time (UTC seconds) with fractions
  @param lat Latitude in degrees, north positive
  @param lon Longitude in degrees, east positive
*/
sunPosition
sunGetPosition(double t, double lat, double lon);

/*!
  The moon's position, as sunGetPosition
*/
moonPosition
moonGetPosition(double t, double lat, double lon);

/*!
  The times between t0 and t1 where f(t) goes from below zero to zero or
  above (bRising), or the other way. f must not cross zero twice in the same
  direction within ten minutes.
  @return The times (Unix time, to a tenth of a second), in order
*/
std::vector<double>
findCrossings(const std::function<double(double)> &f, double t0, double t1, bool bRising);

/*!
  The times between t0 and t1 where the sun passes an altitude
  @param altitude Altitude of the sun's centre in degrees
  @param bRising true for the sun going up through the altitude, false for down
*/
std::vector<double>
sunFindCrossings(double t0, double t1, double lat, double lon, double altitude, bool bRising);

/*!
  The solar noons (the sun at its highest) between t0 and t1
*/
std::vector<double>
sunFindNoons(double t0, double t1, double lat, double lon);

/*!
  Seconds between t0 and t1 where the sun is above an altitude
*/
double
sunTimeAbove(double t0, double t1, double lat, double lon, double altitude);

/*!
  Moonrise (bRising) or moonset times between t0 and t1: the moon's upper
  edge on the horizon, with refraction
*/
std::vector<double>
moonFindRiseSet(double t0, double t1, double lat, double lon, bool bRising);

/*!
  The times between t0 and t1 of a phase of the moon
  @param quarter 0 new moon, 1 first quarter, 2 full moon, 3 last quarter
*/
std::vector<double>
moonFindPhase(double t0, double t1, int quarter);

#endif
