#ifndef ALARM_H
#define ALARM_H

#include <Arduino.h>

// Output pins and siren tone agreed for the ESP32-C3 prototype.
constexpr int BUZZER_PIN = 5;
constexpr int ALARM_LED_PIN = 6;
constexpr unsigned int ALARM_TONE_FREQ_HZ = 1000;

// Configure alarm output pins once and leave the alarm off.
void initAlarm();

// Turn on the red warning LED and play the 1000 Hz buzzer tone.
void activateAlarm();

// Stop the buzzer tone and turn off the red warning LED.
void resetAlarm();

// Return true while the warning alarm outputs are active.
bool isAlarmActive();

#endif // ALARM_H
