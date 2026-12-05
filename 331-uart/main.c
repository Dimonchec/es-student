#include "platform/platform.h"
#include "logic/api/api.h"
#include "stdio-text-protocol/stdio-text-protocol.h"
#include "led-task/led-task.h"
#include "button-task/button-task.h"
#include "pi-task/pi-task.h"
#include "edge-task/edge-task.h"
#include "uart-task/uart-task.h"   // <--- ДОБАВИТЬ
#include "logging/log.h"          // <--- ДОБАВИТЬ
#include "systime/systime.h"      // <--- ДОБАВИТЬ
#include "firmware.h"             // <--- ДОБАВИТЬ

int main()
{
    platform_init();
    led_task_init();
    button_task_init(led_task_next_state);
    pi_task_init();
    stdio_text_protocol_init();

    LOG_INF("%s %s\n", FIRMWARE_NAME, FIRMWARE_VERSION);

    while (1) {
        const command_t *command = stdio_text_protocol_handle();
        if (command != NULL) api_handle(command);
        
        led_task_handle();
        button_task_handle();
        pi_task_handle();
        edge_task_handle();
        uart_task_handle(); // <--- ДОБАВИТЬ
    }
}