// WSDOT API dates are .NET-style strings: "/Date(1761237600000-0700)/"
#pragma once

#include <cstdint>
#include <optional>

namespace ferry {

// The UTC milliseconds in a WSDOT date (the offset suffix is informational and ignored)
std::optional<int64_t> parseWsdotDate(const char* text);

// Timetable times are times of day on a placeholder date, e.g. "/Date(-2208940800000-0800)/" = 5:20 AM.
// Returns minutes after midnight in the stated offset's local time.
std::optional<int> minutesOfDay(const char* text);

}  // namespace ferry
