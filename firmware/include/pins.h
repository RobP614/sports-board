#pragma once
// Pin map for the Waveshare ESP32-S3-RGB-Matrix.
//
// Source: Waveshare's official demo
//   repo:   https://github.com/waveshareteam/ESP32-S3-RGB-Matrix
//   commit: 6e92fbe4f982d078150fa901fcc48e3f19b59313
//   file:   example/arduino_v3.3.7/01_SimpleTestShapes/platforms/esp32s3/esp32s3-default-pins.hpp
//
// The same demo configures the library as:
//   mxconfig.gpio.e   = 9;
//   mxconfig.clkphase = false;
//   mxconfig.driver   = HUB75_I2S_CFG::FM6126A;
//   dma_display->setBrightness8(90);
// (display.cpp reproduces these settings.)
#include <stdint.h>

constexpr int8_t PIN_HUB75_R1  = 4;
constexpr int8_t PIN_HUB75_G1  = 5;
constexpr int8_t PIN_HUB75_B1  = 6;
constexpr int8_t PIN_HUB75_R2  = 7;
constexpr int8_t PIN_HUB75_G2  = 15;
constexpr int8_t PIN_HUB75_B2  = 16;
constexpr int8_t PIN_HUB75_A   = 18;
constexpr int8_t PIN_HUB75_B   = 8;
constexpr int8_t PIN_HUB75_C   = 3;
constexpr int8_t PIN_HUB75_D   = 42;
constexpr int8_t PIN_HUB75_E   = 9;   // unused by our 1/16-scan panel; set because Waveshare's demo sets it
constexpr int8_t PIN_HUB75_LAT = 40;
constexpr int8_t PIN_HUB75_OE  = 2;
constexpr int8_t PIN_HUB75_CLK = 41;

// BOOT button: GPIO0 (standard ESP32-S3 strapping pin). Active low. Hold 5 s = erase WiFi (main.cpp).
constexpr int8_t PIN_BOOT_BUTTON = 0;

// Speaker: ES8311 codec (control over I2C, samples over I2S) and NS4150B amplifier.
// Source: the same repo, example/arduino_v3.3.7/09_Music_Player (pins in the .ino, register values in its es8311.cpp).
constexpr int8_t PIN_I2C_SDA = 47;
constexpr int8_t PIN_I2C_SCL = 48;
constexpr int8_t PIN_I2S_BCLK = 43;   // also UART0 TX after a reset: soundBegin() takes it away from there
constexpr int8_t PIN_I2S_LRCK = 38;
constexpr int8_t PIN_I2S_DOUT = 21;
constexpr int8_t PIN_I2S_MCLK = 12;
constexpr int8_t PIN_AMP_ENABLE = 11; // active high, 10K pull-down on the board: off during a reset
constexpr uint8_t ES8311_ADDRESS = 0x18;
