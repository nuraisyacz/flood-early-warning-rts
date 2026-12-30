#ifndef TIMING_H
#define TIMING_H

#include <Arduino.h>

enum class TimedTask { SENSOR, ROUTINE };

// Set the common start time of the test (esp_timer clock, microseconds).
void timingBegin(int64_t epochUs);

// Call when a job begins and when its work is complete. Jobs count from 1.
void timingStart(TimedTask task, uint32_t job);
void timingFinish(TimedTask task, uint32_t job);

// Print every job, then a summary. Call only after all deadlines have passed.
void printTimingResults();

#endif // TIMING_H