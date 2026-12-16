// automation.h
//
// The automation driver: sun and moon events for a place, events at set
// times and intervals with data that is filled in when they are sent, the
// positions of the sun and the moon, time broadcasts, a presence simulation,
// and HLO commands to ask and control the driver.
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

#ifndef VSCPL2DRV_AUTOMATION_AUTOMATION_H
#define VSCPL2DRV_AUTOMATION_AUTOMATION_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include <vscp.h>

#include "moontypes.h"

#include "eventdata.h"

using json = nlohmann::json;

// Default maximum number of events waiting to be read by the host
#define AUTOMATION_MAX_QUEUE 32000

// Largest HLO payload (512 data bytes less the GUID and the type byte)
#define HLO_MAX_PAYLOAD 495

// The kinds of built-in events
enum class builtinKind { SUN_ALT, SUN_NOON, MOON_RISE, MOON_SET, MOON_PHASE };

// A built-in sun or moon event
struct builtinDef {
  const char *name;   // Name in the log, the settings and time expressions
  builtinKind kind;
  double altitude;    // SUN_ALT: altitude of the sun's centre
  bool bRising;       // SUN_ALT: going up
  int quarter;        // MOON_PHASE: 0 new, 1 first quarter, 2 full, 3 last quarter
  uint16_t vscpClass; // Default class and type
  uint16_t vscpType;
  bool bDefault;      // Enabled when the configuration does not say
};

// How a built-in event is set up
struct builtinCfg {
  bool bEnable;
  double offset; // Seconds, added to the time
  uint16_t vscpClass;
  uint16_t vscpType;
};

// What a user event sends
struct userEvent {
  std::string name;
  bool bEnable;
  uint16_t vscpClass;
  uint16_t vscpType;
  uint8_t priority;
  bool bOwnGuid;
  uint8_t guid[16];
  uint8_t index;
  uint8_t zone;
  uint8_t subzone;
  CDataTemplate data;
  uint64_t counter;
  bool bTruncLogged;
};

// An event at a time of day
struct scheduleEntry {
  userEvent ev;
  timeExpr when;
  uint8_t days; // Bit 0 Sunday ... bit 6 Saturday
};

// A time window ("from" - "to") on some days
struct timeWindow {
  bool bSet;
  timeExpr from;
  timeExpr to;
  uint8_t days;
};

// An event at an interval
struct periodicEntry {
  userEvent ev;
  double interval; // Seconds
  bool bAlign;     // On multiples of the interval from midnight
  timeWindow window;
  double next;     // Next time (Unix time)
};

// The sun's or moon's position as measurement events
struct positionCfg {
  bool bEnable;
  bool bMoon;
  double interval;
  uint16_t vscpClass; // 10 (CLASS1.MEASUREMENT) or 1060 (CLASS2.MEASUREMENT_FLOAT)
  uint8_t elevationIndex;
  uint8_t azimuthIndex;
  uint8_t zone;
  uint8_t subzone;
  bool bOnlyAbove;
  double next;
};

// Date and time events
struct timeBroadcastCfg {
  bool bEnable;
  double interval;
  bool bDateTime, bDate, bTime, bWeekday;
  uint8_t index, zone, subzone;
  double next;
};

// A lamp of the presence simulation
struct presenceOutput {
  uint8_t index, zone, subzone;
  bool bOn;
  double next;
};

struct presenceCfg {
  bool bEnable;
  timeWindow window;
  double onMin, onMax, offMin, offMax; // Seconds
  uint16_t vscpClass;
  uint16_t onType, offType;
  std::vector<presenceOutput> outputs;
  // Events that turn the simulation on and off
  bool bControl;
  uint16_t ctrlClass, ctrlOnType, ctrlOffType;
  int ctrlIndex; // -1: any
};

// A variable for event data
struct variableCfg {
  std::string name;
  bool bFromEvent;
  uint16_t vscpClass;
  uint16_t vscpType;
  int index; // data byte 0 must be this (-1: any)
  size_t offset;
  bool bMeasurement; // Decode a measurement value at the offset
  valueFormat format;
};

// A planned event of a day
struct plannedEvent {
  double time;
  int kind;    // 0 built-in, 1 schedule
  size_t item; // Index in the definitions or the schedule
};

// What is worked out for one local day
struct dayPlan {
  double start;
  double end;
  std::map<std::string, std::vector<double>> times; // Built-in event times (no offset)
  std::vector<plannedEvent> events;
  std::optional<std::pair<double, double>> presence;
  std::vector<std::optional<std::pair<double, double>>> windows; // Per periodic entry
};

