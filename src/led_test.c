// Автономный тест индикации Transporter.
// Никакого USB_KEY, никакого PIO-USB host: только светодиод и консоль.
// Проверяет все пять требуемых режимов по кругу, каждый 8 секунд.
//
// Сборка: cmake --build build-led-test --target fm1_led_test

#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"

#include "led.h"

// Сколько держать каждое состояние, мс.
#define STATE_HOLD_MS 8000

typedef struct {
    led_state_t st;
    const char *name;
    const char *expect;
} demo_t;

static const demo_t demo[] = {
    { LED_ST_WRITING,       "WRITING",       "solid RED"                  },
    { LED_ST_KEY_IDLE,      "KEY_IDLE",      "BLUE blink 500/500 ms"      },
    { LED_ST_TARGET_NOBOOT, "TARGET_NOBOOT", "GREEN blink 500/500 ms"     },
    { LED_ST_KEY_TARGET,    "KEY_TARGET",    "BLUE/GREEN blink 300/300 ms"},
    { LED_ST_BOOT,          "BOOT",          "solid GREEN"                },
    { LED_ST_ERROR,         "ERROR",         "RED blink 100/100 ms"       },
};

int main(void) {
    // Та же частота, что и в боевой прошивке: делитель WS2812 считается от неё.
    set_sys_clock_khz(120000, true);

    // stdio по USB не поднимаем (в боевой прошивке свой CDC); здесь UART для простоты.
    stdio_init_all();
    sleep_ms(1500);

    printf("\n=== Transporter LED test ===\n");
    printf("clk_sys = %u Hz\n", (unsigned)clock_get_hz(clk_sys));

    led_init();
    printf("led_init done\n");

    // Прямая проверка каналов: по 1 с каждый, без автоматной логики.
    printf("\n-- direct RGB check --\n");
    const struct { const char *n; uint8_t r, g, b; } ch[] = {
        {"RED",   48, 0,  0},
        {"GREEN", 0,  48, 0},
        {"BLUE",  0,  0,  48},
        {"OFF",   0,  0,  0},
    };
    for (unsigned i = 0; i < 4; i++) {
        printf("direct %s\n", ch[i].n);
        led_direct(ch[i].r, ch[i].g, ch[i].b);
        led_flush();                 // <-- отправить кадр
        sleep_ms(1000);
    }
    led_resume_auto();

    printf("\n-- state machine cycle --\n");
    unsigned idx = 0;
    uint64_t next = time_us_64();

    for (;;) {
        if (time_us_64() >= next) {
            printf("[%2u s] %-14s expect: %s\n",
                   (unsigned)(time_us_64() / 1000000ull),
                   demo[idx].name, demo[idx].expect);
            led_set_state(demo[idx].st);
            idx = (idx + 1) % (sizeof(demo) / sizeof(demo[0]));
            next = time_us_64() + (uint64_t)STATE_HOLD_MS * 1000ull;
        }
        led_task();
        // Тик чаще, чем самая короткая половина периода (100 мс у ERROR).
        led_flush();
        sleep_ms(5);
    }
}
