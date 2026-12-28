// WIF3008 Part 2.2: SensorTask vs RoutineTask contention test
#include <Arduino.h>
#include "esp_timer.h"
#include "sensor.h"

const uint32_t SENSOR_PERIOD_MS = 20;
const uint32_t ROUTINE_PERIOD_MS = 200;
const uint32_t SENSOR_WORK_MS = 2;     // stress test: 12
const uint32_t ROUTINE_WORK_MS = 35;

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

static void SensorTask(void *) {
  TickType_t last = xTaskGetTickCount();
  xTaskDelayUntil(&last, startTick - last);
  for (uint32_t job = 1;; job++) {
    if (job <= 3) addLog('S', job, "start");
    int level = readWaterLevel(); // ADD (replaces TODO line)
      if (detectRapidRise(level)) addLog('S', job, "rapid_rise"); // ADD
      burn(itersPerMs * SENSOR_WORK_MS);
    if (job <= 3) addLog('S', job, "finish");
    xTaskDelayUntil(&last, pdMS_TO_TICKS(SENSOR_PERIOD_MS));
  }
}

static void RoutineTask(void *) {
  TickType_t last = xTaskGetTickCount();
  xTaskDelayUntil(&last, startTick - last);
  for (uint32_t job = 1;; job++) {
    routineDone = 0;
    if (job == 1) addLog('R', job, "start");
    for (uint32_t ms = 0; ms < ROUTINE_WORK_MS; ms++) {
      burn(itersPerMs);
      routineDone = ms + 1;
    }
    if (job == 1) addLog('R', job, "finish");
    xTaskDelayUntil(&last, pdMS_TO_TICKS(ROUTINE_PERIOD_MS));
  }
}

// Placeholders until Farah's communication module is ready
static void LinkTask(void *)  { for (;;) ulTaskNotifyTake(pdTRUE, portMAX_DELAY); }
static void AlarmTask(void *) { for (;;) ulTaskNotifyTake(pdTRUE, portMAX_DELAY); }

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

  vTaskDelay(1);  // line up with a tick boundary
  startTick = xTaskGetTickCount() + pdMS_TO_TICKS(100);
  epochUs = esp_timer_get_time() + 100000;

  makeTask(AlarmTask, "Alarm", 4);
  makeTask(SensorTask, "Sensor", 3);
  makeTask(LinkTask, "Link", 2);
  makeTask(RoutineTask, "Routine", 1);
}

void loop() {
  static bool printed = false;
  if (!printed && esp_timer_get_time() > epochUs + 500000) {
    printed = true;
    Serial.println("job,event,time_ms,release_ms,routine_done_ms");
    for (int i = 0; i < logCount; i++) {
      const Entry &e = logBuf[i];
      uint32_t period = e.task == 'S' ? SENSOR_PERIOD_MS : ROUTINE_PERIOD_MS;
      Serial.printf("%c%03lu,%s,%.3f,%lu,%lu\n", e.task, (unsigned long)e.job,
                    e.event, e.t / 1000.0,
                    (unsigned long)((e.job - 1) * period), (unsigned long)e.done);
    }
  }
  vTaskDelay(pdMS_TO_TICKS(100));
}