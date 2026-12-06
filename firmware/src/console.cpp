#include "console.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "model/ring_log.h"

static constexpr size_t CONSOLE_RING_BYTES = 8192;
static RingLog ring(CONSOLE_RING_BYTES);
static SemaphoreHandle_t mtx = nullptr;

// Created on first use. The first print happens in setup() before the relay/OTA tasks exist, so this is not racy.
static SemaphoreHandle_t lock() {
  if (!mtx) mtx = xSemaphoreCreateMutex();
  if (mtx) xSemaphoreTake(mtx, portMAX_DELAY);
  return mtx;
}
static void unlock(SemaphoreHandle_t m) {
  if (m) xSemaphoreGive(m);
}

namespace {
class ConsolePrint : public Print {
 public:
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *p, size_t n) override {
    Serial.write(p, n);   // outside the lock
    SemaphoreHandle_t m = lock();
    ring.write((const char *)p, n);
    unlock(m);
    return n;
  }
};
ConsolePrint consolePrint;
}  // namespace

Print &Con = consolePrint;

size_t consoleRead(uint64_t since, char *out, size_t max, uint64_t *next, bool *gap) {
  SemaphoreHandle_t m = lock();
  const size_t n = ring.read(since, out, max, next, gap);
  unlock(m);
  return n;
}
