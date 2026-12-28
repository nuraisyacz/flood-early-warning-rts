#include "alarm.h"

static bool alarmInitialized = false;
static bool alarmActive = false;

static void ensureAlarmPinsConfigured() {
  if (!alarmInitialized) {
    pinMode(ALARM_LED_PIN, OUTPUT);
    pinMode(BUZZER_PIN, OUTPUT);
    alarmInitialized = true;
  }
}

void initAlarm() {
  ensureAlarmPinsConfigured();
  noTone(BUZZER_PIN);
  digitalWrite(ALARM_LED_PIN, LOW);
  alarmActive = false;
}

void activateAlarm() {
  ensureAlarmPinsConfigured();
  digitalWrite(ALARM_LED_PIN, HIGH);
  tone(BUZZER_PIN, ALARM_TONE_FREQ_HZ);
  alarmActive = true;
}

void resetAlarm() {
  ensureAlarmPinsConfigured();
  noTone(BUZZER_PIN);
  digitalWrite(ALARM_LED_PIN, LOW);
  alarmActive = false;
}

bool isAlarmActive() {
  return alarmActive;
}
