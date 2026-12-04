// Display and touch hardware for the touchscreen build (USE_GUI=1).
//
// Everything here is set with -D flags in platformio.ini, so a new board is
// a new [env] with its own pin list and no code change.
//
//   DISP_PANEL      1 = ST7789, 2 = ILI9341 (both 240x320 SPI)
//   DISP_SCLK/MOSI/MISO/CS/DC/RST   SPI pins (-1 = not connected)
//   DISP_INVERT     1 for IPS panels that show inverted colours
//   DISP_BGR        1 if red and blue are swapped
//   DISP_ROTATION   0-3, LovyanGFX rotation (0 = portrait)
//   TOUCH_CHIP      1 = FT6336/FT6206 (I2C 0x38), 2 = CST816 (I2C 0x15)
//   TOUCH_RST/INT   touch controller pins (-1 = not connected). The touch
//                   chip shares the I2C bus PIN_I2C_SDA/SCL with the SHT31.
//   TOUCH_SWAP_XY, TOUCH_FLIP_X, TOUCH_FLIP_Y   orientation fixes
#pragma once

#if USE_GUI

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#ifndef DISP_PANEL
#define DISP_PANEL 1
#endif
#ifndef DISP_SPI_HZ
#define DISP_SPI_HZ 40000000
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

class LGFX : public lgfx::LGFX_Device {
#if DISP_PANEL == 2
  lgfx::Panel_ILI9341 panel_;
#else
  lgfx::Panel_ST7789 panel_;
#endif
  lgfx::Bus_SPI bus_;

 public:
  LGFX() {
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
    {
      auto c = panel_.config();
      c.pin_cs = DISP_CS;
      c.pin_rst = DISP_RST;
      c.pin_busy = -1;
      c.panel_width = DISP_W;
      c.panel_height = DISP_H;
      c.offset_x = 0;
      c.offset_y = 0;
      c.offset_rotation = 0;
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
