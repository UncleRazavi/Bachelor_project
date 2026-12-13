/**
 * @file    bsp_touch.h
 * @brief   FT5336 capacitive touch screen driver on I2C3 for STM32F746G-DISCO.
 */

#ifndef __BSP_TOUCH_H
#define __BSP_TOUCH_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool     pressed;
    uint16_t x;
    uint16_t y;
    uint8_t  touch_count;
} TouchState_t;

bool BSP_Touch_Init(void);
bool BSP_Touch_Read(TouchState_t *state);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_TOUCH_H */
