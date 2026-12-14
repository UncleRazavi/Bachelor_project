/**
 * @file    ui_app.c
 * @brief   Native 480x272 touchscreen interface for the STM32F746G-DISCO.
 */

#include "ui_app.h"
#include "app_config.h"
#include "app_main.h"
#include "bsp_lcd.h"
#include "bsp_touch.h"
#include <stdio.h>
#include <string.h>

#define UI_REFRESH_MS          250U
#define UI_TOUCH_POLL_MS       25U
#define UI_NAV_Y               239
#define UI_NAV_H               33
#define UI_KEY_W               36
#define UI_KEY_H               20

typedef enum {
    UI_SCREEN_CHAT = 0,
    UI_SCREEN_VOICE,
    UI_SCREEN_RADIO
} UiScreen_t;

static UiScreen_t s_screen = UI_SCREEN_CHAT;
static bool s_ready;
static bool s_dirty = true;
static bool s_touch_was_pressed;
static bool s_ptt_held;
static bool s_numeric_keyboard;
static bool s_keyboard_shift;
static uint32_t s_last_refresh;
static uint32_t s_last_touch_poll;
static char s_input[CHAT_MAX_TEXT_LEN + 1U];
static char s_feedback[32];

static void draw_button(int16_t x, int16_t y, int16_t w, int16_t h,
                        const char *label, uint16_t fill, uint16_t text)
{
    BSP_LCD_FillRoundRect(x, y, w, h, 4, fill);
    BSP_LCD_DrawStringCentered(x, y, w, h, label, text, 1U);
}

/* Small line-art icons keep the UI crisp without adding a bitmap/font asset. */
static void draw_mic_icon(int16_t cx, int16_t cy, uint16_t color)
{
    BSP_LCD_FillRoundRect((int16_t)(cx - 3), (int16_t)(cy - 9), 7, 13, 3, color);
    BSP_LCD_DrawVLine(cx, (int16_t)(cy + 5), 5, color);
    BSP_LCD_DrawHLine((int16_t)(cx - 5), (int16_t)(cy + 10), 11, color);
    BSP_LCD_DrawHLine((int16_t)(cx - 7), (int16_t)(cy + 1), 2, color);
    BSP_LCD_DrawHLine((int16_t)(cx + 6), (int16_t)(cy + 1), 2, color);
    BSP_LCD_DrawVLine((int16_t)(cx - 7), (int16_t)(cy - 1), 3, color);
    BSP_LCD_DrawVLine((int16_t)(cx + 7), (int16_t)(cy - 1), 3, color);
}

static void draw_speaker_icon(int16_t x, int16_t cy, uint16_t color)
{
    BSP_LCD_FillRect(x, (int16_t)(cy - 3), 4, 7, color);
    BSP_LCD_FillRect((int16_t)(x + 4), (int16_t)(cy - 7), 4, 15, color);
    BSP_LCD_DrawCircle((int16_t)(x + 5), cy, 10, color);
    BSP_LCD_DrawCircle((int16_t)(x + 5), cy, 6, color);
}

static void draw_level_bar(int16_t x, int16_t y, int16_t w, uint8_t level)
{
    if (level > 100U) {
        level = 100U;
    }
    int16_t fill = (int16_t)(((uint16_t)w * level) / 100U);
    BSP_LCD_FillRoundRect(x, y, w, 5, 2, LCD_COLOR_CARD);
    if (fill > 0) {
        uint16_t color = (level > 85U) ? LCD_COLOR_WARNING : LCD_COLOR_ACCENT;
        BSP_LCD_FillRoundRect(x, y, fill, 5, 2, color);
    }
}

static void draw_nav_icon(uint8_t index, int16_t cx, uint16_t color)
{
    if (index == 0U) {
        BSP_LCD_DrawRoundRect((int16_t)(cx - 7), 249, 15, 13, 3, color);
        BSP_LCD_DrawHLine((int16_t)(cx - 4), 253, 8, color);
        BSP_LCD_DrawHLine((int16_t)(cx - 4), 257, 5, color);
    } else if (index == 1U) {
        BSP_LCD_FillRect((int16_t)(cx - 7), 253, 3, 7, color);
        BSP_LCD_FillRect((int16_t)(cx - 4), 251, 4, 11, color);
        BSP_LCD_DrawCircle((int16_t)(cx + 2), 256, 5, color);
    } else {
        BSP_LCD_DrawCircle(cx, 256, 6, color);
        BSP_LCD_DrawCircle(cx, 256, 2, color);
        BSP_LCD_DrawVLine(cx, 248, 4, color);
        BSP_LCD_DrawHLine((int16_t)(cx - 3), 248, 7, color);
    }
}

