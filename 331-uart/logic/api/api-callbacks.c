#include "api/api-commands.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>

#include "device/device.h"
#include "systime/systime.h"
#include "firmware.h"
#include "led-task/led-task.h"
#include "button-task/button-task.h"
#include "pi-task/pi-task.h"
#include "edge-task/edge-task.h"
#include "uart-task/uart-task.h"
#include "block-task/block-task.h"

// <--- ПРОТОТИПЫ
static void print_errors(uint32_t errors);
static void print_block(const uint8_t *data, size_t size, uint32_t errors);

// <--- ГЛОБАЛЬНАЯ ПЕРЕМЕННАЯ ДЛЯ РЕЖИМА
static const char *block_mode = "irq";

static bool parse_u32(const char *text, uint32_t *value)
{
    if (!isdigit((unsigned char)text[0])) return false;
    char *end;
    errno = 0;
    unsigned long number = strtoul(text, &end, 10);
    if (*end != '\0' || errno == ERANGE || number > UINT32_MAX) return false;
    *value = (uint32_t)number;
    return true;
}

static void print_led_state(void)
{
    led_state_t state = led_task_get_state();
    uint32_t period = led_task_get_period_ms();
    const char *name = (state == LED_STATE_OFF) ? "off" :
                       (state == LED_STATE_ON) ? "on" : "blink";
    printf("led: %s, period %u ms\n", name, (unsigned)period);
}

static void cmd_help(const command_t *cmd) { (void)cmd; }

static void cmd_info(const command_t *cmd)
{
    (void)cmd;
    device_info_t info;
    device_get_info(&info, FIRMWARE_PROJECT, FIRMWARE_VERSION, FIRMWARE_REPO);
    
    printf("name: %s\n", FIRMWARE_NAME);
    printf("version: %s\n", info.version);
    printf("project: %s\n", info.project);
    printf("repo: %s\n", info.repo);
    printf("board: %s\n", info.board);
    printf("serial: %s\n", info.serial);
    printf("chip: manufacturer 0x%03x, part 0x%04x, revision %u\n", 
           (unsigned)info.manufacturer, (unsigned)info.part, (unsigned)info.revision);
    printf("pico-sdk: %s\n", info.sdk_version);
}

static void cmd_uptime(const command_t *cmd) { (void)cmd; printf("uptime: %llu ms\n", systime_ms()); }
static void cmd_led_enable(const command_t *cmd) { (void)cmd; led_task_set_state(LED_STATE_ON); print_led_state(); }
static void cmd_led_disable(const command_t *cmd) { (void)cmd; led_task_set_state(LED_STATE_OFF); print_led_state(); }
static void cmd_led_blink(const command_t *cmd) { (void)cmd; led_task_set_state(LED_STATE_BLINK); print_led_state(); }

static void cmd_led_period(const command_t *cmd)
{
    uint32_t period_ms;
    if (cmd->argc != 1 || !parse_u32(cmd->argv[0], &period_ms))
    {
        printf("error: usage led_period <period_ms>\n");
        return;
    }
    if (!led_task_set_period_ms(period_ms))
    {
        printf("error: period_ms must be greater than 0\n");
        return;
    }
    print_led_state();
}

static void cmd_button(const command_t *cmd)
{
    (void)cmd;
    bool pressed = button_task_is_pressed();
    uint32_t count = button_task_get_press_count();
    printf("button: %s, presses %u\n", pressed ? "pressed" : "released", (unsigned)count);
}

static void cmd_pi_start(const command_t *cmd)
{
    if (pi_task_is_busy()) { printf("error: pi is busy\n"); return; }

    uint32_t terms = 1000000;
    if (cmd->argc > 1) { printf("error: usage pi_start [terms]\n"); return; }

    if (cmd->argc == 1)
    {
        char *endptr;
        long val = strtol(cmd->argv[0], &endptr, 10);
        if (*endptr != '\0' || val <= 0) 
        { 
            if (*endptr == '\0' && val == 0) printf("error: terms must be greater than 0\n");
            else printf("error: usage pi_start [terms]\n"); 
            return; 
        }
        terms = (uint32_t)val;
    }
    pi_task_start(terms);
    printf("pi: started, %u terms\n", (unsigned)terms);
}

