/**
 * @file    ui_app.h
 * @brief   480x272 Touchscreen GUI with Chat Messenger, Virtual Keyboard,
 *          Voice PTT controls, and LoRa Link Quality / Radio Settings.
 */

#ifndef __UI_APP_H
#define __UI_APP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

void UiApp_Init(void);
void UiApp_TaskStep(void);
void UiApp_RequestRedraw(void);

#ifdef __cplusplus
}
#endif

#endif /* __UI_APP_H */
