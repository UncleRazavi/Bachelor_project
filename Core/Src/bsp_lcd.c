/**
 * @file    bsp_lcd.c
 * @brief   480x272 RGB565 LTDC + DMA2D graphics driver and 5x7 bitmap font.
 */

#include "bsp_lcd.h"
#include <string.h>

extern LTDC_HandleTypeDef  hltdc;
extern DMA2D_HandleTypeDef hdma2d;

static uint16_t * const s_front_fb = (uint16_t *)LCD_FB_FRONT_ADDR;
static uint16_t * const s_back_fb  = (uint16_t *)LCD_FB_BACK_ADDR;

/* Crisp 5x7 ASCII font (0x20..0x7E), column-major, bit 0 = top row */
static const uint8_t s_font5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x00,0x00,0x5F,0x00,0x00}, /* '!' */
    {0x00,0x07,0x00,0x07,0x00}, /* '"' */
    {0x14,0x7F,0x14,0x7F,0x14}, /* '#' */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* '$' */
    {0x23,0x13,0x08,0x64,0x62}, /* '%' */
    {0x36,0x49,0x55,0x22,0x50}, /* '&' */
    {0x00,0x05,0x03,0x00,0x00}, /* ''' */
    {0x00,0x1C,0x22,0x41,0x00}, /* '(' */
    {0x00,0x41,0x22,0x1C,0x00}, /* ')' */
    {0x14,0x08,0x3E,0x08,0x14}, /* '*' */
    {0x08,0x08,0x3E,0x08,0x08}, /* '+' */
    {0x00,0x50,0x30,0x00,0x00}, /* ',' */
    {0x08,0x08,0x08,0x08,0x08}, /* '-' */
    {0x00,0x60,0x60,0x00,0x00}, /* '.' */
    {0x20,0x10,0x08,0x04,0x02}, /* '/' */
    {0x3E,0x51,0x49,0x45,0x3E}, /* '0' */
    {0x00,0x42,0x7F,0x40,0x00}, /* '1' */
    {0x42,0x61,0x51,0x49,0x46}, /* '2' */
    {0x21,0x41,0x45,0x4B,0x31}, /* '3' */
    {0x18,0x14,0x12,0x7F,0x10}, /* '4' */
    {0x27,0x45,0x45,0x45,0x39}, /* '5' */
    {0x3C,0x4A,0x49,0x49,0x30}, /* '6' */
    {0x01,0x71,0x09,0x05,0x03}, /* '7' */
    {0x36,0x49,0x49,0x49,0x36}, /* '8' */
    {0x06,0x49,0x49,0x29,0x1E}, /* '9' */
    {0x00,0x36,0x36,0x00,0x00}, /* ':' */
    {0x00,0x56,0x36,0x00,0x00}, /* ';' */
    {0x08,0x14,0x22,0x41,0x00}, /* '<' */
    {0x14,0x14,0x14,0x14,0x14}, /* '=' */
    {0x00,0x41,0x22,0x14,0x08}, /* '>' */
    {0x02,0x01,0x51,0x09,0x06}, /* '?' */
    {0x32,0x49,0x79,0x41,0x3E}, /* '@' */
    {0x7E,0x11,0x11,0x11,0x7E}, /* 'A' */
    {0x7F,0x49,0x49,0x49,0x36}, /* 'B' */
    {0x3E,0x41,0x41,0x41,0x22}, /* 'C' */
    {0x7F,0x41,0x41,0x22,0x1C}, /* 'D' */
    {0x7F,0x49,0x49,0x49,0x41}, /* 'E' */
    {0x7F,0x09,0x09,0x09,0x01}, /* 'F' */
    {0x3E,0x41,0x49,0x49,0x7A}, /* 'G' */
    {0x7F,0x08,0x08,0x08,0x7F}, /* 'H' */
    {0x00,0x41,0x7F,0x41,0x00}, /* 'I' */
    {0x20,0x40,0x41,0x3F,0x01}, /* 'J' */
    {0x7F,0x08,0x14,0x22,0x41}, /* 'K' */
    {0x7F,0x40,0x40,0x40,0x40}, /* 'L' */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* 'M' */
    {0x7F,0x04,0x08,0x10,0x7F}, /* 'N' */
    {0x3E,0x41,0x41,0x41,0x3E}, /* 'O' */
    {0x7F,0x09,0x09,0x09,0x06}, /* 'P' */
    {0x3E,0x41,0x51,0x21,0x5E}, /* 'Q' */
    {0x7F,0x09,0x19,0x29,0x46}, /* 'R' */
    {0x46,0x49,0x49,0x49,0x31}, /* 'S' */
    {0x01,0x01,0x7F,0x01,0x01}, /* 'T' */
    {0x3F,0x40,0x40,0x40,0x3F}, /* 'U' */
    {0x1F,0x20,0x40,0x20,0x1F}, /* 'V' */
    {0x3F,0x40,0x38,0x40,0x3F}, /* 'W' */
    {0x63,0x14,0x08,0x14,0x63}, /* 'X' */
    {0x07,0x08,0x70,0x08,0x07}, /* 'Y' */
    {0x61,0x51,0x49,0x45,0x43}, /* 'Z' */
    {0x00,0x7F,0x41,0x41,0x00}, /* '[' */
    {0x02,0x04,0x08,0x10,0x20}, /* '\' */
    {0x00,0x41,0x41,0x7F,0x00}, /* ']' */
    {0x04,0x02,0x01,0x02,0x04}, /* '^' */
    {0x40,0x40,0x40,0x40,0x40}, /* '_' */
    {0x00,0x01,0x02,0x04,0x00}, /* '`' */
    {0x20,0x54,0x54,0x54,0x78}, /* 'a' */
    {0x7F,0x48,0x44,0x44,0x38}, /* 'b' */
    {0x38,0x44,0x44,0x44,0x20}, /* 'c' */
    {0x38,0x44,0x44,0x48,0x7F}, /* 'd' */
    {0x38,0x54,0x54,0x54,0x18}, /* 'e' */
    {0x08,0x7E,0x09,0x01,0x02}, /* 'f' */
    {0x0C,0x52,0x52,0x52,0x3E}, /* 'g' */
    {0x7F,0x08,0x04,0x04,0x78}, /* 'h' */
    {0x00,0x44,0x7D,0x40,0x00}, /* 'i' */
    {0x20,0x40,0x44,0x3D,0x00}, /* 'j' */
    {0x7F,0x10,0x28,0x44,0x00}, /* 'k' */
    {0x00,0x41,0x7F,0x40,0x00}, /* 'l' */
    {0x7C,0x04,0x18,0x04,0x78}, /* 'm' */
    {0x7C,0x08,0x04,0x04,0x78}, /* 'n' */
    {0x38,0x44,0x44,0x44,0x38}, /* 'o' */
    {0x7C,0x14,0x14,0x14,0x08}, /* 'p' */
    {0x08,0x14,0x14,0x18,0x7C}, /* 'q' */
    {0x7C,0x08,0x04,0x04,0x08}, /* 'r' */
    {0x48,0x54,0x54,0x54,0x20}, /* 's' */
    {0x04,0x3F,0x44,0x40,0x20}, /* 't' */
    {0x3C,0x40,0x40,0x20,0x7C}, /* 'u' */
    {0x1C,0x20,0x40,0x20,0x1C}, /* 'v' */
    {0x3C,0x40,0x30,0x40,0x3C}, /* 'w' */
    {0x44,0x28,0x10,0x28,0x44}, /* 'x' */
    {0x0C,0x50,0x50,0x50,0x3C}, /* 'y' */
    {0x44,0x64,0x54,0x4C,0x44}, /* 'z' */
    {0x00,0x08,0x36,0x41,0x00}, /* '{' */
    {0x00,0x00,0x7F,0x00,0x00}, /* '|' */
    {0x00,0x41,0x36,0x08,0x00}, /* '}' */
    {0x10,0x08,0x08,0x10,0x08}, /* '~' */
};

