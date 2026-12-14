#pragma once
// The session ticks the clock itself (MasterClock::dispatchTick); the timer never runs.
#include <cstdint>
typedef void* esp_timer_handle_t;
enum { ESP_TIMER_TASK = 0 };
struct esp_timer_create_args_t { void (*callback)(void*); void* arg; int dispatch_method; const char* name; };
inline int esp_timer_create(const esp_timer_create_args_t*, esp_timer_handle_t* h) { static int t; *h = &t; return 0; }
inline int esp_timer_start_periodic(esp_timer_handle_t, uint64_t) { return 0; }
inline int esp_timer_restart(esp_timer_handle_t, uint64_t) { return 0; }
inline int esp_timer_stop(esp_timer_handle_t) { return 0; }
