#pragma once

// ============================================================================
// Nettigo LCD-2322 (MSP3526) on ESP32-S3-N16R8: ST7796 IPS (SPI) + FT6336U
// capacitive touch (I2C) + PWM backlight. Included by tft_driver.cpp only:
// LovyanGFX defines colour macros (TFT_BLACK ...) that must not leak into
// gateway files.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY) && !defined(TFT_HOST_SIM)

#include <LovyanGFX.hpp>

// Zero conflict with OPI PSRAM (26-37), GeminiProtocol USB link (19/20),
// boot button (0) and RGB LED (38/48)
static constexpr int8_t  TFT_PIN_CS       = 10; // Native FSPICS0
static constexpr int8_t  TFT_PIN_MOSI     = 11; // Native FSPID (SDI)
static constexpr int8_t  TFT_PIN_SCLK     = 12; // Native FSPICLK (SCK)
static constexpr int8_t  TFT_PIN_MISO     = -1; // Write-only saves a pin
static constexpr int8_t  TFT_PIN_DC       = 9;  // LCD_RS
static constexpr int8_t  TFT_PIN_RST      = 14; // LCD_RST
static constexpr int8_t  TFT_PIN_BL       = 21; // LED (LEDC PWM)

static constexpr int8_t  TOUCH_PIN_SDA    = 4;  // CTP_SDA
static constexpr int8_t  TOUCH_PIN_SCL    = 5;  // CTP_SCL
static constexpr int8_t  TOUCH_PIN_INT    = 6;  // CTP_INT
static constexpr int8_t  TOUCH_PIN_RST    = 7;  // CTP_RST
static constexpr uint8_t TOUCH_I2C_ADDR   = 0x38;
// I2C_NUM_1: the gateway's local I2C sensors (SHT3x, BH1750, BME280, ...)
// use Arduino Wire = I2C_NUM_0 on pins the user picks. The touch panel gets
// the second controller so the two never fight over pins or speed.
static constexpr int8_t  TOUCH_I2C_PORT   = 1;

// 0 (default): read the FT6336U over I2C on every LVGL input poll (20 ms).
// 1: read only while CTP_INT is low. LovyanGFX asks the chip for
//    "INT low while touched" (reg 0xA4 = 0), but many FT6336U ignore it and
//    keep pulse mode: INT is low for a few ms per report, the 20 ms poll
//    misses most of them and only about 1 tap in 10 gets through.
#ifndef TFT_TOUCH_USE_INT
  #define TFT_TOUCH_USE_INT 0
#endif

// Display SPI clock. 40 MHz runs next to the touch I2C wires in a jumper
// bundle; if touch reads fail while the screen redraws, try 20000000.
#ifndef TFT_SPI_WRITE_HZ
  #define TFT_SPI_WRITE_HZ 40000000
#endif

// Touch I2C clock. 100 kHz: the panel's long flex lines and weak pull-ups
// gave sporadic "ack wait" errors at 400 kHz. A full touch read at 100 kHz
// takes ~3 ms, an idle poll ~0.4 ms.
#ifndef TFT_TOUCH_I2C_FREQ
  #define TFT_TOUCH_I2C_FREQ 100000
#endif

// 1 (default): keep the FT6336U in active mode (reg 0x86 = 0). Its automatic
// switch to low-power monitor mode after a few idle seconds makes the first
// reads after that NACK.
#ifndef TFT_TOUCH_KEEP_ACTIVE
  #define TFT_TOUCH_KEEP_ACTIVE 1
#endif

// Touch axis fix-up on top of the panel rotation: 0..3 rotate by 90° steps,
// 4..7 the same mirrored. Change it if the debug ring (TFT_TOUCH_DEBUG_DOT)
// does not sit under your finger.
#ifndef TFT_TOUCH_OFFSET_ROTATION
  #define TFT_TOUCH_OFFSET_ROTATION 0
#endif