static uint32_t rgb565_to_argb8888(uint16_t c)
{
    uint32_t r = ((uint32_t)(c >> 11) & 0x1FU) << 3;
    uint32_t g = ((uint32_t)(c >> 5)  & 0x3FU) << 2;
    uint32_t b = ((uint32_t)(c)       & 0x1FU) << 3;
    return 0xFF000000UL | (r << 16) | (g << 8) | b;
}

void BSP_LCD_Init(void)
{
    HAL_GPIO_WritePin(LCD_DISP_GPIO_Port, LCD_DISP_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(LCD_BL_CTRL_GPIO_Port, LCD_BL_CTRL_Pin, GPIO_PIN_SET);

    /* Ensure LTDC points at front framebuffer */
    HAL_LTDC_SetAddress(&hltdc, LCD_FB_FRONT_ADDR, 0U);
    BSP_LCD_Clear(LCD_COLOR_BG);
    BSP_LCD_SwapBuffers();
}

void BSP_LCD_Clear(uint16_t color)
{
    BSP_LCD_FillRect(0, 0, (int16_t)LCD_WIDTH, (int16_t)LCD_HEIGHT, color);
}

void BSP_LCD_SwapBuffers(void)
{
    hdma2d.Init.Mode         = DMA2D_M2M;
    hdma2d.Init.ColorMode    = DMA2D_OUTPUT_RGB565;
    hdma2d.Init.OutputOffset = 0U;
    hdma2d.LayerCfg[1].InputColorMode = DMA2D_INPUT_RGB565;
    hdma2d.LayerCfg[1].InputOffset    = 0U;
    hdma2d.LayerCfg[1].AlphaMode      = DMA2D_NO_MODIF_ALPHA;
    hdma2d.LayerCfg[1].InputAlpha     = 0xFFU;

    if (HAL_DMA2D_Init(&hdma2d) == HAL_OK &&
        HAL_DMA2D_ConfigLayer(&hdma2d, 1U) == HAL_OK) {
        if (HAL_DMA2D_Start(&hdma2d, LCD_FB_BACK_ADDR, LCD_FB_FRONT_ADDR,
                            LCD_WIDTH, LCD_HEIGHT) == HAL_OK) {
            (void)HAL_DMA2D_PollForTransfer(&hdma2d, 50U);
            return;
        }
    }

    /* Fallback CPU copy if DMA2D busy */
    memcpy(s_front_fb, s_back_fb, LCD_FB_BYTES);
}

void BSP_LCD_DrawPixel(int16_t x, int16_t y, uint16_t color)
{
    if (x < 0 || y < 0 || x >= (int16_t)LCD_WIDTH || y >= (int16_t)LCD_HEIGHT) {
        return;
    }
    s_back_fb[(uint32_t)y * LCD_WIDTH + (uint32_t)x] = color;
}

void BSP_LCD_DrawHLine(int16_t x, int16_t y, int16_t w, uint16_t color)
{
    if (w <= 0 || y < 0 || y >= (int16_t)LCD_HEIGHT) {
        return;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (x + w > (int16_t)LCD_WIDTH) {
        w = (int16_t)LCD_WIDTH - x;
    }
    if (w <= 0) {
        return;
    }
    uint16_t *dst = &s_back_fb[(uint32_t)y * LCD_WIDTH + (uint32_t)x];
    for (int16_t i = 0; i < w; i++) {
        dst[i] = color;
    }
}

void BSP_LCD_DrawVLine(int16_t x, int16_t y, int16_t h, uint16_t color)
{
    if (h <= 0 || x < 0 || x >= (int16_t)LCD_WIDTH) {
        return;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (y + h > (int16_t)LCD_HEIGHT) {
        h = (int16_t)LCD_HEIGHT - y;
    }
    if (h <= 0) {
        return;
    }
    uint16_t *dst = &s_back_fb[(uint32_t)y * LCD_WIDTH + (uint32_t)x];
    for (int16_t i = 0; i < h; i++) {
        *dst = color;
        dst += LCD_WIDTH;
    }
}

void BSP_LCD_DrawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    BSP_LCD_DrawHLine(x, y, w, color);
    BSP_LCD_DrawHLine(x, (int16_t)(y + h - 1), w, color);
    BSP_LCD_DrawVLine(x, y, h, color);
    BSP_LCD_DrawVLine((int16_t)(x + w - 1), y, h, color);
}

void BSP_LCD_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > (int16_t)LCD_WIDTH) {
        w = (int16_t)LCD_WIDTH - x;
    }
    if (y + h > (int16_t)LCD_HEIGHT) {
        h = (int16_t)LCD_HEIGHT - y;
    }
    if (w <= 0 || h <= 0) {
        return;
    }

    uint32_t dst_addr = LCD_FB_BACK_ADDR + (((uint32_t)y * LCD_WIDTH + (uint32_t)x) * 2U);
    hdma2d.Init.Mode         = DMA2D_R2M;
    hdma2d.Init.ColorMode    = DMA2D_OUTPUT_RGB565;
    hdma2d.Init.OutputOffset = LCD_WIDTH - (uint32_t)w;

    if (HAL_DMA2D_Init(&hdma2d) == HAL_OK) {
        if (HAL_DMA2D_Start(&hdma2d, rgb565_to_argb8888(color), dst_addr,
                            (uint32_t)w, (uint32_t)h) == HAL_OK) {
            (void)HAL_DMA2D_PollForTransfer(&hdma2d, 50U);
            return;
        }
    }

    /* CPU fallback */
    for (int16_t row = 0; row < h; row++) {
        BSP_LCD_DrawHLine(x, (int16_t)(y + row), w, color);
    }
}