static bool inside(const TouchState_t *touch, int16_t x, int16_t y, int16_t w, int16_t h)
{
    return touch->x >= (uint16_t)x && touch->x < (uint16_t)(x + w) &&
           touch->y >= (uint16_t)y && touch->y < (uint16_t)(y + h);
}

static void draw_header(const char *title, const SystemStatus_t *status)
{
    char link[24];
    BSP_LCD_FillRect(0, 0, LCD_WIDTH, 31, LCD_COLOR_SURFACE);
    BSP_LCD_DrawString(10, 8, title, LCD_COLOR_TEXT, LCD_COLOR_SURFACE, 2U, true);
    if (status->lora_hw_present) {
        (void)snprintf(link, sizeof(link), "RSSI %d", status->last_rssi_dbm);
        BSP_LCD_FillCircle(385, 15, 4, LCD_COLOR_SUCCESS);
        BSP_LCD_DrawString(396, 10, link, LCD_COLOR_MUTED, LCD_COLOR_SURFACE, 1U, true);
    } else {
        BSP_LCD_FillCircle(385, 15, 4, LCD_COLOR_DANGER);
        BSP_LCD_DrawString(396, 10, "RADIO OFF", LCD_COLOR_MUTED, LCD_COLOR_SURFACE, 1U, true);
    }
}

static void draw_navigation(void)
{
    const char *labels[3] = {"CHAT", "VOICE", "RADIO"};
    for (uint8_t i = 0U; i < 3U; i++) {
        uint16_t fill = ((UiScreen_t)i == s_screen) ? LCD_COLOR_PRIMARY : LCD_COLOR_SURFACE;
        int16_t x = (int16_t)(4 + i * 158);
        draw_button(x, UI_NAV_Y, 154, UI_NAV_H, "", fill, LCD_COLOR_TEXT);
        draw_nav_icon(i, (int16_t)(x + 61), LCD_COLOR_TEXT);
        BSP_LCD_DrawString((int16_t)(x + 76), 252, labels[i],
                           LCD_COLOR_TEXT, fill, 1U, true);
    }
}