static void cmd_pi(const command_t *cmd)
{
    (void)cmd;
    if (pi_task_is_done()) 
        printf("pi: %.9f in %u ms\n", pi_task_get_result(), (unsigned)pi_task_get_time_ms());
    else if (pi_task_is_busy())
        printf("pi: running\n");
    else
        printf("pi: not started\n");
}

static void print_edge(platform_line_mode_t mode, bool ok, uint32_t rise_us, uint32_t fall_us)
{
    if (!ok)
    {
        printf("edge %s: timeout\n", (mode == PLATFORM_LINE_PUSH_PULL) ? "pp" : "od");
        return;
    }
    printf("edge %s: rise %.1f ms, fall %.1f ms\n",
           (mode == PLATFORM_LINE_PUSH_PULL) ? "pp" : "od",
           (double)rise_us / 1000.0, (double)fall_us / 1000.0);
}

static void cmd_edge(const command_t *cmd)
{
    if (cmd->argc != 1)
    {
        printf("error: usage edge pp|od\n");
        return;
    }
    
    platform_line_mode_t mode;
    if (strcmp(cmd->argv[0], "pp") == 0) mode = PLATFORM_LINE_PUSH_PULL;
    else if (strcmp(cmd->argv[0], "od") == 0) mode = PLATFORM_LINE_OPEN_DRAIN;
    else 
    {
        printf("error: usage edge pp|od\n");
        return;
    }
    
    if (!edge_task_start(mode, print_edge))
    {
        printf("error: edge is busy\n");
        return;
    }
}

#define ECHO_MAX 32

static void print_bytes(const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++)
    {
        if (isprint(data[i])) printf("%c", data[i]);
        else printf(".");
    }
}

// <--- РЕАЛИЗАЦИЯ print_errors
static void print_errors(uint32_t errors)
{
    if (errors == 0)
    {
        printf("err: none");
        return;
    }
    printf("err:");
    if (errors & PLATFORM_UART_FE) printf(" FE");
    if (errors & PLATFORM_UART_PE) printf(" PE");
    if (errors & PLATFORM_UART_BE) printf(" BE");
    if (errors & PLATFORM_UART_OE) printf(" OE");
}

static void print_echo(const uint8_t *data, size_t size, uint32_t errors)
{
    printf("rx: ");
    print_bytes(data, size);
    printf(" ");
    print_errors(errors);
    printf("\n");
}

static void cmd_loop(const command_t *cmd)
{
    if (cmd->argc != 1)
    {
        printf("error: usage loop internal|pins\n");
        return;
    }

    if (strcmp(cmd->argv[0], "internal") == 0)
    {
        platform_uart_loop_set(true);
        printf("loop: internal\n");
    }
    else if (strcmp(cmd->argv[0], "pins") == 0)
    {
        platform_uart_loop_set(false);
        printf("loop: pins\n");
    }
    else
    {
        printf("error: usage loop internal|pins\n");
    }
}

static void cmd_echo(const command_t *cmd)
{
    if (cmd->argc != 1)
    {
        printf("error: usage echo <text>\n");
        return;
    }

    size_t len = strlen(cmd->argv[0]);
    if (len > ECHO_MAX)
    {
        printf("error: text longer than %d\n", ECHO_MAX);
        return;
    }

    if (!uart_task_start(PLATFORM_UART0, PLATFORM_UART0, (const uint8_t *)cmd->argv[0], len, print_echo))
    {
        printf("error: uart is busy\n");
    }
}

