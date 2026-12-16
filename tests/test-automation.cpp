// test-automation.cpp
//
// Tests of vscpl2drv-automation: the solar calculation against known times,
// and the driver loaded through the Level II driver API with a fast simulated
// clock.
//
//   test-automation <path to the driver library>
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

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <map>
#include <random>

#include <canal.h>
#include <vscp-class.h>
#include <vscp-type.h>
#include <vscp.h>

#include "astro.h"
#include "moontypes.h"
#include "eventdata.h"

typedef long (*fnOpen)(const char *, const char *);
typedef int (*fnClose)(long);
typedef int (*fnWrite)(long, const vscpEvent *, unsigned long);
typedef int (*fnRead)(long, vscpEvent *, unsigned long);
typedef unsigned long (*fnGetVersion)(void);
typedef const char *(*fnGetVendorString)(void);

static fnOpen pOpen;
static fnClose pClose;
static fnWrite pWrite;
static fnRead pRead;
static fnGetVersion pGetVersion;
static fnGetVendorString pGetVendorString;

static int g_passed = 0;
static int g_failed = 0;

static const uint8_t g_guid[16] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFE,
                                    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x00, 0x01 };

static void
check(bool ok, const std::string &what)
{
  printf("%s: %s\n", ok ? "ok  " : "FAIL", what.c_str());
  ok ? g_passed++ : g_failed++;
}

// Days from 1970-01-01 (proleptic Gregorian)
static long long
daysFromCivil(int y, int m, int d)
{
  y -= (m <= 2) ? 1 : 0;
  const long long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe  = static_cast<unsigned>(y - era * 400);
  const unsigned doy  = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe  = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<long long>(doe) - 719468;
}

static double
utc(int y, int mo, int d, int h = 0, int mi = 0, int s = 0)
{
  return static_cast<double>(daysFromCivil(y, mo, d) * 86400LL + h * 3600 + mi * 60 + s);
}

static std::string
hm(double t)
{
  long long s = static_cast<long long>(std::floor(t + 0.5));
  s           = ((s % 86400) + 86400) % 86400;
  char buf[16];
  snprintf(buf, sizeof(buf), "%02d:%02d", static_cast<int>(s / 3600), static_cast<int>((s / 60) % 60));
  return buf;
}

// One crossing in a UTC day, within tolerance (seconds) of hh:mm
static void
checkTime(const char *what, const std::vector<double> &times, double expected, double tolerance = 120)
{
  bool ok = (1 == times.size()) && (std::fabs(times[0] - expected) <= tolerance);
  check(ok,
        std::string(what) + ": " + (times.empty() ? std::string("none") : hm(times[0])) + " (expected " +
          hm(expected) + ")");
}

// ---------------------------------------------------------------------------
// The events the driver should send
// ---------------------------------------------------------------------------

struct expected {
  uint16_t type;
  double time;
};

struct defn {
  const char *name;
  uint16_t type;
  double alt;
  bool rising;
  bool noon;
};

static const defn g_defs[] = {
  { "astronomical-sunrise-twilight", VSCP_TYPE_INFORMATION_ASTRONOMICAL_SUNRISE_TWILIGHT_START, -18, true, false },
  { "nautical-sunrise-twilight", VSCP_TYPE_INFORMATION_NAUTICAL_SUNRISE_TWILIGHT_START, -12, true, false },
  { "sunrise-twilight", VSCP_TYPE_INFORMATION_SUNRISE_TWILIGHT_START, -6, true, false },
  { "sunrise", VSCP_TYPE_INFORMATION_SUNRISE, -0.833, true, false },
  { "noon", VSCP_TYPE_INFORMATION_CALCULATED_NOON, 0, false, true },
  { "sunset", VSCP_TYPE_INFORMATION_SUNSET, -0.833, false, false },
  { "sunset-twilight", VSCP_TYPE_INFORMATION_SUNSET_TWILIGHT_START, -6, false, false },
  { "nautical-sunset-twilight", VSCP_TYPE_INFORMATION_NAUTICAL_SUNSET_TWILIGHT_START, -12, false, false },
  { "astronomical-sunset-twilight", VSCP_TYPE_INFORMATION_ASTRONOMICAL_SUNSET_TWILIGHT_START, -18, false, false },
};

static std::vector<expected>
expectedEvents(double t0, double t1, double lat, double lon, const std::vector<std::string> &names)
{
  std::vector<expected> out;
  for (const defn &d : g_defs) {
    bool bOn = false;
    for (const std::string &n : names) {
      bOn |= (n == d.name);
    }
    if (!bOn) {
      continue;
    }
    std::vector<double> times =
      d.noon ? sunFindNoons(t0, t1, lat, lon) : sunFindCrossings(t0, t1, lat, lon, d.alt, d.rising);
    for (double t : times) {
      out.push_back({ d.type, t });
    }
  }
  return out;
}

struct received {
  vscpEvent ev;
  uint8_t data[8];
  std::vector<uint8_t> bytes;
  double time;
};

// Read events for a while
static std::vector<received>
readFor(long h, int ms)
{
  std::vector<received> out;
  auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    vscpEvent ev;
    memset(&ev, 0, sizeof(ev));
    if (CANAL_ERROR_SUCCESS == pRead(h, &ev, 100)) {
      received r;
      r.ev = ev;
      memset(r.data, 0, sizeof(r.data));
      if (ev.pdata) {
        memcpy(r.data, ev.pdata, (ev.sizeData < 8) ? ev.sizeData : 8);
        r.bytes.assign(ev.pdata, ev.pdata + ev.sizeData);
        delete[] ev.pdata;
      }
      r.ev.pdata = nullptr;
      r.time     = utc(ev.year, ev.month, ev.day, ev.hour, ev.minute, ev.second);
      out.push_back(r);
    }
  }
  return out;
}

static const char *
typeName(uint16_t type)
{
  for (const defn &d : g_defs) {
    if (d.type == type) {
      return d.name;
    }
  }
  return "?";
}

