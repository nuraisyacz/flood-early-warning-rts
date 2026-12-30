#ifndef TEST_CONFIG_H
#define TEST_CONFIG_H

#include <Arduino.h>

// Choose the test: 0 = normal, 1 = stress
#define STRESS_TEST 0

// CPU work per job (ms). Sensor work is the only value that changes.
#if STRESS_TEST
constexpr uint32_t SENSOR_WORK_MS = 12;
#else
constexpr uint32_t SENSOR_WORK_MS = 2;
#endif
constexpr uint32_t ROUTINE_WORK_MS = 35;

// How often each task is released (ms)
constexpr uint32_t SENSOR_PERIOD_MS = 20;
constexpr uint32_t ROUTINE_PERIOD_MS = 200;

// Deadlines, counted from release (ms)
constexpr uint32_t SENSOR_DEADLINE_MS = 20;
constexpr uint32_t ROUTINE_DEADLINE_MS = 50;
// The 200 ms urgent deadline is URGENT_DEADLINE_MS in communication.h

// Jobs are released during this window (ms). Results print after the drain time,
// when every job and message deadline has passed.
constexpr uint32_t TEST_DURATION_MS = 2000;
constexpr uint32_t TEST_DRAIN_MS = 500;

// Number of jobs expected in each test
constexpr uint32_t SENSOR_JOBS = TEST_DURATION_MS / SENSOR_PERIOD_MS;    // 100
constexpr uint32_t ROUTINE_JOBS = TEST_DURATION_MS / ROUTINE_PERIOD_MS;  // 10

// Loop count for 1 ms of work, from Izzani's trace. Confirm by calibration,
// then keep the same value for both tests.
constexpr uint32_t ITERS_PER_MS = 2577;

// Scripted water level (%) for each sensor job, identical in both tests.
// Rapid rises happen at job 28 (540 ms) and job 63 (1240 ms). They are far
// apart so the two urgent messages never wait for each other.
constexpr int testWaterLevel(uint32_t job) {
  return job < 28 ? 20 : (job < 63 ? 45 : 65);
}

#endif // TEST_CONFIG_H