void BSP_LCD_FillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    if (r <= 1 || w < 2 * r || h < 2 * r) {
        BSP_LCD_FillRect(x, y, w, h, color);
        return;
    }

    /* Center band */
    BSP_LCD_FillRect(x, (int16_t)(y + r), w, (int16_t)(h - 2 * r), color);

    /* Rounded top & bottom corners */
    int16_t f = (int16_t)(1 - r);
    int16_t ddF_x = 1;
    int16_t ddF_y = (int16_t)(-2 * r);
    int16_t dx = 0;
    int16_t dy = r;

    BSP_LCD_DrawHLine((int16_t)(x + r), y, (int16_t)(w - 2 * r), color);
    BSP_LCD_DrawHLine((int16_t)(x + r), (int16_t)(y + h - 1), (int16_t)(w - 2 * r), color);

    while (dx < dy) {
        if (f >= 0) {
            dy--;
            ddF_y += 2;
            f += ddF_y;
        }
        dx++;
        ddF_x += 2;
        f += ddF_x;

        BSP_LCD_DrawHLine((int16_t)(x + r - dx), (int16_t)(y + r - dy), (int16_t)(w - 2 * (r - dx)), color);
        BSP_LCD_DrawHLine((int16_t)(x + r - dx), (int16_t)(y + h - 1 - r + dy), (int16_t)(w - 2 * (r - dx)), color);
        BSP_LCD_DrawHLine((int16_t)(x + r - dy), (int16_t)(y + r - dx), (int16_t)(w - 2 * (r - dy)), color);
        BSP_LCD_DrawHLine((int16_t)(x + r - dy), (int16_t)(y + h - 1 - r + dx), (int16_t)(w - 2 * (r - dy)), color);
    }
}

