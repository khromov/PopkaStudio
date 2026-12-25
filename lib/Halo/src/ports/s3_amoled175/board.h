// Waveshare ESP32-S3-Touch-AMOLED-1.75C: the numbers every part of Halo needs to know about this board.
// The same port runs the 1.75 (-B, -G), the 2.06 (-DHALO_BOARD_AMOLED206: a 410 × 502 rounded rectangle, the same
// CO5300 panel chip), the 1.8 V2 (-DHALO_BOARD_AMOLED18: 368 × 448, CO5300 too) and the round 1.43C
// (-DHALO_BOARD_AMOLED143C: the 1.75C's 466 × 466 and its panel chip, mounted the other way up) and the LCD 1.83
// (-DHALO_BOARD_LCD183: the 1.8's chips, but a 240 × 284 IPS LCD — an ST7789 on SPI): their differences below.
#pragma once

#if defined(HALO_BOARD_AMOLED206) && defined(HALO_LANDSCAPE)
// The 2.06 held wide (-DHALO_LANDSCAPE: turned left; with -DHALO_FLIP — turned right): the screen is 502 × 410 for
// everything above the port; the panel can't turn (CO5300: no row/column swap in MADCTL), so halo_display.cpp turns
// each band as it sends it, halo_touch.cpp — the finger
#define HALO_W 502
#define HALO_H 410
#define HALO_PANEL_W 410  // the panel's own columns and rows
#define HALO_PANEL_H 502
#elif defined(HALO_BOARD_AMOLED206)
#define HALO_W 410
#define HALO_H 502
#elif defined(HALO_BOARD_AMOLED18)
#define HALO_W 368
#define HALO_H 448
#elif defined(HALO_BOARD_LCD183)
#define HALO_W 240
#define HALO_H 284
#else
#define HALO_W 466
#define HALO_H 466
#endif
#if defined(HALO_BOARD_AMOLED18)
#define HALO_GLASS_R 102  // (the 1.8: not measured — the 2.06's R114 in proportion to its width, 368 / 410)
#endif
#if defined(HALO_BOARD_LCD183)
#define HALO_GLASS_R 46  // the LCD 1.83's glass, set on the board by eye (15 Dec 2026: R46). Waveshare's drawing of the
                          // 1.83inch LCD Module has its visible area's corners at R5.0 mm, ~40 px — but it is the first
                          // panel's (240 × 280), and the bezel hides a little more
#endif
#if defined(HALO_BOARD_AMOLED206)
#define HALO_GLASS_R 114  // the glass's round corners, either way up: the panel lights 33.087 × 40.511 mm of its 410 × 502
                          // pixels with 4 × R9.2 mm corners (80.7 µm a pixel; Waveshare's 3D model and the panel's
                          // drawing, 27 Nov 2026 — the mockups' ~64 was a guess). What runs along the edge follows them
                          // (the rings, Pomodoro's frame, the shade's panel); the studio cuts the screen so (passport
                          // "corner")
#define HALO_AOD_NORMAL 38  // "Normal" in Always On's settings on the watch (aodset.h): the passport's "aod_bright"
#ifndef __EMSCRIPTEN__
#define HALO_MOTION_LISTEN 1  // halo_motion_listen: motion only noted while asleep (power.h — Always On's "lying still")
#define HALO_PANEL_IDLE 1  // halo_display_idle: the panel's own scan 60 → 15 Hz (CO5300 Idle, 0x39) — measured 30 Nov
                           // 2026 by pbench: the panel ~2.5 → ~2.0 mA, the picture the same; power.h — in Always On
