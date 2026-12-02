#pragma once
// Индикация состояния Transporter. Один вызывающий — core 1.
//
// Соответствие требованиям:
//  1) идёт прошивка (запись секторов)      -> ровный КРАСНЫЙ
//  2) USB_KEY, цели на GP0/GP1 нет         -> мигание СИНИМ   500/500 мс
//  3) цель есть, но НЕ в UBOOT             -> мигание ЗЕЛЁНЫМ 500/500 мс
//  4) USB_KEY + цель есть, но НЕ в UBOOT   -> мигание СИНИЙ/ЗЕЛЁНЫЙ 300/300 мс
//  5) цель в UBOOT (BOOT)                  -> ровный ЗЕЛЁНЫЙ

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    LED_ST_OFF = 0,        // до инициализации
    LED_ST_KEY_IDLE,       // (2) ключ, никого нет
    LED_ST_TARGET_NOBOOT,  // (3) цель подключена, не UBOOT
    LED_ST_KEY_TARGET,     // (4) ключ + цель, не UBOOT
    LED_ST_BOOT,           // (5) UBOOT готов
    LED_ST_WRITING,        // (1) идёт запись
    LED_ST_ERROR           // ошибка (ровный красный мигающий 100/100)
} led_state_t;

void led_init(void);

// Немедленно выставить состояние (без блокировок).
void led_set_state(led_state_t st);

// Неблокирующий тик: вызывать из циклов core 1 не реже раза в ~10 мс.
// Сам решает, когда переключить фазу мигания и переотправить кадр WS2812.
void led_task(void);

// Совместимость со старым кодом recovery.c/pio_host.c: rgb(r,g,b).
// Оставляет прежние вызовы рабочими, переводя их в прямой цвет.
void rgb(bool r, bool g, bool b);

// Прямая установка цвета (используется rgb() и тестовыми командами).
void led_direct(uint8_t r, uint8_t g, uint8_t b);

// Вернуть управление автоматной индикации после led_direct().
void led_resume_auto(void);

// Отложенная отправка кадра WS2812. Вызывать из цикла core 0.
// На GPIO-платах пустая: hw_show() применяет цвет сразу.
void led_flush(void);
