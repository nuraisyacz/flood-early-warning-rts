#ifndef SENSOR_H
#define SENSOR_H

#include <Arduino.h>

// Hardware and detection parameters agreed for the ESP32-C3 prototype.
constexpr int WATER_LEVEL_PIN = 4;
constexpr int ADC_RESOLUTION_BITS = 12;
constexpr int ADC_MAX_VALUE = 4095;
constexpr int RAPID_RISE_THRESHOLD = 10;

enum SensorMode {
  SENSOR_MODE_MANUAL = 0,
  SENSOR_MODE_SCRIPTED = 1
};

// Default repeatable water-level percentage sequence for testing.
extern const int DEFAULT_SCRIPTED_LEVELS[];
extern const int DEFAULT_SCRIPTED_COUNT;

// Configure the ADC pin and reset sample history.
void initSensor();

// Clear previous-sample history and restart the scripted sequence index.
void resetSensorState();

// Switch between live potentiometer readings and scripted test inputs.
void setSensorMode(SensorMode mode);
SensorMode getSensorMode();

// Override the scripted sequence; invalid input restores the default sequence.
void setScriptedSequence(const int* sequence, int length);

// True while scripted samples remain unread.
bool hasMoreScriptedSamples();

// Return water level as a percentage (0-100).
int readWaterLevel();

// Return true when currentLevel rises by >= 10 percentage points from the previous sample.
// Ignores the first sample and never directly actuates the buzzer or LED.
bool detectRapidRise(int currentLevel);
bool detectRapidRise();

#endif // SENSOR_H
