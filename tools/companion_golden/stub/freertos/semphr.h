#pragma once
#include "FreeRTOS.h"
inline SemaphoreHandle_t golden_handle() { static int h; return &h; }
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return golden_handle(); }
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { return golden_handle(); }
inline BaseType_t xSemaphoreTake(SemaphoreHandle_t, TickType_t) { return pdTRUE; }
inline BaseType_t xSemaphoreGive(SemaphoreHandle_t) { return pdTRUE; }
inline BaseType_t xSemaphoreTakeRecursive(SemaphoreHandle_t, TickType_t) { return pdTRUE; }
inline BaseType_t xSemaphoreGiveRecursive(SemaphoreHandle_t) { return pdTRUE; }
