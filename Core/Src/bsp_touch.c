/**
 * @file    bsp_touch.c
 * @brief   FT5336 capacitive touch screen driver on I2C3 for STM32F746G-DISCO.
 */

#include "bsp_touch.h"
#include "bsp_i2c.h"
#include "app_config.h"

#define FT5336_I2C_ADDR          ((uint16_t)0x70U) /* 7-bit 0x38 << 1 */

#define FT5336_REG_DEV_MODE      0x00U
#define FT5336_REG_TD_STATUS     0x02U
#define FT5336_REG_P1_XH         0x03U
#define FT5336_REG_TH_GROUP      0x80U
#define FT5336_REG_CHIP_ID       0xA8U

#define FT5336_CHIP_ID_VAL       0x51U

static bool s_touch_ready = false;

bool BSP_Touch_Init(void)
{
    uint8_t id = 0U;
    if (BSP_I2C3_MemRead(FT5336_I2C_ADDR, FT5336_REG_CHIP_ID, I2C_MEMADD_SIZE_8BIT, &id, 1U) != HAL_OK) {
        s_touch_ready = false;
        return false;
    }

    /* Accept FT5336 (0x51) or compatible FocalTech revisions */
    if (id == 0x00U || id == 0xFFU) {
        s_touch_ready = false;
        return false;
    }

    /* Normal operating mode + touch detection threshold */
    uint8_t mode = 0x00U;
    uint8_t thresh = 22U;
    (void)BSP_I2C3_MemWrite(FT5336_I2C_ADDR, FT5336_REG_DEV_MODE, I2C_MEMADD_SIZE_8BIT, &mode, 1U);
    (void)BSP_I2C3_MemWrite(FT5336_I2C_ADDR, FT5336_REG_TH_GROUP, I2C_MEMADD_SIZE_8BIT, &thresh, 1U);

    s_touch_ready = true;
    return true;
}

bool BSP_Touch_Read(TouchState_t *state)
{
    if (state == NULL) {
        return false;
    }
    state->pressed = false;
    state->touch_count = 0U;

    if (!s_touch_ready) {
        return false;
    }

    uint8_t buf[5] = {0};
    /* Burst read TD_STATUS (0x02) + P1_XH..P1_YL (0x03..0x06) */
    if (BSP_I2C3_MemRead(FT5336_I2C_ADDR, FT5336_REG_TD_STATUS, I2C_MEMADD_SIZE_8BIT, buf, sizeof(buf)) != HAL_OK) {
        return false;
    }

    uint8_t nb = (uint8_t)(buf[0] & 0x0FU);
    if (nb == 0U || nb > 5U) {
        return true;
    }

    /* STM32F746G-DISCO panel has X/Y swapped in FT5336 raw registers */
    uint16_t raw_y = (uint16_t)(((uint16_t)(buf[1] & 0x0FU) << 8) | buf[2]);
    uint16_t raw_x = (uint16_t)(((uint16_t)(buf[3] & 0x0FU) << 8) | buf[4]);

    if (raw_x >= LCD_WIDTH)  { raw_x = LCD_WIDTH - 1U; }
    if (raw_y >= LCD_HEIGHT) { raw_y = LCD_HEIGHT - 1U; }

    state->pressed     = true;
    state->touch_count = nb;
    state->x           = raw_x;
    state->y           = raw_y;
    return true;
}