#define LINK_MAX 32
static const char text_line[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV";

static void print_link_back(const uint8_t *data, size_t size, uint32_t errors);

static void print_link_forth(const uint8_t *data, size_t size, uint32_t errors)
{
    printf("0->1: ");
    for (size_t i = 0; i < size; i++) printf("%c", data[i]);
    printf(" ");
    print_errors(errors);
    printf("\n");
    
    uart_task_start(PLATFORM_UART1, PLATFORM_UART0, data, size, print_link_back);
}

static void print_link_back(const uint8_t *data, size_t size, uint32_t errors)
{
    printf("1->0: ");
    for (size_t i = 0; i < size; i++) printf("%c", data[i]);
    printf(" ");
    print_errors(errors);
    printf("\n");
}

static void cmd_link(const command_t *cmd)
{
    if (cmd->argc != 1)
    {
        printf("error: usage link <text>\n");
        return;
    }
    size_t len = strlen(cmd->argv[0]);
    if (len > LINK_MAX)
    {
        printf("error: text longer than %d\n", LINK_MAX);
        return;
    }
    if (!uart_task_start(PLATFORM_UART0, PLATFORM_UART1, (const uint8_t *)cmd->argv[0], len, print_link_forth))
    {
        printf("error: uart is busy\n");
    }
}

static void cmd_baud_shift(const command_t *cmd)
{
    if (cmd->argc != 1)
    {
        printf("error: usage baud_shift <percent>\n");
        return;
    }
    int percent = atoi(cmd->argv[0]);
    if (percent < -50 || percent > 50)
    {
        printf("error: percent must be -50..50\n");
        return;
    }
    uint32_t new_baud = 115200 * (100 + percent) / 100;
    uint32_t actual = platform_uart_baud_set(PLATFORM_UART1, new_baud);
    printf("baud_shift: uart1 %u baud\n", (unsigned)actual);
}

static void print_text(const uint8_t *data, size_t size, uint32_t errors)
{
    printf("text: %d chars ", (int)size);
    for (size_t i = 0; i < size; i++) printf("%c", data[i]);
    printf(" ");
    print_errors(errors);
    printf("\n");
}

static void cmd_text(const command_t *cmd)
{
    (void)cmd;
    uart_task_start(PLATFORM_UART1, PLATFORM_UART0, (const uint8_t *)text_line, strlen(text_line), print_text);
}

static void cmd_parity(const command_t *cmd)
{
    if (cmd->argc != 2)
    {
        printf("error: usage parity none|even|odd none|even|odd\n");
        return;
    }
    
    platform_parity_t p0, p1;
    
    if (strcmp(cmd->argv[0], "none") == 0) p0 = PLATFORM_PARITY_NONE;
    else if (strcmp(cmd->argv[0], "even") == 0) p0 = PLATFORM_PARITY_EVEN;
    else if (strcmp(cmd->argv[0], "odd") == 0) p0 = PLATFORM_PARITY_ODD;
    else { printf("error: usage parity none|even|odd none|even|odd\n"); return; }
    
    if (strcmp(cmd->argv[1], "none") == 0) p1 = PLATFORM_PARITY_NONE;
    else if (strcmp(cmd->argv[1], "even") == 0) p1 = PLATFORM_PARITY_EVEN;
    else if (strcmp(cmd->argv[1], "odd") == 0) p1 = PLATFORM_PARITY_ODD;
    else { printf("error: usage parity none|even|odd none|even|odd\n"); return; }
    
    platform_uart_parity_set(PLATFORM_UART0, p0);
    platform_uart_parity_set(PLATFORM_UART1, p1);
    
    printf("parity: uart0 %s, uart1 %s\n", cmd->argv[0], cmd->argv[1]);
}

// <--- РЕАЛИЗАЦИЯ print_block С ИСПОЛЬЗОВАНИЕМ block_mode
#define BLOCK_SIZE 64

static void print_block(const uint8_t *data, size_t size, uint32_t errors)
{
    static const uint8_t block[BLOCK_SIZE] = {
        0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
        16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
        32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47,
        48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63
    };
    
    size_t match = 0;
    for (size_t i = 0; i < size && i < BLOCK_SIZE; i++)
    {
        if (data[i] == block[i]) match++;
    }
    
    printf("block %s: %u/%u match, ", 
           block_mode,
           (unsigned)match, (unsigned)BLOCK_SIZE);
    print_errors(errors);
    printf("\n");
    
    platform_uart_rx_irq_set(false);
}

static void cmd_block(const command_t *cmd)
{
    if (cmd->argc != 1)
    {
        printf("error: usage block irq|poll\n");
        return;
    }
    
    bool use_irq;
    if (strcmp(cmd->argv[0], "irq") == 0) use_irq = true;
    else if (strcmp(cmd->argv[0], "poll") == 0) use_irq = false;
    else 
    {
        printf("error: usage block irq|poll\n");
        return;
    }
    
    block_mode = use_irq ? "irq" : "poll";
    
    uint8_t block[BLOCK_SIZE];
    for (int i = 0; i < BLOCK_SIZE; i++) block[i] = i;
    
    platform_uart_rx_irq_set(use_irq);
    
    if (!uart_task_start(PLATFORM_UART1, PLATFORM_UART0, block, BLOCK_SIZE, print_block))
    {
        platform_uart_rx_irq_set(false);
        printf("error: uart is busy\n");
    }
}

#define SCOPE_SAMPLES PLATFORM_BLOCK_MAX
#define SCOPE_BAUD_MIN 9600
#define SCOPE_TEXT_MAX 4

static uint32_t scope_baud = 115200;
static uint16_t scope_samples_buf[SCOPE_SAMPLES];
static uint32_t scope_count_buf;

static void print_scope_rx(const uint8_t *data, size_t size, uint32_t errors)
{
    if (size >= 1)
    {
        // <--- ПОЛНЫЙ ЗАГОЛОВОК В ОДНОЙ СТРОКЕ
        printf("scope: %u samples, %u Hz, %u baud, uart1 %c ", 
               (unsigned)scope_count_buf, (unsigned)PLATFORM_SAMPLE_RATE_HZ,
               (unsigned)scope_baud,
               data[0]);
        print_errors(errors);
        printf("\n");

        // <--- ВЫВОДИМ ОТСЧЁТЫ
        for (uint32_t i = 0; i < scope_count_buf; i++)
        {
            if (i % 16 == 0) printf("\n");
            printf(" %u", scope_samples_buf[i]);
        }
        printf("\nscope: end\n");
    }
}

static void print_scope(const uint16_t *samples, uint32_t count, uint32_t time_us)
{
    (void)time_us;
    
    // Сохраняем отсчёты
    scope_count_buf = count;
    for (uint32_t i = 0; i < count && i < SCOPE_SAMPLES; i++)
    {
        scope_samples_buf[i] = samples[i];
    }
    
    // Запускаем приём UART1 (заголовок будет выведен в print_scope_rx)
    uart_task_start(PLATFORM_UART0, PLATFORM_UART1, (const uint8_t *)"U", 1, print_scope_rx);
}

static void cmd_scope(const command_t *cmd)
{
    if (cmd->argc != 2)
    {
        printf("error: usage scope <baud> <text>\n");
        return;
    }

    uint32_t baud;
    if (!parse_u32(cmd->argv[0], &baud))
    {
        printf("error: usage scope <baud> <text>\n");
        return;
    }
    if (baud < SCOPE_BAUD_MIN || baud > 115200)
    {
        printf("error: usage scope <baud> <text>\n");
        return;
    }
    if (strlen(cmd->argv[1]) > SCOPE_TEXT_MAX)
    {
        printf("error: usage scope <baud> <text>\n");
        return;
    }

    scope_baud = baud;
    platform_uart_baud_set(PLATFORM_UART1, baud);

    if (!block_task_start(SCOPE_SAMPLES, print_scope))
    {
        printf("error: adc busy\n");
        return;
    }
}

// ТАБЛИЦА БЕЗ ПРОФИЛИРОВАНИЯ
const api_command_t api_commands[] = {
    { "help",           "list of commands",                        cmd_help },
    { "info",           "device passport",                         cmd_info },
    { "uptime",         "time since reset",                        cmd_uptime },
    { "led_enable",     "turn LED on",                             cmd_led_enable },
    { "led_disable",    "turn LED off",                            cmd_led_disable },
    { "led_blink",      "start blinking",                          cmd_led_blink },
    { "led_period",     "set blink period in ms: led_period <ms>", cmd_led_period },
    { "button",         "button state and press count",            cmd_button },
    { "pi_start",       "start pi calculation: pi_start [terms]",  cmd_pi_start },
    { "pi",             "get last pi result",                      cmd_pi },
    { "edge", "rise and fall of the RC line: edge pp|od", cmd_edge },
    { "loop", "UART0 loopback: loop internal|pins", cmd_loop },
    { "echo", "text through UART0 and back: echo <text>", cmd_echo },
    { "link", "text from UART0 to UART1 and back: link <text>", cmd_link },
    { "baud_shift", "shift UART1 baud rate: baud_shift <percent>", cmd_baud_shift },
    { "text", "32 characters from UART1 to UART0", cmd_text },
    { "parity", "parity of UART0 and UART1: parity <rx> <tx>", cmd_parity },
    { "block", "64 bytes from UART1 to UART0: block irq|poll", cmd_block },
    { "scope", "UART0 line on ADC: scope <baud> <text>", cmd_scope },
};

const uint32_t api_command_count = sizeof(api_commands) / sizeof(api_commands[0]);