// eventdata.cpp
//
// Event data templates, time expressions and weekday sets.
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

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <limits>

#include "astro.h"
#include "eventdata.h"

static std::string
lower(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

static std::string
trim(const std::string &s)
{
  size_t a = s.find_first_not_of(" \t");
  if (std::string::npos == a) {
    return "";
  }
  size_t b = s.find_last_not_of(" \t");
  return s.substr(a, b - a + 1);
}

static bool
toUtc(double t, struct tm *ptm)
{
  time_t tt = static_cast<time_t>(std::floor(t));
#ifdef _WIN32
  return (0 == gmtime_s(ptm, &tt));
#else
  return (nullptr != gmtime_r(&tt, ptm));
#endif
}

static bool
toLocal(double t, struct tm *ptm)
{
  time_t tt = static_cast<time_t>(std::floor(t));
#ifdef _WIN32
  return (0 == localtime_s(ptm, &tt));
#else
  return (nullptr != localtime_r(&tt, ptm));
#endif
}

///////////////////////////////////////////////////////////////////////////////
// Value formats
//

bool
parseValueFormat(const std::string &str, valueFormat &format)
{
  static const std::map<std::string, valueFormat> names = {
    { "u8", valueFormat::U8 },   { "i8", valueFormat::I8 },   { "u16", valueFormat::U16 }, { "i16", valueFormat::I16 },
    { "u32", valueFormat::U32 }, { "i32", valueFormat::I32 }, { "u64", valueFormat::U64 }, { "i64", valueFormat::I64 },
    { "f32", valueFormat::F32 }, { "f64", valueFormat::F64 }, { "str", valueFormat::STR },
  };
  auto it = names.find(lower(str));
  if (it == names.end()) {
    return false;
  }
  format = it->second;
  return true;
}

static void
putBig(uint64_t v, int bytes, std::vector<uint8_t> &out)
{
  for (int i = bytes - 1; i >= 0; i--) {
    out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
  }
}

// Rounded and limited to [lo, hi]
static double
clampRound(double v, double lo, double hi)
{
  if (std::isnan(v)) {
    return 0;
  }
  v = std::round(v);
  return std::max(lo, std::min(hi, v));
}

void
encodeValue(double value, valueFormat format, std::vector<uint8_t> &out)
{
  switch (format) {
    case valueFormat::U8:
      out.push_back(static_cast<uint8_t>(clampRound(value, 0, 255)));
      break;
    case valueFormat::I8:
      out.push_back(static_cast<uint8_t>(static_cast<int8_t>(clampRound(value, -128, 127))));
      break;
    case valueFormat::U16:
      putBig(static_cast<uint64_t>(clampRound(value, 0, 65535)), 2, out);
      break;
    case valueFormat::I16:
      putBig(static_cast<uint16_t>(static_cast<int16_t>(clampRound(value, -32768, 32767))), 2, out);
      break;
    case valueFormat::U32:
      putBig(static_cast<uint64_t>(clampRound(value, 0, 4294967295.0)), 4, out);
      break;
    case valueFormat::I32:
      putBig(static_cast<uint32_t>(static_cast<int32_t>(clampRound(value, -2147483648.0, 2147483647.0))), 4, out);
      break;
    case valueFormat::U64:
      putBig(static_cast<uint64_t>(clampRound(value, 0, 18446744073709549568.0)), 8, out);
      break;
    case valueFormat::I64:
      putBig(static_cast<uint64_t>(static_cast<int64_t>(clampRound(value, -9223372036854775808.0, 9223372036854774784.0))),
             8,
             out);
      break;
    case valueFormat::F32: {
      float f = static_cast<float>(value);
      uint32_t u;
      memcpy(&u, &f, 4);
      putBig(u, 4, out);
      break;
    }
    case valueFormat::F64: {
      uint64_t u;
      memcpy(&u, &value, 8);
      putBig(u, 8, out);
      break;
    }
    case valueFormat::STR: {
      char buf[40];
      if (value == std::floor(value) && std::fabs(value) < 1e15) {
        snprintf(buf, sizeof(buf), "%.0f", value);
      }
      else {
        snprintf(buf, sizeof(buf), "%.6g", value);
      }
      out.insert(out.end(), buf, buf + strlen(buf));
      break;
    }
  }
}

bool
decodeValue(const uint8_t *p, size_t size, valueFormat format, double &value)
{
  auto big = [&](int n, uint64_t &v) {
    if (size < static_cast<size_t>(n)) {
      return false;
    }
    v = 0;
    for (int i = 0; i < n; i++) {
      v = (v << 8) | p[i];
    }
    return true;
  };
  uint64_t v;
  switch (format) {
    case valueFormat::U8:
      if (!big(1, v)) return false;
      value = static_cast<double>(v);
      return true;
    case valueFormat::I8:
      if (!big(1, v)) return false;
      value = static_cast<int8_t>(v);
      return true;
    case valueFormat::U16:
      if (!big(2, v)) return false;
      value = static_cast<double>(v);
      return true;
    case valueFormat::I16:
      if (!big(2, v)) return false;
      value = static_cast<int16_t>(v);
      return true;
    case valueFormat::U32:
      if (!big(4, v)) return false;
      value = static_cast<double>(v);
      return true;
    case valueFormat::I32:
      if (!big(4, v)) return false;
      value = static_cast<int32_t>(v);
      return true;
    case valueFormat::U64:
      if (!big(8, v)) return false;
      value = static_cast<double>(v);
      return true;
    case valueFormat::I64:
      if (!big(8, v)) return false;
      value = static_cast<double>(static_cast<int64_t>(v));
      return true;
    case valueFormat::F32: {
      if (!big(4, v)) return false;
      uint32_t u = static_cast<uint32_t>(v);
      float f;
      memcpy(&f, &u, 4);
      value = f;
      return true;
    }
    case valueFormat::F64: {
      if (!big(8, v)) return false;
      memcpy(&value, &v, 8);
      return true;
    }
    case valueFormat::STR: {
      std::string s(reinterpret_cast<const char *>(p), size);
      try {
        value = std::stod(s);
        return true;
      }
      catch (...) {
        return false;
      }
    }
  }
  return false;
}

///////////////////////////////////////////////////////////////////////////////
// VSCP date and time
//

void
vscpDateTime(double t, std::vector<uint8_t> &out)
{
  struct tm g;
  memset(&g, 0, sizeof(g));
  toUtc(t, &g);
  uint64_t v = (static_cast<uint64_t>(g.tm_year + 1900) & 0xFFF) << 26;
  v |= static_cast<uint64_t>((g.tm_mon + 1) & 0x0F) << 22;
  v |= static_cast<uint64_t>(g.tm_mday & 0x1F) << 17;
  v |= static_cast<uint64_t>(g.tm_hour & 0x1F) << 12;
  v |= static_cast<uint64_t>(g.tm_min & 0x3F) << 6;
  v |= static_cast<uint64_t>(std::min(g.tm_sec, 59) & 0x3F);
  putBig(v, 5, out);
}

void
vscpDate(double t, std::vector<uint8_t> &out)
{
  struct tm g;
  memset(&g, 0, sizeof(g));
  toUtc(t, &g);
  int year = g.tm_year + 1900;
  out.push_back(static_cast<uint8_t>(year / 100));
  out.push_back(static_cast<uint8_t>(year % 100));
  out.push_back(static_cast<uint8_t>(g.tm_mon + 1));
  out.push_back(static_cast<uint8_t>(g.tm_mday));
}

void
vscpTime(double t, std::vector<uint8_t> &out)
{
  struct tm g;
  memset(&g, 0, sizeof(g));
  toUtc(t, &g);
  int ms = static_cast<int>((t - std::floor(t)) * 1000.0);
  out.push_back(static_cast<uint8_t>(g.tm_hour));
  out.push_back(static_cast<uint8_t>(g.tm_min));
  out.push_back(static_cast<uint8_t>(g.tm_sec));
  out.push_back(static_cast<uint8_t>((ms >> 8) & 0xFF));
  out.push_back(static_cast<uint8_t>(ms & 0xFF));
}

///////////////////////////////////////////////////////////////////////////////
// Template values
//

const std::vector<std::string> &
templateValueNames(void)
{
  static const std::vector<std::string> names = {
    "index",          "zone",          "subzone",         "counter",           "year",        "month",
    "day",            "hour",          "minute",          "second",            "weekday",     "yearday",
    "utc-year",       "utc-month",     "utc-day",         "utc-hour",          "utc-minute",  "utc-second",
    "unixtime",       "sun-elevation", "sun-azimuth",     "sun-declination",   "is-day",      "moon-elevation",
    "moon-azimuth",   "moon-illumination", "moon-phase",  "moon-age",          "moon-distance", "latitude",
    "longitude",
  };
  return names;
}

bool
CDataTemplate::value(const std::string &name, const templateContext &ctx, double &v)
{
  struct tm l, g;
  memset(&l, 0, sizeof(l));
  memset(&g, 0, sizeof(g));
  toLocal(ctx.time, &l);
  toUtc(ctx.time, &g);

  if ("index" == name) v = ctx.index;
  else if ("zone" == name) v = ctx.zone;
  else if ("subzone" == name) v = ctx.subzone;
  else if ("counter" == name) v = static_cast<double>(ctx.counter);
  else if ("year" == name) v = l.tm_year + 1900;
  else if ("month" == name) v = l.tm_mon + 1;
  else if ("day" == name) v = l.tm_mday;
  else if ("hour" == name) v = l.tm_hour;
  else if ("minute" == name) v = l.tm_min;
  else if ("second" == name) v = l.tm_sec;
  else if ("weekday" == name) v = (l.tm_wday + 6) % 7; // VSCP: 0 Monday ... 6 Sunday
  else if ("yearday" == name) v = l.tm_yday + 1;
  else if ("utc-year" == name) v = g.tm_year + 1900;
  else if ("utc-month" == name) v = g.tm_mon + 1;
  else if ("utc-day" == name) v = g.tm_mday;
  else if ("utc-hour" == name) v = g.tm_hour;
  else if ("utc-minute" == name) v = g.tm_min;
  else if ("utc-second" == name) v = g.tm_sec;
  else if ("unixtime" == name) v = std::floor(ctx.time);
  else if ("latitude" == name) v = ctx.latitude;
  else if ("longitude" == name) v = ctx.longitude;
  else if (0 == name.compare(0, 4, "sun-") || "is-day" == name) {
    sunPosition p = sunGetPosition(ctx.time, ctx.latitude, ctx.longitude);
    if ("sun-elevation" == name) v = p.elevation;
    else if ("sun-azimuth" == name) v = p.azimuth;
    else if ("sun-declination" == name) v = p.declination;
    else if ("is-day" == name) v = (p.elevation >= SUN_ALT_SUNRISE) ? 1 : 0;
    else return false;
  }
  else if (0 == name.compare(0, 5, "moon-")) {
    moonPosition p = moonGetPosition(ctx.time, ctx.latitude, ctx.longitude);
    if ("moon-elevation" == name) v = p.elevation;
    else if ("moon-azimuth" == name) v = p.azimuth;
    else if ("moon-illumination" == name) v = p.illumination * 100.0;
    else if ("moon-phase" == name) v = std::fmod(std::floor(p.phase * 8.0 + 0.5), 8.0); // 0 new ... 4 full ... 7
    else if ("moon-age" == name) v = p.phase * 29.530589;
    else if ("moon-distance" == name) v = p.distance;
    else return false;
  }
  else {
    return false;
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// CDataTemplate::parseToken
//
// {name}, {name:format}, {name*scale:format}, {var:name[:format]},
// {random}, {random:lo-hi[:format]}, {datetime}, {date}, {time},
// {text:any text}
//

bool
CDataTemplate::parseToken(const std::string &token, item &it, std::string &err)
{
  it.bFormatSet = false;
  it.format     = valueFormat::U8;
  it.scale      = 1.0;
  it.lo         = 0;
  it.hi         = 255;

  std::string t = trim(token);
  if (0 == t.compare(0, 5, "text:")) {
    it.kind = itemKind::BYTES;
    it.bytes.assign(t.begin() + 5, t.end());
    return true;
  }

  // Split on ':'
  std::vector<std::string> parts;
  size_t start = 0;
  while (true) {
    size_t p = t.find(':', start);
    parts.push_back(trim(t.substr(start, (std::string::npos == p) ? std::string::npos : p - start)));
    if (std::string::npos == p) {
      break;
    }
    start = p + 1;
  }

  std::string name = lower(parts[0]);
  size_t next      = 1;

  if ("datetime" == name || "date" == name || "time" == name) {
    it.kind = ("datetime" == name) ? itemKind::DATETIME : (("date" == name) ? itemKind::DATE : itemKind::TIME);
    if (parts.size() > 1) {
      err = "{" + name + "} takes no format";
      return false;
    }
    return true;
  }

  if ("var" == name) {
    if (parts.size() < 2 || parts[1].empty()) {
      err = "{var:name} needs a variable name";
      return false;
    }
    it.kind = itemKind::VARIABLE;
    it.name = parts[1];
    next    = 2;
  }
  else if ("random" == name) {
    it.kind = itemKind::RANDOM;
    if ((parts.size() > 1) && (std::string::npos != parts[1].find('-', 1))) {
      size_t dash = parts[1].find('-', 1);
      try {
        it.lo = std::stod(parts[1].substr(0, dash));
        it.hi = std::stod(parts[1].substr(dash + 1));
      }
      catch (...) {
        err = "{random:lo-hi} needs two numbers";
        return false;
      }
      if (it.hi < it.lo) {
        std::swap(it.lo, it.hi);
      }
      next = 2;
    }
  }
  else {
    // name*scale
    size_t star = name.find('*');
    if (std::string::npos != star) {
      try {
        it.scale = std::stod(name.substr(star + 1));
      }
      catch (...) {
        err = "bad scale in {" + token + "}";
        return false;
      }
      name = trim(name.substr(0, star));
    }
    const std::vector<std::string> &names = templateValueNames();
    if (std::find(names.begin(), names.end(), name) == names.end()) {
      err = "unknown value {" + name + "}";
      return false;
    }
    it.kind = itemKind::VALUE;
    it.name = name;
  }

  if (parts.size() > next) {
    if (!parseValueFormat(parts[next], it.format)) {
      err = "unknown format '" + parts[next] + "' in {" + token + "} (u8, i8, u16, i16, u32, i32, u64, i64, f32, f64, str)";
      return false;
    }
    it.bFormatSet = true;
    next++;
  }
  if (parts.size() > next) {
    err = "too many parts in {" + token + "}";
    return false;
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// CDataTemplate::parse
//

bool
CDataTemplate::parse(const json &j, std::string &err)
{
  m_items.clear();

  json arr = j;
  if (j.is_string()) {
    arr = json::array({ j });
  }
  if (!arr.is_array()) {
    err = "'data' must be an array of numbers and strings";
    return false;
  }

  for (const json &e : arr) {
    item it;
    it.bFormatSet = false;
    it.format     = valueFormat::U8;
    it.scale      = 1;
    it.lo         = 0;
    it.hi         = 255;
    if (e.is_number()) {
      double d = e.get<double>();
      if ((d < 0) || (d > 255) || (d != std::floor(d))) {
        err = "data bytes must be 0-255 (" + e.dump() + ")";
        return false;
      }
      it.kind = itemKind::BYTES;
      it.bytes.push_back(static_cast<uint8_t>(d));
    }
    else if (e.is_string()) {
      std::string s = e.get<std::string>();
      // In text ("T={var:t} C") a value without a format is written as text;
      // alone ("{hour}") as a byte
      bool bInText = !((s.size() > 1) && ('{' == s[0]) && (s.find('{', 1) == std::string::npos) &&
                       (s.find('}') == s.size() - 1));
      // Text with {tokens} in it: split into text and tokens
      size_t pos = 0;
      while (pos < s.length()) {
        size_t open = s.find('{', pos);
        if (std::string::npos == open) {
          item txt = it;
          txt.kind = itemKind::BYTES;
          txt.bytes.assign(s.begin() + static_cast<long>(pos), s.end());
          m_items.push_back(txt);
          break;
        }
        if (open > pos) {
          item txt = it;
          txt.kind = itemKind::BYTES;
          txt.bytes.assign(s.begin() + static_cast<long>(pos), s.begin() + static_cast<long>(open));
          m_items.push_back(txt);
        }
        size_t close = s.find('}', open);
        if (std::string::npos == close) {
          err = "missing '}' in \"" + s + "\"";
          return false;
        }
        item tok = it;
        if (!parseToken(s.substr(open + 1, close - open - 1), tok, err)) {
          return false;
        }
        if (bInText && !tok.bFormatSet && ((itemKind::VALUE == tok.kind) || (itemKind::RANDOM == tok.kind))) {
          tok.format = valueFormat::STR;
        }
        m_items.push_back(tok);
        pos = close + 1;
      }
      continue;
    }
    else {
      err = "data items must be numbers or strings (" + e.dump() + ")";
      return false;
    }
    m_items.push_back(it);
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// CDataTemplate::expand
//

std::vector<uint8_t>
CDataTemplate::expand(const templateContext &ctx) const
{
  std::vector<uint8_t> out;
  for (const item &it : m_items) {
    switch (it.kind) {
      case itemKind::BYTES:
        out.insert(out.end(), it.bytes.begin(), it.bytes.end());
        break;
      case itemKind::DATETIME:
        vscpDateTime(ctx.time, out);
        break;
      case itemKind::DATE:
        vscpDate(ctx.time, out);
        break;
      case itemKind::TIME:
        vscpTime(ctx.time, out);
        break;
      case itemKind::VALUE: {
        double v = 0;
        value(it.name, ctx, v);
        encodeValue(v * it.scale, it.format, out);
        break;
      }
      case itemKind::RANDOM: {
        double v = it.lo;
        if (nullptr != ctx.pRandom) {
          if ((it.lo == std::floor(it.lo)) && (it.hi == std::floor(it.hi)) &&
              (!it.bFormatSet || ((it.format != valueFormat::F32) && (it.format != valueFormat::F64)))) {
            std::uniform_int_distribution<long long> dist(static_cast<long long>(it.lo), static_cast<long long>(it.hi));
            v = static_cast<double>(dist(*ctx.pRandom));
          }
          else {
            std::uniform_real_distribution<double> dist(it.lo, it.hi);
            v = dist(*ctx.pRandom);
          }
        }
        encodeValue(v, it.format, out);
        break;
      }
      case itemKind::VARIABLE: {
        json jv;
        if (nullptr != ctx.pVariables) {
          auto f = ctx.pVariables->find(it.name);
          if (f != ctx.pVariables->end()) {
            jv = f->second;
          }
        }
        if (jv.is_string()) {
          std::string s = jv.get<std::string>();
          if (it.bFormatSet && (it.format != valueFormat::STR)) {
            double d = 0;
            try {
              d = std::stod(s);
            }
            catch (...) {
            }
            encodeValue(d, it.format, out);
          }
          else {
            out.insert(out.end(), s.begin(), s.end());
          }
        }
        else if (jv.is_number()) {
          encodeValue(jv.get<double>(), it.format, out);
        }
        else if (jv.is_boolean()) {
          encodeValue(jv.get<bool>() ? 1 : 0, it.format, out);
        }
        else if (jv.is_array()) {
          // A byte array
          for (const json &b : jv) {
            if (b.is_number()) {
              out.push_back(static_cast<uint8_t>(clampRound(b.get<double>(), 0, 255)));
            }
          }
        }
        else {
          encodeValue(0, it.format, out);
        }
        break;
      }
    }
  }
  return out;
}

///////////////////////////////////////////////////////////////////////////////
// Time expressions
//

// "30m", "1h15m", "90s", "2.5h", "00:45", "1:30:00"; no sign
static bool
parseDuration(const std::string &str, double &seconds)
{
  std::string s = trim(str);
  if (s.empty()) {
    return false;
  }
  if (std::string::npos != s.find(':')) {
    int h = 0, m = 0, sec = 0;
    int n = sscanf(s.c_str(), "%d:%d:%d", &h, &m, &sec);
    if ((n < 2) || (h < 0) || (m < 0) || (m > 59) || (sec < 0) || (sec > 59)) {
      return false;
    }
    seconds = h * 3600.0 + m * 60.0 + sec;
    return true;
  }
  seconds    = 0;
  size_t pos = 0;
  bool bAny  = false;
  while (pos < s.length()) {
    size_t used = 0;
    double v;
    try {
      v = std::stod(s.substr(pos), &used);
    }
    catch (...) {
      return false;
    }
    pos += used;
    if (pos >= s.length()) {
      return false; // A unit is needed
    }
    char unit = static_cast<char>(std::tolower(static_cast<unsigned char>(s[pos++])));
    if ('h' == unit) seconds += v * 3600.0;
    else if ('m' == unit) seconds += v * 60.0;
    else if ('s' == unit) seconds += v;
    else return false;
    bAny = true;
  }
  return bAny;
}

bool
parseOffset(const json &j, double &seconds)
{
  if (j.is_number()) {
    seconds = j.get<double>() * 60.0;
    return true;
  }
  if (!j.is_string()) {
    return false;
  }
  std::string s = trim(j.get<std::string>());
  double sign   = 1;
  if (!s.empty() && ('-' == s[0] || '+' == s[0])) {
    sign = ('-' == s[0]) ? -1 : 1;
    s    = s.substr(1);
  }
  // A bare number is minutes
  try {
    size_t used;
    double v = std::stod(s, &used);
    if (used == s.length()) {
      seconds = sign * v * 60.0;
      return true;
    }
  }
  catch (...) {
  }
  if (!parseDuration(s, seconds)) {
    return false;
  }
  seconds *= sign;
  return true;
}

bool
parseTimeExpr(const std::string &str,
              timeExpr &expr,
              const std::function<bool(const std::string &)> &isEvent,
              std::string &err)
{
  std::string s = lower(trim(str));
  if (s.empty()) {
    err = "empty time";
    return false;
  }

  // A clock time
  if (isdigit(static_cast<unsigned char>(s[0]))) {
    int h = -1, m = -1, sec = 0;
    int n = sscanf(s.c_str(), "%d:%d:%d", &h, &m, &sec);
    if ((n < 2) || (h < 0) || (h > 23) || (m < 0) || (m > 59) || (sec < 0) || (sec > 59)) {
      err = "'" + str + "' is not a time (HH:MM or HH:MM:SS)";
      return false;
    }
    expr.bClock  = true;
    expr.seconds = h * 3600.0 + m * 60.0 + sec;
    expr.event.clear();
    return true;
  }

  // An event with an optional offset. Event names have '-' in them
  // ("sunset-twilight"), so the longest known name is used.
  std::string name;
  for (size_t len = s.length(); len > 0; len--) {
    std::string cand = s.substr(0, len);
    if (isEvent(cand) && ((len == s.length()) || ('+' == s[len]) || ('-' == s[len]))) {
      name = cand;
      break;
    }
  }
  if (name.empty()) {
    err = "'" + str + "' is not a time (HH:MM) or an event (sunrise, sunset-30m, ...)";
    return false;
  }
  expr.bClock  = false;
  expr.event   = name;
  expr.seconds = 0;
  std::string rest = s.substr(name.length());
  if (!rest.empty()) {
    double sign = ('-' == rest[0]) ? -1 : 1;
    double secs;
    if (!parseDuration(rest.substr(1), secs)) {
      err = "bad offset in '" + str + "' (for example sunset-30m, sunrise+1h15m, noon-00:45)";
      return false;
    }
    expr.seconds = sign * secs;
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// parseDays
//

static int
dayNumber(const std::string &name)
{
  static const char *days[] = { "sun", "mon", "tue", "wed", "thu", "fri", "sat" };
  std::string n = lower(trim(name));
  if (n.length() < 3) {
    return -1;
  }
  for (int i = 0; i < 7; i++) {
    if (0 == n.compare(0, 3, days[i])) {
      return i;
    }
  }
  return -1;
}

bool
parseDays(const json &j, uint8_t &days, std::string &err)
{
  std::vector<std::string> items;
  if (j.is_string()) {
    std::string s = j.get<std::string>();
    size_t start  = 0;
    while (true) {
      size_t p = s.find(',', start);
      items.push_back(trim(s.substr(start, (std::string::npos == p) ? std::string::npos : p - start)));
      if (std::string::npos == p) {
        break;
      }
      start = p + 1;
    }
  }
  else if (j.is_array()) {
    for (const json &e : j) {
      if (!e.is_string()) {
        err = "'days' must hold day names";
        return false;
      }
      items.push_back(e.get<std::string>());
    }
  }
  else {
    err = "'days' must be a string or an array of day names";
    return false;
  }

  days = 0;
  for (const std::string &raw : items) {
    std::string it = lower(trim(raw));
    if (it.empty()) {
      continue;
    }
    if ("all" == it || "daily" == it || "every day" == it) {
      days |= 0x7F;
    }
    else if ("weekdays" == it || "workdays" == it) {
      days |= 0x3E;
    }
    else if ("weekends" == it || "weekend" == it) {
      days |= 0x41;
    }
    else if (std::string::npos != it.find('-')) {
      size_t dash = it.find('-');
      int a = dayNumber(it.substr(0, dash)), b = dayNumber(it.substr(dash + 1));
      if ((a < 0) || (b < 0)) {
        err = "'" + raw + "' is not a range of days (mon-fri)";
        return false;
      }
      for (int d = a;; d = (d + 1) % 7) {
        days |= static_cast<uint8_t>(1 << d);
        if (d == b) {
          break;
        }
      }
    }
    else {
      int d = dayNumber(it);
      if (d < 0) {
        err = "'" + raw + "' is not a day";
        return false;
      }
      days |= static_cast<uint8_t>(1 << d);
    }
  }
  if (0 == days) {
    err = "'days' has no days";
    return false;
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// parseGuid
//

bool
parseGuid(const std::string &str, uint8_t *guid)
{
  std::string s;
  for (char c : str) {
    if (':' != c && ' ' != c) {
      s += c;
    }
  }
  if (32 != s.length()) {
    return false;
  }
  for (int i = 0; i < 16; i++) {
    unsigned v;
    if (1 != sscanf(s.substr(2 * i, 2).c_str(), "%2x", &v)) {
      return false;
    }
    guid[i] = static_cast<uint8_t>(v);
  }
  return true;
}
