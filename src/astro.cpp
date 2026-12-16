// astro.cpp
//
// The positions of the sun and the moon, the times they pass an altitude and
// the moon's phases.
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

#include <cmath>

#include "astro.h"

static const double PI  = 3.14159265358979323846;
static const double RAD = PI / 180.0;
static const double DEG = 180.0 / PI;

// The search steps through the time span in these steps (seconds)
static const double SEARCH_STEP = 600.0;

static double
norm360(double a)
{
  a = std::fmod(a, 360.0);
  return (a < 0) ? a + 360.0 : a;
}

// -180..180
static double
norm180(double a)
{
  a = norm360(a);
  return (a > 180.0) ? a - 360.0 : a;
}

// Julian centuries from J2000.0
static double
julianCentury(double t)
{
  return (t / 86400.0 + 2440587.5 - 2451545.0) / 36525.0;
}

// Elevation and azimuth from declination, hour angle and latitude (degrees)
static void
horizontal(double decl, double ha, double lat, double &elevation, double &azimuth)
{
  double sinAlt = std::sin(lat * RAD) * std::sin(decl * RAD) + std::cos(lat * RAD) * std::cos(decl * RAD) * std::cos(ha * RAD);
  sinAlt        = std::fmax(-1.0, std::fmin(1.0, sinAlt));
  elevation     = std::asin(sinAlt) * DEG;
  double y      = -std::sin(ha * RAD);
  double x      = std::tan(decl * RAD) * std::cos(lat * RAD) - std::sin(lat * RAD) * std::cos(ha * RAD);
  azimuth       = norm360(std::atan2(y, x) * DEG);
}

///////////////////////////////////////////////////////////////////////////////
// sunGetPosition
//

sunPosition
sunGetPosition(double t, double lat, double lon)
{
  sunPosition pos;
  double T = julianCentury(t);

  // Geometric mean longitude and anomaly of the sun (degrees)
  double L0 = norm360(280.46646 + T * (36000.76983 + T * 0.0003032));
  double M  = 357.52911 + T * (35999.05029 - 0.0001537 * T);
  double e  = 0.016708634 - T * (0.000042037 + 0.0000001267 * T);

  // Equation of the centre, true and apparent longitude
  double C = std::sin(M * RAD) * (1.914602 - T * (0.004817 + 0.000014 * T)) +
             std::sin(2 * M * RAD) * (0.019993 - 0.000101 * T) + std::sin(3 * M * RAD) * 0.000289;
  double trueLong = L0 + C;
  double omega    = 125.04 - 1934.136 * T;
  double lambda   = trueLong - 0.00569 - 0.00478 * std::sin(omega * RAD);
  pos.longitude   = norm360(lambda);

  // Obliquity of the ecliptic
  double eps0 = 23.0 + (26.0 + (21.448 - T * (46.815 + T * (0.00059 - T * 0.001813))) / 60.0) / 60.0;
  double eps  = eps0 + 0.00256 * std::cos(omega * RAD);

  double decl     = std::asin(std::sin(eps * RAD) * std::sin(lambda * RAD)) * DEG;
  pos.declination = decl;

  // Equation of time (minutes)
  double y = std::tan(eps * RAD / 2.0);
  y *= y;
  double eqt = y * std::sin(2 * L0 * RAD) - 2 * e * std::sin(M * RAD) +
               4 * e * y * std::sin(M * RAD) * std::cos(2 * L0 * RAD) - 0.5 * y * y * std::sin(4 * L0 * RAD) -
               1.25 * e * e * std::sin(2 * M * RAD);
  pos.eqOfTime = 4.0 * eqt * DEG;

  // True solar time (minutes) and hour angle (degrees)
  double minutes = std::fmod(t, 86400.0) / 60.0;
  if (minutes < 0) {
    minutes += 1440.0;
  }
  double tst = std::fmod(minutes + pos.eqOfTime + 4.0 * lon, 1440.0);
  if (tst < 0) {
    tst += 1440.0;
  }
  double ha = tst / 4.0 - 180.0;
  if (ha < -180.0) {
    ha += 360.0;
  }
  pos.hourAngle = ha;

  horizontal(decl, ha, lat, pos.elevation, pos.azimuth);
  return pos;
}

///////////////////////////////////////////////////////////////////////////////
// moonGetPosition
//

