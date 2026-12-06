#pragma once
// The board's console: everything printed goes to USB Serial AND to an 8 KB in-memory ring that the web page
// (/log) shows, so the page mirrors the serial monitor. Use `Con.print/printf/println` instead of `Serial.…`.
// Safe from any task (the ring is behind a FreeRTOS mutex; Serial is never called with it held).
#include <Print.h>
#include <stddef.h>
#include <stdint.h>

extern Print &Con;

// Same contract as RingLog::read (model/ring_log.h), under the console lock.
size_t consoleRead(uint64_t since, char *out, size_t max, uint64_t *next, bool *gap);