void BSP_LCD_DrawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    if (r <= 1 || w < 2 * r || h < 2 * r) {
        BSP_LCD_DrawRect(x, y, w, h, color);
        return;
    }

    BSP_LCD_DrawHLine((int16_t)(x + r), y, (int16_t)(w - 2 * r), color);
    BSP_LCD_DrawHLine((int16_t)(x + r), (int16_t)(y + h - 1), (int16_t)(w - 2 * r), color);
    BSP_LCD_DrawVLine(x, (int16_t)(y + r), (int16_t)(h - 2 * r), color);
    BSP_LCD_DrawVLine((int16_t)(x + w - 1), (int16_t)(y + r), (int16_t)(h - 2 * r), color);

    int16_t f = (int16_t)(1 - r);
    int16_t ddF_x = 1;
    int16_t ddF_y = (int16_t)(-2 * r);
    int16_t dx = 0;
    int16_t dy = r;

    while (dx < dy) {
        if (f >= 0) {
            dy--;
            ddF_y += 2;
            f += ddF_y;
        }
        dx++;
        ddF_x += 2;
        f += ddF_x;

        BSP_LCD_DrawPixel((int16_t)(x + r - dx),         (int16_t)(y + r - dy),         color);
        BSP_LCD_DrawPixel((int16_t)(x + w - 1 - r + dx), (int16_t)(y + r - dy),         color);
        BSP_LCD_DrawPixel((int16_t)(x + r - dx),         (int16_t)(y + h - 1 - r + dy), color);
        BSP_LCD_DrawPixel((int16_t)(x + w - 1 - r + dx), (int16_t)(y + h - 1 - r + dy), color);

        BSP_LCD_DrawPixel((int16_t)(x + r - dy),         (int16_t)(y + r - dx),         color);
        BSP_LCD_DrawPixel((int16_t)(x + w - 1 - r + dy), (int16_t)(y + r - dx),         color);
        BSP_LCD_DrawPixel((int16_t)(x + r - dy),         (int16_t)(y + h - 1 - r + dx), color);
        BSP_LCD_DrawPixel((int16_t)(x + w - 1 - r + dy), (int16_t)(y + h - 1 - r + dx), color);
    }
}

