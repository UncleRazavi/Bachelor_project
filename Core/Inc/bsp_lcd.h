/**
 * @file    bsp_lcd.h
 * @brief   480x272 RGB565 LTDC + DMA2D graphics driver and bitmap font renderer.
 */

#ifndef __BSP_LCD_H
#define __BSP_LCD_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "app_config.h"

/* RGB565 Helper & Modern Dark-Slate UI Palette */
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8U) << 8) | (((g) & 0xFCU) << 3) | (((b) & 0xF8U) >> 3)))

#define LCD_COLOR_BG           RGB565(15, 23, 42)    /* #0F172A Slate 900  */
#define LCD_COLOR_SURFACE      RGB565(30, 41, 59)    /* #1E293B Slate 800  */
#define LCD_COLOR_CARD         RGB565(51, 65, 85)    /* #334155 Slate 700  */
#define LCD_COLOR_BORDER       RGB565(71, 85, 105)   /* #475569 Slate 600  */
#define LCD_COLOR_TEXT         RGB565(241, 245, 249) /* #F1F5F9 Slate 100  */
#define LCD_COLOR_MUTED        RGB565(148, 163, 184) /* #94A3B8 Slate 400  */
#define LCD_COLOR_ACCENT       RGB565(56, 189, 248)  /* #38BDF8 Sky 400    */
#define LCD_COLOR_PRIMARY      RGB565(37, 99, 235)   /* #2563EB Blue 600   */
#define LCD_COLOR_SUCCESS      RGB565(34, 197, 94)   /* #22C55E Green 500  */
#define LCD_COLOR_WARNING      RGB565(245, 158, 11)  /* #F59E0B Amber 500  */
#define LCD_COLOR_DANGER       RGB565(239, 68, 68)   /* #EF4444 Red 500    */
#define LCD_COLOR_ME_BUBBLE    RGB565(29, 78, 216)   /* #1D4ED8 Blue 700   */
#define LCD_COLOR_PEER_BUBBLE  RGB565(51, 65, 85)    /* #334155 Slate 700  */
#define LCD_COLOR_KEY_BG       RGB565(40, 52, 72)
#define LCD_COLOR_KEY_PRESSED  RGB565(56, 189, 248)
#define LCD_COLOR_BLACK        RGB565(0, 0, 0)
#define LCD_COLOR_WHITE        RGB565(255, 255, 255)

void BSP_LCD_Init(void);
void BSP_LCD_Clear(uint16_t color);
void BSP_LCD_SwapBuffers(void);

void BSP_LCD_DrawPixel(int16_t x, int16_t y, uint16_t color);
void BSP_LCD_DrawHLine(int16_t x, int16_t y, int16_t w, uint16_t color);
void BSP_LCD_DrawVLine(int16_t x, int16_t y, int16_t h, uint16_t color);
void BSP_LCD_DrawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
void BSP_LCD_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
void BSP_LCD_FillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color);
void BSP_LCD_DrawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color);
void BSP_LCD_DrawCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color);
void BSP_LCD_FillCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color);

void BSP_LCD_DrawChar(int16_t x, int16_t y, char ch, uint16_t fg, uint16_t bg, uint8_t scale, bool transparent_bg);
void BSP_LCD_DrawString(int16_t x, int16_t y, const char *str, uint16_t fg, uint16_t bg, uint8_t scale, bool transparent_bg);
void BSP_LCD_DrawStringCentered(int16_t x, int16_t y, int16_t w, int16_t h, const char *str, uint16_t fg, uint8_t scale);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_LCD_H */
