#include "timing.h"
#include "esp_timer.h"

#if __has_include("../config/test_config.h")
#include "../config/test_config.h"
#else
#include "test_config.h"
#endif

// Times are microseconds from the test start. -1 means it never happened.
struct JobTiming {
  int64_t startUs = -1;
  int64_t finishUs = -1;
};

// Each task writes only its own array, so no lock is needed.
static JobTiming sensorJobs[SENSOR_JOBS];
static JobTiming routineJobs[ROUTINE_JOBS];
static int64_t testEpochUs = 0;

static JobTiming *findJob(TimedTask task, uint32_t job) {
  const bool sensor = task == TimedTask::SENSOR;
  const uint32_t count = sensor ? SENSOR_JOBS : ROUTINE_JOBS;
  if (job < 1 || job > count) return nullptr;
  return sensor ? &sensorJobs[job - 1] : &routineJobs[job - 1];
}

void timingBegin(int64_t epochUs) {
  testEpochUs = epochUs;
}

void timingStart(TimedTask task, uint32_t job) {
  const int64_t now = esp_timer_get_time() - testEpochUs;
  JobTiming *record = findJob(task, job);
  if (record) record->startUs = now;
}

void timingFinish(TimedTask task, uint32_t job) {
  const int64_t now = esp_timer_get_time() - testEpochUs;
  JobTiming *record = findJob(task, job);
  if (record) record->finishUs = now;
}

struct Summary {
  uint32_t completed = 0;
  uint32_t misses = 0;
  int64_t maxResponseUs = 0;
};

static Summary printJobs(const char *name, char prefix, const JobTiming *jobs,
                         uint32_t count, uint32_t periodMs, uint32_t deadlineMs) {
  Summary summary;
  for (uint32_t i = 0; i < count; i++) {
    const uint32_t releaseMs = i * periodMs;
    const int64_t releaseUs = (int64_t)releaseMs * 1000;
    const JobTiming &job = jobs[i];

    Serial.printf("%c%03lu,%s,%lu,", prefix, (unsigned long)(i + 1), name,
                  (unsigned long)releaseMs);

    bool met = false;
    if (job.finishUs >= 0) {
      const int64_t responseUs = job.finishUs - releaseUs;
      met = responseUs <= (int64_t)deadlineMs * 1000;
      summary.completed++;
      if (responseUs > summary.maxResponseUs) summary.maxResponseUs = responseUs;
      Serial.printf("%.3f,%.3f,%.3f,%.3f,", job.startUs / 1000.0,
                    job.finishUs / 1000.0, (job.startUs - releaseUs) / 1000.0,
                    responseUs / 1000.0);
    } else if (job.startUs >= 0) {
      Serial.printf("%.3f,,%.3f,,", job.startUs / 1000.0,
                    (job.startUs - releaseUs) / 1000.0);
    } else {
      Serial.print(",,,,");
    }

    // An unfinished job is a miss, because its deadline has already passed.
    if (!met) summary.misses++;
    Serial.printf("%lu,%s\n", (unsigned long)deadlineMs, met ? "MET" : "MISSED");
  }
  return summary;
}

static void printSummary(const char *name, uint32_t count, const Summary &summary) {
  Serial.printf("%s,%lu,%lu,%.3f,%lu,%.1f\n", name, (unsigned long)count,
                (unsigned long)summary.completed, summary.maxResponseUs / 1000.0,
                (unsigned long)summary.misses, 100.0 * summary.misses / count);
}

void printTimingResults() {
  Serial.println("=== JOB TIMING ===");
  Serial.println("job_id,task,release_ms,start_ms,finish_ms,"
                 "start_delay_ms,response_ms,deadline_ms,status");
  const Summary sensor = printJobs("SensorTask", 'S', sensorJobs, SENSOR_JOBS,
                                   SENSOR_PERIOD_MS, SENSOR_DEADLINE_MS);
  const Summary routine = printJobs("RoutineTask", 'R', routineJobs, ROUTINE_JOBS,
                                    ROUTINE_PERIOD_MS, ROUTINE_DEADLINE_MS);

  Serial.println("=== SUMMARY ===");
  Serial.println("task,jobs,completed,max_response_ms,misses,miss_percent");
  printSummary("SensorTask", SENSOR_JOBS, sensor);
  printSummary("RoutineTask", ROUTINE_JOBS, routine);
}