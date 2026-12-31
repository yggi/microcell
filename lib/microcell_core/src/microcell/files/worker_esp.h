#pragma once
// A worker (worker.h) that is a FreeRTOS task: the jobs given are run in the order they came.
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "worker.h"

namespace mc::files {

class TaskWorker : public Worker {
public:
  // False where there is no memory for it: jobs are then done at once, by whoever gives them
  bool begin(const char* name, uint32_t stack, UBaseType_t priority, BaseType_t core) {
    queue = xQueueCreate(DEPTH, sizeof(Job*));
    if (!queue) return false;
    if (xTaskCreatePinnedToCore(run, name, stack, this, priority, nullptr, core) == pdPASS) return true;
    vQueueDelete(queue);
    queue = nullptr;
    return false;
  }
  void give(Job& job) override {
    Job* j = &job;
    if (!queue || xQueueSend(queue, &j, 0) != pdPASS) job.run();
  }

private:
  static constexpr UBaseType_t DEPTH = 4;  // givers, each with one job at a time
  static void run(void* self) {
    for (Job* j;;)
      if (xQueueReceive(static_cast<TaskWorker*>(self)->queue, &j, portMAX_DELAY) == pdTRUE) j->run();
  }
  QueueHandle_t queue = nullptr;
};

}  // namespace mc::files
