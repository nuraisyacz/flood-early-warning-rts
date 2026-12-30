#include "communication.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#if __has_include("../hardware/alarm.h")
#include "../hardware/alarm.h"
#else
#include "alarm.h"
#endif

constexpr size_t BUFFER_CAPACITY = 20;
constexpr size_t TRACE_CAPACITY = 128;

static Message pendingBuffer[BUFFER_CAPACITY];
static size_t pendingCount = 0;
static uint32_t nextMessageId = 1;

static MessagePolicy currentPolicy = MessagePolicy::FIFO;

static SemaphoreHandle_t bufferMutex = nullptr;
static SemaphoreHandle_t pendingSemaphore = nullptr;
static QueueHandle_t receiverQueue = nullptr;

static float lastRoutineWaterLevel = 0;

// Buffered communication trace
struct TraceRecord {
    Message message;
    const char* event;
    int64_t timestampUs;
};

static TraceRecord traceBuffer[TRACE_CAPACITY];
static size_t traceCount = 0;
static uint32_t lostTraceRecords = 0;

static portMUX_TYPE traceMux = portMUX_INITIALIZER_UNLOCKED;

static void recordTrace(
    const Message& message,
    const char* event,
    int64_t timestampUs
) {
    portENTER_CRITICAL(&traceMux);

    if (traceCount < TRACE_CAPACITY) {
        traceBuffer[traceCount++] = {
            message,
            event,
            timestampUs
        };
    } else {
        lostTraceRecords++;
    }

    portEXIT_CRITICAL(&traceMux);
}

// Initialise communication resources
bool initCommunication(MessagePolicy policy) {
    currentPolicy = policy;

    bufferMutex = xSemaphoreCreateMutex();

    pendingSemaphore = xSemaphoreCreateCounting(
        BUFFER_CAPACITY,
        0
    );

    receiverQueue = xQueueCreate(
        BUFFER_CAPACITY,
        sizeof(Message)
    );

    if (!bufferMutex || !pendingSemaphore || !receiverQueue) {
        if (bufferMutex) vSemaphoreDelete(bufferMutex);
        if (pendingSemaphore) vSemaphoreDelete(pendingSemaphore);
        if (receiverQueue) vQueueDelete(receiverQueue);

        bufferMutex = nullptr;
        pendingSemaphore = nullptr;
        receiverQueue = nullptr;

        return false;
    }

    return true;
}

// Generate and enqueue a message
bool enqueueMessage(MessageType type, float waterLevel) {
    int64_t eventTimeUs = esp_timer_get_time();

    xSemaphoreTake(bufferMutex, portMAX_DELAY);

    Message message = {
        nextMessageId++,
        type,
        waterLevel,
        eventTimeUs
    };

    recordTrace(message, "GENERATED", eventTimeUs);

    if (pendingCount >= BUFFER_CAPACITY) {
        recordTrace(
            message,
            "PENDING_FULL",
            esp_timer_get_time()
        );

        xSemaphoreGive(bufferMutex);
        return false;
    }

    pendingBuffer[pendingCount++] = message;

    recordTrace(
        message,
        "ENQUEUED",
        esp_timer_get_time()
    );

    xSemaphoreGive(bufferMutex);
    xSemaphoreGive(pendingSemaphore);

    return true;
}

// Select message based on communication policy
static size_t selectNextMessage() {
    // FIFO: select oldest waiting message
    if (currentPolicy == MessagePolicy::FIFO) {
        return 0;
    }

    // Urgent-first: select oldest urgent message
    for (size_t i = 0; i < pendingCount; i++) {
        if (pendingBuffer[i].type == MessageType::URGENT) {
            return i;
        }
    }

    // No urgent message: select oldest routine message
    return 0;
}

// Link processing
void processNextMessage() {
    xSemaphoreTake(pendingSemaphore, portMAX_DELAY);
    xSemaphoreTake(bufferMutex, portMAX_DELAY);

    size_t selectedIndex = selectNextMessage();

    Message message = pendingBuffer[selectedIndex];

    // Remove selected message and preserve arrival order
    for (size_t i = selectedIndex; i + 1 < pendingCount; i++) {
        pendingBuffer[i] = pendingBuffer[i + 1];
    }

    pendingCount--;

    xSemaphoreGive(bufferMutex);

    recordTrace(
        message,
        "TX_START",
        esp_timer_get_time()
    );

    // Simulated transmission; no other message is selected while it is in progress.
    vTaskDelay(pdMS_TO_TICKS(LINK_DELAY_MS));

    recordTrace(
        message,
        "TX_FINISH",
        esp_timer_get_time()
    );

    if (xQueueSend(receiverQueue, &message, 0) != pdPASS) {
        recordTrace(
            message,
            "RECEIVER_QUEUE_FULL",
            esp_timer_get_time()
        );
    }
}

// Receiver processing
void processReceivedMessage() {
    Message message;

    if (xQueueReceive(
        receiverQueue,
        &message,
        portMAX_DELAY
    ) == pdPASS) {

        recordTrace(
            message,
            "RECEIVER_START",
            esp_timer_get_time()
        );

        if (message.type == MessageType::URGENT) {
            activateAlarm();
        } else {
            xSemaphoreTake(bufferMutex, portMAX_DELAY);
            lastRoutineWaterLevel = message.waterLevel;
            xSemaphoreGive(bufferMutex);
        }

        recordTrace(
            message,
            "RECEIVER_DONE",
            esp_timer_get_time()
        );
    }
}

float getLastRoutineWaterLevel() {
    xSemaphoreTake(bufferMutex, portMAX_DELAY);
    float level = lastRoutineWaterLevel;
    xSemaphoreGive(bufferMutex);

    return level;
}

// Print communication trace for testing
void printCommunicationTrace() {
    size_t count;
    uint32_t lost;

    portENTER_CRITICAL(&traceMux);
    count = traceCount;
    lost = lostTraceRecords;
    portEXIT_CRITICAL(&traceMux);

    Serial.println(
        "message_id,type,event,water_level,"
        "generation_us,timestamp_us,elapsed_ms"
    );

    for (size_t i = 0; i < count; i++) {
        const TraceRecord& record = traceBuffer[i];

        const char* type =
            record.message.type == MessageType::URGENT
                ? "URGENT"
                : "ROUTINE";

        double elapsedMs =
            (record.timestampUs -
             record.message.eventTimeUs) / 1000.0;

        Serial.printf(
            "M%03lu,%s,%s,%.1f,%lld,%lld,%.3f\n",
            (unsigned long)record.message.id,
            type,
            record.event,
            record.message.waterLevel,
            (long long)record.message.eventTimeUs,
            (long long)record.timestampUs,
            elapsedMs
        );
    }

    Serial.printf(
        "Lost trace records: %lu\n",
        (unsigned long)lost
    );
}