// The driver ran from start for a while: every event it sent is expected,
// once, in time order, and every expected event up to 'sure' was sent
static void
checkRun(const std::string &what,
         const std::vector<received> &got,
         double start,
         double sure,
         double lat,
         double lon,
         const std::vector<std::string> &names,
         uint8_t index,
         uint8_t zone,
         uint8_t subzone)
{
  std::vector<expected> exp = expectedEvents(start, sure + 3 * 3600, lat, lon, names);

  bool bAllExpected = true;
  bool bOrdered     = true;
  bool bContent     = true;
  std::vector<bool> used(exp.size(), false);
  double last = 0;
  for (const received &r : got) {
    bool bFound = false;
    for (size_t i = 0; i < exp.size(); i++) {
      if (!used[i] && (exp[i].type == r.ev.vscp_type) && (std::fabs(exp[i].time - r.time) <= 1.0)) {
        used[i] = bFound = true;
        break;
      }
    }
    if (!bFound) {
      printf("     unexpected: %s at %s UTC\n", typeName(r.ev.vscp_type), hm(r.time).c_str());
      bAllExpected = false;
    }
    if (r.time < last) {
      bOrdered = false;
    }
    last = r.time;
    if ((VSCP_CLASS1_INFORMATION != r.ev.vscp_class) || (3 != r.ev.sizeData) || (index != r.data[0]) ||
        (zone != r.data[1]) || (subzone != r.data[2]) || (0 != memcmp(r.ev.GUID, g_guid, 16))) {
      bContent = false;
    }
  }
  bool bAllSent = true;
  for (size_t i = 0; i < exp.size(); i++) {
    if (!used[i] && (exp[i].time <= sure)) {
      printf("     missing: %s at %s UTC\n", typeName(exp[i].type), hm(exp[i].time).c_str());
      bAllSent = false;
    }
  }
  check(bAllExpected, what + ": every event sent is expected, at its time (" + std::to_string(got.size()) +
                        " events)");
  check(bAllSent, what + ": every expected event was sent");
  check(bOrdered, what + ": the events come in time order");
  check(bContent, what + ": CLASS1.INFORMATION with index, zone, subzone and the driver's GUID");
}

static std::string
logOff(void)
{
  return "\"send-state-at-start\" : false, \"logging\" : { \"console-enable-log\" : false, \"file-enable-log\" : false }";
}

// ---------------------------------------------------------------------------
// Local time, events to the driver, HLO
// ---------------------------------------------------------------------------

static bool
tmLocal(double t, struct tm *ptm)
{
  time_t tt = static_cast<time_t>(std::floor(t));
#ifdef _WIN32
  return (0 == localtime_s(ptm, &tt));
#else
  return (nullptr != localtime_r(&tt, ptm));
#endif
}

// A local wall clock time as Unix time
static double
localAt(int y, int mo, int d, int h, int mi, int s = 0)
{
  struct tm tmv;
  memset(&tmv, 0, sizeof(tmv));
  tmv.tm_year  = y - 1900;
  tmv.tm_mon   = mo - 1;
  tmv.tm_mday  = d;
  tmv.tm_hour  = h;
  tmv.tm_min   = mi;
  tmv.tm_sec   = s;
  tmv.tm_isdst = -1;
  return static_cast<double>(mktime(&tmv));
}

static std::string
startCfg(double t, double speed)
{
  char buf[100];
  snprintf(buf, sizeof(buf), "\"simulate-clock\" : { \"start\" : %.0f, \"speed\" : %g }, ", t, speed);
  return buf;
}

static int
sendTo(long h, uint16_t vscpClass, uint16_t vscpType, const std::vector<uint8_t> &data, const uint8_t *guid = nullptr)
{
  vscpEvent ev;
  memset(&ev, 0, sizeof(ev));
  ev.vscp_class = vscpClass;
  ev.vscp_type  = vscpType;
  if (guid) {
    memcpy(ev.GUID, guid, 16);
  }
  std::vector<uint8_t> copy = data;
  ev.sizeData               = static_cast<uint16_t>(copy.size());
  ev.pdata                  = copy.empty() ? nullptr : copy.data();
  return pWrite(h, &ev, 0);
}

static const uint8_t g_client[16] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFD,
                                      0xC0, 0xFF, 0xEE, 0x00, 0x00, 0x00, 0x00, 0x07 };

// An HLO command to the driver; the JSON of the answer, or "" if none came
static std::string
hlo(long h, const std::string &cmd, const uint8_t *to = g_guid, std::vector<received> *pOther = nullptr)
{
  std::vector<uint8_t> data(to, to + 16);
  data.push_back(0x20);
  data.insert(data.end(), cmd.begin(), cmd.end());
  sendTo(h, VSCP_CLASS2_HLO, VSCP2_TYPE_HLO_COMMAND, data, g_client);
  auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
  // Other events read with the answer, also after it, go to pOther: a test
  // that counts periodic events must not lose one that came in the same read
  std::string answer;
  bool bAnswer = false;
  while (!bAnswer && (std::chrono::steady_clock::now() < end)) {
    std::vector<received> got = readFor(h, 100);
    for (const received &r : got) {
      if (!bAnswer && (VSCP_CLASS2_HLO == r.ev.vscp_class) && (VSCP2_TYPE_HLO_RESPONSE == r.ev.vscp_type)) {
        bAnswer = true;
        if ((r.bytes.size() > 17) && (0 == memcmp(r.bytes.data(), g_client, 16)) && (0x20 == r.bytes[16])) {
          answer = std::string(r.bytes.begin() + 17, r.bytes.end());
        }
        else {
          answer = "bad answer";
        }
        continue;
      }
      if (pOther) {
        pOther->push_back(r);
      }
    }
  }
  return answer;
}

static bool
has(const std::string &s, const std::string &part)
{
  return std::string::npos != s.find(part);
}

static float
f32At(const std::vector<uint8_t> &b, size_t at)
{
  uint32_t u = (uint32_t(b[at]) << 24) | (uint32_t(b[at + 1]) << 16) | (uint32_t(b[at + 2]) << 8) | b[at + 3];
  float f;
  memcpy(&f, &u, 4);
  return f;
}

static double
f64At(const std::vector<uint8_t> &b, size_t at)
{
  uint64_t u = 0;
  for (int i = 0; i < 8; i++) {
    u = (u << 8) | b[at + i];
  }
  double d;
  memcpy(&d, &u, 8);
  return d;
}

