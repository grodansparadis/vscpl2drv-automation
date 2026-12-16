// eventdata.h
//
// Event data from a template that is filled in when the event is sent
// (counters, the time, the sun and the moon, variables, random numbers),
// time expressions ("06:30", "sunset-30m") and weekday sets.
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

#ifndef VSCPL2DRV_AUTOMATION_EVENTDATA_H
#define VSCPL2DRV_AUTOMATION_EVENTDATA_H

#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

using json = nlohmann::json;

// Values a template can use, given when the event is sent
struct templateContext {
  double time;      // Unix time of the event
  double latitude;  // The place
  double longitude;
  uint8_t index;    // The event's index, zone and subzone
  uint8_t zone;
  uint8_t subzone;
  uint64_t counter; // Times this event has been sent before
  const std::map<std::string, json> *pVariables;
  std::mt19937 *pRandom;
};

// How a value is written into the data
enum class valueFormat { U8, I8, U16, I16, U32, I32, U64, I64, F32, F64, STR };

/*!
  Read a format name: u8, i8, u16, i16, u32, i32, u64, i64, f32, f64, str
  @return false if it is not one
*/
bool
parseValueFormat(const std::string &str, valueFormat &format);

/*!
  Write a value into bytes (MSB first)
*/
void
encodeValue(double value, valueFormat format, std::vector<uint8_t> &out);

/*!
  A value from bytes (MSB first)
  @return false if there are too few bytes
*/
bool
decodeValue(const uint8_t *pData, size_t size, valueFormat format, double &value);

// The VSCP date/time fields
void
vscpDateTime(double t, std::vector<uint8_t> &out); // 5 bytes, CLASS1.INFORMATION DateTime
void
vscpDate(double t, std::vector<uint8_t> &out); // 4 bytes: century, year, month, day (UTC)
void
vscpTime(double t, std::vector<uint8_t> &out); // 5 bytes: hour, minute, second, ms MSB, ms LSB (UTC)

class CDataTemplate {

public:
  /*!
    Read a template: an array of numbers (bytes) and strings (text, or a
    {value} that is filled in), or one string
    @param err The reason when it fails
    @return true if it could be read
  */
  bool parse(const json &j, std::string &err);

  /*!
    The data for an event
  */
  std::vector<uint8_t> expand(const templateContext &ctx) const;

  bool empty(void) const { return m_items.empty(); }

private:
  enum class itemKind { BYTES, VALUE, DATETIME, DATE, TIME, VARIABLE, RANDOM };
  struct item {
    itemKind kind;
    std::vector<uint8_t> bytes; // BYTES
    std::string name;           // VALUE: the value, VARIABLE: the variable
    valueFormat format;
    bool bFormatSet;
    double scale;
    double lo, hi;              // RANDOM
  };

  bool parseToken(const std::string &token, item &it, std::string &err);
  static bool value(const std::string &name, const templateContext &ctx, double &v);

  std::vector<item> m_items;
};

// The value names a template knows (for the error messages and the manual)
const std::vector<std::string> &
templateValueNames(void);

// A time of day: a clock time or a sun or moon event with an offset
struct timeExpr {
  bool bClock;        // A clock time (seconds after midnight in 'seconds')
  double seconds;     // Clock time, or the offset from the event
  std::string event;  // Event name (sunrise, sunset, moonrise, ...)
};

/*!
  Read "06:30", "21:15:30", "sunset", "sunset-30m", "sunrise+1h15m",
  "noon-00:45", "moonrise+90s"
  @param isEvent Tells if a name is a known event
*/
bool
parseTimeExpr(const std::string &str,
              timeExpr &expr,
              const std::function<bool(const std::string &)> &isEvent,
              std::string &err);

/*!
  An offset: a number of minutes, or "-30m", "1h15m", "90s", "-00:45"
  @return false if it can not be read
*/
bool
parseOffset(const json &j, double &seconds);

/*!
  Days of the week as bits (bit 0 Sunday ... bit 6 Saturday) from "all",
  "weekdays", "weekends", "mon-fri", "sat,sun" or an array of day names
*/
bool
parseDays(const json &j, uint8_t &days, std::string &err);

/*!
  A GUID "FF:FF:...:01" (16 hex bytes)
*/
bool
parseGuid(const std::string &str, uint8_t *guid);

#endif