static void draw_chat(const SystemStatus_t *status, const RadioConfig_t *cfg)
{
    ChatMessage_t messages[3];
    uint8_t count = 0U;
    char line[64];
    App_GetChatHistory(messages, 3U, &count);
    draw_header("LORA MESSENGER", status);
    BSP_LCD_FillRect(0, 32, LCD_WIDTH, 68, LCD_COLOR_BG);

    uint8_t first_row = (uint8_t)(3U - count);
    for (uint8_t i = 0U; i < count; i++) {
        const ChatMessage_t *message = &messages[i];
        bool mine = message->sender_id == cfg->node_id;
        int16_t x = mine ? 108 : 8;
        int16_t y = (int16_t)(35 + (first_row + i) * 19);
        int16_t width = 365;
        uint16_t color = mine ? LCD_COLOR_ME_BUBBLE : LCD_COLOR_PEER_BUBBLE;
        BSP_LCD_FillRoundRect(x, y, width, 17, 4, color);
        size_t text_len = 0U;
        while (text_len < 45U && message->text[text_len] != '\0') {
            text_len++;
        }
        const char *ellipsis = message->text[text_len] != '\0' ? "..." : "";
        (void)snprintf(line, sizeof(line), "N%u: %.*s%s", message->sender_id,
                       (int)text_len, message->text, ellipsis);
        BSP_LCD_DrawString((int16_t)(x + 5), (int16_t)(y + 5), line,
                           LCD_COLOR_TEXT, color, 1U, true);
        const char *delivery = (message->status == MSG_STATUS_SENDING) ? "WAIT" :
                               (message->status == MSG_STATUS_DELIVERED) ? "ACK" :
                               (message->status == MSG_STATUS_FAILED) ? "FAIL" : "RX";
        uint16_t delivery_color = (message->status == MSG_STATUS_SENDING) ? LCD_COLOR_WARNING :
                                  (message->status == MSG_STATUS_DELIVERED) ? LCD_COLOR_SUCCESS :
                                  (message->status == MSG_STATUS_FAILED) ? LCD_COLOR_DANGER :
                                  LCD_COLOR_ACCENT;
        BSP_LCD_DrawString((int16_t)(x + width - 29), (int16_t)(y + 5), delivery,
                           delivery_color, color, 1U, true);
    }

    BSP_LCD_FillRoundRect(7, 95, 386, 23, 4, LCD_COLOR_SURFACE);
    size_t input_len = strlen(s_input);
    const char *visible_input = (input_len > 61U) ? &s_input[input_len - 61U] : s_input;
    (void)snprintf(line, sizeof(line), "> %.61s", visible_input);
    BSP_LCD_DrawString(14, 103, line, LCD_COLOR_TEXT, LCD_COLOR_SURFACE, 1U, true);
    draw_button(400, 95, 73, 23, "SEND", LCD_COLOR_SUCCESS, LCD_COLOR_WHITE);

    const char *row0 = s_numeric_keyboard ? "1234567890" : "qwertyuiop";
    const char *row1 = s_numeric_keyboard ? "@#$%&*-+=" : "asdfghjkl";
    const char *row2 = s_numeric_keyboard ? "!?()':;" : "zxcvbnm";
    for (uint8_t i = 0U; i < 10U; i++) {
        char key[2] = {row0[i], '\0'};
        if (s_keyboard_shift && !s_numeric_keyboard && key[0] >= 'a' && key[0] <= 'z') {
            key[0] = (char)(key[0] - ('a' - 'A'));
        }
        draw_button((int16_t)(42 + i * 40), 121, UI_KEY_W, UI_KEY_H, key, LCD_COLOR_KEY_BG, LCD_COLOR_TEXT);
    }
    for (uint8_t i = 0U; i < 9U; i++) {
        char key[2] = {row1[i], '\0'};
        if (s_keyboard_shift && !s_numeric_keyboard && key[0] >= 'a' && key[0] <= 'z') {
            key[0] = (char)(key[0] - ('a' - 'A'));
        }
        draw_button((int16_t)(62 + i * 40), 144, UI_KEY_W, UI_KEY_H, key, LCD_COLOR_KEY_BG, LCD_COLOR_TEXT);
    }
    for (uint8_t i = 0U; i < 7U; i++) {
        char key[2] = {row2[i], '\0'};
        if (s_keyboard_shift && !s_numeric_keyboard && key[0] >= 'a' && key[0] <= 'z') {
            key[0] = (char)(key[0] - ('a' - 'A'));
        }
        draw_button((int16_t)(102 + i * 40), 167, UI_KEY_W, UI_KEY_H, key, LCD_COLOR_KEY_BG, LCD_COLOR_TEXT);
    }
    draw_button(388, 167, 54, UI_KEY_H, "DEL", LCD_COLOR_CARD, LCD_COLOR_TEXT);
    draw_button(8, 190, 54, UI_KEY_H, s_numeric_keyboard ? "ABC" : "123",
                LCD_COLOR_CARD, LCD_COLOR_TEXT);
    draw_button(68, 190, 218, UI_KEY_H, "SPACE", LCD_COLOR_KEY_BG, LCD_COLOR_TEXT);
    draw_button(294, 190, 34, UI_KEY_H, ".", LCD_COLOR_KEY_BG, LCD_COLOR_TEXT);
    draw_button(332, 190, 42, UI_KEY_H, "SHIFT",
                s_keyboard_shift ? LCD_COLOR_PRIMARY : LCD_COLOR_CARD, LCD_COLOR_TEXT);
    draw_button(380, 190, 48, UI_KEY_H, "CLR", LCD_COLOR_CARD, LCD_COLOR_TEXT);
    BSP_LCD_FillRect(0, 210, LCD_WIDTH, 27, LCD_COLOR_BG);
    if (s_feedback[0] != '\0') {
        BSP_LCD_DrawStringCentered(0, 218, LCD_WIDTH, 18, s_feedback, LCD_COLOR_WARNING, 1U);
    } else {
        BSP_LCD_DrawStringCentered(0, 218, LCD_WIDTH, 18,
                                   status->lora_hw_present ? "Touch keys to compose" : "Connect LoRa module to send",
                                   LCD_COLOR_MUTED, 1U);
    }
}