int
main(int argc, char *argv[])
{
  setvbuf(stdout, nullptr, _IONBF, 0);

  if (argc < 2) {
    printf("Usage: test-automation <driver library>\n");
    return 2;
  }

  // ---- The solar calculation ----

  {
    double d = utc(2026, 6, 21);
    double la = 51.5074, lo = -0.1278; // London
    checkTime("London 2026-06-21 sunrise", sunFindCrossings(d, d + 86400, la, lo, -0.833, true), utc(2026, 6, 21, 3, 43));
    checkTime("London 2026-06-21 sunset", sunFindCrossings(d, d + 86400, la, lo, -0.833, false), utc(2026, 6, 21, 20, 21));
    checkTime("London 2026-06-21 solar noon", sunFindNoons(d, d + 86400, la, lo), utc(2026, 6, 21, 12, 2));
    check(sunFindCrossings(d, d + 86400, la, lo, -18, true).empty(),
          "London at midsummer: the sun does not go 18 degrees down (no astronomical twilight)");

    d  = utc(2026, 12, 21);
    la = 59.3293, lo = 18.0686; // Stockholm
    checkTime("Stockholm 2026-12-21 sunrise", sunFindCrossings(d, d + 86400, la, lo, -0.833, true), utc(2026, 12, 21, 7, 43));
    checkTime("Stockholm 2026-12-21 sunset", sunFindCrossings(d, d + 86400, la, lo, -0.833, false), utc(2026, 12, 21, 13, 48));

    d  = utc(2026, 3, 20);
    checkTime("Equator 2026-03-20 sunrise", sunFindCrossings(d, d + 86400, 0, 0, -0.833, true), utc(2026, 3, 20, 6, 4));
    checkTime("Equator 2026-03-20 sunset", sunFindCrossings(d, d + 86400, 0, 0, -0.833, false), utc(2026, 3, 20, 18, 10));

    // Sydney 2026-01-01: sunrise 05:48 and sunset 20:09 local (UTC+11)
    d  = utc(2025, 12, 31, 12);
    la = -33.8688, lo = 151.2093;
    checkTime("Sydney 2026-01-01 sunrise", sunFindCrossings(d, d + 86400, la, lo, -0.833, true), utc(2025, 12, 31, 18, 48));
    checkTime("Sydney 2026-01-01 sunset", sunFindCrossings(d, d + 86400, la, lo, -0.833, false), utc(2026, 1, 1, 9, 9));

    la = 69.6492, lo = 18.9553; // Tromso
    d  = utc(2026, 12, 21);
    check(sunFindCrossings(d, d + 86400, la, lo, -0.833, true).empty() &&
            sunFindCrossings(d, d + 86400, la, lo, -0.833, false).empty() &&
            (sunTimeAbove(d, d + 86400, la, lo, -0.833) < 1),
          "Tromso 2026-12-21: polar night, no sunrise or sunset");
    check(1 == sunFindNoons(d, d + 86400, la, lo).size(), "Tromso 2026-12-21: there is still a solar noon");
    d = utc(2026, 6, 21);
    check(sunFindCrossings(d, d + 86400, la, lo, -0.833, false).empty() &&
            (sunTimeAbove(d, d + 86400, la, lo, -0.833) > 86399),
          "Tromso 2026-06-21: midnight sun, no sunset, 24 h day");

    sunPosition p = sunGetPosition(utc(2026, 6, 21, 12, 2), 51.5074, -0.1278);
    check(std::fabs(p.elevation - 61.9) < 0.3 && std::fabs(p.azimuth - 180) < 2,
          "London at noon 2026-06-21: sun 62 degrees up in the south (" + std::to_string(p.elevation) + ", " +
            std::to_string(p.azimuth) + ")");
  }

  // ---- Moon ----
  {
    double d = utc(2026, 1, 3);
    double la = 51.5074, lo = -0.1278; // London; PyEphem: rise 15:47, set 08:43, full moon 10:03 UTC
    checkTime("London 2026-01-03 moonrise", moonFindRiseSet(d, d + 86400, la, lo, true), utc(2026, 1, 3, 15, 47), 300);
    checkTime("London 2026-01-03 moonset", moonFindRiseSet(d, d + 86400, la, lo, false), utc(2026, 1, 3, 8, 43), 300);
    checkTime("Full moon 2026-01-03", moonFindPhase(d, d + 86400, 2), utc(2026, 1, 3, 10, 3), 1800);
    checkTime("New moon 2026-01-18", moonFindPhase(utc(2026, 1, 18), utc(2026, 1, 19), 0), utc(2026, 1, 18, 19, 52), 1800);
    moonPosition m = moonGetPosition(utc(2026, 1, 3, 10, 3), la, lo);
    check(m.illumination > 0.99 && std::fabs(m.phase - 0.5) < 0.01, "The full moon is lit (" + std::to_string(m.illumination) + ")");
  }

  // ---- Event data templates, times, days ----
  {
    std::map<std::string, json> vars = { { "level", 42 }, { "name", "hall" }, { "t", 21.5 } };
    std::mt19937 rnd(1);
    double t = utc(2026, 12, 16, 13, 45, 30);
    templateContext ctx = { t, 59.33, 18.07, 7, 8, 9, 258, &vars, &rnd };
    CDataTemplate tp;
    std::string err;
    check(tp.parse(json::parse(R"([1, "{index}", "{zone}", "{subzone}", "{counter:u16}", "{var:level}", "{var:name}",
                                   "{var:t:f32}", "{utc-hour}", "{random:5-6}", "{unixtime:u32}"])"),
                   err),
          "Template: parse " + err);
    std::vector<uint8_t> b = tp.expand(ctx);
    bool ok = (b.size() == 1 + 3 + 2 + 1 + 4 + 4 + 1 + 1 + 4) && (1 == b[0]) && (7 == b[1]) && (8 == b[2]) &&
              (9 == b[3]) && (1 == b[4]) && (2 == b[5]) && (42 == b[6]) && (0 == memcmp(&b[7], "hall", 4)) &&
              (std::fabs(f32At(b, 11) - 21.5f) < 1e-6) && (13 == b[15]) && (b[16] >= 5) && (b[16] <= 6);
    uint32_t ut = (uint32_t(b[17]) << 24) | (uint32_t(b[18]) << 16) | (uint32_t(b[19]) << 8) | b[20];
    check(ok && (ut == static_cast<uint32_t>(t)), "Template: bytes, index/zone/subzone, counter u16, variables, f32, UTC hour, random, Unix time");

    CDataTemplate tt;
    tt.parse(json::parse(R"(["T={var:t:str} at {utc-hour}:{utc-minute}"])"), err);
    std::vector<uint8_t> tb = tt.expand(ctx);
    check(std::string(tb.begin(), tb.end()) == "T=21.5 at 13:45",
          "Template: text with values in it (\"" + std::string(tb.begin(), tb.end()) + "\")");

    CDataTemplate td;
    td.parse(json::parse(R"(["{datetime}", "{date}", "{time}", "{sun-elevation*10:i16}"])"), err);
    std::vector<uint8_t> db = td.expand(ctx);
    uint64_t dt = 0;
    for (int i = 0; i < 5; i++) {
      dt = (dt << 8) | db[i];
    }
    bool dok = ((dt >> 26) == 2026) && (((dt >> 22) & 15) == 12) && (((dt >> 17) & 31) == 16) &&
               (((dt >> 12) & 31) == 13) && (((dt >> 6) & 63) == 45) && ((dt & 63) == 30);
    dok &= (20 == db[5]) && (26 == db[6]) && (12 == db[7]) && (16 == db[8]);
    dok &= (13 == db[9]) && (45 == db[10]) && (30 == db[11]);
    int16_t el = static_cast<int16_t>((db[14] << 8) | db[15]);
    double sel = sunGetPosition(t, 59.33, 18.07).elevation;
    check(dok && (std::abs(el - static_cast<int>(std::round(sel * 10))) <= 1),
          "Template: {datetime} (VSCP bit fields), {date}, {time}, {sun-elevation*10:i16}");

    check(!tp.parse(json::parse(R"(["{nothing}"])"), err) && has(err, "unknown value"), "Template: unknown value refused (" + err + ")");
    check(!tp.parse(json::parse(R"(["{counter:u12}"])"), err), "Template: unknown format refused");
    check(!tp.parse(json::parse("[300]"), err), "Template: a byte above 255 refused");

    auto isEv = [](const std::string &n) { return n == "sunset" || n == "sunset-twilight" || n == "sunrise"; };
    timeExpr te;
    check(parseTimeExpr("06:30", te, isEv, err) && te.bClock && (te.seconds == 6.5 * 3600), "Time: 06:30");
    check(parseTimeExpr("sunset-30m", te, isEv, err) && !te.bClock && (te.event == "sunset") && (te.seconds == -1800),
          "Time: sunset-30m");
    check(parseTimeExpr("sunset-twilight+1h15m", te, isEv, err) && (te.event == "sunset-twilight") && (te.seconds == 4500),
          "Time: sunset-twilight+1h15m (an event with '-' in its name)");
    check(parseTimeExpr("sunrise-00:45", te, isEv, err) && (te.seconds == -2700), "Time: sunrise-00:45");
    check(!parseTimeExpr("25:00", te, isEv, err) && !parseTimeExpr("sundown", te, isEv, err) &&
            !parseTimeExpr("sunset-30x", te, isEv, err),
          "Time: 25:00, an unknown event and a bad offset are refused");
    double secs;
    check(parseOffset(json(-30), secs) && (secs == -1800) && parseOffset(json("1h15m"), secs) && (secs == 4500) &&
            parseOffset(json("-00:45"), secs) && (secs == -2700) && parseOffset(json("90s"), secs) && (secs == 90),
          "Offsets: -30, 1h15m, -00:45, 90s");
    uint8_t days;
    check(parseDays(json("weekdays"), days, err) && (0x3E == days) && parseDays(json("sat,sun"), days, err) &&
            (0x41 == days) && parseDays(json("fri-mon"), days, err) && (0x63 == days) &&
            parseDays(json::parse(R"(["Monday","wed"])"), days, err) && (0x0A == days) && !parseDays(json("funday"), days, err),
          "Days: weekdays, sat,sun, fri-mon, [Monday, wed], funday refused");
  }

  // ---- Load the driver ----

