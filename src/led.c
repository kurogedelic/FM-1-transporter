// Индикация Transporter: WS2812B (RP2040-Zero) или три GPIO-LED (XIAO/Probe).
// Драйвер WS2812 занимает свободную SM на PIO0 (key=sm0, sof=sm1, led=sm2);
// PIO1 целиком отдан Pico-PIO-USB, его не трогаем.

#include "led.h"
#include "board.h"

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"

#if FM1T_LED_KIND_WS2812
#include "ws2812.pio.h"
#endif

// Периоды мигания, мс (half-period: столько горит, столько не горит).
#define BLINK_SLOW_MS 500     // состояния (2) и (3)
#define BLINK_FAST_MS 300     // состояние (4)
#define BLINK_ERR_MS  100     // ошибка

static led_state_t state = LED_ST_OFF;
static bool phase;                 // false = первая половина периода
static uint64_t next_toggle_us;
static bool direct_mode;           // true после led_direct()/rgb()
static uint8_t direct_rgb[3];

#if FM1T_LED_KIND_WS2812
static PIO led_pio = pio0;
static uint led_sm;
static uint led_off;
static bool led_ready;

// WS2812B ждёт GRB старшим битом вперёд; autopull threshold 24, shift right.
static inline uint32_t grb_word(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)g << 16 | (uint32_t)r << 8 | (uint32_t)b) << 8;
}

static void ws_send(uint8_t r, uint8_t g, uint8_t b) {
    if (!led_ready) return;
    // Блокирующая запись одного слова: 24 бита * 1.25 мкс = 30 мкс.
    // Допустимо: вызывается не чаще раза в 100 мс и вне тайминг-критичных окон.
    pio_sm_put_blocking(led_pio, led_sm, grb_word(r, g, b));
}
#endif

static void hw_init(void) {
#if FM1T_LED_KIND_WS2812
    led_off = pio_add_program(led_pio, &ws2812_program);
    led_sm = pio_claim_unused_sm(led_pio, true);   // ожидаем sm2 на PIO0
    pio_gpio_init(led_pio, WS2812_PIN);
    gpio_set_drive_strength(WS2812_PIN, GPIO_DRIVE_STRENGTH_4MA);
    gpio_set_slew_rate(WS2812_PIN, GPIO_SLEW_RATE_FAST);

    pio_sm_config c = ws2812_program_get_default_config(led_off);
    sm_config_set_set_pins(&c, WS2812_PIN, 1);
    sm_config_set_out_pins(&c, WS2812_PIN, 1);
    sm_config_set_sideset_pins(&c, WS2812_PIN);
    sm_config_set_out_shift(&c, true, true, 24);   // shift right, autopull, 24 бита
    // Ровно 15 тактов на бит при clk_sys=120 МГц -> PIO 12 МГц.
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / 12000000.0f);
    pio_sm_init(led_pio, led_sm, led_off, &c);
    pio_sm_set_enabled(led_pio, led_sm, true);
    led_ready = true;
    ws_send(0, 0, 0);
#else
    gpio_init(LED_R); gpio_set_dir(LED_R, GPIO_OUT);
    gpio_init(LED_G); gpio_set_dir(LED_G, GPIO_OUT);
    gpio_init(LED_B); gpio_set_dir(LED_B, GPIO_OUT);
#endif
}

static void hw_show(uint8_t r, uint8_t g, uint8_t b) {
#if FM1T_LED_KIND_WS2812
    ws_send(r, g, b);
#else
    // Пороговая индикация: любой ненулевой канал -> полный ток светодиода.
    gpio_put(LED_R, LED_ON ? (r != 0) : (r == 0));
    gpio_put(LED_G, LED_ON ? (g != 0) : (g == 0));
    gpio_put(LED_B, LED_ON ? (b != 0) : (b == 0));
#endif
}

void led_init(void) {
    hw_init();
    state = LED_ST_KEY_IDLE;
    phase = false;
    direct_mode = false;
    next_toggle_us = time_us_64();
    hw_show(0, 0, 0);
}

void led_set_state(led_state_t st) {
    if (state == st) return;
    state = st;
    phase = false;
    direct_mode = false;
    next_toggle_us = time_us_64();   // показать новую фазу немедленно
}

void led_direct(uint8_t r, uint8_t g, uint8_t b) {
    direct_mode = true;
    direct_rgb[0] = r; direct_rgb[1] = g; direct_rgb[2] = b;
    hw_show(r, g, b);
}

void led_resume_auto(void) {
    direct_mode = false;
    next_toggle_us = time_us_64();
}

void rgb(bool r, bool g, bool b) {
    const uint8_t v = FM1T_LED_BRIGHTNESS;
    led_direct(r ? v : 0, g ? v : 0, b ? v : 0);
}

void led_task(void) {
    if (direct_mode) return;

    uint64_t now = time_us_64();
    if (now < next_toggle_us) return;

    const uint8_t v = FM1T_LED_BRIGHTNESS;
    uint32_t half_ms;
    uint8_t r = 0, g = 0, b = 0;

    switch (state) {
    case LED_ST_WRITING:                 // (1) прошивка идёт — ровный красный
        hw_show(v, 0, 0);
        next_toggle_us = now + 200000ull;   // переподтверждаем цвет раз в 200 мс
        return;

    case LED_ST_BOOT:                    // (5) UBOOT — ровный зелёный
        hw_show(0, v, 0);
        next_toggle_us = now + 200000ull;
        return;

    case LED_ST_KEY_IDLE:                // (2) синий 500/500
        half_ms = BLINK_SLOW_MS;
        if (!phase) b = v;
        break;

    case LED_ST_TARGET_NOBOOT:           // (3) зелёный 500/500
        half_ms = BLINK_SLOW_MS;
        if (!phase) g = v;
        break;

    case LED_ST_KEY_TARGET:              // (4) синий/зелёный 300/300
        half_ms = BLINK_FAST_MS;
        if (!phase) b = v; else g = v;
        break;

    case LED_ST_ERROR:                   // ошибка — частый красный
        half_ms = BLINK_ERR_MS;
        if (!phase) r = v;
        break;

    default:
        hw_show(0, 0, 0);
        next_toggle_us = now + 500000ull;
        return;
    }

    hw_show(r, g, b);
    phase = !phase;
    next_toggle_us = now + (uint64_t)half_ms * 1000ull;
}