static void draw_voice(const SystemStatus_t *status)
{
    char text[48];
    const char *codec_name = (status->vocoder_mode == VOCODER_MODE_CODEC2_2400)
                           ? "Codec2 / 2400 bps"
                           : (status->vocoder_mode == VOCODER_MODE_LPC10)
                           ? "LPC-10 / 2.8 kbps" : "IMA-ADPCM / 32 kbps";
    draw_header("VOICE LINK", status);
    BSP_LCD_FillRoundRect(14, 39, 452, 58, 7, LCD_COLOR_SURFACE);
    draw_mic_icon(34, 58, status->audio_hw_present ? LCD_COLOR_ACCENT : LCD_COLOR_MUTED);
    (void)snprintf(text, sizeof(text), "%s  |  %s",
                   codec_name,
                   status->audio_hw_present ? "AUDIO READY" : "AUDIO UNAVAILABLE");
    BSP_LCD_DrawString(52, 48, text, LCD_COLOR_TEXT, LCD_COLOR_SURFACE, 1U, true);
    draw_speaker_icon(26, 79, status->audio_hw_present ? LCD_COLOR_ACCENT : LCD_COLOR_MUTED);
    BSP_LCD_DrawString(44, 72, "MIC", LCD_COLOR_MUTED, LCD_COLOR_SURFACE, 1U, true);
    draw_level_bar(71, 78, 115, status->mic_level_pct);
    BSP_LCD_DrawString(215, 72, "SPK", LCD_COLOR_MUTED, LCD_COLOR_SURFACE, 1U, true);
    draw_level_bar(242, 78, 145, status->spk_level_pct);
    (void)snprintf(text, sizeof(text), "%u%%", status->mic_level_pct);
    BSP_LCD_DrawString(190, 72, text, LCD_COLOR_MUTED, LCD_COLOR_SURFACE, 1U, true);
    (void)snprintf(text, sizeof(text), "%u%%", status->spk_level_pct);
    BSP_LCD_DrawString(390, 72, text, LCD_COLOR_MUTED, LCD_COLOR_SURFACE, 1U, true);

    uint16_t ptt_color = (status->ptt_active || status->ptt_latched) ? LCD_COLOR_DANGER : LCD_COLOR_PRIMARY;
    draw_button(68, 112, 344, 71,
                s_ptt_held ? "RELEASE TO STOP" : "PRESS AND HOLD TO TALK",
                ptt_color, LCD_COLOR_WHITE);
    draw_button(83, 188, 314, 25, status->ptt_latched ? "PTT LATCHED - TAP TO RELEASE" : "TAP TO LATCH PTT",
                status->ptt_latched ? LCD_COLOR_WARNING : LCD_COLOR_CARD, LCD_COLOR_TEXT);
    draw_button(83, 216, 153, 19,
                status->vocoder_mode == VOCODER_MODE_CODEC2_2400 ? "CODEC: C2 2400" :
                status->vocoder_mode == VOCODER_MODE_LPC10 ? "CODEC: LPC" : "CODEC: ADPCM",
                LCD_COLOR_SURFACE, LCD_COLOR_TEXT);
    draw_button(242, 216, 155, 19, "LOCAL LOOPBACK",
                status->loopback_enabled ? LCD_COLOR_SUCCESS : LCD_COLOR_SURFACE, LCD_COLOR_TEXT);
}

