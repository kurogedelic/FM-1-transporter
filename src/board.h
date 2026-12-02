#pragma once
// Выбор платы и её светодиодной подсистемы.
// FM1T_BOARD_RP2040_ZERO=1 -> Waveshare RP2040-Zero: WS2812B на GP16.
// Иначе                    -> Seeed XIAO RP2040: три отдельных LED (active-low).
// Debug Probe обрабатывается отдельно через FM1T_BOARD_DEBUGPROBE.

#include <stdbool.h>
#include <stdint.h>

#ifndef FM1T_BOARD_RP2040_ZERO
#define FM1T_BOARD_RP2040_ZERO 0
#endif

#if FM1T_BOARD_DEBUGPROBE
  // Debug Probe: обычные LED, зажигаются высоким уровнем.
  #define FM1T_LED_KIND_GPIO 1
  #define LED_R 2
  #define LED_G 15
  #define LED_B 16          // жёлтый физически, трактуем как "blue"
  #define LED_ON 1
#elif FM1T_BOARD_RP2040_ZERO
  // RP2040-Zero: единственный RGB — адресный WS2812B на GP16.
  #define FM1T_LED_KIND_WS2812 1
  #define WS2812_PIN 16
#else
  // Seeed XIAO RP2040: три LED, зажигаются низким уровнем.
  #define FM1T_LED_KIND_GPIO 1
  #define LED_R 17
  #define LED_G 16
  #define LED_B 25
  #define LED_ON 0
#endif

#ifndef FM1T_LED_KIND_WS2812
#define FM1T_LED_KIND_WS2812 0
#endif
#ifndef FM1T_LED_KIND_GPIO
#define FM1T_LED_KIND_GPIO 0
#endif

// Яркость 0..255. 48 достаточно, чтобы видеть в помещении и не слепить.
#ifndef FM1T_LED_BRIGHTNESS
#define FM1T_LED_BRIGHTNESS 48
#endif
