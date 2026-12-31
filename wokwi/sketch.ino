// WIF3008 flood early warning: scheduling and communication
#include <Arduino.h>
#include <atomic>
#include "esp_timer.h"

#if __has_include("src/hardware/sensor.h")
#include "src/hardware/sensor.h"
#include "src/hardware/alarm.h"
#include "src/communication/communication.h"
#include "src/config/test_config.h"
#include "src/timing/timing.h"
#else
// Wokwi online editor stores the source files as separate tabs.
#include "sensor.h"
#include "alarm.h"
#include "communication.h"
#include "test_config.h"
#include "timing.h"
#endif

enum class RunMode {
  SCHEDULING_BASELINE,
  INTEGRATED_SYSTEM,
  COMMUNICATION_SMOKE_TEST,
  TIMING_TEST  // integrated system, 2 s window, every job timed (Parts 2.3-2.5)
};

// Select the mode and policy before starting the simulator.
constexpr RunMode RUN_MODE = RunMode::TIMING_TEST;
constexpr MessagePolicy COMMUNICATION_POLICY = MessagePolicy::FIFO;

// TIMING_TEST is the integrated system plus job timing.
constexpr bool TIMING_TEST = RUN_MODE == RunMode::TIMING_TEST;
constexpr bool INTEGRATED = RUN_MODE == RunMode::INTEGRATED_SYSTEM || TIMING_TEST;

static std::atomic<int> latestWaterLevel{0};
static int testLevels[SENSOR_JOBS];    // scripted input for TIMING_TEST

static bool communicationEnabled() {
  return RUN_MODE != RunMode::SCHEDULING_BASELINE;
}

static uint32_t itersPerMs;
static TickType_t startTick;           // common release point (ticks)
static int64_t epochUs;                // same point in microseconds
static volatile uint32_t routineDone;  // ms of routine work completed

// Logs are stored first and printed later, so Serial does not disturb timing
struct Entry { char task; uint32_t job; const char *event; int64_t t; uint32_t done; };
static Entry logBuf[32];
static int logCount = 0;
static portMUX_TYPE logMux = portMUX_INITIALIZER_UNLOCKED;

static void addLog(char task, uint32_t job, const char *event) {
  int64_t now = esp_timer_get_time() - epochUs;
  portENTER_CRITICAL(&logMux);
  if (logCount < 32) logBuf[logCount++] = {task, job, event, now, routineDone};
  portEXIT_CRITICAL(&logMux);
}

// Real CPU work (not a delay), so it can be preempted
static void __attribute__((noinline)) burn(uint32_t iterations) {
  volatile uint32_t x = 0;
  for (uint32_t i = 0; i < iterations; i++) x = x + i;
}

// Measure how long a burst of work takes when nothing else is running.
static float measureWorkMs(uint32_t workMs) {
  const int64_t t0 = esp_timer_get_time();
  for (uint32_t ms = 0; ms < workMs; ms++) burn(itersPerMs);
  return (esp_timer_get_time() - t0) / 1000.0f;
}

static void SensorTask(void *) {
  // The communication smoke test has its own controlled message workload.
  if (RUN_MODE == RunMode::COMMUNICATION_SMOKE_TEST) {
    for (;;) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }

  TickType_t last = xTaskGetTickCount();
  xTaskDelayUntil(&last, startTick - last);
  for (uint32_t job = 1;; job++) {
    if (TIMING_TEST) {
      if (job > SENSOR_JOBS) vTaskSuspend(nullptr);  // test window is over
      timingStart(TimedTask::SENSOR, job);
    }
    if (job <= 3) addLog('S', job, "start");
    int level = readWaterLevel();

    if (INTEGRATED) {
      latestWaterLevel.store(level);
    }

    if (detectRapidRise(level)) {
      // Record the detected event before simulated CPU work.
      if (INTEGRATED) {
        enqueueMessage(MessageType::URGENT, level);
      }
      addLog('S', job, "rapid_rise");
    }

    burn(itersPerMs * SENSOR_WORK_MS);
    if (TIMING_TEST) timingFinish(TimedTask::SENSOR, job);
    if (job <= 3) addLog('S', job, "finish");
    xTaskDelayUntil(&last, pdMS_TO_TICKS(SENSOR_PERIOD_MS));
  }
}

static void RoutineTask(void *) {
  TickType_t last = xTaskGetTickCount();
  xTaskDelayUntil(&last, startTick - last);

  if (RUN_MODE == RunMode::COMMUNICATION_SMOKE_TEST) {
    // Identical workload for a quick policy verification.
    // The actual generation timestamps are recorded by enqueueMessage().
    enqueueMessage(MessageType::ROUTINE, 20);
    xTaskDelayUntil(&last, pdMS_TO_TICKS(20));
    enqueueMessage(MessageType::ROUTINE, 25);
    xTaskDelayUntil(&last, pdMS_TO_TICKS(20));
    enqueueMessage(MessageType::URGENT, 45);

    // Stop generating messages; let the link and receiver finish.
    for (;;) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }

  for (uint32_t job = 1;; job++) {
    if (TIMING_TEST) {
      if (job > ROUTINE_JOBS) vTaskSuspend(nullptr);  // test window is over
      timingStart(TimedTask::ROUTINE, job);
    }
    routineDone = 0;
    if (job == 1) addLog('R', job, "start");

    if (INTEGRATED) {
      enqueueMessage(MessageType::ROUTINE, latestWaterLevel.load());
    }

    for (uint32_t ms = 0; ms < ROUTINE_WORK_MS; ms++) {
      burn(itersPerMs);
      routineDone = ms + 1;
    }
    if (TIMING_TEST) timingFinish(TimedTask::ROUTINE, job);
    if (job == 1) addLog('R', job, "finish");
    xTaskDelayUntil(&last, pdMS_TO_TICKS(ROUTINE_PERIOD_MS));
  }
}

