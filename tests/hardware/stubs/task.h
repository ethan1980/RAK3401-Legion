#pragma once
#include <cstdint>
using StackType_t = uint32_t;
inline uint32_t uxTaskGetStackHighWaterMark(void *) { return 128; }
inline const char *pcTaskGetName(void *) { return "test-loop-task-name"; }
using TaskHandle_t = void *;
inline TaskHandle_t xTaskGetCurrentTaskHandle()
{
    static thread_local char task;
    return &task;
}
