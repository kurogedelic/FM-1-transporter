// Индикация Transporter: WS2812B (RP2040-Zero) или три GPIO-LED (XIAO/Probe).
// Драйвер WS2812 занимает свободную SM (key=sm0, sof=sm1 на PIO0);
// PIO1 целиком отдан Pico-PIO-USB, его не трогаем.

#include "led.h"
#include "board.h"

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"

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
#include "pico/status_led.h"

// status_led_init() вернула true: PIO/SM под WS2812 захвачены, можно слать кадры.
static bool led_ready;
// Флаг «нужно перерисовать» вместо блокирующей отправки в цикле ключа.
static volatile bool led_dirty;
// Цвет, ожидающий отправки из led_flush() (пишет core 1, читает core 0).
static volatile uint8_t pending_rgb[3];
// Последний реально отправленный цвет — чтобы не слать лишние кадры.
static uint32_t led_last = 0xFFFFFFFFu;

// WS2812B требует >=50 мкс низкого уровня между кадрами (RESET).
// Без паузы подряд идущие кадры сливаются в цепочку и цвет отстаёт на кадр.
#define WS_RESET_US 80

static void ws_send(uint8_t r, uint8_t g, uint8_t b) {
    if (!led_ready) return;
    uint32_t color = PICO_COLORED_STATUS_LED_COLOR_FROM_RGB(r, g, b);
    if (color == led_last) return;

    // SDK кэширует состояние и шлёт кадр только при переходе off->on / on->off.
    // Поэтому гасим явно, ждём RESET и лишь затем зажигаем нужным цветом.
    // Вызывается только из led_flush() на core 0 — вне тайминг-критичных окон.
    colored_status_led_set_state(false);              // кадр 0x000000
    sleep_us(WS_RESET_US);                            // >=50 мкс низкого уровня
    if (r || g || b) {
        colored_status_led_set_on_with_color(color);  // кадр цвета
    }
    led_last = color;
}
#endif

static void hw_init(void) {
#if FM1T_LED_KIND_WS2812
    // status_led_init() занимает свободную SM под WS2812 и настраивает делитель.
    // Вызывать ДО захвата PIO0 под key/pulse.
    led_ready = status_led_init();
    ws_send(0, 0, 0);
#else
    gpio_init(LED_R); gpio_set_dir(LED_R, GPIO_OUT);
    gpio_init(LED_G); gpio_set_dir(LED_G, GPIO_OUT);
    gpio_init(LED_B); gpio_set_dir(LED_B, GPIO_OUT);
#endif
}

static void hw_show(uint8_t r, uint8_t g, uint8_t b) {
#if FM1T_LED_KIND_WS2812
    pending_rgb[0] = r; pending_rgb[1] = g; pending_rgb[2] = b;
    led_dirty = true;            // отправим из led_flush() вне тайминг-критичных окон
#else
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
#if FM1T_LED_KIND_WS2812
    led_last = 0xFFFFFFFFu;      // форсируем первый кадр
#endif
    hw_show(0, 0, 0);
}

// Вызывать из main-цикла core 0 (там нет требований к микросекундам).
// На GPIO-платах hw_show() уже применил цвет, так что здесь делать нечего.
void led_flush(void) {
#if FM1T_LED_KIND_WS2812
    if (!led_dirty) return;
    led_dirty = false;
    ws_send(pending_rgb[0], pending_rgb[1], pending_rgb[2]);
#endif
}

void led_set_state(led_state_t st) {
    if (state == st) return;
    state = st;
    phase = false;
    direct_mode = false;
    next_toggle_us = time_us_64();
#if FM1T_LED_KIND_WS2812
    led_last = 0xFFFFFFFFu;      // новое состояние обязано перерисоваться
#endif
    hw_show(0, 0, 0);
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
        next_toggle_us = now + 1000000ull;   // переподтверждаем цвет раз в 1 с
        return;

    case LED_ST_BOOT:                    // (5) UBOOT — ровный зелёный
        hw_show(0, v, 0);
        next_toggle_us = now + 1000000ull;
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