#define HALO_PANEL_IDLE_FROM 38  // … only from this brightness, as on the 1.8 (below)
#endif
#endif
#ifndef HALO_PANEL_W
#define HALO_PANEL_W HALO_W
#define HALO_PANEL_H HALO_H
#endif
#ifndef HALO_PANEL_DX
#define HALO_PANEL_DX 0  // where our screen starts on the panel (none moves it now: the 1.75 G's rect in round is gone)
#define HALO_PANEL_Y 0
#endif
#define HALO_ROWS 16                                // строк в пачке
#if defined(HALO_BOARD_AMOLED206) && defined(HALO_FLIP) && !defined(HALO_LANDSCAPE) && !defined(__EMSCRIPTEN__)
// The 2.06 worn upright but turned 180° (a PopkaWatch's "Vertical", turned in the studio: -DHALO_FLIP without
// HALO_LANDSCAPE, 2 Dec 2026). The panel is not told (no CO5300 datasheet here, its MADCTL mirror bits untried): a band
// is drawn in our rows and turned in place before it goes (halo_display.cpp), the touch is turned (halo_touch.cpp). The
// bands are numbered in the panel's rows (halo_frame.cpp): band b is the panel's rows b·16 …, our rows H − 16(b+1) …,
// so they still go in the order of its pass and can race it or follow it
#define HALO_UPSIDE 1
#define HALO_PASS_UP 1  // the panel's pass runs up our rows: the bands are numbered in its rows (halo_frame.cpp)
#endif
#if defined(HALO_BOARD_AMOLED143C) && !defined(__EMSCRIPTEN__)
// The 1.43C's glass is the 1.75C's kind mounted the other way up. Its panel is told to turn the picture (MADCTL:
// MY | MX — "row / column address increment: decreasing", the CO5300's datasheet; Waveshare's examples do the same), so a
// band goes out as it was drawn, to our own columns and rows — nothing is turned here, unlike HALO_UPSIDE. But that only
// maps the addresses: the pass still runs over the panel's own rows — our rows from the bottom up. So the bands are
// numbered in the panel's rows, as for HALO_UPSIDE, to race the pass or follow it (seen on the board, 8 Dec 2026:
// stripes running sideways over the whole screen are whole this way, and cut in two with the bands top down)
#define HALO_PANEL_MADCTL 0xC0
#define HALO_PASS_UP 1
// Inside a band the rows still go out in our order — for the panel's pass, the last row first (HALO_UPSIDE turns the
// pixels: there the band's first row of the pass is sent first). So a band written ahead of the pass must be all out
// before the pass reaches it, not just begun (halo_frame.cpp fits_ahead)
#define HALO_BAND_ROWS_BACK 1
#define HALO_PANEL_IDLE 1        // as the 1.8's, the same panel chip: 15 Hz in Always On, Sleep In when dark
#define HALO_PANEL_IDLE_FROM 38  // … 15 Hz only from this brightness, as on the 1.8 (below)
#endif
#if !defined(HALO_BOARD_AMOLED206) && !defined(HALO_BOARD_AMOLED18) && !defined(HALO_BOARD_AMOLED143C) && \
    !defined(HALO_BOARD_LCD183) && !defined(__EMSCRIPTEN__)
// The round 1.75, -G and 1.75C: Sleep In when dark, as the other CO5300 boards (25 Dec 2026; NOT tried on a 1.75, nobody
// at hand had one: if its screen stays black after dark, take these two lines out). Never 15 Hz in Always On
#define HALO_PANEL_IDLE 1
#define HALO_PANEL_IDLE_FROM 256
#endif
#if defined(HALO_BOARD_AMOLED143C)
// No power chip on the 1.43C: nothing measures USB's or the system's voltage, or a chip's temperature. The firmware's
// Power and Temperature screens show what the board does know (firmware/PopkaWatch/device.h)
#define HALO_NO_POWER_CHIP 1
#endif
#if defined(HALO_LANDSCAPE) && !defined(__EMSCRIPTEN__)  // (the studio's page engine reads this file too: its bands are
                                                         // still rows — with 8 its damage table overflowed, 26 Nov 2026)
// Held wide a band is HALO_BAND_COLS of the PANEL's rows — as many of our columns, as tall as our screen (halo_frame.cpp):
// the panel's pass runs over its rows, so a band of them can be raced or followed, as on the round watch. A band of our
// rows crossed every row of the pass — every moving frame was torn (26 Nov 2026). It is drawn in pieces of ~100 of our
// rows (a buffer as big as a band of rows); drawing code sees hb.rows up to that. 64, not 16: a shape is drawn a row at a
// time in every band it crosses — 16 cost 2–3 times the rows' way (bench cols)
#define HALO_TALL_BANDS 1
#define HALO_BAND_COLS 64
#define HALO_BANDS ((HALO_PANEL_H + HALO_BAND_COLS - 1) / HALO_BAND_COLS)
#else
#define HALO_BANDS ((HALO_H + HALO_ROWS - 1) / HALO_ROWS)
#endif
#define HALO_HOT IRAM_ATTR __attribute__((noinline))  // горячий код рисования — во внутренней памяти
#define HALO_PX(c) __builtin_bswap16(c)            // a pixel in memory: the panel takes the high byte first
#define HALO_CPU_MHZ 240
#ifndef __EMSCRIPTEN__
#define HALO_CPU_PACE 1  // … by need (halo_frame.cpp cpu_pace): −35 to −45 mW on a still screen (the 1.8, the 2.06)
#endif
#define HALO_TLS __thread
#if defined(HALO_BOARD_AMOLED206) || defined(HALO_BOARD_AMOLED18) || defined(HALO_BOARD_LCD183)
#define HALO_COMPACT 1  // a small rectangle: screens are laid out from HALO_W and HALO_H (the WT32's tall layouts) …
#if defined(HALO_LANDSCAPE)  // held wide: the small rectangle's wide layouts (the WT32 held wide) …
#define HALO_WATCH_WIDE 1  // … but a watch held wide: its own of some screens (*_rect.h, branches HALO_WATCH_WIDE;
                           // web/mockups/watch206-wide.html)