// Event-driven communication tasks; stay blocked in scheduling-baseline mode.
static void LinkTask(void *) {
  if (!communicationEnabled()) {
    for (;;) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }
  for (;;) processNextMessage();
}

static void AlarmTask(void *) {
  if (!communicationEnabled()) {
    for (;;) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }
  for (;;) processReceivedMessage();
}

static void makeTask(TaskFunction_t fn, const char *name, UBaseType_t priority) {
  if (xTaskCreate(fn, name, 4096, nullptr, priority, nullptr) != pdPASS) {
    Serial.printf("Failed to create %s\n", name);
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);

  const uint32_t N = 200000;
  int64_t t0 = esp_timer_get_time();
  burn(N);
  itersPerMs = (uint64_t)N * 1000 / (esp_timer_get_time() - t0);
  Serial.printf("itersPerMs=%lu tickRate=%d Hz\n",
                (unsigned long)itersPerMs, configTICK_RATE_HZ);

  initSensor();
  setSensorMode(SENSOR_MODE_SCRIPTED);

  if (TIMING_TEST) {
    itersPerMs = ITERS_PER_MS;  // same fixed loop count in both tests
    for (uint32_t job = 1; job <= SENSOR_JOBS; job++) {
      testLevels[job - 1] = testWaterLevel(job);
    }
    setScriptedSequence(testLevels, SENSOR_JOBS);

    Serial.printf("Timing test: %s, fixed itersPerMs=%lu, window=%lu ms\n",
                  STRESS_TEST ? "STRESS" : "NORMAL", (unsigned long)itersPerMs,
                  (unsigned long)TEST_DURATION_MS);
    Serial.printf("Sensor work: target %lu ms, measured %.3f ms\n",
                  (unsigned long)SENSOR_WORK_MS, measureWorkMs(SENSOR_WORK_MS));
    Serial.printf("Routine work: target %lu ms, measured %.3f ms\n",
                  (unsigned long)ROUTINE_WORK_MS, measureWorkMs(ROUTINE_WORK_MS));
  }

  if (communicationEnabled()) {
    initAlarm();

    if (!initCommunication(COMMUNICATION_POLICY)) {
      Serial.println("ERROR: communication initialisation failed");
      // Do not start tasks if their communication resources are missing.
      for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
    }

    Serial.printf("Communication policy: %s\n",
        COMMUNICATION_POLICY == MessagePolicy::FIFO ? "FIFO" : "URGENT_FIRST");
    Serial.println(RUN_MODE == RunMode::COMMUNICATION_SMOKE_TEST
        ? "Mode: COMMUNICATION_SMOKE_TEST"
        : TIMING_TEST ? "Mode: TIMING_TEST" : "Mode: INTEGRATED_SYSTEM");
  }

  vTaskDelay(1);  // line up with a tick boundary
  startTick = xTaskGetTickCount() + pdMS_TO_TICKS(100);
  epochUs = esp_timer_get_time() + 100000;
  if (TIMING_TEST) timingBegin(epochUs);

  makeTask(AlarmTask, "Alarm", 4);
  makeTask(SensorTask, "Sensor", 3);
  makeTask(LinkTask, "Link", 2);
  makeTask(RoutineTask, "Routine", 1);
}

static void printScheduleLog() {
  Serial.println("job,event,time_ms,release_ms,routine_done_ms");
  for (int i = 0; i < logCount; i++) {
    const Entry &e = logBuf[i];
    uint32_t period = e.task == 'S' ? SENSOR_PERIOD_MS : ROUTINE_PERIOD_MS;
    Serial.printf("%c%03lu,%s,%.3f,%lu,%lu\n", e.task, (unsigned long)e.job,
                  e.event, e.t / 1000.0,
                  (unsigned long)((e.job - 1) * period), (unsigned long)e.done);
  }
}

void loop() {
  static bool printed = false;

  // Print once, after the test window and all deadlines have passed.
  if (TIMING_TEST) {
    const int64_t endUs = (int64_t)(TEST_DURATION_MS + TEST_DRAIN_MS) * 1000;
    if (!printed && esp_timer_get_time() > epochUs + endUs) {
      printed = true;
      printTimingResults();
      Serial.println("=== MESSAGES ===");
      printCommunicationTrace();
      Serial.println("=== END OF TEST ===");
    }
    vTaskDelay(pdMS_TO_TICKS(100));
    return;
  }

  // Print communication evidence after the test messages have had time to finish.
  // Integrated mode prints a finite snapshot; formal tests should use a defined
  // release window and allow all measured urgent deadlines to resolve.
  if (communicationEnabled()) {
    const int64_t traceAfterUs =
        RUN_MODE == RunMode::COMMUNICATION_SMOKE_TEST ? 600000 : 1500000;

    if (!printed && esp_timer_get_time() > epochUs + traceAfterUs) {
      printed = true;
      if (RUN_MODE == RunMode::INTEGRATED_SYSTEM) printScheduleLog();
        printCommunicationTrace();
    }

    vTaskDelay(pdMS_TO_TICKS(100));
    return;
  }

    // Original Part 2 scheduling trace.
  if (!printed && esp_timer_get_time() > epochUs + 500000) {
    printed = true;
    printScheduleLog();
  }
  vTaskDelay(pdMS_TO_TICKS(100));
}