// FT6336U touch threshold (reg 0x80, ID_G_THGROUP). 0 = keep the chip's
// value. Lower = more sensitive (try 12..20 if light taps are missed;
// too low gives ghost touches).
#ifndef TFT_TOUCH_THRESHOLD
  #define TFT_TOUCH_THRESHOLD 0
#endif

// Every GPIO the display uses: reserved after init so the gateway's pin
// checks (status LED, NCP link) refuse them
static constexpr uint64_t TFT_GPIO_MASK =
    (1ULL << TFT_PIN_CS) | (1ULL << TFT_PIN_MOSI) | (1ULL << TFT_PIN_SCLK) |
    (1ULL << TFT_PIN_DC) | (1ULL << TFT_PIN_RST)  | (1ULL << TFT_PIN_BL)   |
    (1ULL << TOUCH_PIN_SDA) | (1ULL << TOUCH_PIN_SCL) |
    (1ULL << TOUCH_PIN_INT) | (1ULL << TOUCH_PIN_RST);

class Z2S_LGFX : public lgfx::LGFX_Device {
  lgfx::Bus_SPI      _bus;
  lgfx::Panel_ST7796 _panel;
  lgfx::Light_PWM    _light;
  lgfx::Touch_FT5x06 _touch; // Handles FT6236 / FT6336 / FT6336U

public:
  Z2S_LGFX() {
    {
      auto cfg = _bus.config();
      cfg.spi_host    = SPI2_HOST;
      cfg.spi_mode    = 0;
      cfg.freq_write  = TFT_SPI_WRITE_HZ;
      cfg.freq_read   = 16000000;
      cfg.spi_3wire   = false;
      cfg.use_lock    = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk    = TFT_PIN_SCLK;
      cfg.pin_mosi    = TFT_PIN_MOSI;
      cfg.pin_miso    = TFT_PIN_MISO;
      cfg.pin_dc      = TFT_PIN_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }

    {
      auto cfg = _panel.config();
      cfg.pin_cs           = TFT_PIN_CS;
      cfg.pin_rst          = TFT_PIN_RST;
      cfg.pin_busy         = -1;
      cfg.panel_width      = 320;
      cfg.panel_height     = 480;
      cfg.memory_width     = 320;
      cfg.memory_height    = 480;
      cfg.offset_x         = 0;
      cfg.offset_y         = 0;
      cfg.offset_rotation  = 0;
      cfg.readable         = false;
      cfg.invert           = true;  // MSP3526 IPS panel: toggle to false if colors invert
      cfg.rgb_order        = false; // Toggle to true if Red and Blue are swapped
      cfg.dlen_16bit       = false;
      cfg.bus_shared       = false;
      _panel.config(cfg);
    }

    {
      auto cfg = _light.config();
      cfg.pin_bl      = TFT_PIN_BL;
      cfg.invert      = false; // MSP3526 LED pin is active HIGH
      cfg.freq        = 5000;  // 5 kHz flicker-free PWM
      cfg.pwm_channel = 7;
      _light.config(cfg);
      _panel.setLight(&_light);
    }

    {
      auto cfg = _touch.config();
      cfg.x_min           = 0;
      cfg.x_max           = 319;
      cfg.y_min           = 0;
      cfg.y_max           = 479;
      cfg.pin_int         = TFT_TOUCH_USE_INT ? TOUCH_PIN_INT : -1;
      cfg.pin_rst         = TOUCH_PIN_RST;
      cfg.bus_shared      = false;
      cfg.offset_rotation = TFT_TOUCH_OFFSET_ROTATION;
      cfg.i2c_port        = TOUCH_I2C_PORT;
      cfg.i2c_addr        = TOUCH_I2C_ADDR;
      cfg.pin_sda         = TOUCH_PIN_SDA;
      cfg.pin_scl         = TOUCH_PIN_SCL;
      cfg.freq            = TFT_TOUCH_I2C_FREQ;
      _touch.config(cfg);
      _panel.setTouch(&_touch);
    }

    setPanel(&_panel);
  }
};

#endif  // USE_TFT_DISPLAY && !TFT_HOST_SIM