void BSP_LCD_DrawCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color)
{
    int16_t f = (int16_t)(1 - r);
    int16_t ddF_x = 1;
    int16_t ddF_y = (int16_t)(-2 * r);
    int16_t x = 0;
    int16_t y = r;

    BSP_LCD_DrawPixel(cx, (int16_t)(cy + r), color);
    BSP_LCD_DrawPixel(cx, (int16_t)(cy - r), color);
    BSP_LCD_DrawPixel((int16_t)(cx + r), cy, color);
    BSP_LCD_DrawPixel((int16_t)(cx - r), cy, color);

    while (x < y) {
        if (f >= 0) {
            y--;
            ddF_y += 2;
            f += ddF_y;
        }
        x++;
        ddF_x += 2;
        f += ddF_x;

        BSP_LCD_DrawPixel((int16_t)(cx + x), (int16_t)(cy + y), color);
        BSP_LCD_DrawPixel((int16_t)(cx - x), (int16_t)(cy + y), color);
        BSP_LCD_DrawPixel((int16_t)(cx + x), (int16_t)(cy - y), color);
        BSP_LCD_DrawPixel((int16_t)(cx - x), (int16_t)(cy - y), color);
        BSP_LCD_DrawPixel((int16_t)(cx + y), (int16_t)(cy + x), color);
        BSP_LCD_DrawPixel((int16_t)(cx - y), (int16_t)(cy + x), color);
        BSP_LCD_DrawPixel((int16_t)(cx + y), (int16_t)(cy - x), color);
        BSP_LCD_DrawPixel((int16_t)(cx - y), (int16_t)(cy - x), color);
    }
}

void BSP_LCD_FillCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color)
{
    BSP_LCD_DrawHLine((int16_t)(cx - r), cy, (int16_t)(2 * r + 1), color);
    int16_t f = (int16_t)(1 - r);
    int16_t ddF_x = 1;
    int16_t ddF_y = (int16_t)(-2 * r);
    int16_t x = 0;
    int16_t y = r;

    while (x < y) {
        if (f >= 0) {
            y--;
            ddF_y += 2;
            f += ddF_y;
        }
        x++;
        ddF_x += 2;
        f += ddF_x;

        BSP_LCD_DrawHLine((int16_t)(cx - x), (int16_t)(cy + y), (int16_t)(2 * x + 1), color);
        BSP_LCD_DrawHLine((int16_t)(cx - x), (int16_t)(cy - y), (int16_t)(2 * x + 1), color);
        BSP_LCD_DrawHLine((int16_t)(cx - y), (int16_t)(cy + x), (int16_t)(2 * y + 1), color);
        BSP_LCD_DrawHLine((int16_t)(cx - y), (int16_t)(cy - x), (int16_t)(2 * y + 1), color);
    }
}

void BSP_LCD_DrawChar(int16_t x, int16_t y, char ch, uint16_t fg, uint16_t bg, uint8_t scale, bool transparent_bg)
{
    if (scale == 0U) {
        scale = 1U;
    }
    uint8_t idx = (ch >= 0x20 && ch <= 0x7E) ? (uint8_t)(ch - 0x20) : (uint8_t)('?' - 0x20);
    const uint8_t *glyph = s_font5x7[idx];

    for (uint8_t col = 0; col < 5U; col++) {
        uint8_t line = glyph[col];
        for (uint8_t row = 0; row < 7U; row++) {
            bool on = ((line & (1U << row)) != 0U);
            if (on || !transparent_bg) {
                uint16_t c = on ? fg : bg;
                if (scale == 1U) {
                    BSP_LCD_DrawPixel((int16_t)(x + col), (int16_t)(y + row), c);
                } else {
                    for (uint8_t sy = 0; sy < scale; sy++) {
                        for (uint8_t sx = 0; sx < scale; sx++) {
                            BSP_LCD_DrawPixel((int16_t)(x + col * scale + sx),
                                              (int16_t)(y + row * scale + sy), c);
                        }
                    }
                }
            }
        }
    }
}

void BSP_LCD_DrawString(int16_t x, int16_t y, const char *str, uint16_t fg, uint16_t bg, uint8_t scale, bool transparent_bg)
{
    if (str == NULL) {
        return;
    }
    if (scale == 0U) {
        scale = 1U;
    }
    int16_t step = (int16_t)(6U * scale);
    int16_t cur_x = x;

    while (*str != '\0') {
        if (*str == '\n') {
            y += (int16_t)(9U * scale);
            cur_x = x;
        } else {
            BSP_LCD_DrawChar(cur_x, y, *str, fg, bg, scale, transparent_bg);
            cur_x += step;
        }
        str++;
    }
}

void BSP_LCD_DrawStringCentered(int16_t x, int16_t y, int16_t w, int16_t h, const char *str, uint16_t fg, uint8_t scale)
{
    if (str == NULL) {
        return;
    }
    if (scale == 0U) {
        scale = 1U;
    }
    int16_t len = (int16_t)strlen(str);
    int16_t text_w = (len > 0) ? (int16_t)(len * 6 * scale - scale) : 0;
    int16_t text_h = (int16_t)(7 * scale);
    int16_t tx = (int16_t)(x + (w - text_w) / 2);
    int16_t ty = (int16_t)(y + (h - text_h) / 2);
    BSP_LCD_DrawString(tx, ty, str, fg, 0U, scale, true);
}
