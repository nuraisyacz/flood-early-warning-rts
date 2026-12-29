#ifndef COMMUNICATION_H
#define COMMUNICATION_H

#include <Arduino.h>

enum class MessageType {
    ROUTINE,
    URGENT
};

enum class MessagePolicy {
    FIFO,
    URGENT_FIRST
};

struct Message {
    uint32_t id;
    MessageType type;
    float waterLevel;
    int64_t eventTimeUs;
};

constexpr uint32_t LINK_DELAY_MS = 100;
constexpr uint32_t URGENT_DEADLINE_MS = 200;

bool initCommunication(MessagePolicy policy);
bool enqueueMessage(MessageType type, float waterLevel);
void processNextMessage();
void processReceivedMessage();
void printCommunicationTrace();
float getLastRoutineWaterLevel();

#endif
