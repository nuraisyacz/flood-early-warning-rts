#include "sensor.h"

const int DEFAULT_SCRIPTED_LEVELS[] = {20, 25, 28, 45, 48, 65};
const int DEFAULT_SCRIPTED_COUNT = 6;

static bool adcConfigured = false;
static bool hasPreviousSample = false;
static int previousWaterLevel = 0;

static SensorMode currentMode = SENSOR_MODE_MANUAL;
static const int* scriptedLevels = DEFAULT_SCRIPTED_LEVELS;
static int scriptedCount = DEFAULT_SCRIPTED_COUNT;
static int scriptedIndex = 0;

static int clampPercent(int value) {
  if (value < 0) {
    return 0;
  }
  if (value > 100) {
    return 100;
  }
  return value;
}

void initSensor() {
  pinMode(WATER_LEVEL_PIN, INPUT);
  analogReadResolution(ADC_RESOLUTION_BITS);
  adcConfigured = true;
  resetSensorState();
}

void resetSensorState() {
  hasPreviousSample = false;
  previousWaterLevel = 0;
  scriptedIndex = 0;
}

void setSensorMode(SensorMode mode) {
  currentMode = mode;
  // Clear history so switching modes never compares samples across sources.
  resetSensorState();
}

SensorMode getSensorMode() {
  return currentMode;
}

void setScriptedSequence(const int* sequence, int length) {
  if (sequence != nullptr && length > 0) {
    scriptedLevels = sequence;
    scriptedCount = length;
  } else {
    scriptedLevels = DEFAULT_SCRIPTED_LEVELS;
    scriptedCount = DEFAULT_SCRIPTED_COUNT;
  }
  resetSensorState();
}

bool hasMoreScriptedSamples() {
  return (scriptedLevels != nullptr) && (scriptedIndex < scriptedCount);
}

int readWaterLevel() {
  if (currentMode == SENSOR_MODE_SCRIPTED) {
    if (scriptedLevels == nullptr || scriptedCount <= 0) {
      return 0;
    }

    int index = scriptedIndex;
    if (index >= scriptedCount) {
      // Hold the final sample after exhaustion to avoid wrap-around false events.
      index = scriptedCount - 1;
    } else {
      scriptedIndex++;
    }
    return clampPercent(scriptedLevels[index]);
  }

  if (!adcConfigured) {
    pinMode(WATER_LEVEL_PIN, INPUT);
    analogReadResolution(ADC_RESOLUTION_BITS);
    adcConfigured = true;
  }

  int rawValue = analogRead(WATER_LEVEL_PIN);
  if (rawValue < 0) {
    rawValue = 0;
  } else if (rawValue > ADC_MAX_VALUE) {
    rawValue = ADC_MAX_VALUE;
  }

  int waterLevel = (rawValue * 100) / ADC_MAX_VALUE;
  return clampPercent(waterLevel);
}

bool detectRapidRise(int currentLevel) {
  if (currentLevel < 0 || currentLevel > 100) {
    return false;
  }

  if (!hasPreviousSample) {
    previousWaterLevel = currentLevel;
    hasPreviousSample = true;
    return false;
  }

  int rise = currentLevel - previousWaterLevel;
  previousWaterLevel = currentLevel;
  return (rise >= RAPID_RISE_THRESHOLD);
}

bool detectRapidRise() {
  return detectRapidRise(readWaterLevel());
}
