#include "wsdot_date.h"

#include <cctype>
#include <cstring>

namespace ferry {

namespace {

// Reads "(<ms>[+-]HHMM)" after "/Date"; offset is optional
bool parseParts(const char* text, int64_t& ms, bool& hasOffset, int& offsetMinutes) {
  if (!text) return false;
  const char* p = strstr(text, "/Date(");
  if (!p) return false;
  p += 6;
  bool negative = false;
  if (*p == '-') {
    negative = true;
    p++;
  }
  if (!isdigit(static_cast<unsigned char>(*p))) return false;
  int64_t value = 0;
  while (isdigit(static_cast<unsigned char>(*p))) value = value * 10 + (*p++ - '0');
  ms = negative ? -value : value;

  hasOffset = false;
  offsetMinutes = 0;
  if ((*p == '+' || *p == '-') && isdigit(static_cast<unsigned char>(p[1])) && isdigit(static_cast<unsigned char>(p[2])) &&
      isdigit(static_cast<unsigned char>(p[3])) && isdigit(static_cast<unsigned char>(p[4]))) {
    int hours = (p[1] - '0') * 10 + (p[2] - '0');
    int minutes = (p[3] - '0') * 10 + (p[4] - '0');
    offsetMinutes = (*p == '-' ? -1 : 1) * (hours * 60 + minutes);
    hasOffset = true;
    p += 5;
  }
  return *p == ')';
}

}  // namespace

std::optional<int64_t> parseWsdotDate(const char* text) {
  int64_t ms;
  bool hasOffset;
  int offsetMinutes;
  if (!parseParts(text, ms, hasOffset, offsetMinutes)) return std::nullopt;
  return ms;
}

std::optional<int> minutesOfDay(const char* text) {
  int64_t ms;
  bool hasOffset;
  int offsetMinutes;
  if (!parseParts(text, ms, hasOffset, offsetMinutes) || !hasOffset) return std::nullopt;
  const int64_t dayMs = 24LL * 60 * 60 * 1000;
  int64_t local = ((ms + offsetMinutes * 60000LL) % dayMs + dayMs) % dayMs;
  return static_cast<int>(local / 60000);
}

}  // namespace ferry
