// Schedule.cpp  -  core: daily queue schedule

#include "core/Schedule.h"

#include <cstdio>

using namespace std;

int weekdayOf(long long day) {
    // 1970-01-01 was a Thursday (3 when Monday is 0).
    long long w = (day + 3) % 7;
    if (w < 0) w += 7;
    return static_cast<int>(w);
}

static bool dayAllowed(const ScheduleConfig& c, long long day) {
    return (c.daysMask >> weekdayOf(day)) & 1;
}

static bool hasStop(const ScheduleConfig& c) {
    return c.stopEnabled && c.stopMinute != c.startMinute;
}

ScheduleAction evaluateSchedule(const ScheduleConfig& c, long long day, int minute,
                                ScheduleState& state, bool queueRunning) {
    if (!c.enabled || c.startMinute < 0 || c.startMinute >= 1440 || (c.daysMask & 0x7f) == 0)
        return ScheduleAction::None;
    const bool stop = hasStop(c);

    // Which day's window, if any, are we inside now?
    bool inWindow = false;
    long long windowDay = day;
    if (!stop) {
        inWindow = minute >= c.startMinute;  // no stop: the rest of the day
    } else if (c.startMinute < c.stopMinute) {
        inWindow = minute >= c.startMinute && minute < c.stopMinute;
    } else if (minute >= c.startMinute) {
        inWindow = true;                       // evening part, ends tomorrow
    } else if (minute < c.stopMinute) {
        inWindow = true;                       // morning part of yesterday's window
        windowDay = day - 1;
    }
    if (inWindow && !dayAllowed(c, windowDay)) inWindow = false;

    if (inWindow && state.lastStartDay != windowDay) {
        state.lastStartDay = windowDay;
        return queueRunning ? ScheduleAction::None : ScheduleAction::StartQueue;
    }

    if (stop && !inWindow && minute >= c.stopMinute && state.lastStopDay != day) {
        // The window that ends today began today (same-day window) or
        // yesterday (window across midnight). Only stop on its days.
        const long long began = (c.startMinute < c.stopMinute) ? day : day - 1;
        if (!dayAllowed(c, began)) return ScheduleAction::None;
        state.lastStopDay = day;
        return queueRunning ? ScheduleAction::StopQueue : ScheduleAction::None;
    }
    return ScheduleAction::None;
}

long long minutesUntilNextStart(const ScheduleConfig& c, long long day, int minute) {
    if (!c.enabled || (c.daysMask & 0x7f) == 0) return -1;
    for (int ahead = 0; ahead <= 7; ++ahead) {
        const long long d = day + ahead;
        if (!dayAllowed(c, d)) continue;
        const long long when = ahead * 1440LL + c.startMinute - minute;
        if (when >= 0) return when;
    }
    return -1;
}

string minuteText(int minute) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d:%02d", (minute / 60) % 24, minute % 60);
    return buf;
}
