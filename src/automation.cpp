// automation.cpp
//
// The automation driver: sun and moon events, schedules, events at intervals,
// positions, time broadcasts, a presence simulation and HLO commands.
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
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

#include <canal.h>
#include <vscp-class.h>
#include <vscp-type.h>
#include <vscp.h>

#include <spdlog/async.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include "automation.h"
#include "astro.h"
#include "eventdata.h"

// The driver's logger is the default spdlog logger of the library. When an
// instance is closed it is replaced by one without sinks, so a later
// instance in the same process can log and set up its own.
static void
releaseLogger(void)
{
  spdlog::drop("logger");
  spdlog::drop("vscpl2drv-automation-idle");
  spdlog::set_default_logger(std::make_shared<spdlog::logger>("vscpl2drv-automation-idle"));
}

// localtime that is safe with several threads
static bool
toLocal(time_t t, struct tm *ptm)
{
#ifdef _WIN32
  return (0 == localtime_s(ptm, &t));
#else
  return (nullptr != localtime_r(&t, ptm));
#endif
}

static bool
toUtc(time_t t, struct tm *ptm)
{
#ifdef _WIN32
  return (0 == gmtime_s(ptm, &t));
#else
  return (nullptr != gmtime_r(&t, ptm));
#endif
}

// Local time as text, for the log
static std::string
localTimeStr(double t, bool bDate = false)
{
  struct tm tmv;
  if (!toLocal(static_cast<time_t>(std::floor(t + 0.5)), &tmv)) {
    return "?";
  }
  char buf[40];
  strftime(buf, sizeof(buf), bDate ? "%Y-%m-%d %H:%M:%S" : "%H:%M:%S", &tmv);
  return buf;
}

// Days from 1970-01-01 to a date (proleptic Gregorian calendar)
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