static void draw_radio(const SystemStatus_t *status, const RadioConfig_t *cfg)
{
    char text[48];
    draw_header("RADIO / SYSTEM", status);
    BSP_LCD_FillRoundRect(8, 39, 464, 58, 6, LCD_COLOR_SURFACE);
    (void)snprintf(text, sizeof(text), "FREQ %lu MHz   SF%u   BW %lu kHz",
                   (unsigned long)(cfg->freq_hz / 1000000UL), cfg->sf,
                   (unsigned long)(cfg->bw_hz / 1000UL));
    BSP_LCD_DrawString(18, 47, text, LCD_COLOR_TEXT, LCD_COLOR_SURFACE, 1U, true);
    (void)snprintf(text, sizeof(text), "CR 4/%u   TX %d dBm   NODE %u -> %u",
                   cfg->cr, cfg->tx_power_dbm, cfg->node_id, cfg->peer_id);
    BSP_LCD_DrawString(18, 65, text, LCD_COLOR_MUTED, LCD_COLOR_SURFACE, 1U, true);
    (void)snprintf(text, sizeof(text), "TX %lu  RX %lu  ACK %lu  ERR %lu",
                   (unsigned long)status->tx_packets, (unsigned long)status->rx_packets,
                   (unsigned long)status->ack_received, (unsigned long)status->crc_errors);
    BSP_LCD_DrawString(18, 83, text, LCD_COLOR_MUTED, LCD_COLOR_SURFACE, 1U, true);

    draw_button(8, 112, 146, 25, "SF  - / +", LCD_COLOR_CARD, LCD_COLOR_TEXT);
    draw_button(166, 112, 146, 25, "BW CYCLE", LCD_COLOR_CARD, LCD_COLOR_TEXT);
    draw_button(324, 112, 148, 25, "PING", LCD_COLOR_PRIMARY, LCD_COLOR_TEXT);
    draw_button(8, 143, 146, 25, "POWER  - / +", LCD_COLOR_CARD, LCD_COLOR_TEXT);
    draw_button(166, 143, 146, 25,
                status->mic_source == AUDIO_MIC_DMIC ? "MIC: MEMS" : "MIC: LINE IN",
                LCD_COLOR_CARD, LCD_COLOR_TEXT);
    draw_button(324, 143, 148, 25, "AUDIO TEST", LCD_COLOR_CARD, LCD_COLOR_TEXT);
    (void)snprintf(text, sizeof(text), "VOLUME %u%%    RTT %lu ms    SDRAM %s",
                   status->speaker_volume, (unsigned long)status->last_ping_rtt_ms,
                   status->sdram_ok ? "OK" : "ERR");
    BSP_LCD_DrawStringCentered(8, 189, 464, 17, text, LCD_COLOR_MUTED, 1U);
    draw_button(8, 201, 220, 25, "RUN DIAGNOSTICS", LCD_COLOR_SURFACE, LCD_COLOR_TEXT);
    draw_button(236, 201, 236, 25, "VOLUME - / +", LCD_COLOR_SURFACE, LCD_COLOR_TEXT);
}

static void render(void)
{
    SystemStatus_t status;
    RadioConfig_t cfg;
    App_GetStatus(&status, &cfg);
    BSP_LCD_Clear(LCD_COLOR_BG);
    if (s_screen == UI_SCREEN_CHAT) {
        draw_chat(&status, &cfg);
    } else if (s_screen == UI_SCREEN_VOICE) {
        draw_voice(&status);
    } else {
        draw_radio(&status, &cfg);
    }
    draw_navigation();
    BSP_LCD_SwapBuffers();
    s_dirty = false;
}

static void append_char(char value)
{
    size_t length = 0U;
    while (length < CHAT_MAX_TEXT_LEN && s_input[length] != '\0') {
        length++;
    }
    if (length < CHAT_MAX_TEXT_LEN) {
        s_input[length] = value;
        s_input[length + 1U] = '\0';
    }
    s_feedback[0] = '\0';
}

static void send_message(void)
{
    SystemStatus_t status;
    if (s_input[0] == '\0') {
        (void)snprintf(s_feedback, sizeof(s_feedback), "TYPE A MESSAGE FIRST");
    } else {
        App_GetStatus(&status, NULL);
        if (!status.lora_hw_present) {
            (void)snprintf(s_feedback, sizeof(s_feedback), "RADIO NOT READY");
        } else if (App_SendTextMessage(s_input)) {
            s_input[0] = '\0';
            s_feedback[0] = '\0';
        } else {
            (void)snprintf(s_feedback, sizeof(s_feedback), "SEND QUEUE FULL - TRY AGAIN");
        }
    }
    s_dirty = true;
}

