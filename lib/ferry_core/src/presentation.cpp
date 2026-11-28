#include "presentation.h"

#include "pacific_time.h"

namespace ferry {

Tone delayTone(std::optional<int> delayMinutes) {
  if (!delayMinutes || *delayMinutes < 5) return Tone::Dimmed;
  if (*delayMinutes <= 30) return Tone::Yellow;
  if (*delayMinutes <= 60) return Tone::Red;
  return Tone::Purple;
}

Tone spaceTone(std::optional<int> spaceCount, std::optional<int> maxSpaceCount) {
  if (!spaceCount || !maxSpaceCount || *maxSpaceCount == 0) return Tone::Dimmed;
  double percentLeft = 100.0 * *spaceCount / *maxSpaceCount;
  if (percentLeft <= 0) return Tone::Purple;
  if (percentLeft <= 10) return Tone::Red;
  if (percentLeft <= 50) return Tone::Yellow;
  return Tone::Dimmed;
}

RowView presentRow(const SailingRow& row) {
  RowView view;
  view.departed = row.hasDeparted;
  view.canceled = row.isCancelled;
  view.scheduled = {formatSeattleTime(row.departingTimestamp), Tone::Normal, false};

  // Estimated time: italic and colored by delay while upcoming; "Dep:" (not italic) once departed
  if (row.isCancelled) {
    view.estimate = {"N/A", Tone::Dimmed, false};
  } else if (row.hasDeparted) {
    view.estimate = {"Dep: " + formatSeattleTime(row.departedTimestamp), Tone::Dimmed, false};
  } else if (row.delayMinutes > 0) {
    view.estimate = {"Est: " + formatSeattleTime(row.estDeptTimestamp), delayTone(row.delayMinutes), true};
  } else {
    view.estimate = {formatSeattleTime(row.estDeptTimestamp), Tone::Dimmed, true};
  }

  // Drive-up spaces: live counts (upcoming) are italic and colored; departed counts are the last seen
  bool live = !row.hasDeparted && !row.isCancelled;
  if (!row.isCancelled && row.driveUpSpaceCount) {
    view.spaces = {std::to_string(*row.driveUpSpaceCount), live ? spaceTone(row.driveUpSpaceCount, row.maxSpaceCount) : Tone::Dimmed,
                   live};
  } else {
    view.spaces = {"N/A", Tone::Dimmed, false};
  }

  // The three-letter abbreviation keeps the column narrow; the full name until it's known
  const std::string& vessel = row.vesselAbbrev.empty() ? row.vesselName : row.vesselAbbrev;
  view.vessel = {row.isCancelled ? "N/A" : vessel, Tone::Dimmed, false};
  return view;
}

int rowFadePercent(size_t index) {
  if (index == 6) return 60;  // row 7
  if (index == 7) return 35;  // row 8
  return 100;
}

}  // namespace ferry
