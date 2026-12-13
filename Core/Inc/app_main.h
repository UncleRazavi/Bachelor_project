/**
 * @file    app_main.h
 * @brief   Application coordinator, FreeRTOS tasks, queues, and state API.
 */

#ifndef __APP_MAIN_H
#define __APP_MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "app_config.h"

void App_InitBeforeRtos(void);
void App_StartTasks(void);
void App_DefaultTaskStep(void);

/* UI adapter seam: TouchGFX task can call the same application operations. */
void App_UiTaskStep(void);

void App_GetStatus(SystemStatus_t *st, RadioConfig_t *cfg);
void App_GetChatHistory(ChatMessage_t *out, uint8_t max_count, uint8_t *out_count);

bool App_SendTextMessage(const char *text);
void App_SendPing(void);
void App_ReinitRadio(void);
void App_UpdateRadioConfig(const RadioConfig_t *new_cfg);

void App_SetPttHeld(bool held);
void App_SetPttLatched(bool latched);
void App_SetVocoderMode(VocoderMode_t mode);
void App_SetMicSource(AudioMicSource_t src);
void App_SetLoopback(bool enabled);
void App_SetSpeakerVolume(uint8_t vol_pct);
void App_PlayTestTone(void);
void App_RunDiagnostics(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_MAIN_H */