static void handle_chat_touch(const TouchState_t *touch)
{
    const char *row0 = s_numeric_keyboard ? "1234567890" : "qwertyuiop";
    const char *row1 = s_numeric_keyboard ? "@#$%&*-+=" : "asdfghjkl";
    const char *row2 = s_numeric_keyboard ? "!?()':;" : "zxcvbnm";

    if (inside(touch, 400, 95, 73, 23)) {
        send_message();
    } else if (touch->y >= 121U && touch->y < 141U && touch->x >= 42U && touch->x < 438U) {
        uint8_t key = (uint8_t)((touch->x - 42U) / 40U);
        if (key < 10U) {
            char value = row0[key];
            if (s_keyboard_shift && !s_numeric_keyboard && value >= 'a' && value <= 'z') {
                value = (char)(value - ('a' - 'A'));
            }
            append_char(value);
        }
    } else if (touch->y >= 144U && touch->y < 164U && touch->x >= 62U && touch->x < 422U) {
        uint8_t key = (uint8_t)((touch->x - 62U) / 40U);
        if (key < 9U) {
            char value = row1[key];
            if (s_keyboard_shift && !s_numeric_keyboard && value >= 'a' && value <= 'z') {
                value = (char)(value - ('a' - 'A'));
            }
            append_char(value);
        }
    } else if (touch->y >= 167U && touch->y < 187U) {
        if (inside(touch, 388, 167, 54, UI_KEY_H)) {
            size_t length = strlen(s_input);
            if (length > 0U) {
                s_input[length - 1U] = '\0';
            }
        } else if (touch->x >= 102U && touch->x < 382U) {
            uint8_t key = (uint8_t)((touch->x - 102U) / 40U);
            if (key < 7U) {
                char value = row2[key];
                if (s_keyboard_shift && !s_numeric_keyboard && value >= 'a' && value <= 'z') {
                    value = (char)(value - ('a' - 'A'));
                }
                append_char(value);
            }
        }
        s_feedback[0] = '\0';
    } else if (touch->y >= 190U && touch->y < 210U) {
        if (inside(touch, 8, 190, 54, UI_KEY_H)) {
            s_numeric_keyboard = !s_numeric_keyboard;
            s_keyboard_shift = false;
            s_feedback[0] = '\0';
        } else if (inside(touch, 68, 190, 218, UI_KEY_H)) {
            append_char(' ');
        } else if (inside(touch, 294, 190, 34, UI_KEY_H)) {
            append_char('.');
        } else if (inside(touch, 332, 190, 42, UI_KEY_H)) {
            s_keyboard_shift = !s_keyboard_shift;
            s_feedback[0] = '\0';
        } else if (inside(touch, 380, 190, 48, UI_KEY_H)) {
            s_input[0] = '\0';
            s_feedback[0] = '\0';
        }
    }
    s_dirty = true;
}

static void change_screen(UiScreen_t screen)
{
    if (s_ptt_held) {
        App_SetPttHeld(false);
        s_ptt_held = false;
    }
    s_screen = screen;
    s_dirty = true;
}

static bool handle_navigation(const TouchState_t *touch)
{
    if (touch->y < UI_NAV_Y) {
        return false;
    }
    if (touch->x < 160U) {
        change_screen(UI_SCREEN_CHAT);
    } else if (touch->x < 320U) {
        change_screen(UI_SCREEN_VOICE);
    } else {
        change_screen(UI_SCREEN_RADIO);
    }
    return true;
}

