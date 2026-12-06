// Display and touch hardware for the touchscreen build (USE_GUI=1).
//
// Everything here is set with -D flags in platformio.ini, so a new board is
// a new [env] with its own pin list and no code change.
//
//   DISP_BUS        1 = SPI, 2 = 8-bit parallel (8080, ESP32-S3 LCD_CAM)
//   DISP_PANEL      1 = ST7789, 2 = ILI9341, 3 = ST7789 with the PanelLan
//                   ZX2D80CE02S vendor init sequence
//   DISP_SCLK/MOSI/MISO   SPI pins (DISP_BUS 1)
//   DISP_WR, DISP_D0..DISP_D7   parallel pins (DISP_BUS 2)
//   DISP_CS/DC/RST  shared (-1 = not connected)
//   DISP_OFFSET_ROT 0-3, the panel's mounting rotation
//   DISP_INVERT     1 for IPS panels that show inverted colours
//   DISP_BGR        1 if red and blue are swapped
//   DISP_ROTATION   0-3, LovyanGFX rotation (0 = portrait)
//   TOUCH_CHIP      1 = FT6336/FT6206 (I2C 0x38), 2 = CST816 (I2C 0x15)
//   TOUCH_RST/INT   touch controller pins (-1 = not connected)
//   TOUCH_SDA/SCL   touch I2C pins (default: the sensor bus PIN_I2C_SDA/SCL;
//                   if they differ, put the SHT31 on SENSOR_I2C_BUS=1)
//   TOUCH_SWAP_XY, TOUCH_FLIP_X, TOUCH_FLIP_Y   orientation fixes
#pragma once

#if USE_GUI

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#ifndef DISP_BUS
#define DISP_BUS 1
#endif
#ifndef DISP_CS
#define DISP_CS -1
#endif
#ifndef DISP_OFFSET_ROT
#define DISP_OFFSET_ROT 0
#endif
#ifndef TOUCH_SDA
#define TOUCH_SDA PIN_I2C_SDA
#endif
#ifndef TOUCH_SCL
#define TOUCH_SCL PIN_I2C_SCL
#endif
#ifndef DISP_PANEL
#define DISP_PANEL 1
#endif
#ifndef DISP_SPI_HZ
#define DISP_SPI_HZ 40000000
#endif
#ifndef DISP_BUS_HZ
#define DISP_BUS_HZ 20000000  // parallel bus; the vendor uses 16-20 MHz
#endif
#ifndef DISP_MISO
#define DISP_MISO -1
#endif
#ifndef DISP_RST
#define DISP_RST -1
#endif
#ifndef DISP_INVERT
#define DISP_INVERT 1
#endif
#ifndef DISP_BGR
#define DISP_BGR 0
#endif
#ifndef DISP_ROTATION
#define DISP_ROTATION 0
#endif
#ifndef TOUCH_CHIP
#define TOUCH_CHIP 1
#endif
#ifndef TOUCH_RST
#define TOUCH_RST -1
#endif
#ifndef TOUCH_INT
#define TOUCH_INT -1
#endif
#ifndef TOUCH_SWAP_XY
#define TOUCH_SWAP_XY 0
#endif
#ifndef TOUCH_FLIP_X
#define TOUCH_FLIP_X 0
#endif
#ifndef TOUCH_FLIP_Y
#define TOUCH_FLIP_Y 0
#endif

constexpr int DISP_W = 240;
constexpr int DISP_H = 320;

#if DISP_PANEL == 3
// ST7789 with the init sequence from PanelLan's own BSP for the ZX2D80CE02S
// (porch, gate, VCOM, power and gamma settings for that glass).
class Panel_PanelLan2D80 : public lgfx::Panel_ST7789 {
 protected:
  const uint8_t* getInitCommands(uint8_t listno) const override {
    static constexpr uint8_t list0[] = {
        0x11, 0 + CMD_INIT_DELAY, 120,  // sleep out
        0x36, 1, 0x00,
        0x3A, 1, 0x05,
        0xB2, 5, 0x0C, 0x0C, 0x00, 0x33, 0x33,
        0xB7, 1, 0x46,
        0xBB, 1, 0x1B,
        0xC0, 1, 0x2C,
        0xC2, 1, 0x01,
        0xC3, 1, 0x0F,
        0xC4, 1, 0x20,
        0xC6, 1, 0x0F,
        0xD0, 2, 0xA4, 0xA1,
        0xD6, 1, 0xA1,
        0xE0, 14, 0xF0, 0x00, 0x06, 0x04, 0x05, 0x05, 0x31, 0x44, 0x48, 0x36, 0x12, 0x12, 0x2B, 0x34,
        0xE1, 14, 0xF0, 0x0B, 0x0F, 0x0F, 0x0D, 0x26, 0x31, 0x43, 0x47, 0x38, 0x14, 0x14, 0x2C, 0x32,
        0x21, 0,  // inversion on (IPS)
        0x29, 0,  // display on
        0xFF, 0xFF,
    };
    return listno == 0 ? list0 : nullptr;
  }
};
#endif

class LGFX : public lgfx::LGFX_Device {
#if DISP_PANEL == 3
  Panel_PanelLan2D80 panel_;
#elif DISP_PANEL == 2
  lgfx::Panel_ILI9341 panel_;
#else
  lgfx::Panel_ST7789 panel_;
#endif
#if DISP_BUS == 2
  lgfx::Bus_Parallel8 bus_;
#else
  lgfx::Bus_SPI bus_;
#endif

 public:
  LGFX() {
#if DISP_BUS == 2
    {
      auto c = bus_.config();
      c.port = 0;
      c.freq_write = DISP_BUS_HZ;
      c.pin_wr = DISP_WR;
      c.pin_rd = -1;
      c.pin_rs = DISP_DC;
      c.pin_d0 = DISP_D0;
      c.pin_d1 = DISP_D1;
      c.pin_d2 = DISP_D2;
      c.pin_d3 = DISP_D3;
      c.pin_d4 = DISP_D4;
      c.pin_d5 = DISP_D5;
      c.pin_d6 = DISP_D6;
      c.pin_d7 = DISP_D7;
      bus_.config(c);
      panel_.setBus(&bus_);
    }
#else
    {
      auto c = bus_.config();
      c.spi_host = SPI2_HOST;
      c.spi_mode = 0;
      c.freq_write = DISP_SPI_HZ;
      c.freq_read = 16000000;
      c.spi_3wire = false;
      c.use_lock = true;
      c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = DISP_SCLK;
      c.pin_mosi = DISP_MOSI;
      c.pin_miso = DISP_MISO;
      c.pin_dc = DISP_DC;
      bus_.config(c);
      panel_.setBus(&bus_);
    }
#endif
    {
      auto c = panel_.config();
      c.pin_cs = DISP_CS;
      c.pin_rst = DISP_RST;
      c.pin_busy = -1;
      c.panel_width = DISP_W;
      c.panel_height = DISP_H;
      c.offset_x = 0;
      c.offset_y = 0;
      c.offset_rotation = DISP_OFFSET_ROT;
      c.readable = false;
      c.invert = DISP_INVERT;
      c.rgb_order = DISP_BGR;
      c.dlen_16bit = false;
      c.bus_shared = false;
      panel_.config(c);
    }
    setPanel(&panel_);
  }
};

#endif  // USE_GUI