// "2026-06-21T03:00:00Z" (UTC) to Unix time. False if it can not be read.
static bool
parseUtc(const std::string &str, double &t)
{
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
  int n = sscanf(str.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s);
  if (n < 3) {
    n = sscanf(str.c_str(), "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &s);
  }
  if ((n < 3) || (mo < 1) || (mo > 12) || (d < 1) || (d > 31) || (h < 0) || (h > 23) || (mi < 0) || (mi > 59) ||
      (s < 0) || (s > 60)) {
    return false;
  }
  t = static_cast<double>(daysFromCivil(y, mo, d) * 86400LL + h * 3600 + mi * 60 + s);
  return true;
}

// A number, also written as a string ("15.16")
static bool
readNumber(const json &j, const char *name, double &value)
{
  if (!j.contains(name)) {
    return false;
  }
  const json &v = j[name];
  if (v.is_number()) {
    value = v.get<double>();
    return true;
  }
  if (v.is_string()) {
    try {
      size_t pos;
      std::string s = v.get<std::string>();
      double d      = std::stod(s, &pos);
      if (pos == s.length()) {
        value = d;
        return true;
      }
    }
    catch (...) {
    }
  }
  spdlog::error("ReadConfig: '{}' must be a number. The default is used.", name);
  return false;
}

// A boolean, also written as "true"/"false"
static bool
readBool(const json &j, const char *name, bool &value)
{
  if (!j.contains(name)) {
    return false;
  }
  const json &v = j[name];
  if (v.is_boolean()) {
    value = v.get<bool>();
    return true;
  }
  if (v.is_string()) {
    std::string s = v.get<std::string>();
    if (("true" == s) || ("false" == s)) {
      value = ("true" == s);
      return true;
    }
  }
  spdlog::error("ReadConfig: '{}' must be true or false. The default is used.", name);
  return false;
}

static void
readByte(const json &j, const char *name, uint8_t &value)
{
  double d;
  if (readNumber(j, name, d)) {
    if ((d < 0) || (d > 255) || (d != std::floor(d))) {
      spdlog::error("ReadConfig: '{}' must be 0-255, is {}. {} is used.", name, d, value);
      return;
    }
    value = static_cast<uint8_t>(d);
  }
}

static int
logLevel(const std::string &str, int def)
{
  if (str.find("off") != std::string::npos) {
    return spdlog::level::off;
  }
  if (str.find("crit") != std::string::npos) {
    return spdlog::level::critical;
  }
  if (str.find("err") != std::string::npos) {
    return spdlog::level::err;
  }
  if (str.find("warn") != std::string::npos) {
    return spdlog::level::warn;
  }
  if (str.find("info") != std::string::npos) {
    return spdlog::level::info;
  }
  if (str.find("debug") != std::string::npos) {
    return spdlog::level::debug;
  }
  if (str.find("trace") != std::string::npos) {
    return spdlog::level::trace;
  }
  return def;
}

///////////////////////////////////////////////////////////////////////////////
// localDayStart / nextLocalDayStart
//

double
CAutomationDrv::localDayStart(double t)
{
  struct tm tmv;
  if (!toLocal(static_cast<time_t>(std::floor(t)), &tmv)) {
    return std::floor(t / 86400.0) * 86400.0;
  }
  tmv.tm_hour  = 0;
  tmv.tm_min   = 0;
  tmv.tm_sec   = 0;
  tmv.tm_isdst = -1;
  return static_cast<double>(mktime(&tmv));
}

double
CAutomationDrv::nextLocalDayStart(double t)
{
  struct tm tmv;
  if (!toLocal(static_cast<time_t>(std::floor(t)), &tmv)) {
    return std::floor(t / 86400.0) * 86400.0 + 86400.0;
  }
  tmv.tm_mday += 1;
  tmv.tm_hour  = 0;
  tmv.tm_min   = 0;
  tmv.tm_sec   = 0;
  tmv.tm_isdst = -1;
  return static_cast<double>(mktime(&tmv));
}

static std::string
lowerStr(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

// Local weekday of a time: 0 Sunday ... 6 Saturday
static int
localWeekday(double t)
{
  struct tm tmv;
  if (!toLocal(static_cast<time_t>(std::floor(t)), &tmv)) {
    return 0;
  }
  return tmv.tm_wday;
}

static uint16_t
readU16(const json &j, const char *name, uint16_t def, bool &bOk)
{
  if (!j.contains(name)) {
    return def;
  }
  if (!j[name].is_number_integer() || (j[name].get<long long>() < 0) || (j[name].get<long long>() > 65535)) {
    spdlog::error("ReadConfig: '{}' must be 0-65535.", name);
    bOk = false;
    return def;
  }
  return static_cast<uint16_t>(j[name].get<long long>());
}

static std::string
hhmmss(double seconds)
{
  long s = static_cast<long>(std::floor(std::fabs(seconds) + 0.5));
  return fmt::format("{}{}:{:02}:{:02}", seconds < 0 ? "-" : "", s / 3600, (s / 60) % 60, s % 60);
}

// The value of a measurement at the data coding byte (VSCP Level I coding)
static bool
decodeMeasurement(const uint8_t *p, size_t size, double &value)
{
  if (size < 2) {
    return false;
  }
  int coding = (p[0] >> 5) & 7;
  const uint8_t *d = p + 1;
  size_t n         = size - 1;
  switch (coding) {
    case 0: // Bits
    case 1: { // Byte
      uint64_t v = 0;
      for (size_t i = 0; i < n && i < 8; i++) {
        v = (v << 8) | d[i];
      }
      value = static_cast<double>(v);
      return true;
    }
    case 2: { // String
      std::string s(reinterpret_cast<const char *>(d), n);
      try {
        value = std::stod(s);
        return true;
      }
      catch (...) {
        return false;
      }
    }
    case 3: { // Signed integer
      int64_t v = (d[0] & 0x80) ? -1 : 0;
      for (size_t i = 0; i < n && i < 8; i++) {
        v = static_cast<int64_t>((static_cast<uint64_t>(v) << 8) | d[i]);
      }
      value = static_cast<double>(v);
      return true;
    }
    case 4: { // Normalized: exponent byte, then a signed integer
      if (n < 2) {
        return false;
      }
      int exp   = d[0] & 0x1F;
      int64_t v = (d[1] & 0x80) ? -1 : 0;
      for (size_t i = 1; i < n && i < 9; i++) {
        v = static_cast<int64_t>((static_cast<uint64_t>(v) << 8) | d[i]);
      }
      value = static_cast<double>(v) * std::pow(10.0, (d[0] & 0x80) ? -exp : exp);
      return true;
    }
    case 5: { // Float
      return decodeValue(d, n, valueFormat::F32, value);
    }
    default:
      return false;
  }
}

///////////////////////////////////////////////////////////////////////////////
// builtinDefs
//

const std::vector<builtinDef> &
CAutomationDrv::builtinDefs(void)
{
  static const std::vector<builtinDef> defs = {
    { "astronomical-sunrise-twilight", builtinKind::SUN_ALT, SUN_ALT_ASTRONOMICAL, true, 0,
      VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_ASTRONOMICAL_SUNRISE_TWILIGHT_START, false },
    { "nautical-sunrise-twilight", builtinKind::SUN_ALT, SUN_ALT_NAUTICAL, true, 0,
      VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_NAUTICAL_SUNRISE_TWILIGHT_START, false },
    { "sunrise-twilight", builtinKind::SUN_ALT, SUN_ALT_CIVIL, true, 0,
      VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_SUNRISE_TWILIGHT_START, true },
    { "sunrise", builtinKind::SUN_ALT, SUN_ALT_SUNRISE, true, 0,
      VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_SUNRISE, true },
    { "noon", builtinKind::SUN_NOON, 0, false, 0,
      VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_CALCULATED_NOON, true },
    { "sunset", builtinKind::SUN_ALT, SUN_ALT_SUNRISE, false, 0,
      VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_SUNSET, true },
    { "sunset-twilight", builtinKind::SUN_ALT, SUN_ALT_CIVIL, false, 0,
      VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_SUNSET_TWILIGHT_START, true },
    { "nautical-sunset-twilight", builtinKind::SUN_ALT, SUN_ALT_NAUTICAL, false, 0,
      VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_NAUTICAL_SUNSET_TWILIGHT_START, false },
    { "astronomical-sunset-twilight", builtinKind::SUN_ALT, SUN_ALT_ASTRONOMICAL, false, 0,
      VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_ASTRONOMICAL_SUNSET_TWILIGHT_START, false },
    { "moonrise", builtinKind::MOON_RISE, 0, true, 0, VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_RISING, false },
    { "moonset", builtinKind::MOON_SET, 0, false, 0, VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_FALLING, false },
    { "new-moon", builtinKind::MOON_PHASE, 0, false, 0, VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_UPDATED, false },
    { "first-quarter", builtinKind::MOON_PHASE, 0, false, 1, VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_UPDATED, false },
    { "full-moon", builtinKind::MOON_PHASE, 0, false, 2, VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_UPDATED, false },
    { "last-quarter", builtinKind::MOON_PHASE, 0, false, 3, VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_UPDATED, false },
  };
  return defs;
}

int
CAutomationDrv::builtinIndex(const std::string &name) const
{
  const std::vector<builtinDef> &defs = builtinDefs();
  for (size_t i = 0; i < defs.size(); i++) {
    if (name == defs[i].name) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

bool
CAutomationDrv::isEventName(const std::string &name) const
{
  return builtinIndex(name) >= 0;
}

///////////////////////////////////////////////////////////////////////////////
// Constructor / destructor
//

CAutomationDrv::CAutomationDrv(void)
{
  m_bDebug       = false;
  m_latitude     = 61.7441833; // Los, in the middle of Sweden
  m_longitude    = 15.1604167;
  m_index        = 0;
  m_zone         = 0;
  m_subzone      = 0;
  m_bStateAtStart = true;
  m_maxQueueSize = AUTOMATION_MAX_QUEUE;
  m_bHlo         = true;
  for (const builtinDef &def : builtinDefs()) {
    m_builtins.push_back({ def.bDefault, 0, def.vscpClass, def.vscpType });
  }

  m_sunPos  = { false, false, 300, VSCP_CLASS1_MEASUREMENT, 0, 1, 0, 0, false, 0 };
  m_moonPos = { false, true, 300, VSCP_CLASS1_MEASUREMENT, 2, 3, 0, 0, false, 0 };
  m_timeCast = { false, 60, true, false, false, false, 0, 0, 0, 0 };

  m_presence.bEnable  = false;
  m_presence.window   = { false, {}, {}, 0x7F };
  m_presence.onMin    = 20 * 60;
  m_presence.onMax    = 90 * 60;
  m_presence.offMin   = 10 * 60;
  m_presence.offMax   = 45 * 60;
  m_presence.vscpClass = VSCP_CLASS1_CONTROL;
  m_presence.onType   = VSCP_TYPE_CONTROL_TURNON;
  m_presence.offType  = VSCP_TYPE_CONTROL_TURNOFF;
  m_presence.bControl = false;
  m_presence.ctrlClass = VSCP_CLASS1_CONTROL;
  m_presence.ctrlOnType  = VSCP_TYPE_CONTROL_TURNON;
  m_presence.ctrlOffType = VSCP_TYPE_CONTROL_TURNOFF;
  m_presence.ctrlIndex   = -1;

  m_bSimClock = false;
  m_simStart  = 0;
  m_simSpeed  = 1;
  m_realStart = std::chrono::steady_clock::now();
  m_random.seed(std::random_device{}());

  m_bConsoleLogEnable = true;
  m_consoleLogLevel   = spdlog::level::info;
  m_consoleLogPattern = "[vscpl2drv-automation %c] [%^%l%$] %v";
  m_bFileLogEnable    = false;
  m_fileLogLevel      = spdlog::level::info;
  m_fileLogPattern    = "[vscpl2drv-automation %c] [%^%l%$] %v";
#ifdef _WIN32
  m_fileLogPath = "vscpl2drv-automation.log";
#else
  m_fileLogPath = "/var/log/vscp/vscpl2drv-automation.log";
#endif
  m_fileLogMaxSize  = 5242880;
  m_fileLogMaxFiles = 7;

  memset(m_guid, 0, sizeof(m_guid));

  m_loggedDay = 0;
  m_bQuit     = false;

  if (nullptr == spdlog::thread_pool()) {
    spdlog::init_thread_pool(8192, 1);
  }
}

CAutomationDrv::~CAutomationDrv(void)
{
  close();

  std::lock_guard<std::mutex> lock(m_mutexReceive);
  while (!m_receiveQueue.empty()) {
    vscpEvent *pEvent = m_receiveQueue.front();
    m_receiveQueue.pop_front();
    delete[] pEvent->pdata;
    delete pEvent;
  }
}

///////////////////////////////////////////////////////////////////////////////
// open / close
//

int
CAutomationDrv::open(const std::string &config, const uint8_t *pguid)
{
  if (nullptr != pguid) {
    memcpy(m_guid, pguid, 16);
  }

  int rv = loadConfig(config);
  if (VSCP_ERROR_SUCCESS != rv) {
    releaseLogger();
    return rv;
  }

  m_realStart = std::chrono::steady_clock::now();
  m_bQuit     = false;
  try {
    m_thread = std::thread(&CAutomationDrv::worker, this);
  }
  catch (...) {
    spdlog::critical("Unable to start the worker thread.");
    releaseLogger();
    return VSCP_ERROR_INIT_FAIL;
  }

  return VSCP_ERROR_SUCCESS;
}

void
CAutomationDrv::close(void)
{
  if (!m_thread.joinable()) {
    return;
  }

  {
    std::lock_guard<std::mutex> lock(m_mutexQuit);
    m_bQuit = true;
  }
  m_cvQuit.notify_all();
  m_thread.join();

  spdlog::info("Driver closed.");
  spdlog::default_logger()->flush();
  releaseLogger();
}

///////////////////////////////////////////////////////////////////////////////
// readUserEvent / readWindow
//

bool
CAutomationDrv::readUserEvent(const json &j, userEvent &ev, const std::string &what)
{
  bool bOk        = true;
  ev.name         = (j.contains("name") && j["name"].is_string()) ? j["name"].get<std::string>() : what;
  ev.bEnable      = true;
  readBool(j, "enable", ev.bEnable);
  if (!j.contains("class") || !j.contains("type")) {
    spdlog::critical("ReadConfig: {} '{}' needs a 'class' and a 'type'.", what, ev.name);
    return false;
  }
  ev.vscpClass = readU16(j, "class", 0, bOk);
  ev.vscpType  = readU16(j, "type", 0, bOk);
  ev.priority  = 3;
  uint8_t prio = 3;
  readByte(j, "priority", prio);
  if (prio > 7) {
    spdlog::error("ReadConfig: {} '{}': 'priority' must be 0-7.", what, ev.name);
    bOk = false;
  }
  ev.priority = prio & 7;
  ev.bOwnGuid = false;
  if (j.contains("guid")) {
    if (!j["guid"].is_string() || !parseGuid(j["guid"].get<std::string>(), ev.guid)) {
      spdlog::critical("ReadConfig: {} '{}': 'guid' must be 16 hex bytes (FF:FF:...:01).", what, ev.name);
      return false;
    }
    ev.bOwnGuid = true;
  }
  ev.index   = m_index;
  ev.zone    = m_zone;
  ev.subzone = m_subzone;
  readByte(j, "index", ev.index);
  readByte(j, "zone", ev.zone);
  readByte(j, "subzone", ev.subzone);
  std::string err;
  json data = j.contains("data") ? j["data"] : json::array({ "{index}", "{zone}", "{subzone}" });
  if (!ev.data.parse(data, err)) {
    spdlog::critical("ReadConfig: {} '{}': {}.", what, ev.name, err);
    return false;
  }
  ev.counter      = 0;
  ev.bTruncLogged = false;
  if (!bOk) {
    spdlog::critical("ReadConfig: {} '{}' has errors.", what, ev.name);
  }
  return bOk;
}

bool
CAutomationDrv::readWindow(const json &j, timeWindow &w, const std::string &what)
{
  std::string err;
  auto isEvent = [this](const std::string &n) { return isEventName(n); };
  w.bSet = false;
  w.days = 0x7F;
  if (j.contains("days") && !parseDays(j["days"], w.days, err)) {
    spdlog::critical("ReadConfig: {}: {}.", what, err);
    return false;
  }
  if (j.contains("from") || j.contains("to")) {
    if (!j.contains("from") || !j.contains("to") || !j["from"].is_string() || !j["to"].is_string()) {
      spdlog::critical("ReadConfig: {}: both 'from' and 'to' are needed.", what);
      return false;
    }
    if (!parseTimeExpr(j["from"].get<std::string>(), w.from, isEvent, err) ||
        !parseTimeExpr(j["to"].get<std::string>(), w.to, isEvent, err)) {
      spdlog::critical("ReadConfig: {}: {}.", what, err);
      return false;
    }
    w.bSet = true;
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// loadConfig
//

int
CAutomationDrv::loadConfig(const std::string &config)
{
  json j;

  // The configuration is a JSON string or the path to a JSON file
  std::string str = config;
  str.erase(0, str.find_first_not_of(" \t\r\n"));
  if (str.empty()) {
    spdlog::critical("No configuration given.");
    return VSCP_ERROR_PARAMETER;
  }
  try {
    if ('{' == str[0]) {
      j = json::parse(str);
    }
    else {
      std::ifstream in(str);
      if (!in.is_open()) {
        spdlog::critical("Can not open the configuration file '{}'.", str);
        return VSCP_ERROR_PARAMETER;
      }
      in >> j;
    }
  }
  catch (const std::exception &ex) {
    spdlog::critical("Failed to parse the JSON configuration: {}", ex.what());
    return VSCP_ERROR_PARSING;
  }
  if (!j.is_object()) {
    spdlog::critical("The configuration must be a JSON object.");
    return VSCP_ERROR_PARSING;
  }

  // Logging first, so the rest is logged where it should be
  if (j.contains("logging") && j["logging"].is_object()) {
    const json &jl = j["logging"];
    readBool(jl, "console-enable-log", m_bConsoleLogEnable);
    if (jl.contains("console-log-level") && jl["console-log-level"].is_string()) {
      m_consoleLogLevel = logLevel(jl["console-log-level"].get<std::string>(), m_consoleLogLevel);
    }
    if (jl.contains("console-pattern") && jl["console-pattern"].is_string()) {
      m_consoleLogPattern = jl["console-pattern"].get<std::string>();
    }
    readBool(jl, "file-enable-log", m_bFileLogEnable);
    if (jl.contains("file-log-level") && jl["file-log-level"].is_string()) {
      m_fileLogLevel = logLevel(jl["file-log-level"].get<std::string>(), m_fileLogLevel);
    }
    if (jl.contains("file-pattern") && jl["file-pattern"].is_string()) {
      m_fileLogPattern = jl["file-pattern"].get<std::string>();
    }
    if (jl.contains("file-path") && jl["file-path"].is_string()) {
      m_fileLogPath = jl["file-path"].get<std::string>();
    }
    double d;
    if (readNumber(jl, "file-max-size", d) && (d > 0)) {
      m_fileLogMaxSize = static_cast<size_t>(d);
    }
    if (readNumber(jl, "file-max-files", d) && (d > 0)) {
      m_fileLogMaxFiles = static_cast<size_t>(d);
    }
  }
  setupLogger();

  // "debug-enable" is the old name
  if (!readBool(j, "debug", m_bDebug)) {
    readBool(j, "debug-enable", m_bDebug);
  }
  if (m_bDebug) {
    spdlog::default_logger()->set_level(spdlog::level::debug);
  }

  // The place
  bool bLat = readNumber(j, "latitude", m_latitude);
  bool bLon = readNumber(j, "longitude", m_longitude);
  if (!bLat || !bLon) {
    spdlog::warn("ReadConfig: 'latitude' and 'longitude' should be set. Los, Sweden ({}, {}) is used.",
                 m_latitude,
                 m_longitude);
  }
  if ((m_latitude < -90.0) || (m_latitude > 90.0)) {
    spdlog::critical("ReadConfig: 'latitude' must be -90 to 90 degrees (north positive), is {}.", m_latitude);
    return VSCP_ERROR_PARAMETER;
  }
  if ((m_longitude < -180.0) || (m_longitude > 180.0)) {
    spdlog::critical("ReadConfig: 'longitude' must be -180 to 180 degrees (east positive), is {}.", m_longitude);
    return VSCP_ERROR_PARAMETER;
  }

  readByte(j, "index", m_index);
  readByte(j, "zone", m_zone);
  readByte(j, "subzone", m_subzone);
  readBool(j, "send-state-at-start", m_bStateAtStart);
  readBool(j, "hlo", m_bHlo);

  double d;
  if (readNumber(j, "max-queue-size", d) && (d >= 1)) {
    m_maxQueueSize = static_cast<size_t>(d);
  }
  if (readNumber(j, "random-seed", d)) {
    m_random.seed(static_cast<uint32_t>(d));
  }

  // The built-in events: "enable-sunrise" (the old "sunrise-enable" is also
  // read), "offsets" and "event-types"
  const std::vector<builtinDef> &defs = builtinDefs();
  for (size_t i = 0; i < defs.size(); i++) {
    bool b = m_builtins[i].bEnable;
    if (readBool(j, ("enable-" + std::string(defs[i].name)).c_str(), b) ||
        readBool(j, (std::string(defs[i].name) + "-enable").c_str(), b)) {
      m_builtins[i].bEnable = b;
    }
  }
  if (j.contains("offsets")) {
    if (!j["offsets"].is_object()) {
      spdlog::critical("ReadConfig: 'offsets' must be an object, for example {{ \"sunset\" : \"-30m\" }}.");
      return VSCP_ERROR_PARAMETER;
    }
    for (auto &it : j["offsets"].items()) {
      int idx = builtinIndex(it.key());
      double secs;
      if (idx < 0) {
        spdlog::critical("ReadConfig: 'offsets': '{}' is not an event.", it.key());
        return VSCP_ERROR_PARAMETER;
      }
      if (!parseOffset(it.value(), secs)) {
        spdlog::critical("ReadConfig: 'offsets': '{}' must be minutes or a time like -30m, 1h15m, -00:45.", it.key());
        return VSCP_ERROR_PARAMETER;
      }
      m_builtins[static_cast<size_t>(idx)].offset = secs;
    }
  }
  if (j.contains("event-types")) {
    if (!j["event-types"].is_object()) {
      spdlog::critical("ReadConfig: 'event-types' must be an object.");
      return VSCP_ERROR_PARAMETER;
    }
    for (auto &it : j["event-types"].items()) {
      int idx = builtinIndex(it.key());
      if (idx < 0 || !it.value().is_object()) {
        spdlog::critical("ReadConfig: 'event-types': '{}' is not an event with a class and a type.", it.key());
        return VSCP_ERROR_PARAMETER;
      }
      bool bOk = true;
      builtinCfg &b = m_builtins[static_cast<size_t>(idx)];
      b.vscpClass   = readU16(it.value(), "class", b.vscpClass, bOk);
      b.vscpType    = readU16(it.value(), "type", b.vscpType, bOk);
      if (!bOk) {
        return VSCP_ERROR_PARAMETER;
      }
    }
  }

  // The schedule
  if (j.contains("schedule")) {
    if (!j["schedule"].is_array()) {
      spdlog::critical("ReadConfig: 'schedule' must be an array.");
      return VSCP_ERROR_PARAMETER;
    }
    auto isEvent = [this](const std::string &n) { return isEventName(n); };
    for (const json &e : j["schedule"]) {
      scheduleEntry se;
      if (!e.is_object() || !readUserEvent(e, se.ev, "schedule")) {
        return VSCP_ERROR_PARAMETER;
      }
      std::string err;
      if (!e.contains("time") || !e["time"].is_string() ||
          !parseTimeExpr(e["time"].get<std::string>(), se.when, isEvent, err)) {
        spdlog::critical("ReadConfig: schedule '{}': {}.", se.ev.name, err.empty() ? "'time' is needed" : err);
        return VSCP_ERROR_PARAMETER;
      }
      se.days = 0x7F;
      if (e.contains("days") && !parseDays(e["days"], se.days, err)) {
        spdlog::critical("ReadConfig: schedule '{}': {}.", se.ev.name, err);
        return VSCP_ERROR_PARAMETER;
      }
      m_schedule.push_back(se);
    }
  }

  // Events at intervals
  if (j.contains("periodic")) {
    if (!j["periodic"].is_array()) {
      spdlog::critical("ReadConfig: 'periodic' must be an array.");
      return VSCP_ERROR_PARAMETER;
    }
    for (const json &e : j["periodic"]) {
      periodicEntry pe;
      if (!e.is_object() || !readUserEvent(e, pe.ev, "periodic")) {
        return VSCP_ERROR_PARAMETER;
      }
      double iv = 0;
      if (!readNumber(e, "interval", iv) || (iv < 0.1)) {
        spdlog::critical("ReadConfig: periodic '{}': 'interval' must be at least 0.1 seconds.", pe.ev.name);
        return VSCP_ERROR_PARAMETER;
      }
      pe.interval = iv;
      pe.bAlign   = false;
      readBool(e, "align", pe.bAlign);
      bool bAtStart = false;
      readBool(e, "at-start", bAtStart);
      pe.next = bAtStart ? -1 : 0; // Set when the worker starts
      if (!readWindow(e, pe.window, "periodic '" + pe.ev.name + "'")) {
        return VSCP_ERROR_PARAMETER;
      }
      m_periodic.push_back(pe);
    }
  }

  // The sun's and the moon's positions
  for (positionCfg *p : { &m_sunPos, &m_moonPos }) {
    const char *key = p->bMoon ? "moon-position" : "sun-position";
    if (!j.contains(key)) {
      continue;
    }
    const json &jp = j[key];
    if (!jp.is_object()) {
      spdlog::critical("ReadConfig: '{}' must be an object.", key);
      return VSCP_ERROR_PARAMETER;
    }
    p->bEnable = true;
    readBool(jp, "enable", p->bEnable);
    if (readNumber(jp, "interval", d)) {
      if (d < 1) {
        spdlog::critical("ReadConfig: '{}': 'interval' must be at least 1 second.", key);
        return VSCP_ERROR_PARAMETER;
      }
      p->interval = d;
    }
    bool bOk     = true;
    p->vscpClass = readU16(jp, "vscp-class", p->vscpClass, bOk);
    if ((VSCP_CLASS1_MEASUREMENT != p->vscpClass) && (VSCP_CLASS2_MEASUREMENT_FLOAT != p->vscpClass)) {
      spdlog::critical("ReadConfig: '{}': 'vscp-class' must be 10 (CLASS1.MEASUREMENT) or 1060 "
                       "(CLASS2.MEASUREMENT_FLOAT).",
                       key);
      return VSCP_ERROR_PARAMETER;
    }
    p->zone    = m_zone;
    p->subzone = m_subzone;
    readByte(jp, "elevation-index", p->elevationIndex);
    readByte(jp, "azimuth-index", p->azimuthIndex);
    readByte(jp, "zone", p->zone);
    readByte(jp, "subzone", p->subzone);
    readBool(jp, "only-above-horizon", p->bOnlyAbove);
    if ((VSCP_CLASS1_MEASUREMENT == p->vscpClass) && ((p->elevationIndex > 7) || (p->azimuthIndex > 7))) {
      spdlog::critical("ReadConfig: '{}': with CLASS1.MEASUREMENT the sensor indexes must be 0-7.", key);
      return VSCP_ERROR_PARAMETER;
    }
  }

  // Date and time events
  if (j.contains("time-broadcast")) {
    const json &jt = j["time-broadcast"];
    if (!jt.is_object()) {
      spdlog::critical("ReadConfig: 'time-broadcast' must be an object.");
      return VSCP_ERROR_PARAMETER;
    }
    m_timeCast.bEnable = true;
    readBool(jt, "enable", m_timeCast.bEnable);
    if (readNumber(jt, "interval", d)) {
      if (d < 1) {
        spdlog::critical("ReadConfig: 'time-broadcast': 'interval' must be at least 1 second.");
        return VSCP_ERROR_PARAMETER;
      }
      m_timeCast.interval = d;
    }
    if (jt.contains("events")) {
      m_timeCast.bDateTime = m_timeCast.bDate = m_timeCast.bTime = m_timeCast.bWeekday = false;
      if (!jt["events"].is_array()) {
        spdlog::critical("ReadConfig: 'time-broadcast': 'events' must be an array (datetime, date, time, weekday).");
        return VSCP_ERROR_PARAMETER;
      }
      for (const json &e : jt["events"]) {
        std::string s = e.is_string() ? lowerStr(e.get<std::string>()) : "";
        if ("datetime" == s) m_timeCast.bDateTime = true;
        else if ("date" == s) m_timeCast.bDate = true;
        else if ("time" == s) m_timeCast.bTime = true;
        else if ("weekday" == s) m_timeCast.bWeekday = true;
        else {
          spdlog::critical("ReadConfig: 'time-broadcast': '{}' is not datetime, date, time or weekday.", e.dump());
          return VSCP_ERROR_PARAMETER;
        }
      }
    }
    m_timeCast.index   = m_index;
    m_timeCast.zone    = m_zone;
    m_timeCast.subzone = m_subzone;
    readByte(jt, "index", m_timeCast.index);
    readByte(jt, "zone", m_timeCast.zone);
    readByte(jt, "subzone", m_timeCast.subzone);
  }

  // The presence simulation
  if (j.contains("presence-simulation")) {
    const json &jp = j["presence-simulation"];
    if (!jp.is_object()) {
      spdlog::critical("ReadConfig: 'presence-simulation' must be an object.");
      return VSCP_ERROR_PARAMETER;
    }
    readBool(jp, "enable", m_presence.bEnable);
    if (!readWindow(jp, m_presence.window, "presence-simulation")) {
      return VSCP_ERROR_PARAMETER;
    }
    if (!m_presence.window.bSet) {
      spdlog::critical("ReadConfig: 'presence-simulation' needs 'from' and 'to' (for example \"sunset-15m\" and "
                       "\"23:30\").");
      return VSCP_ERROR_PARAMETER;
    }
    for (const char *key : { "on-minutes", "off-minutes" }) {
      if (!jp.contains(key)) {
        continue;
      }
      const json &r = jp[key];
      if (!r.is_array() || (2 != r.size()) || !r[0].is_number() || !r[1].is_number() || (r[0].get<double>() <= 0) ||
          (r[1].get<double>() < r[0].get<double>())) {
        spdlog::critical("ReadConfig: 'presence-simulation': '{}' must be [shortest, longest] minutes.", key);
        return VSCP_ERROR_PARAMETER;
      }
      double lo = r[0].get<double>() * 60, hi = r[1].get<double>() * 60;
      if (0 == strcmp(key, "on-minutes")) {
        m_presence.onMin = lo;
        m_presence.onMax = hi;
      }
      else {
        m_presence.offMin = lo;
        m_presence.offMax = hi;
      }
    }
    bool bOk = true;
    m_presence.vscpClass = readU16(jp, "class", m_presence.vscpClass, bOk);
    m_presence.onType    = readU16(jp, "on-type", m_presence.onType, bOk);
    m_presence.offType   = readU16(jp, "off-type", m_presence.offType, bOk);
    if (!jp.contains("outputs") || !jp["outputs"].is_array() || jp["outputs"].empty()) {
      spdlog::critical("ReadConfig: 'presence-simulation' needs 'outputs': the lamps, as {{ \"index\" : 1, \"zone\" : "
                       "0, \"subzone\" : 0 }}.");
      return VSCP_ERROR_PARAMETER;
    }
    for (const json &o : jp["outputs"]) {
      presenceOutput po = { 0, m_zone, m_subzone, false, 0 };
      if (!o.is_object()) {
        spdlog::critical("ReadConfig: 'presence-simulation': each output is an object.");
        return VSCP_ERROR_PARAMETER;
      }
      readByte(o, "index", po.index);
      readByte(o, "zone", po.zone);
      readByte(o, "subzone", po.subzone);
      m_presence.outputs.push_back(po);
    }
    if (jp.contains("control")) {
      const json &jc = jp["control"];
      if (!jc.is_object()) {
        spdlog::critical("ReadConfig: 'presence-simulation': 'control' must be an object.");
        return VSCP_ERROR_PARAMETER;
      }
      m_presence.bControl    = true;
      m_presence.ctrlClass   = readU16(jc, "class", m_presence.ctrlClass, bOk);
      m_presence.ctrlOnType  = readU16(jc, "on-type", m_presence.ctrlOnType, bOk);
      m_presence.ctrlOffType = readU16(jc, "off-type", m_presence.ctrlOffType, bOk);
      if (jc.contains("index")) {
        uint8_t idx = 0;
        readByte(jc, "index", idx);
        m_presence.ctrlIndex = idx;
      }
    }
    if (!bOk) {
      return VSCP_ERROR_PARAMETER;
    }
  }

  // Variables
  if (j.contains("variables")) {
    if (!j["variables"].is_array()) {
      spdlog::critical("ReadConfig: 'variables' must be an array.");
      return VSCP_ERROR_PARAMETER;
    }
    for (const json &v : j["variables"]) {
      if (!v.is_object() || !v.contains("name") || !v["name"].is_string()) {
        spdlog::critical("ReadConfig: each variable needs a 'name'.");
        return VSCP_ERROR_PARAMETER;
      }
      variableCfg vc;
      vc.name       = v["name"].get<std::string>();
      vc.bFromEvent = false;
      m_variables[vc.name] = v.contains("value") ? v["value"] : json(0);
      if (v.contains("from-event")) {
        const json &fe = v["from-event"];
        bool bOk       = true;
        if (!fe.is_object() || !fe.contains("class") || !fe.contains("type")) {
          spdlog::critical("ReadConfig: variable '{}': 'from-event' needs 'class' and 'type'.", vc.name);
          return VSCP_ERROR_PARAMETER;
        }
        vc.bFromEvent = true;
        vc.vscpClass  = readU16(fe, "class", 0, bOk);
        vc.vscpType   = readU16(fe, "type", 0, bOk);
        vc.index      = -1;
        if (fe.contains("index")) {
          uint8_t idx = 0;
          readByte(fe, "index", idx);
          vc.index = idx;
        }
        double off = 0;
        readNumber(fe, "offset", off);
        vc.offset       = static_cast<size_t>(std::max(0.0, off));
        vc.bMeasurement = false;
        vc.format       = valueFormat::U8;
        std::string fmtName = (fe.contains("format") && fe["format"].is_string()) ? fe["format"].get<std::string>() : "u8";
        if ("measurement" == lowerStr(fmtName)) {
          vc.bMeasurement = true;
        }
        else if (!parseValueFormat(fmtName, vc.format)) {
          spdlog::critical("ReadConfig: variable '{}': 'format' must be u8, i8, u16, i16, u32, i32, u64, i64, f32, "
                           "f64, str or measurement.",
                           vc.name);
          return VSCP_ERROR_PARAMETER;
        }
        if (!bOk) {
          return VSCP_ERROR_PARAMETER;
        }
      }
      m_varCfg.push_back(vc);
    }
  }

  // A simulated clock, for testing
  if (j.contains("simulate-clock") && j["simulate-clock"].is_object()) {
    const json &jc = j["simulate-clock"];
    m_bSimClock    = true;
    m_simStart     = static_cast<double>(time(nullptr));
    if (jc.contains("start")) {
      if (jc["start"].is_number()) {
        m_simStart = jc["start"].get<double>();
      }
      else if (!jc["start"].is_string() || !parseUtc(jc["start"].get<std::string>(), m_simStart)) {
        spdlog::critical("ReadConfig: 'simulate-clock' 'start' must be a UTC time like 2026-06-21T00:00:00Z.");
        return VSCP_ERROR_PARAMETER;
      }
    }
    if (readNumber(jc, "speed", d)) {
      if (d <= 0) {
        spdlog::critical("ReadConfig: 'simulate-clock' 'speed' must be above zero.");
        return VSCP_ERROR_PARAMETER;
      }
      m_simSpeed = d;
    }
    spdlog::warn("The clock is simulated: it starts at {} (local time) and runs {} times faster.",
                 localTimeStr(m_simStart, true),
                 m_simSpeed);
  }

  std::string enabled;
  for (size_t i = 0; i < defs.size(); i++) {
    if (m_builtins[i].bEnable) {
      enabled += (enabled.empty() ? "" : ", ") + std::string(defs[i].name);
      if (0 != m_builtins[i].offset) {
        enabled += " " + std::string(m_builtins[i].offset > 0 ? "+" : "") + hhmmss(m_builtins[i].offset);
      }
    }
  }
  spdlog::info("Latitude {}, longitude {}. Events: {}. {} scheduled, {} periodic.",
               m_latitude,
               m_longitude,
               enabled.empty() ? "none" : enabled,
               m_schedule.size(),
               m_periodic.size());

  return VSCP_ERROR_SUCCESS;
}

///////////////////////////////////////////////////////////////////////////////
// eventTimes
//
// The times of a built-in event in a span (no offset)
//

std::vector<double>
CAutomationDrv::eventTimes(size_t def, double t0, double t1) const
{
  const builtinDef &d = builtinDefs()[def];
  switch (d.kind) {
    case builtinKind::SUN_ALT:
      return sunFindCrossings(t0, t1, m_latitude, m_longitude, d.altitude, d.bRising);
    case builtinKind::SUN_NOON:
      return sunFindNoons(t0, t1, m_latitude, m_longitude);
    case builtinKind::MOON_RISE:
      return moonFindRiseSet(t0, t1, m_latitude, m_longitude, true);
    case builtinKind::MOON_SET:
      return moonFindRiseSet(t0, t1, m_latitude, m_longitude, false);
    case builtinKind::MOON_PHASE:
      return moonFindPhase(t0, t1, d.quarter);
  }
  return {};
}

///////////////////////////////////////////////////////////////////////////////
// resolve
//
// The time of a time expression on a local day
//

std::optional<double>
CAutomationDrv::resolve(const timeExpr &expr, double dayStart)
{
  if (expr.bClock) {
    struct tm tmv;
    if (!toLocal(static_cast<time_t>(dayStart + 12 * 3600), &tmv)) {
      return std::nullopt;
    }
    int s        = static_cast<int>(expr.seconds);
    tmv.tm_hour  = s / 3600;
    tmv.tm_min   = (s / 60) % 60;
    tmv.tm_sec   = s % 60;
    tmv.tm_isdst = -1;
    return static_cast<double>(mktime(&tmv));
  }

  int idx = builtinIndex(expr.event);
  if (idx < 0) {
    return std::nullopt;
  }
  std::vector<double> times;
  auto it = m_plans.find(dayStart);
  if (it != m_plans.end()) {
    times = it->second.times[expr.event];
  }
  else {
    times = eventTimes(static_cast<size_t>(idx), dayStart, nextLocalDayStart(dayStart + 1));
  }
  if (times.empty()) {
    return std::nullopt;
  }
  return times[0] + expr.seconds;
}

std::optional<std::pair<double, double>>
CAutomationDrv::resolveWindow(const timeWindow &w, double dayStart)
{
  if (!w.bSet || !(w.days & (1 << localWeekday(dayStart + 12 * 3600)))) {
    return std::nullopt;
  }
  std::optional<double> from = resolve(w.from, dayStart);
  std::optional<double> to   = resolve(w.to, dayStart);
  if (from && to && (*to <= *from)) {
    // Past midnight: "to" on the next day
    to = resolve(w.to, nextLocalDayStart(dayStart + 1));
  }
  if (!from || !to || (*to <= *from)) {
    return std::nullopt;
  }
  return std::make_pair(*from, *to);
}

// In a window that started on the day of t or the day before. which: -1 the
// presence simulation, else a periodic entry.
bool
CAutomationDrv::inWindow(const timeWindow &w, int which, double t)
{
  if (!w.bSet) {
    return (0 != (w.days & (1 << localWeekday(t))));
  }
  double today     = localDayStart(t);
  double yesterday = localDayStart(today - 1);
  for (double ds : { yesterday, today }) {
    auto it = m_plans.find(ds);
    std::optional<std::pair<double, double>> win;
    if (it != m_plans.end()) {
      win = (which < 0) ? it->second.presence : it->second.windows[static_cast<size_t>(which)];
    }
    else {
      win = resolveWindow(w, ds);
    }
    if (win && (t >= win->first) && (t < win->second)) {
      return true;
    }
  }
  return false;
}

///////////////////////////////////////////////////////////////////////////////
// makePlan / ensurePlans / logDay
//

dayPlan
CAutomationDrv::makePlan(double dayStart)
{
  dayPlan plan;
  plan.start = dayStart;
  plan.end   = nextLocalDayStart(dayStart + 1);

  const std::vector<builtinDef> &defs = builtinDefs();
  for (size_t i = 0; i < defs.size(); i++) {
    std::vector<double> times = eventTimes(i, plan.start, plan.end);
    plan.times[defs[i].name]  = times;
    if (m_builtins[i].bEnable) {
      for (double t : times) {
        plan.events.push_back({ t + m_builtins[i].offset, 0, i });
      }
    }
  }

  // Store the plan's times first: the schedule uses them
  m_plans[dayStart] = plan;
  int wday          = localWeekday(dayStart + 12 * 3600);
  for (size_t i = 0; i < m_schedule.size(); i++) {
    const scheduleEntry &se = m_schedule[i];
    if (!se.ev.bEnable || !(se.days & (1 << wday))) {
      continue;
    }
    std::optional<double> t = resolve(se.when, dayStart);
    if (t) {
      plan.events.push_back({ *t, 1, i });
    }
  }

  std::sort(plan.events.begin(), plan.events.end(), [](const plannedEvent &a, const plannedEvent &b) {
    return a.time < b.time;
  });

  plan.presence = resolveWindow(m_presence.window, dayStart);
  for (const periodicEntry &pe : m_periodic) {
    plan.windows.push_back(resolveWindow(pe.window, dayStart));
  }
  return plan;
}

void
CAutomationDrv::ensurePlans(double t)
{
  double today     = localDayStart(t);
  double yesterday = localDayStart(today - 1);
  double tomorrow  = nextLocalDayStart(t);
  for (double ds : { yesterday, today, tomorrow }) {
    if (!m_plans.count(ds)) {
      dayPlan plan = makePlan(ds);
      m_plans[ds]  = plan;
    }
  }
  while (!m_plans.empty() && (m_plans.begin()->first < yesterday)) {
    m_plans.erase(m_plans.begin());
  }
  if (m_loggedDay != today) {
    m_loggedDay = today;
    logDay(m_plans[today]);
  }
}

void
CAutomationDrv::logDay(const dayPlan &plan)
{
  const std::vector<builtinDef> &defs = builtinDefs();
  std::string summary;
  for (size_t i = 0; i < defs.size(); i++) {
    auto it = plan.times.find(defs[i].name);
    if ((defs[i].kind == builtinKind::MOON_PHASE) && ((it == plan.times.end()) || it->second.empty())) {
      continue; // Phases only on their day
    }
    std::string when;
    if (it != plan.times.end()) {
      for (double t : it->second) {
        when += (when.empty() ? "" : " and ") + localTimeStr(t);
      }
    }
    summary += fmt::format("{}{} {}", summary.empty() ? "" : ", ", defs[i].name, when.empty() ? "none" : when);
  }

  double daylength = sunTimeAbove(plan.start, plan.end, m_latitude, m_longitude, SUN_ALT_SUNRISE);
  std::vector<double> noons = sunFindNoons(plan.start, plan.end, m_latitude, m_longitude);
  double maxAlt = noons.empty() ? 0 : sunGetPosition(noons[0], m_latitude, m_longitude).elevation;
  int dlh       = static_cast<int>(daylength / 3600.0);
  int dlm       = static_cast<int>(std::fmod(daylength, 3600.0) / 60.0);
  moonPosition mp = moonGetPosition(plan.start + 12 * 3600, m_latitude, m_longitude);
  spdlog::info("{}: {}. Day length {}:{:02}, sun at most {:.1f} degrees up, moon {:.0f}% lit.",
               localTimeStr(plan.start, true).substr(0, 10),
               summary,
               dlh,
               dlm,
               maxAlt,
               mp.illumination * 100.0);

  std::string sched;
  for (const plannedEvent &pe : plan.events) {
    if (1 == pe.kind) {
      sched += fmt::format("{}{} {}", sched.empty() ? "" : ", ", m_schedule[pe.item].ev.name, localTimeStr(pe.time));
    }
  }
  if (!sched.empty()) {
    spdlog::info("Scheduled today: {}.", sched);
  }
  if (plan.presence) {
    spdlog::info("Presence simulation window {} - {} ({}).",
                 localTimeStr(plan.presence->first),
                 localTimeStr(plan.presence->second),
                 m_presence.bEnable ? "on" : "off");
  }
}

///////////////////////////////////////////////////////////////////////////////
// Aligned times
//

// The next multiple of the interval from local midnight after t
static double
alignedNext(double t, double interval)
{
  double ds   = CAutomationDrv::localDayStart(t);
  double next = ds + (std::floor((t - ds) / interval + 1e-9) + 1) * interval;
  double nd   = CAutomationDrv::nextLocalDayStart(t);
  return (next > nd) ? nd : next;
}

///////////////////////////////////////////////////////////////////////////////
// worker
//

void
CAutomationDrv::worker(void)
{
  double start = now();
  ensurePlans(start);

  for (periodicEntry &pe : m_periodic) {
    if (pe.next < 0) {
      pe.next = start; // at-start
    }
    else {
      pe.next = pe.bAlign ? alignedNext(start, pe.interval) : start + pe.interval;
    }
  }
  m_sunPos.next   = alignedNext(start, m_sunPos.interval);
  m_moonPos.next  = alignedNext(start, m_moonPos.interval);
  m_timeCast.next = alignedNext(start, m_timeCast.interval);

  if (m_bStateAtStart) {
    sendState(start);
  }

  // A simulated clock is checked often, so events are sent close to their
  // (simulated) time
  const auto tick = m_bSimClock ? std::chrono::milliseconds(5) : std::chrono::milliseconds(100);

  // Events up to 'last' have been sent; at the start events at the start
  // time are sent (at-start periodic events), earlier ones are not
  double last = start - 1e-6;
  for (;;) {
    double n = now();
    doTick(last, n);
    last = n;

    std::unique_lock<std::mutex> lock(m_mutexQuit);
    if (m_cvQuit.wait_for(lock, tick, [this] {
          std::lock_guard<std::mutex> hl(m_mutexHost);
          return m_bQuit || !m_hostQueue.empty();
        })) {
      if (m_bQuit) {
        break;
      }
    }
  }
}

///////////////////////////////////////////////////////////////////////////////
// doTick
//

void
CAutomationDrv::doTick(double last, double n)
{
  ensurePlans(n);

  // Events from the host
  std::deque<hostEvent> host;
  {
    std::lock_guard<std::mutex> lock(m_mutexHost);
    host.swap(m_hostQueue);
  }
  for (const hostEvent &ev : host) {
    handleHostEvent(ev, n);
  }

  // Planned events that are due
  std::vector<plannedEvent> due;
  for (auto &it : m_plans) {
    for (const plannedEvent &pe : it.second.events) {
      if ((pe.time > last) && (pe.time <= n)) {
        due.push_back(pe);
      }
    }
  }
  std::sort(due.begin(), due.end(), [](const plannedEvent &a, const plannedEvent &b) { return a.time < b.time; });
  for (const plannedEvent &pe : due) {
    if (0 == pe.kind) {
      sendBuiltin(pe.item, pe.time);
    }
    else {
      scheduleEntry &se = m_schedule[pe.item];
      spdlog::info("Schedule '{}' ({})", se.ev.name, localTimeStr(pe.time, true));
      sendUser(se.ev, pe.time);
    }
  }

  // Events at intervals. After a long pause (a computer that slept) the
  // missed ones are skipped.
  for (size_t i = 0; i < m_periodic.size(); i++) {
    periodicEntry &pe = m_periodic[i];
    if (!pe.ev.bEnable) {
      continue;
    }
    if ((n - pe.next) > 10 * pe.interval) {
      spdlog::debug("Periodic '{}': {} intervals missed, skipped.", pe.ev.name, std::floor((n - pe.next) / pe.interval));
      pe.next = pe.bAlign ? alignedNext(n, pe.interval) : n + pe.interval;
    }
    while (pe.next <= n) {
      if (inWindow(pe.window, static_cast<int>(i), pe.next)) {
        sendUser(pe.ev, pe.next);
      }
      pe.next = pe.bAlign ? alignedNext(pe.next, pe.interval) : pe.next + pe.interval;
    }
  }

  // Positions and time
  for (positionCfg *p : { &m_sunPos, &m_moonPos }) {
    if (!p->bEnable) {
      continue;
    }
    if ((n - p->next) > 10 * p->interval) {
      p->next = alignedNext(n, p->interval);
    }
    while (p->next <= n) {
      sendPositions(*p, p->next);
      p->next = alignedNext(p->next, p->interval);
    }
  }
  if (m_timeCast.bEnable) {
    if ((n - m_timeCast.next) > 10 * m_timeCast.interval) {
      m_timeCast.next = alignedNext(n, m_timeCast.interval);
    }
    while (m_timeCast.next <= n) {
      sendTime(m_timeCast.next);
      m_timeCast.next = alignedNext(m_timeCast.next, m_timeCast.interval);
    }
  }

  doPresence(n);
}

///////////////////////////////////////////////////////////////////////////////
// sendEvent
//

void
CAutomationDrv::sendEvent(uint16_t vscpClass,
                          uint16_t vscpType,
                          uint8_t priority,
                          const uint8_t *guid,
                          const std::vector<uint8_t> &data,
                          double t)
{
  vscpEvent *pEvent = new vscpEvent;
  memset(pEvent, 0, sizeof(vscpEvent));
  pEvent->head       = static_cast<uint16_t>((priority & 7) << 5);
  pEvent->vscp_class = vscpClass;
  pEvent->vscp_type  = vscpType;
  memcpy(pEvent->GUID, (nullptr != guid) ? guid : m_guid, 16);

  // The time of the event (UTC)
  struct tm tmv;
  if (toUtc(static_cast<time_t>(std::floor(t)), &tmv)) {
    pEvent->year   = static_cast<uint16_t>(tmv.tm_year + 1900);
    pEvent->month  = static_cast<uint8_t>(tmv.tm_mon + 1);
    pEvent->day    = static_cast<uint8_t>(tmv.tm_mday);
    pEvent->hour   = static_cast<uint8_t>(tmv.tm_hour);
    pEvent->minute = static_cast<uint8_t>(tmv.tm_min);
    pEvent->second = static_cast<uint8_t>(tmv.tm_sec);
  }
  pEvent->timestamp = static_cast<uint32_t>(
    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());

  size_t size      = std::min<size_t>(data.size(), 512);
  pEvent->sizeData = static_cast<uint16_t>(size);
  if (size) {
    pEvent->pdata = new uint8_t[size];
    memcpy(pEvent->pdata, data.data(), size);
  }

  addToReceiveQueue(pEvent);
}

///////////////////////////////////////////////////////////////////////////////
// sendBuiltin
//

void
CAutomationDrv::sendBuiltin(size_t def, double t, bool bState)
{
  const builtinDef &d = builtinDefs()[def];
  const builtinCfg &c = m_builtins[def];
  std::vector<uint8_t> data = { m_index, m_zone, m_subzone };
  if (builtinKind::MOON_PHASE == d.kind) {
    data.push_back(static_cast<uint8_t>(d.quarter));
  }
  spdlog::info("{}{} ({})", bState ? "State at start: " : "", d.name, localTimeStr(t, true));
  sendEvent(c.vscpClass, c.vscpType, 3, nullptr, data, t);
}

///////////////////////////////////////////////////////////////////////////////
// sendUser
//

void
CAutomationDrv::sendUser(userEvent &ev, double t)
{
  templateContext ctx = { t, m_latitude, m_longitude, ev.index, ev.zone, ev.subzone, ev.counter, &m_variables, &m_random };
  std::vector<uint8_t> data = ev.data.expand(ctx);
  ev.counter++;

  // Level I classes carry at most 8 data bytes
  if ((ev.vscpClass < 512) && (data.size() > 8)) {
    if (!ev.bTruncLogged) {
      spdlog::warn("'{}': {} data bytes, a Level I class (below 512) carries 8: the rest is cut.", ev.name, data.size());
      ev.bTruncLogged = true;
    }
    data.resize(8);
  }
  spdlog::debug("'{}': class {} type {}, {} data bytes", ev.name, ev.vscpClass, ev.vscpType, data.size());
  sendEvent(ev.vscpClass, ev.vscpType, ev.priority, ev.bOwnGuid ? ev.guid : nullptr, data, t);
}

///////////////////////////////////////////////////////////////////////////////
// sendPositions
//

void
CAutomationDrv::sendPositions(positionCfg &cfg, double t)
{
  double elevation, azimuth;
  if (cfg.bMoon) {
    moonPosition p = moonGetPosition(t, m_latitude, m_longitude);
    elevation      = p.elevation;
    azimuth        = p.azimuth;
  }
  else {
    sunPosition p = sunGetPosition(t, m_latitude, m_longitude);
    elevation     = p.elevation;
    azimuth       = p.azimuth;
  }
  if (cfg.bOnlyAbove && (elevation < 0)) {
    return;
  }

  for (int i = 0; i < 2; i++) {
    double value  = (0 == i) ? elevation : azimuth;
    uint8_t index = (0 == i) ? cfg.elevationIndex : cfg.azimuthIndex;
    std::vector<uint8_t> data;
    uint16_t vscpClass = cfg.vscpClass;
    if (VSCP_CLASS1_MEASUREMENT == vscpClass) {
      // Float coding, unit 1 (degree), the sensor index
      data.push_back(static_cast<uint8_t>(0xA0 | (1 << 3) | (index & 7)));
      encodeValue(value, valueFormat::F32, data);
    }
    else {
      data = { index, cfg.zone, cfg.subzone, 1 };
      encodeValue(value, valueFormat::F64, data);
    }
    sendEvent(vscpClass, VSCP_TYPE_MEASUREMENT_ANGLE, 3, nullptr, data, t);
  }
}

///////////////////////////////////////////////////////////////////////////////
// sendTime
//

void
CAutomationDrv::sendTime(double t)
{
  std::vector<uint8_t> base = { m_timeCast.index, m_timeCast.zone, m_timeCast.subzone };
  if (m_timeCast.bDateTime) {
    std::vector<uint8_t> d = base;
    vscpDateTime(t, d);
    sendEvent(VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_DATETIME, 3, nullptr, d, t);
  }
  if (m_timeCast.bDate) {
    std::vector<uint8_t> d = base;
    vscpDate(t, d);
    sendEvent(VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_DATE, 3, nullptr, d, t);
  }
  if (m_timeCast.bTime) {
    std::vector<uint8_t> d = base;
    vscpTime(t, d);
    sendEvent(VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_TIME, 3, nullptr, d, t);
  }
  if (m_timeCast.bWeekday) {
    std::vector<uint8_t> d = base;
    d.push_back(static_cast<uint8_t>((localWeekday(t) + 6) % 7)); // 0 Monday
    sendEvent(VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_WEEKDAY, 3, nullptr, d, t);
  }
}

///////////////////////////////////////////////////////////////////////////////
// doPresence
//

void
CAutomationDrv::doPresence(double n)
{
  if (m_presence.outputs.empty()) {
    return;
  }
  bool bActive = m_presence.bEnable && inWindow(m_presence.window, -1, n);

  for (presenceOutput &o : m_presence.outputs) {
    std::vector<uint8_t> data = { o.index, o.zone, o.subzone };
    if (!bActive) {
      if (o.bOn) {
        o.bOn = false;
        spdlog::info("Presence simulation: off index {} (end)", o.index);
        sendEvent(m_presence.vscpClass, m_presence.offType, 3, nullptr, data, n);
      }
      o.next = 0;
      continue;
    }
    if (0 == o.next) {
      // Start the lamps at different times
      std::uniform_real_distribution<double> first(0, m_presence.offMax);
      o.next = n + first(m_random);
    }
    if (n >= o.next) {
      o.bOn = !o.bOn;
      std::uniform_real_distribution<double> len(o.bOn ? m_presence.onMin : m_presence.offMin,
                                                 o.bOn ? m_presence.onMax : m_presence.offMax);
      o.next = n + len(m_random);
      spdlog::info("Presence simulation: {} index {}", o.bOn ? "on" : "off", o.index);
      sendEvent(m_presence.vscpClass, o.bOn ? m_presence.onType : m_presence.offType, 3, nullptr, data, n);
    }
  }
}

///////////////////////////////////////////////////////////////////////////////
// sendState
//
// The latest sun event before now, so nodes know where the day is
//

void
CAutomationDrv::sendState(double n)
{
  const std::vector<builtinDef> &defs = builtinDefs();
  double best = -1;
  size_t def  = 0;
  for (auto &it : m_plans) {
    for (const plannedEvent &pe : it.second.events) {
      if ((0 == pe.kind) && (pe.time <= n) && (pe.time > best) &&
          ((builtinKind::SUN_ALT == defs[pe.item].kind) || (builtinKind::SUN_NOON == defs[pe.item].kind))) {
        best = pe.time;
        def  = pe.item;
      }
    }
  }
  if (best > 0) {
    sendBuiltin(def, best, true);
  }
}

///////////////////////////////////////////////////////////////////////////////
// eventFromHost / handleHostEvent
//

void
CAutomationDrv::eventFromHost(const vscpEvent *pEvent)
{
  hostEvent ev;
  ev.vscpClass = pEvent->vscp_class;
  ev.vscpType  = pEvent->vscp_type;
  memcpy(ev.guid, pEvent->GUID, 16);
  if (pEvent->pdata && pEvent->sizeData) {
    ev.data.assign(pEvent->pdata, pEvent->pdata + pEvent->sizeData);
  }
  {
    std::lock_guard<std::mutex> lock(m_mutexHost);
    if (m_hostQueue.size() > 1000) {
      return; // The worker is far behind: drop
    }
    m_hostQueue.push_back(ev);
  }
  m_cvQuit.notify_all();
}

void
CAutomationDrv::handleHostEvent(const hostEvent &ev, double n)
{
  // HLO commands to this driver
  if (m_bHlo && (VSCP_CLASS2_HLO == ev.vscpClass) && (VSCP2_TYPE_HLO_COMMAND == ev.vscpType)) {
    handleHlo(ev, n);
    return;
  }

  // Variables from events
  for (const variableCfg &vc : m_varCfg) {
    if (!vc.bFromEvent || (vc.vscpClass != ev.vscpClass) || (vc.vscpType != ev.vscpType)) {
      continue;
    }
    if ((vc.index >= 0) && (ev.data.empty() || (ev.data[0] != vc.index))) {
      continue;
    }
    if (vc.offset >= ev.data.size()) {
      continue;
    }
    const uint8_t *p = ev.data.data() + vc.offset;
    size_t size      = ev.data.size() - vc.offset;
    double v;
    bool bOk = vc.bMeasurement ? decodeMeasurement(p, size, v) : decodeValue(p, size, vc.format, v);
    if (vc.format == valueFormat::STR && !vc.bMeasurement) {
      m_variables[vc.name] = std::string(reinterpret_cast<const char *>(p), size);
      spdlog::debug("Variable '{}' = \"{}\" (from an event)", vc.name, m_variables[vc.name].get<std::string>());
    }
    else if (bOk) {
      m_variables[vc.name] = v;
      spdlog::debug("Variable '{}' = {} (from an event)", vc.name, v);
    }
  }

  // Presence simulation on and off
  if (m_presence.bControl && (ev.vscpClass == m_presence.ctrlClass) &&
      ((ev.vscpType == m_presence.ctrlOnType) || (ev.vscpType == m_presence.ctrlOffType)) &&
      ((m_presence.ctrlIndex < 0) || (!ev.data.empty() && (ev.data[0] == m_presence.ctrlIndex)))) {
    bool bOn = (ev.vscpType == m_presence.ctrlOnType);
    if (bOn != m_presence.bEnable) {
      m_presence.bEnable = bOn;
      spdlog::info("Presence simulation turned {} by an event.", bOn ? "on" : "off");
    }
  }
}

///////////////////////////////////////////////////////////////////////////////
// handleHlo
//
// CLASS2.HLO command: bytes 0-15 the GUID of the addressed node (this
// driver), byte 16 the type (0x20: JSON, not encrypted), then the JSON. The
// answer is a CLASS2.HLO response to the sender's GUID.
//

void
CAutomationDrv::handleHlo(const hostEvent &ev, double n)
{
  if ((ev.data.size() < 18) || (0 != memcmp(ev.data.data(), m_guid, 16))) {
    return; // Not to this driver
  }
  json reply;
  if (0x20 != ev.data[16]) {
    reply = { { "result", "error" }, { "error", "only unencrypted JSON (type byte 0x20) is understood" } };
  }
  else {
    std::string text(ev.data.begin() + 17, ev.data.end());
    while (!text.empty() && ('\0' == text.back())) {
      text.pop_back();
    }
    json cmd;
    try {
      cmd = json::parse(text);
    }
    catch (const std::exception &ex) {
      cmd = nullptr;
      reply = { { "result", "error" }, { "error", std::string("bad JSON: ") + ex.what() } };
    }
    if (!cmd.is_null()) {
      reply = hloCommand(cmd, n);
    }
  }

  std::string out = reply.dump();
  if (out.length() > HLO_MAX_PAYLOAD) {
    json small = { { "result", "error" }, { "error", "the answer is too long: ask for less" } };
    if (reply.contains("op")) {
      small["op"] = reply["op"];
    }
    out = small.dump();
  }
  std::vector<uint8_t> data(ev.guid, ev.guid + 16);
  data.push_back(0x20);
  data.insert(data.end(), out.begin(), out.end());
  spdlog::debug("HLO answer: {}", out);
  sendEvent(VSCP_CLASS2_HLO, VSCP2_TYPE_HLO_RESPONSE, 3, nullptr, data, n);
}

///////////////////////////////////////////////////////////////////////////////
// hloCommand
//

json
CAutomationDrv::hloCommand(const json &cmd, double n)
{
  json r;
  std::string op = (cmd.is_object() && cmd.contains("op") && cmd["op"].is_string()) ? cmd["op"].get<std::string>() : "";
  r["op"]        = op;
  r["result"]    = "ok";
  auto error     = [&r](const std::string &msg) {
    r["result"] = "error";
    r["error"]  = msg;
    return r;
  };
  auto round2 = [](double v) { return std::round(v * 100.0) / 100.0; };

  if ("help" == op || op.empty()) {
    if (op.empty()) {
      return error("no 'op': try {\"op\":\"help\"}");
    }
    r["ops"] = { "get-times", "get-position", "get-state", "get-schedule", "get-variables", "get-variable",
                 "set-variable", "presence", "send-state", "fire", "recalculate" };
    return r;
  }

  if ("get-times" == op) {
    double day = localDayStart(n);
    if (cmd.contains("date")) {
      double t;
      if (!cmd["date"].is_string() || !parseUtc(cmd["date"].get<std::string>(), t)) {
        return error("'date' must be YYYY-MM-DD");
      }
      day = localDayStart(t + 12 * 3600);
    }
    double end = nextLocalDayStart(day + 1);
    std::vector<std::string> names;
    if (cmd.contains("events") && cmd["events"].is_array()) {
      for (const json &e : cmd["events"]) {
        if (!e.is_string() || builtinIndex(e.get<std::string>()) < 0) {
          return error("unknown event " + e.dump());
        }
        names.push_back(e.get<std::string>());
      }
    }
    else {
      for (size_t i = 0; i < builtinDefs().size(); i++) {
        const builtinDef &d = builtinDefs()[i];
        if (m_builtins[i].bEnable || !strcmp(d.name, "sunrise") || !strcmp(d.name, "sunset") ||
            !strcmp(d.name, "noon")) {
          names.push_back(d.name);
        }
      }
    }
    r["date"] = localTimeStr(day, true).substr(0, 10);
    for (const std::string &name : names) {
      std::vector<double> times = eventTimes(static_cast<size_t>(builtinIndex(name)), day, end);
      if (times.empty()) {
        r[name] = nullptr;
      }
      else {
        r[name] = localTimeStr(times[0] + m_builtins[static_cast<size_t>(builtinIndex(name))].offset);
      }
    }
    double daylength = sunTimeAbove(day, end, m_latitude, m_longitude, SUN_ALT_SUNRISE);
    r["day-length"]  = hhmmss(daylength).substr(0, hhmmss(daylength).length() - 3);
    return r;
  }

  if ("get-position" == op) {
    sunPosition s  = sunGetPosition(n, m_latitude, m_longitude);
    moonPosition m = moonGetPosition(n, m_latitude, m_longitude);
    r["sun"]  = { { "elevation", round2(s.elevation) }, { "azimuth", round2(s.azimuth) } };
    r["moon"] = { { "elevation", round2(m.elevation) },
                  { "azimuth", round2(m.azimuth) },
                  { "illumination", std::round(m.illumination * 100.0) },
                  { "phase", round2(m.phase) } };
    return r;
  }

  if ("get-state" == op) {
    double e = sunGetPosition(n, m_latitude, m_longitude).elevation;
    std::string state = (e >= SUN_ALT_SUNRISE)        ? "day"
                        : (e >= SUN_ALT_CIVIL)        ? "civil-twilight"
                        : (e >= SUN_ALT_NAUTICAL)     ? "nautical-twilight"
                        : (e >= SUN_ALT_ASTRONOMICAL) ? "astronomical-twilight"
                                                      : "night";
    r["state"]         = state;
    r["sun-elevation"] = round2(e);
    r["rising"]        = sunGetPosition(n + 60, m_latitude, m_longitude).elevation > e;
    r["time"]          = localTimeStr(n, true);
    return r;
  }

  if ("get-schedule" == op) {
    json list = json::array();
    for (size_t i = 0; i < m_schedule.size(); i++) {
      double next = -1;
      for (auto &it : m_plans) {
        for (const plannedEvent &pe : it.second.events) {
          if ((1 == pe.kind) && (pe.item == i) && (pe.time > n) && ((next < 0) || (pe.time < next))) {
            next = pe.time;
          }
        }
      }
      list.push_back({ { "name", m_schedule[i].ev.name }, { "next", next < 0 ? json(nullptr) : json(localTimeStr(next, true)) } });
    }
    r["schedule"] = list;
    return r;
  }

  if ("get-variables" == op) {
    json vars = json::object();
    for (auto &it : m_variables) {
      vars[it.first] = it.second;
    }
    r["variables"] = vars;
    return r;
  }

  if ("get-variable" == op || "set-variable" == op) {
    if (!cmd.contains("name") || !cmd["name"].is_string()) {
      return error("'name' is needed");
    }
    std::string name = cmd["name"].get<std::string>();
    if ("set-variable" == op) {
      if (!cmd.contains("value") || !(cmd["value"].is_number() || cmd["value"].is_string() ||
                                      cmd["value"].is_boolean() || cmd["value"].is_array())) {
        return error("'value' must be a number, a string, true/false or an array of bytes");
      }
      m_variables[name] = cmd["value"];
      spdlog::info("Variable '{}' = {} (HLO)", name, cmd["value"].dump());
    }
    else if (!m_variables.count(name)) {
      return error("no variable '" + name + "'");
    }
    r["name"]  = name;
    r["value"] = m_variables[name];
    return r;
  }

  if ("presence" == op) {
    if (cmd.contains("enable")) {
      if (!cmd["enable"].is_boolean()) {
        return error("'enable' must be true or false");
      }
      if (m_presence.outputs.empty()) {
        return error("no presence simulation is configured");
      }
      m_presence.bEnable = cmd["enable"].get<bool>();
      spdlog::info("Presence simulation turned {} (HLO).", m_presence.bEnable ? "on" : "off");
    }
    r["enable"] = m_presence.bEnable;
    r["active"] = m_presence.bEnable && inWindow(m_presence.window, -1, n);
    return r;
  }

  if ("send-state" == op) {
    sendState(n);
    return r;
  }

  if ("fire" == op) {
    if (!cmd.contains("name") || !cmd["name"].is_string()) {
      return error("'name' is needed (a schedule or periodic entry)");
    }
    std::string name = cmd["name"].get<std::string>();
    for (scheduleEntry &se : m_schedule) {
      if (se.ev.name == name) {
        sendUser(se.ev, n);
        return r;
      }
    }
    for (periodicEntry &pe : m_periodic) {
      if (pe.ev.name == name) {
        sendUser(pe.ev, n);
        return r;
      }
    }
    return error("no schedule or periodic entry '" + name + "'");
  }

  if ("recalculate" == op) {
    m_plans.clear();
    m_loggedDay = 0;
    ensurePlans(n);
    return r;
  }

  return error("unknown op '" + op + "': try {\"op\":\"help\"}");
}

///////////////////////////////////////////////////////////////////////////////
// setupLogger
//

void
CAutomationDrv::setupLogger(void)
{
  std::vector<spdlog::sink_ptr> sinks;

  auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
  console_sink->set_level(m_bConsoleLogEnable ? static_cast<spdlog::level::level_enum>(m_consoleLogLevel)
                                              : spdlog::level::off);
  console_sink->set_pattern(m_consoleLogPattern);
  sinks.push_back(console_sink);

  // The file sink only when it is used: creating it creates the file
  if (m_bFileLogEnable) {
    try {
      auto file_sink =
        std::make_shared<spdlog::sinks::rotating_file_sink_mt>(m_fileLogPath, m_fileLogMaxSize, m_fileLogMaxFiles);
      file_sink->set_level(static_cast<spdlog::level::level_enum>(m_fileLogLevel));
      file_sink->set_pattern(m_fileLogPattern);
      sinks.push_back(file_sink);
    }
    catch (const std::exception &ex) {
      console_sink->set_level(spdlog::level::info);
      fprintf(stderr, "[vscpl2drv-automation] Can not open the log file '%s': %s\n", m_fileLogPath.c_str(), ex.what());
    }
  }

  auto logger = std::make_shared<spdlog::async_logger>("logger",
                                                       sinks.begin(),
                                                       sinks.end(),
                                                       spdlog::thread_pool(),
                                                       spdlog::async_overflow_policy::block);
  logger->set_level(spdlog::level::trace);
  spdlog::drop("logger");
  spdlog::register_logger(logger);
  spdlog::set_default_logger(logger);
  spdlog::flush_every(std::chrono::seconds(5));
}

///////////////////////////////////////////////////////////////////////////////
// now
//

double
CAutomationDrv::now(void)
{
  if (m_bSimClock) {
    double real = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_realStart).count();
    return m_simStart + real * m_simSpeed;
  }
  return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

///////////////////////////////////////////////////////////////////////////////
// addToReceiveQueue
//

void
CAutomationDrv::addToReceiveQueue(vscpEvent *pEvent)
{
  {
    std::lock_guard<std::mutex> lock(m_mutexReceive);
    if (m_receiveQueue.size() >= m_maxQueueSize) {
      spdlog::warn("The queue to the host is full ({} events): an event is dropped.", m_receiveQueue.size());
      delete[] pEvent->pdata;
      delete pEvent;
      return;
    }
    m_receiveQueue.push_back(pEvent);
  }
  m_cvReceive.notify_one();
}

///////////////////////////////////////////////////////////////////////////////
// readEvent
//

int
CAutomationDrv::readEvent(vscpEvent *pEvent, unsigned long timeout)
{
  std::unique_lock<std::mutex> lock(m_mutexReceive);
  if (!m_cvReceive.wait_for(lock, std::chrono::milliseconds(timeout), [this] { return !m_receiveQueue.empty(); })) {
    return CANAL_ERROR_TIMEOUT;
  }
  vscpEvent *pLocal = m_receiveQueue.front();
  m_receiveQueue.pop_front();
  lock.unlock();

  // The caller's event gets the data buffer
  *pEvent = *pLocal;
  delete pLocal;

  return CANAL_ERROR_SUCCESS;
}

