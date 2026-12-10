#pragma once

#include <ArduinoJson.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace aurora {
struct Reading {
  int64_t utc = 0;
  float kp = 0;
};

inline int digits(const char* s, size_t count) {
  int result = 0;
  for (size_t i = 0; i < count; ++i) {
    if (s[i] < '0' || s[i] > '9') return -1;
    result = result * 10 + s[i] - '0';
  }
  return result;
}

inline bool leap(int y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); }

inline int64_t utcTimestamp(const char* s) {
  if (!s) return 0;
  const size_t n = std::strlen(s);
  if ((n != 19 && !(n == 20 && s[19] == 'Z')) ||
      s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':') return 0;
  const int y = digits(s, 4), m = digits(s + 5, 2), d = digits(s + 8, 2);
  const int h = digits(s + 11, 2), min = digits(s + 14, 2), sec = digits(s + 17, 2);
  if (y < 2020 || y > 2199 || m < 1 || m > 12 || d < 1 ||
      h < 0 || h > 23 || min < 0 || min > 59 || sec < 0 || sec > 59) return 0;
  static const uint8_t daysInMonth[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  if (d > daysInMonth[m - 1] + (m == 2 && leap(y))) return 0;
  int64_t days = d - 1;
  for (int year = 1970; year < y; ++year) days += 365 + leap(year);
  for (int month = 1; month < m; ++month) days += daysInMonth[month - 1] + (month == 2 && leap(y));
  return ((days * 24 + h) * 60 + min) * 60 + sec;
}

constexpr size_t MaxFeedBytes = 64 * 1024;
constexpr int64_t MaxAgeSeconds = 30 * 60;
constexpr int64_t MaxFutureSeconds = 2 * 60;

inline bool fresh(const Reading& reading, int64_t now) {
  return reading.utc > 0 && now - reading.utc <= MaxAgeSeconds &&
         reading.utc - now <= MaxFutureSeconds;
}

// Parse one NOAA record at a time; the complete response is never buffered.
class Feed {
 public:
  explicit Feed(int64_t now) : now_(now) {}

  bool push(uint8_t c) {
    if (++received_ > MaxFeedBytes) state_ = State::Invalid;
    if (state_ == State::Record) {
      if (used_ == sizeof buffer_) return fail();
      buffer_[used_++] = c;
      if (quoted_) {
        if (escaped_) escaped_ = false;
        else if (c == '\\') escaped_ = true;
        else if (c == '"') quoted_ = false;
      } else if (c == '"') quoted_ = true;
      else if (c == '{') ++depth_;
      else if (c == '}' && --depth_ == 0) {
        if (!consumeRecord()) return fail();
        state_ = State::Delimiter;
      }
      return true;
    }
    if (state_ == State::Invalid) return false;
    if (c == ' ' || c == '\r' || c == '\n' || c == '\t') return true;
    switch (state_) {
      case State::Start:
        if (c != '[') return fail();
        state_ = State::First;
        return true;
      case State::First:
        if (c == ']') { state_ = State::Done; return true; }
        // fall through
      case State::Next:
        if (c != '{') return fail();
        used_ = 1;
        buffer_[0] = c;
        depth_ = 1;
        quoted_ = escaped_ = false;
        state_ = State::Record;
        return true;
      case State::Delimiter:
        if (c == ',') state_ = State::Next;
        else if (c == ']') state_ = State::Done;
        else return fail();
        return true;
      default:
        return fail();
    }
  }

  bool result(Reading& out) const {
    if (state_ != State::Done || latest_.utc == 0) return false;
    out = latest_;
    return true;
  }

 private:
  enum class State { Start, First, Next, Record, Delimiter, Done, Invalid };

  bool fail() { state_ = State::Invalid; return false; }

  bool consumeRecord() {
    // Mutable input lets ArduinoJson point into the record rather than copying strings.
    StaticJsonDocument<512> doc;
    if (deserializeJson(doc, buffer_, used_, DeserializationOption::NestingLimit(6))) return false;
    const auto value = doc["estimated_kp"];
    if (!value.is<float>() || value.is<bool>()) return true;
    const Reading reading{utcTimestamp(doc["time_tag"].as<const char*>()), value.as<float>()};
    if (std::isfinite(reading.kp) && reading.kp >= 0 && reading.kp <= 9 &&
        fresh(reading, now_) && reading.utc >= latest_.utc) latest_ = reading;
    return true;
  }

  int64_t now_;
  Reading latest_{};
  State state_ = State::Start;
  size_t used_ = 0, received_ = 0;
  unsigned depth_ = 0;
  bool quoted_ = false, escaped_ = false;
  char buffer_[384]{};
};
}  // namespace aurora