#else
#define HALO_WATCH 1    // … but a watch: its own layouts of some screens — pills the whole width, the round watch's sizes
                        // (*_rect.h, branches #if defined(HALO_WATCH); web/mockups/watch206-look.html)
#if defined(HALO_BOARD_LCD183)
#define HALO_WATCH_SMALL 1  // … and a small one (240 × 284): even the places the 1.8 keeps at the 2.06's numbers are taken
                            // in proportion (WATCH_SX, WATCH_SY — PopkaWatch.ino)
#endif
#endif
#else
#define HALO_ROUND 1  // the screen is a circle: nothing outside it is drawn
#endif

#if defined(HALO_BOARD_AMOLED175G)
// The 1.75 (-B, -G) has a microSD slot, wired for SPI (its own bus, SPI3: SPI2 is the display's). The firmware's
// Music player reads its tracks from it (firmware/PopkaWatch/music_sd.h); a board without these has no card
#define HALO_SD_MOSI 1
#define HALO_SD_SCK 2
#define HALO_SD_MISO 3
#define HALO_SD_CS 41
#elif defined(HALO_BOARD_AMOLED206)
#define HALO_SD_MOSI 1  // the 2.06's microSD slot: the same wiring, its own chip select
#define HALO_SD_SCK 2
#define HALO_SD_MISO 3
#define HALO_SD_CS 17
#endif
// The 1.8's microSD — and the LCD 1.83's, on the same pins (Waveshare's BSP for that board; its D3 is not driven)
#if defined(HALO_BOARD_AMOLED18) || defined(HALO_BOARD_LCD183)
#define HALO_SD_MMC 1   // its microSD: SD_MMC, one data line — its CS (the card's D3) is on the I/O expander, held high
#define HALO_SD_CLK 2
#define HALO_SD_CMD 1
#define HALO_SD_D0 3
#define HALO_SD_CS -1   // (no CS pin: the card is there all the same — music.h, player.h)
#endif
#if defined(HALO_BOARD_AMOLED18)
#define HALO_ONE_MIC 1  // the 1.8: one microphone (the ES8311's), not two — what About says
// Its panel misdraws the first column of a window that starts inside a row — black and coloured pixels down the left
// end of whatever was redrawn (an About chart's, every update); the picture sent is right (a copy of it on the board
// matched the frame). From the row's first column it shows nowhere (in the 16 hidden columns before the screen, it
// seems): every redraw's window starts there (halo_frame.cpp), one per band, to the end of what changed
#define HALO_WINDOW_X0 1
#ifndef __EMSCRIPTEN__
#define HALO_PANEL_IDLE 1  // as the 2.06's: 15 Hz in Always On, Sleep In when dark (23 Dec 2026, a USB meter: −13 mW each)
#define HALO_PANEL_IDLE_FROM 38  // … 15 Hz only from this brightness (of 255: 15 %): dimmer, the clock flickers to the eye.
                                 // Dark gray (the round face's weather pill) flickers at 15 Hz at any brightness, on the 1.8,
                                 // the 2.06 and the 1.43C alike (25 Dec 2026): taken for the ~13 mW. So "Normal" in Always On
                                 // is 38 on these boards (the passport's "aod_bright")
#endif
#endif
#if defined(HALO_BOARD_LCD183) && !defined(__EMSCRIPTEN__)
// The LCD 1.83: no TE line from its panel (an ST7789 on plain SPI: halo_display_st7789.cpp) — the frames' step is a
// 60 Hz timer's, so the frame engine has no pass to race or follow: every frame is drawn ahead (halo_frame.cpp)
#define HALO_NO_TE 1
#endif
