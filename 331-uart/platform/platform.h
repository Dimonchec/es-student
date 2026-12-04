#pragma once
#include <stdbool.h>
#include <stdint.h>

void platform_init(void);
void platform_led_set(bool on);
bool platform_button_read(void);
float platform_voltage_read(void); // <--- ДОБАВЛЕНО

// --- РЕЖИМ ЛИНИИ ---
typedef enum {
    PLATFORM_LINE_PUSH_PULL,
    PLATFORM_LINE_OPEN_DRAIN,
} platform_line_mode_t;

void platform_line_set(platform_line_mode_t mode, bool high);