#ifdef _WIN32
  HMODULE lib = LoadLibraryA(argv[1]);
  if (nullptr == lib) {
    printf("Can not load %s (error %lu)\n", argv[1], GetLastError());
    return 1;
  }
#define SYM(name) GetProcAddress(lib, name)
#else
  void *lib = dlopen(argv[1], RTLD_NOW);
  if (nullptr == lib) {
    printf("Can not load %s: %s\n", argv[1], dlerror());
    return 1;
  }
#define SYM(name) dlsym(lib, name)
#endif
  pOpen            = (fnOpen) SYM("VSCPOpen");
  pClose           = (fnClose) SYM("VSCPClose");
  pWrite           = (fnWrite) SYM("VSCPWrite");
  pRead            = (fnRead) SYM("VSCPRead");
  pGetVersion      = (fnGetVersion) SYM("VSCPGetVersion");
  pGetVendorString = (fnGetVendorString) SYM("VSCPGetVendorString");
  if (!pOpen || !pClose || !pWrite || !pRead || !pGetVersion || !pGetVendorString) {
    printf("The driver does not export the Level II API\n");
    return 1;
  }
  check(true, "The driver exports VSCPOpen, VSCPClose, VSCPWrite, VSCPRead, VSCPGetVersion, VSCPGetVendorString");
  check(26 == (pGetVersion() >> 24), "VSCPGetVersion gives the two-digit year");
  check(nullptr != strstr(pGetVendorString(), "VSCP"), "VSCPGetVendorString");

  // ---- A day in London, every event ----
  {
    double start = utc(2026, 6, 21, 0, 0, 0);
    std::vector<std::string> all;
    std::string enables;
    for (const defn &d : g_defs) {
      all.push_back(d.name);
      enables += std::string("\"enable-") + d.name + "\" : true, ";
    }
    // 14400 times faster: a day in six seconds
    std::string cfg = "{ \"latitude\" : 51.5074, \"longitude\" : -0.1278, \"index\" : 1, \"zone\" : 2, "
                      "\"subzone\" : 3, " +
                      enables + "\"simulate-clock\" : { \"start\" : \"2026-06-21T00:00:00Z\", \"speed\" : 14400 }, " +
                      logOff() + " }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    check(0 != h, "VSCPOpen with a simulated clock (London, all events)");
    if (h) {
      std::vector<received> got = readFor(h, 6500);
      // 6.5 s is 26 h: everything up to 24 h is sure
      checkRun("London, a day", got, start, start + 24 * 3600, 51.5074, -0.1278, all, 1, 2, 3);
      bool bSunrise = false;
      for (const received &r : got) {
        bSunrise |= (VSCP_TYPE_INFORMATION_SUNRISE == r.ev.vscp_type) && (std::fabs(r.time - utc(2026, 6, 21, 3, 43)) < 120);
      }
      check(bSunrise, "London: sunrise 03:43 UTC");
      vscpEvent ev;
      memset(&ev, 0, sizeof(ev));
      ev.vscp_class = VSCP_CLASS1_CONTROL;
      check(CANAL_ERROR_SUCCESS == pWrite(h, &ev, 0), "VSCPWrite: an event from the host is accepted");
      check(CANAL_ERROR_SUCCESS == pClose(h), "VSCPClose");
    }
  }

  // ---- Defaults, the old setting names and strings as numbers (Sydney) ----
  {
    double start = utc(2026, 1, 1, 0, 0, 0);
    std::string cfg = "{ \"latitude\" : \"-33.8688\", \"longitude\" : \"151.2093\", \"sunset-enable\" : \"false\", "
                      "\"simulate-clock\" : { \"start\" : \"2026-01-01T00:00:00Z\", \"speed\" : 14400 }, " +
                      logOff() + " }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    check(0 != h, "VSCPOpen with the old 'sunset-enable' and latitude/longitude as strings");
    if (h) {
      std::vector<received> got = readFor(h, 6500);
      checkRun("Sydney, the default events without sunset",
               got,
               start,
               start + 24 * 3600,
               -33.8688,
               151.2093,
               { "sunrise-twilight", "sunrise", "noon", "sunset-twilight" },
               0,
               0,
               0);
      pClose(h);
    }
  }

  // ---- Polar night ----
  {
    double start = utc(2026, 12, 20, 0, 0, 0);
    std::string cfg = "{ \"latitude\" : 69.6492, \"longitude\" : 18.9553, "
                      "\"simulate-clock\" : { \"start\" : \"2026-12-20T00:00:00Z\", \"speed\" : 14400 }, " +
                      logOff() + " }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    check(0 != h, "VSCPOpen in Tromso in December");
    if (h) {
      std::vector<received> got = readFor(h, 6500);
      bool bSun = false;
      for (const received &r : got) {
        bSun |= (VSCP_TYPE_INFORMATION_SUNRISE == r.ev.vscp_type) || (VSCP_TYPE_INFORMATION_SUNSET == r.ev.vscp_type);
      }
      check(!bSun, "Tromso in December: no sunrise or sunset events");
      checkRun("Tromso in December",
               got,
               start,
               start + 24 * 3600,
               69.6492,
               18.9553,
               { "sunrise-twilight", "sunrise", "noon", "sunset", "sunset-twilight" },
               0,
               0,
               0);
      pClose(h);
    }
  }

  // ---- No events, and a long read timeout ----
  {
    std::string cfg = "{ \"latitude\" : 0, \"longitude\" : 0, \"enable-sunrise-twilight\" : false, "
                      "\"enable-sunrise\" : false, \"enable-noon\" : false, \"enable-sunset\" : false, "
                      "\"enable-sunset-twilight\" : false, " +
                      logOff() + " }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    check(0 != h, "VSCPOpen with every event off");
    if (h) {
      vscpEvent ev;
      memset(&ev, 0, sizeof(ev));
      auto t0  = std::chrono::steady_clock::now();
      int rv   = pRead(h, &ev, 4500);
      double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      check((CANAL_ERROR_TIMEOUT == rv) && (s > 4.3) && (s < 6.0),
            "VSCPRead with a 4.5 s timeout waits 4.5 s and times out (" + std::to_string(s) + " s)");
      pClose(h);
    }
  }

  // ---- The state at start ----
  {
    std::string cfg = "{ \"latitude\" : 51.5074, \"longitude\" : -0.1278, " + startCfg(utc(2026, 6, 21, 12, 0), 1) +
                      "\"logging\" : { \"console-enable-log\" : false } }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    std::vector<received> got = h ? readFor(h, 400) : std::vector<received>();
    check((1 == got.size()) && (VSCP_TYPE_INFORMATION_SUNRISE == got[0].ev.vscp_type) &&
            (std::fabs(got[0].time - utc(2026, 6, 21, 3, 43)) < 120),
          "State at start (12:00 UTC in London): the last event, sunrise 03:43, is sent");
    if (h) {
      got.clear();
      std::string a = hlo(h, "{\"op\":\"send-state\"}", g_guid, &got);
      check(has(a, "\"result\":\"ok\"") && (1 == got.size()) && (VSCP_TYPE_INFORMATION_SUNRISE == got[0].ev.vscp_type),
            "HLO send-state sends it again");
      pClose(h);
    }
  }

  // ---- Offsets and the moon ----
  {
    double start = utc(2026, 1, 3, 0, 0);
    std::string cfg = "{ \"latitude\" : 51.5074, \"longitude\" : -0.1278, \"index\" : 4, "
                      "\"offsets\" : { \"sunset\" : \"-30m\", \"sunrise\" : 15 }, "
                      "\"enable-moonrise\" : true, \"enable-moonset\" : true, \"enable-full-moon\" : true, "
                      "\"event-types\" : { \"moonset\" : { \"class\" : 20, \"type\" : 81 } }, " +
                      startCfg(start, 14400) + logOff() + " }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    check(0 != h, "VSCPOpen with offsets and moon events");
    if (h) {
      std::vector<received> got = readFor(h, 6500);
      double sunrise = sunFindCrossings(start, start + 86400, 51.5074, -0.1278, -0.833, true)[0];
      double sunset  = sunFindCrossings(start, start + 86400, 51.5074, -0.1278, -0.833, false)[0];
      double mrise   = moonFindRiseSet(start, start + 86400, 51.5074, -0.1278, true)[0];
      bool bRise = false, bSet = false, bMoonRise = false, bMoonSet = false, bFull = false;
      for (const received &r : got) {
        if (r.time > start + 86400) {
          continue;
        }
        bRise |= (VSCP_TYPE_INFORMATION_SUNRISE == r.ev.vscp_type) && (std::fabs(r.time - (sunrise + 900)) <= 1);
        bSet |= (VSCP_TYPE_INFORMATION_SUNSET == r.ev.vscp_type) && (std::fabs(r.time - (sunset - 1800)) <= 1);
        bMoonRise |= (VSCP_TYPE_INFORMATION_MOONRISE == r.ev.vscp_type) && (std::fabs(r.time - mrise) <= 1) && (4 == r.data[0]);
        bMoonSet |= (81 == r.ev.vscp_type);
        bFull |= (VSCP_TYPE_INFORMATION_FULL_MOON == r.ev.vscp_type) && (3 == r.ev.sizeData) &&
                 (std::fabs(r.time - utc(2026, 1, 3, 10, 3)) < 1800);
      }
      check(bRise && bSet, "Offsets: sunrise 15 minutes late, sunset 30 minutes early");
      check(bMoonRise, "Moonrise (CLASS1.INFORMATION 89) at its time");
      check(bMoonSet, "Moonset with its own event type (event-types)");
      check(bFull, "Full moon (CLASS1.INFORMATION 93) near 10:03 UTC");
      pClose(h);
    }
  }

  // ---- The schedule ----
  {
    // Monday 22 June 2026, local time
    double start = localAt(2026, 6, 22, 0, 0, 10);
    std::string cfg = "{ \"latitude\" : 59.3293, \"longitude\" : 18.0686, \"zone\" : 5, "
                      "\"enable-sunrise-twilight\" : false, \"enable-sunrise\" : false, \"enable-noon\" : false, "
                      "\"enable-sunset\" : false, \"enable-sunset-twilight\" : false, "
                      "\"schedule\" : [ "
                      "{ \"name\" : \"wake\", \"time\" : \"06:30\", \"days\" : \"weekdays\", \"class\" : 30, "
                      "\"type\" : 5, \"data\" : [ 1, \"{zone}\", \"{subzone}\" ] }, "
                      "{ \"name\" : \"weekend\", \"time\" : \"09:00\", \"days\" : \"weekends\", \"class\" : 30, "
                      "\"type\" : 5 }, "
                      "{ \"name\" : \"dusk\", \"time\" : \"sunset-30m\", \"class\" : 30, \"type\" : 6, \"priority\" : 1, "
                      "\"guid\" : \"FF:FF:FF:FF:FF:FF:FF:FE:00:00:00:00:00:00:00:99\" } ], " +
                      startCfg(start, 14400) + logOff() + " }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    check(0 != h, "VSCPOpen with a schedule");
    if (h) {
      std::vector<received> got = readFor(h, 5700); // 22.8 h
      double ds     = localAt(2026, 6, 22, 0, 0);
      double sunset = sunFindCrossings(ds, ds + 86400, 59.3293, 18.0686, -0.833, false)[0];
      int nWake = 0, nWeekend = 0, nDusk = 0;
      bool bOk  = true;
      for (const received &r : got) {
        if ((5 == r.ev.vscp_type) && (1 == r.data[0])) {
          nWake++;
          bOk &= (std::fabs(r.time - localAt(2026, 6, 22, 6, 30)) <= 1) && (5 == r.data[1]);
        }
        else if (5 == r.ev.vscp_type) {
          nWeekend++;
        }
        else if (6 == r.ev.vscp_type) {
          nDusk++;
          bOk &= (std::fabs(r.time - (sunset - 1800)) <= 1) && (0x99 == r.ev.GUID[15]) && (0x20 == (r.ev.head & 0xE0));
        }
      }
      check((1 == nWake) && (0 == nWeekend) && (1 == nDusk) && bOk,
            "Schedule: 06:30 on weekdays, not the weekend entry on a Monday, sunset-30m with its own GUID and priority");
      std::string a = hlo(h, "{\"op\":\"get-schedule\"}");
      check(has(a, "\"name\":\"wake\"") && has(a, "2026-06-23 06:30:00"), "HLO get-schedule: the next times");
      std::vector<received> other;
      a = hlo(h, "{\"op\":\"fire\",\"name\":\"weekend\"}", g_guid, &other);
      check(has(a, "\"result\":\"ok\"") && !other.empty() && (5 == other[0].ev.vscp_type), "HLO fire: sends an entry now");
      pClose(h);
    }
  }

  // ---- Events at intervals with dynamic data ----
  {
    double start = localAt(2026, 3, 10, 9, 59, 30);
    std::string cfg = "{ \"latitude\" : 59.3293, \"longitude\" : 18.0686, " +
                      std::string("\"variables\" : [ { \"name\" : \"level\", \"value\" : 7 }, "
                                  "{ \"name\" : \"temp\", \"value\" : 0, \"from-event\" : { \"class\" : 10, \"type\" : 6, "
                                  "\"offset\" : 0, \"format\" : \"measurement\" } } ], "
                                  "\"periodic\" : [ "
                                  "{ \"name\" : \"tick\", \"interval\" : 10, \"class\" : 20, \"type\" : 9, "
                                  "\"data\" : [ \"{counter:u16}\", \"{var:level}\", \"{var:temp:f32}\" ] }, "
                                  "{ \"name\" : \"window\", \"interval\" : 10, \"align\" : true, \"from\" : \"10:00\", "
                                  "\"to\" : \"10:01\", \"class\" : 20, \"type\" : 10, \"data\" : [ \"{second}\" ] } ], ") +
                      startCfg(start, 60) + logOff() + " }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    check(0 != h, "VSCPOpen with periodic events and variables");
    if (h) {
      std::vector<received> got = readFor(h, 1000);
      // A measurement sets 'temp': CLASS1.MEASUREMENT temperature, float coding, 21.5
      sendTo(h, 10, 6, { 0xA8, 0x41, 0xAC, 0x00, 0x00 });
      std::string a = hlo(h, "{\"op\":\"set-variable\",\"name\":\"level\",\"value\":99}", g_guid, &got);
      std::vector<received> more = readFor(h, 1500);
      got.insert(got.end(), more.begin(), more.end());
      std::vector<received> ticks, win;
      for (const received &r : got) {
        if (9 == r.ev.vscp_type) ticks.push_back(r);
        if (10 == r.ev.vscp_type) win.push_back(r);
      }
      bool bCount = ticks.size() >= 5, bStep = true, bVarLater = false, bTemp = false;
      for (size_t i = 0; i < ticks.size(); i++) {
        bCount &= (((ticks[i].bytes[0] << 8) | ticks[i].bytes[1]) == static_cast<int>(i));
        if (i) {
          bStep &= (std::fabs(ticks[i].time - ticks[i - 1].time - 10) <= 1);
        }
        bVarLater |= (99 == ticks[i].bytes[2]);
        bTemp |= (std::fabs(f32At(ticks[i].bytes, 3) - 21.5f) < 1e-5);
      }
      check(bCount && bStep && (7 == ticks[0].bytes[2]), "Periodic: every 10 s with a counter (" + std::to_string(ticks.size()) + " events)");
      check(has(a, "\"value\":99") && bVarLater, "HLO set-variable changes the data of the next events");
      check(bTemp, "A variable from a measurement event (float coding) goes into the data");
      bool bWin = (6 == win.size());
      for (size_t i = 0; i < win.size(); i++) {
        bWin &= (win[i].bytes[0] == i * 10) && (std::fabs(win[i].time - localAt(2026, 3, 10, 10, 0, static_cast<int>(i * 10))) <= 1);
      }
      check(bWin, "Periodic in a window 10:00-10:01 on multiples of 10 s: six events (" + std::to_string(win.size()) + ")");
      a = hlo(h, "{\"op\":\"get-variables\"}");
      check(has(a, "\"level\":99") && has(a, "\"temp\":21.5"), "HLO get-variables");
      // Normalized coding, exponent 0x21: shift 33 places (it needs bits 0-6)
      sendTo(h, 10, 6, { 0x88, 0x21, 0x02 });
      readFor(h, 300);
      a = hlo(h, "{\"op\":\"get-variables\"}");
      check(has(a, "\"temp\":2e+33"), "A normalized measurement with a seven-bit exponent (2 * 10^33): " + a);
      pClose(h);
    }
  }

  // ---- Positions and time broadcasts ----
  {
    double start = utc(2026, 6, 21, 11, 59, 0);
    std::string cfg = "{ \"latitude\" : 51.5074, \"longitude\" : -0.1278, " +
                      std::string("\"sun-position\" : { \"interval\" : 60 }, "
                                  "\"moon-position\" : { \"interval\" : 60, \"vscp-class\" : 1060, \"zone\" : 3 }, "
                                  "\"time-broadcast\" : { \"interval\" : 30, \"events\" : [ \"datetime\", \"time\", \"weekday\" ] }, ") +
                      startCfg(start, 60) + logOff() + " }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    check(0 != h, "VSCPOpen with positions and time broadcasts");
    if (h) {
      std::vector<received> got = readFor(h, 2600);
      int nSun = 0, nMoon = 0, nDt = 0, nTime = 0, nWd = 0;
      bool bSun = true, bMoon = true, bDt = true;
      for (const received &r : got) {
        if ((VSCP_CLASS1_MEASUREMENT == r.ev.vscp_class) && (VSCP_TYPE_MEASUREMENT_ANGLE == r.ev.vscp_type)) {
          nSun++;
          sunPosition p = sunGetPosition(r.time, 51.5074, -0.1278);
          int idx       = r.bytes[0] & 7;
          double want   = (0 == idx) ? p.elevation : p.azimuth;
          bSun &= ((r.bytes[0] & 0xF8) == 0xA8) && (std::fabs(f32At(r.bytes, 1) - want) < 0.01);
        }
        else if (1060 == r.ev.vscp_class) {
          nMoon++;
          moonPosition p = moonGetPosition(r.time, 51.5074, -0.1278);
          double want    = (2 == r.bytes[0]) ? p.elevation : p.azimuth;
          bMoon &= (3 == r.bytes[1]) && (1 == r.bytes[3]) && (std::fabs(f64At(r.bytes, 4) - want) < 0.01);
        }
        else if (VSCP_TYPE_INFORMATION_DATETIME == r.ev.vscp_type) {
          nDt++;
          uint64_t dt = 0;
          for (int i = 3; i < 8; i++) {
            dt = (dt << 8) | r.bytes[i];
          }
          bDt &= (((dt >> 12) & 31) == r.ev.hour) && (((dt >> 6) & 63) == r.ev.minute) && ((dt & 63) == r.ev.second) &&
                 (0 == (r.ev.second % 30));
        }
        else if (VSCP_TYPE_INFORMATION_TIME == r.ev.vscp_type) {
          nTime++;
          bDt &= (8 == r.bytes.size()) && (r.bytes[3] == r.ev.hour) && (r.bytes[4] == r.ev.minute) &&
                 (r.bytes[5] == r.ev.second) && (0 == r.bytes[6]) && (0 == r.bytes[7]);
        }
        else if (VSCP_TYPE_INFORMATION_WEEKDAY == r.ev.vscp_type) {
          nWd++;
          struct tm lt;
          tmLocal(r.time, &lt);
          bDt &= ((lt.tm_wday + 6) % 7 == r.bytes[3]); // Local weekday, 0 Monday
        }
      }
      check((nSun >= 4) && (0 == nSun % 2) && bSun, "Sun position: elevation and azimuth as CLASS1.MEASUREMENT angle, float, degrees");
      check((nMoon >= 4) && bMoon, "Moon position: CLASS2.MEASUREMENT_FLOAT with zone and unit");
      check((nDt >= 4) && (nTime == nDt) && (nWd == nDt) && bDt, "Time broadcasts every 30 s: DateTime, Time and Weekday");
      std::string a = hlo(h, "{\"op\":\"get-position\"}");
      check(has(a, "\"sun\":{\"azimuth\":") && has(a, "\"moon\""), "HLO get-position");
      a = hlo(h, "{\"op\":\"get-state\"}");
      check(has(a, "\"state\":\"day\""), "HLO get-state: day at noon");
      a = hlo(h, "{\"op\":\"get-times\",\"date\":\"2026-06-21\"}");
      check(has(a, "\"sunrise\":\"") && has(a, "\"day-length\":\"16:"), "HLO get-times");
      a = hlo(h, "{\"op\":\"nonsense\"}");
      check(has(a, "\"result\":\"error\""), "HLO unknown op: an error answer");
      a = hlo(h, "not json");
      check(has(a, "bad JSON"), "HLO bad JSON: an error answer");
      uint8_t other[16] = { 1 };
      check(hlo(h, "{\"op\":\"help\"}", other).empty(), "HLO to another GUID: no answer");
      pClose(h);
    }
  }

  // ---- Presence simulation ----
  {
    double start = localAt(2026, 10, 5, 9, 55, 0);
    std::string cfg = "{ \"latitude\" : 59.3293, \"longitude\" : 18.0686, \"random-seed\" : 3, " +
                      std::string("\"presence-simulation\" : { \"enable\" : false, \"from\" : \"10:00\", \"to\" : \"12:00\", "
                                  "\"on-minutes\" : [ 5, 15 ], \"off-minutes\" : [ 5, 15 ], "
                                  "\"outputs\" : [ { \"index\" : 1 }, { \"index\" : 2, \"zone\" : 4 } ], "
                                  "\"control\" : { \"index\" : 250 } }, ") +
                      startCfg(start, 600) + logOff() + " }";
    long h = pOpen(cfg.c_str(), (const char *) g_guid);
    check(0 != h, "VSCPOpen with a presence simulation");
    if (h) {
      std::vector<received> first = readFor(h, 300);
      // Turned on by a TurnOn event with index 250
      sendTo(h, 30, 5, { 250, 0, 0 });
      std::vector<received> got = readFor(h, 14000); // to 12:15
      bool bOk = true;
      for (const received &r : first) {
        bOk &= (VSCP_CLASS1_CONTROL != r.ev.vscp_class); // Nothing before it is turned on
      }
      int on[3] = { 0 }, off[3] = { 0 };
      bool state[3] = { false };
      for (const received &r : got) {
        int idx = r.data[0];
        if (VSCP_CLASS1_CONTROL != r.ev.vscp_class) {
          continue; // Sun events
        }
        if ((idx < 1) || (idx > 2)) {
          bOk = false;
          continue;
        }
        bool bOn = (5 == r.ev.vscp_type);
        if ((bOn == state[idx]) || (r.time < localAt(2026, 10, 5, 10, 0) - 1) || (r.time > localAt(2026, 10, 5, 12, 0) + 30)) {
          struct tm lt;
          tmLocal(r.time, &lt);
          printf("     lamp %d %s at %02d:%02d:%02d\n", idx, bOn ? "on" : "off", lt.tm_hour, lt.tm_min, lt.tm_sec);
        }
        bOk &= (bOn != state[idx]) && (r.time >= localAt(2026, 10, 5, 10, 0) - 1) && (r.time <= localAt(2026, 10, 5, 12, 0) + 30);
        bOk &= (2 != idx) || (4 == r.data[1]);
        state[idx] = bOn;
        (bOn ? on : off)[idx]++;
      }
      check(bOk && (on[1] >= 2) && (on[2] >= 2) && !state[1] && !state[2],
            "Presence: lamps 1 and 2 on and off at random between 10:00 and 12:00, off at the end (" +
              std::to_string(on[1] + on[2]) + " times on)");
      std::string a = hlo(h, "{\"op\":\"presence\",\"enable\":false}");
      check(has(a, "\"enable\":false"), "HLO presence: turned off");
      pClose(h);
    }
  }

  // ---- Errors ----
  check(0 == pOpen("/no/such/file.json", (const char *) g_guid), "Missing configuration file: VSCPOpen fails");
  check(0 == pOpen("{ \"latitude\" : ", (const char *) g_guid), "Broken JSON: VSCPOpen fails");
  check(0 == pOpen(("{ \"latitude\" : 95, \"longitude\" : 0, " + logOff() + " }").c_str(), (const char *) g_guid),
        "Latitude 95: VSCPOpen fails");
  check(0 == pOpen(("{ \"latitude\" : 10, \"longitude\" : -190, " + logOff() + " }").c_str(), (const char *) g_guid),
        "Longitude -190: VSCPOpen fails");
  check(0 == pOpen(("{ \"latitude\" : 10, \"longitude\" : 10, \"simulate-clock\" : { \"start\" : \"tomorrow\" }, " +
                    logOff() + " }")
                     .c_str(),
                   (const char *) g_guid),
        "A simulated clock with a bad start: VSCPOpen fails");
  check(CANAL_ERROR_PARAMETER == pClose(12345), "VSCPClose with a bad handle");
  for (const char *bad : { "\"schedule\" : [ { \"time\" : \"25:00\", \"class\" : 20, \"type\" : 3 } ]",
                           "\"schedule\" : [ { \"time\" : \"07:00\", \"class\" : 20, \"type\" : 3, \"days\" : \"funday\" } ]",
                           "\"periodic\" : [ { \"interval\" : 0, \"class\" : 20, \"type\" : 3 } ]",
                           "\"periodic\" : [ { \"interval\" : 5, \"class\" : 20, \"type\" : 3, \"data\" : [ \"{nothing}\" ] } ]",
                           "\"offsets\" : { \"sundown\" : 10 }",
                           "\"presence-simulation\" : { \"from\" : \"sunset\", \"to\" : \"23:00\" }",
                           "\"sun-position\" : { \"vscp-class\" : 1040 }" }) {
    std::string cfg = "{ \"latitude\" : 10, \"longitude\" : 10, " + std::string(bad) + ", " + logOff() + " }";
    check(0 == pOpen(cfg.c_str(), (const char *) g_guid), std::string("Refused: ") + bad);
  }

  printf("\n%d passed, %d failed\n", g_passed, g_failed);
  return g_failed ? 1 : 0;
}