moonPosition
moonGetPosition(double t, double lat, double lon)
{
  moonPosition pos;
  double T = julianCentury(t);

  // Ecliptic longitude, latitude and horizontal parallax (degrees), the low
  // precision formulas of the Astronomical Almanac
  double lambda = 218.32 + 481267.881 * T + 6.29 * std::sin((135.0 + 477198.87 * T) * RAD) -
                  1.27 * std::sin((259.3 - 413335.36 * T) * RAD) + 0.66 * std::sin((235.7 + 890534.22 * T) * RAD) +
                  0.21 * std::sin((269.9 + 954397.74 * T) * RAD) - 0.19 * std::sin((357.5 + 35999.05 * T) * RAD) -
                  0.11 * std::sin((186.5 + 966404.03 * T) * RAD);
  double beta = 5.13 * std::sin((93.3 + 483202.02 * T) * RAD) + 0.28 * std::sin((228.2 + 960400.89 * T) * RAD) -
                0.28 * std::sin((318.3 + 6003.15 * T) * RAD) - 0.17 * std::sin((217.6 - 407332.21 * T) * RAD);
  double parallax = 0.9508 + 0.0518 * std::cos((135.0 + 477198.87 * T) * RAD) +
                    0.0095 * std::cos((259.3 - 413335.38 * T) * RAD) + 0.0078 * std::cos((235.7 + 890534.22 * T) * RAD) +
                    0.0028 * std::cos((269.9 + 954397.70 * T) * RAD);
  lambda        = norm360(lambda);
  pos.longitude = lambda;
  pos.distance  = 6378.14 / std::sin(parallax * RAD);

  // Equatorial coordinates
  double eps = 23.439291 - 0.0130042 * T;
  double l   = std::cos(beta * RAD) * std::cos(lambda * RAD);
  double m   = std::cos(eps * RAD) * std::cos(beta * RAD) * std::sin(lambda * RAD) - std::sin(eps * RAD) * std::sin(beta * RAD);
  double n   = std::sin(eps * RAD) * std::cos(beta * RAD) * std::sin(lambda * RAD) + std::cos(eps * RAD) * std::sin(beta * RAD);
  double ra  = norm360(std::atan2(m, l) * DEG);
  double dec = std::asin(n) * DEG;

  // Local sidereal time and hour angle
  double d    = t / 86400.0 + 2440587.5 - 2451545.0;
  double gmst = norm360(280.46061837 + 360.98564736629 * d + 0.000387933 * T * T);
  double ha   = norm180(gmst + lon - ra);

  double alt, az;
  horizontal(dec, ha, lat, alt, az);
  pos.geoElevation = alt;
  pos.azimuth      = az;
  // Seen from the surface: lower by the parallax
  pos.elevation = alt - parallax * std::cos(alt * RAD);
  // The upper edge on the horizon with refraction (Meeus)
  pos.h0 = 0.7275 * parallax - 0.5667;

  // Phase from the difference in longitude to the sun
  double sunLong   = sunGetPosition(t, lat, lon).longitude;
  double elong     = norm360(lambda - sunLong);
  pos.phase        = elong / 360.0;
  double cosE      = std::cos(beta * RAD) * std::cos(elong * RAD);
  pos.illumination = (1.0 - cosE) / 2.0;

  return pos;
}

///////////////////////////////////////////////////////////////////////////////
// findCrossings
//

std::vector<double>
findCrossings(const std::function<double(double)> &f, double t0, double t1, bool bRising)
{
  std::vector<double> times;
  if (t1 <= t0) {
    return times;
  }

  double a  = t0;
  double fa = f(a);
  while (a < t1) {
    double b  = std::fmin(a + SEARCH_STEP, t1);
    double fb = f(b);
    bool bHit = bRising ? ((fa < 0) && (fb >= 0)) : ((fa >= 0) && (fb < 0));
    if (bHit) {
      // Bisection to a tenth of a second
      double lo = a, hi = b, flo = fa;
      while ((hi - lo) > 0.1) {
        double mid  = (lo + hi) / 2.0;
        double fmid = f(mid);
        if ((flo < 0) == (fmid < 0)) {
          lo  = mid;
          flo = fmid;
        }
        else {
          hi = mid;
        }
      }
      if (hi > t0) {
        times.push_back(hi);
      }
    }
    a  = b;
    fa = fb;
  }

  return times;
}

///////////////////////////////////////////////////////////////////////////////
// Sun
//

std::vector<double>
sunFindCrossings(double t0, double t1, double lat, double lon, double altitude, bool bRising)
{
  return findCrossings([&](double t) { return sunGetPosition(t, lat, lon).elevation - altitude; }, t0, t1, bRising);
}

std::vector<double>
sunFindNoons(double t0, double t1, double lat, double lon)
{
  // The hour angle goes from negative to positive at solar noon. Its jump
  // from +180 to -180 at solar midnight goes the other way, so a rising
  // search does not find it.
  return findCrossings([&](double t) { return sunGetPosition(t, lat, lon).hourAngle; }, t0, t1, true);
}

double
sunTimeAbove(double t0, double t1, double lat, double lon, double altitude)
{
  if (t1 <= t0) {
    return 0;
  }

  std::vector<double> ups   = sunFindCrossings(t0, t1, lat, lon, altitude, true);
  std::vector<double> downs = sunFindCrossings(t0, t1, lat, lon, altitude, false);

  // Walk through the crossings in time order from the state at t0
  bool bAbove  = (sunGetPosition(t0, lat, lon).elevation >= altitude);
  double since = t0;
  double total = 0;
  size_t i = 0, j = 0;
  while ((i < ups.size()) || (j < downs.size())) {
    bool bUpNext = (j >= downs.size()) || ((i < ups.size()) && (ups[i] < downs[j]));
    double t     = bUpNext ? ups[i++] : downs[j++];
    if (bUpNext) {
      since  = t;
      bAbove = true;
    }
    else {
      if (bAbove) {
        total += t - since;
      }
      bAbove = false;
    }
  }
  if (bAbove) {
    total += t1 - since;
  }

  return total;
}

///////////////////////////////////////////////////////////////////////////////
// Moon
//

std::vector<double>
moonFindRiseSet(double t0, double t1, double lat, double lon, bool bRising)
{
  return findCrossings(
    [&](double t) {
      moonPosition p = moonGetPosition(t, lat, lon);
      return p.geoElevation - p.h0;
    },
    t0,
    t1,
    bRising);
}

std::vector<double>
moonFindPhase(double t0, double t1, int quarter)
{
  // The moon's longitude minus the sun's grows about 12 degrees a day; the
  // phase is where it passes 0, 90, 180 or 270 degrees. The place does not
  // matter.
  double target = 90.0 * quarter;
  // The jump from +180 to -180 half a month away goes from positive to
  // negative: a rising search does not find it.
  return findCrossings(
    [&](double t) { return norm180(moonGetPosition(t, 0, 0).phase * 360.0 - target); }, t0, t1, true);
}