static void handle_radio_touch(const TouchState_t *touch)
{
    SystemStatus_t status;
    RadioConfig_t cfg;
    App_GetStatus(&status, &cfg);
    if (inside(touch, 8, 112, 146, 25)) {
        if (touch->x < 81U && cfg.sf > 6U) {
            cfg.sf--;
        } else if (touch->x >= 81U && cfg.sf < 12U) {
            cfg.sf++;
        }
        App_UpdateRadioConfig(&cfg);
    } else if (inside(touch, 166, 112, 146, 25)) {
        if (cfg.bw_hz == 125000UL) {
            cfg.bw_hz = 250000UL;
        } else if (cfg.bw_hz == 250000UL) {
            cfg.bw_hz = 500000UL;
        } else {
            cfg.bw_hz = 125000UL;
        }
        App_UpdateRadioConfig(&cfg);
    } else if (inside(touch, 324, 112, 148, 25)) {
        App_SendPing();
    } else if (inside(touch, 8, 143, 146, 25)) {
        if (touch->x < 81U && cfg.tx_power_dbm > 2) {
            cfg.tx_power_dbm--;
        } else if (touch->x >= 81U && cfg.tx_power_dbm < 17) {
            cfg.tx_power_dbm++;
        }
        App_UpdateRadioConfig(&cfg);
    } else if (inside(touch, 166, 143, 146, 25)) {
        App_SetMicSource(status.mic_source == AUDIO_MIC_DMIC ? AUDIO_MIC_LINEIN : AUDIO_MIC_DMIC);
    } else if (inside(touch, 324, 143, 148, 25)) {
        App_PlayTestTone();
    } else if (inside(touch, 8, 201, 220, 25)) {
        App_RunDiagnostics();
    } else if (inside(touch, 236, 201, 236, 25)) {
        uint8_t volume = status.speaker_volume;
        if (touch->x < 354U && volume >= 10U) {
            volume = (uint8_t)(volume - 10U);
        } else if (touch->x >= 354U && volume <= 90U) {
            volume = (uint8_t)(volume + 10U);
        }
        App_SetSpeakerVolume(volume);
    }
    s_dirty = true;
}

static void handle_touch_down(const TouchState_t *touch)
{
    if (handle_navigation(touch)) {
        return;
    }
    if (s_screen == UI_SCREEN_CHAT) {
        handle_chat_touch(touch);
    } else if (s_screen == UI_SCREEN_VOICE) {
        if (inside(touch, 68, 112, 344, 71)) {
            return;
        }
        if (inside(touch, 83, 188, 314, 25)) {
            SystemStatus_t status;
            App_GetStatus(&status, NULL);
            App_SetPttLatched(!status.ptt_latched);
        } else if (inside(touch, 83, 216, 153, 19)) {
            SystemStatus_t status;
            App_GetStatus(&status, NULL);
            VocoderMode_t next_mode =
                (status.vocoder_mode == VOCODER_MODE_CODEC2_2400) ? VOCODER_MODE_ADPCM :
                (status.vocoder_mode == VOCODER_MODE_ADPCM) ? VOCODER_MODE_LPC10 :
                VOCODER_MODE_CODEC2_2400;
            App_SetVocoderMode(next_mode);
        } else if (inside(touch, 242, 216, 155, 19)) {
            SystemStatus_t status;
            App_GetStatus(&status, NULL);
            App_SetLoopback(!status.loopback_enabled);
        }
    } else {
        handle_radio_touch(touch);
    }
}

void UiApp_Init(void)
{
    s_screen = UI_SCREEN_CHAT;
    s_input[0] = '\0';
    s_feedback[0] = '\0';
    s_numeric_keyboard = false;
    s_keyboard_shift = false;
    s_touch_was_pressed = false;
    s_ptt_held = false;
    s_ready = true;
    s_dirty = true;
    render();
}

void UiApp_RequestRedraw(void)
{
    s_dirty = true;
}

void UiApp_TaskStep(void)
{
    if (!s_ready) {
        return;
    }

    uint32_t now = HAL_GetTick();
    if ((now - s_last_refresh) >= UI_REFRESH_MS) {
        s_last_refresh = now;
        s_dirty = true;
    }

    if ((now - s_last_touch_poll) >= UI_TOUCH_POLL_MS) {
        s_last_touch_poll = now;
        TouchState_t touch;
        if (BSP_Touch_Read(&touch)) {
            bool ptt_pressed = (s_screen == UI_SCREEN_VOICE) &&
                               touch.pressed && inside(&touch, 68, 112, 344, 71);
            if (ptt_pressed != s_ptt_held) {
                s_ptt_held = ptt_pressed;
                App_SetPttHeld(ptt_pressed);
                s_dirty = true;
            }
            if (touch.pressed && !s_touch_was_pressed) {
                handle_touch_down(&touch);
            }
            s_touch_was_pressed = touch.pressed;
        } else {
            if (s_ptt_held) {
                s_ptt_held = false;
                App_SetPttHeld(false);
                s_dirty = true;
            }
            s_touch_was_pressed = false;
        }
    }

    if (s_dirty) {
        render();
    }
}
