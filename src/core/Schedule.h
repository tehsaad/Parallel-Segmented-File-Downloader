// Schedule.h  -  core: start and stop the queue at set times each day.
// Pure logic with plain numbers (no clock inside), so every case can be tested:
//   * a window may cross midnight, e.g. start 23:00, stop 06:00
//   * if the app is opened late but still inside the window, the queue starts
//   * each start or stop happens once per window, never twice
//   * the window can be limited to some weekdays

#ifndef SCHEDULE_H
#define SCHEDULE_H

#include <cstdint>
#include <string>

struct ScheduleConfig {
    bool enabled = false;
    int startMinute = 2 * 60;   // minutes after midnight, 0..1439
    bool stopEnabled = false;
    int stopMinute = 8 * 60;
    int daysMask = 0x7f;        // bit 0 = Monday ... bit 6 = Sunday
};

// Remembers which windows were already acted on. Saved between runs.
struct ScheduleState {
    long long lastStartDay = -1;  // day number of the window that was started
    long long lastStopDay = -1;   // day number on which the stop already ran
};

enum class ScheduleAction { None, StartQueue, StopQueue };

// `day` = days since 1970-01-01 in local time, `minute` = minutes after local
// midnight. `queueRunning` = something is downloading or waiting to run.
ScheduleAction evaluateSchedule(const ScheduleConfig& config, long long day, int minute,
                                ScheduleState& state, bool queueRunning);

// 0 = Monday ... 6 = Sunday for a day number.
int weekdayOf(long long day);

// Minutes from (day, minute) until the next start, or -1 if there is none.
long long minutesUntilNextStart(const ScheduleConfig& config, long long day, int minute);

// "02:00" for 120.
std::string minuteText(int minute);

#endif