// An event from the host
struct hostEvent {
  uint16_t vscpClass;
  uint16_t vscpType;
  uint8_t guid[16];
  std::vector<uint8_t> data;
};

class CAutomationDrv {

public:
  CAutomationDrv(void);
  ~CAutomationDrv(void);

  /*!
    Read the configuration and start
    @param config Path to a JSON configuration file, or the JSON itself
    @param pguid The driver's GUID (16 bytes)
    @return VSCP_ERROR_SUCCESS or an error code
  */
  int open(const std::string &config, const uint8_t *pguid);

  /*!
    Stop the driver
  */
  void close(void);

  /*!
    An event from the host (HLO commands, variables, presence control)
  */
  void eventFromHost(const vscpEvent *pEvent);

  /*!
    Wait for an event for the host
    @param pEvent Filled in; its pdata is allocated with new[]
    @param timeout Milliseconds to wait
    @return CANAL_ERROR_SUCCESS, CANAL_ERROR_TIMEOUT or another error
  */
  int readEvent(vscpEvent *pEvent, unsigned long timeout);

  /*!
    The built-in events, sun in the order of a day, then the moon
  */
  static const std::vector<builtinDef> &builtinDefs(void);

  static double localDayStart(double t);
  static double nextLocalDayStart(double t);

private:
  int loadConfig(const std::string &config);
  bool readUserEvent(const json &j, userEvent &ev, const std::string &what);
  bool readWindow(const json &j, timeWindow &w, const std::string &what);
  void setupLogger(void);
  double now(void);

  // Planning
  bool isEventName(const std::string &name) const;
  int builtinIndex(const std::string &name) const;
  std::vector<double> eventTimes(size_t def, double dayStart, double dayEnd) const;
  std::optional<double> resolve(const timeExpr &expr, double dayStart);
  std::optional<std::pair<double, double>> resolveWindow(const timeWindow &w, double dayStart);
  bool inWindow(const timeWindow &w, int which, double t);
  void ensurePlans(double t);
  dayPlan makePlan(double dayStart);
  void logDay(const dayPlan &plan);

  // Work
  void worker(void);
  void doTick(double last, double n);
  void sendBuiltin(size_t def, double t, bool bState = false);
  void sendUser(userEvent &ev, double t);
  void sendPositions(positionCfg &cfg, double t);
  void sendTime(double t);
  void doPresence(double n);
  void sendState(double n);
  void handleHostEvent(const hostEvent &ev, double n);
  void handleHlo(const hostEvent &ev, double n);
  json hloCommand(const json &cmd, double n);
  void sendEvent(uint16_t vscpClass,
                 uint16_t vscpType,
                 uint8_t priority,
                 const uint8_t *guid,
                 const std::vector<uint8_t> &data,
                 double t);
  void addToReceiveQueue(vscpEvent *pEvent);

  // Configuration
  bool m_bDebug;
  double m_latitude;
  double m_longitude;
  uint8_t m_index;
  uint8_t m_zone;
  uint8_t m_subzone;
  std::vector<builtinCfg> m_builtins;
  bool m_bStateAtStart;
  size_t m_maxQueueSize;
  std::vector<scheduleEntry> m_schedule;
  std::vector<periodicEntry> m_periodic;
  positionCfg m_sunPos;
  positionCfg m_moonPos;
  timeBroadcastCfg m_timeCast;
  presenceCfg m_presence;
  std::vector<variableCfg> m_varCfg;
  std::map<std::string, json> m_variables;
  bool m_bHlo;

  // Simulated clock (for testing): start time and speed
  bool m_bSimClock;
  double m_simStart;
  double m_simSpeed;
  std::chrono::steady_clock::time_point m_realStart;

  std::mt19937 m_random;

  // Logging
  bool m_bConsoleLogEnable;
  int m_consoleLogLevel;
  std::string m_consoleLogPattern;
  bool m_bFileLogEnable;
  int m_fileLogLevel;
  std::string m_fileLogPattern;
  std::string m_fileLogPath;
  size_t m_fileLogMaxSize;
  size_t m_fileLogMaxFiles;

  uint8_t m_guid[16];

  // The days being worked on (yesterday, today, tomorrow)
  std::map<double, dayPlan> m_plans;
  double m_loggedDay;

  // Worker
  std::thread m_thread;
  std::mutex m_mutexQuit;
  std::condition_variable m_cvQuit;
  bool m_bQuit;

  // Events from the host
  std::mutex m_mutexHost;
  std::deque<hostEvent> m_hostQueue;

  // Events for the host
  std::mutex m_mutexReceive;
  std::condition_variable m_cvReceive;
  std::deque<vscpEvent *> m_receiveQueue;
};

#endif
