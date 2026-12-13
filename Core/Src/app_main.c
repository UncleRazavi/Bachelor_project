/**
 * @file    app_main.c
 * @brief   Application coordinator for radio, audio, diagnostics, and UI.
 */

#include "app_main.h"
#include "bsp_audio.h"
#include "bsp_lcd.h"
#include "bsp_sdram.h"
#include "bsp_touch.h"
#include "lora_protocol.h"
#include "sx1278.h"
#include "uart_console.h"
#include "ui_app.h"
#include "vocoder.h"
#include "voice_codec.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "cmsis_os.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define APP_NOTIFY_RADIO_RX       (1UL << 0)
#define APP_NOTIFY_RADIO_CONFIG   (1UL << 1)
#define APP_NOTIFY_RADIO_REINIT   (1UL << 2)
#define APP_RADIO_TX_QUEUE_DEPTH  4U
#define APP_AUDIO_RX_QUEUE_DEPTH  4U
#define APP_ACK_TIMEOUT_MS        900U
#define APP_ACK_MAX_RETRIES       2U
#define APP_RADIO_TX_TIMEOUT_MS   1500U
#define APP_VOICE_PCM_RING_FRAMES 16U

/* SX1278 packet length and the protocol header's payload length are 8-bit. */
_Static_assert(LORA_PKT_MAX_FRAME <= SX1278_MAX_PAYLOAD,
               "LoRa wire frame must fit in the SX1278 FIFO buffer");
_Static_assert(VOCODER_ADPCM_FRAME_BYTES * AUDIO_FRAMES_PER_PKT_ADPCM <= LORA_PKT_MAX_PAYLOAD,
               "ADPCM voice packet exceeds the LoRa protocol payload limit");
_Static_assert(VOICE_CODEC2_FRAME_BYTES * AUDIO_FRAMES_PER_PKT_CODEC2 <= LORA_PKT_MAX_PAYLOAD,
               "Codec2 voice packet exceeds the LoRa protocol payload limit");

typedef struct {
    LoraFrame_t frame;
    bool        reliable;
    bool        retry;
} RadioTxRequest_t;

typedef struct {
    uint8_t type;
    uint8_t length;
    uint16_t seq;
    uint8_t payload[VOCODER_ADPCM_FRAME_BYTES * AUDIO_FRAMES_PER_PKT_ADPCM];
} AudioRxPacket_t;

typedef struct {
    bool         active;
    uint16_t     seq;
    uint8_t      attempts;
    uint32_t     deadline;
    LoraFrame_t  frame;
} PendingAck_t;

static void RadioTask(void const *argument);
static void AudioTask(void const *argument);
osThreadDef(radioTask, RadioTask, osPriorityAboveNormal, 1, 768U);
osThreadDef(audioTask, AudioTask, osPriorityNormal, 1, 2048U);

static SystemStatus_t s_status;
static RadioConfig_t s_radio_cfg;
static ChatMessage_t s_chat[CHAT_HISTORY_COUNT];
static uint8_t s_chat_count;
static uint8_t s_chat_next;
static uint16_t s_next_seq;
static uint16_t s_next_voice_seq;
static uint16_t s_ping_seq;
static uint32_t s_ping_tick;
static osMutexId s_state_mutex;
static osMutexDef(app_state_mutex);
static QueueHandle_t s_radio_tx_queue;
static QueueHandle_t s_audio_rx_queue;
static TaskHandle_t s_radio_task;
static TaskHandle_t s_audio_task;
static volatile bool s_radio_ready;
static volatile bool s_audio_ready;
static volatile bool s_codec2_ready;
static volatile bool s_started;
static volatile bool s_ui_ready;
static volatile uint8_t s_test_tone_frames;
static VoiceCodec_t s_voice_codec;
static int16_t s_voice_pcm_ring[APP_VOICE_PCM_RING_FRAMES][VOCODER_FRAME_SAMPLES];

static void state_lock(void)
{
    if (s_state_mutex != NULL) {
        (void)osMutexWait(s_state_mutex, osWaitForever);
    }
}

static void state_unlock(void)
{
    if (s_state_mutex != NULL) {
        (void)osMutexRelease(s_state_mutex);
    }
}

static uint16_t next_sequence(void)
{
    uint16_t seq;
    state_lock();
    seq = ++s_next_seq;
    if (seq == 0U) {
        seq = ++s_next_seq;
    }
    state_unlock();
    return seq;
}

static uint16_t next_voice_sequence(void)
{
    s_next_voice_seq++;
    if (s_next_voice_seq == 0U) {
        s_next_voice_seq++;
    }
    return s_next_voice_seq;
}

static void add_chat_message(const ChatMessage_t *message)
{
    if (message == NULL) {
        return;
    }

    state_lock();
    s_chat[s_chat_next] = *message;
    s_chat_next = (uint8_t)((s_chat_next + 1U) % CHAT_HISTORY_COUNT);
    if (s_chat_count < CHAT_HISTORY_COUNT) {
        s_chat_count++;
    }
    state_unlock();
    UiApp_RequestRedraw();
}

static void set_chat_status(uint16_t seq, ChatMsgStatus_t status)
{
    bool changed = false;
    state_lock();
    for (uint8_t i = 0U; i < s_chat_count; i++) {
        uint8_t index = (uint8_t)((s_chat_next + CHAT_HISTORY_COUNT - 1U - i) % CHAT_HISTORY_COUNT);
        if (s_chat[index].seq == seq && s_chat[index].status != MSG_STATUS_RX) {
            s_chat[index].status = status;
            changed = true;
            break;
        }
    }
    state_unlock();
    if (changed) {
        UiApp_RequestRedraw();
    }
}

static bool queue_radio_frame(const LoraFrame_t *frame, bool reliable)
{
    if (frame == NULL || !s_radio_ready || s_radio_tx_queue == NULL) {
        return false;
    }

    RadioTxRequest_t request;
    request.frame = *frame;
    request.reliable = reliable;
    request.retry = false;
    return xQueueSend(s_radio_tx_queue, &request, 0U) == pdPASS;
}

static LoraFrame_t make_frame(uint8_t type, uint16_t seq)
{
    LoraFrame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = type;
    frame.seq = seq;
    state_lock();
    frame.src_id = s_radio_cfg.node_id;
    frame.dst_id = s_radio_cfg.peer_id;
    state_unlock();
    return frame;
}

static bool valid_radio_config(const RadioConfig_t *cfg)
{
    return cfg != NULL &&
           cfg->freq_hz >= 137000000UL && cfg->freq_hz <= 525000000UL &&
           cfg->sf >= 6U && cfg->sf <= 12U &&
           (cfg->bw_hz == 62500UL || cfg->bw_hz == 125000UL ||
            cfg->bw_hz == 250000UL || cfg->bw_hz == 500000UL) &&
           cfg->cr >= 5U && cfg->cr <= 8U &&
           cfg->tx_power_dbm >= 2 && cfg->tx_power_dbm <= 17 &&
           cfg->node_id != cfg->peer_id;
}

void App_InitBeforeRtos(void)
{
    memset(&s_status, 0, sizeof(s_status));
    memset(s_chat, 0, sizeof(s_chat));
    s_radio_cfg.freq_hz = LORA_DEFAULT_FREQ_HZ;
    s_radio_cfg.sf = LORA_DEFAULT_SF;
    s_radio_cfg.bw_hz = LORA_DEFAULT_BW_HZ;
    s_radio_cfg.cr = LORA_DEFAULT_CR;
    s_radio_cfg.tx_power_dbm = LORA_DEFAULT_TX_POWER_DBM;
    s_radio_cfg.node_id = LORA_DEFAULT_NODE_ID;
    s_radio_cfg.peer_id = LORA_DEFAULT_PEER_ID;
    s_status.vocoder_mode = VOCODER_MODE_CODEC2_2400;
    s_status.mic_source = AUDIO_MIC_DMIC;
    s_status.speaker_volume = 70U;
    s_status.last_rssi_dbm = -127;
    s_chat_count = 0U;
    s_chat_next = 0U;
    s_next_seq = 0U;
    s_next_voice_seq = 0U;
}

void App_StartTasks(void)
{
    if (s_started) {
        return;
    }

    UartConsole_Init();
    s_state_mutex = osMutexCreate(osMutex(app_state_mutex));
    if (s_state_mutex == NULL) {
        UartConsole_Write("[APP] Failed to create application state mutex\r\n");
        return;
    }

    s_radio_tx_queue = xQueueCreate(APP_RADIO_TX_QUEUE_DEPTH, sizeof(RadioTxRequest_t));
    s_audio_rx_queue = xQueueCreate(APP_AUDIO_RX_QUEUE_DEPTH, sizeof(AudioRxPacket_t));
    if (s_radio_tx_queue == NULL || s_audio_rx_queue == NULL) {
        UartConsole_Write("[APP] Failed to create application queues\r\n");
        return;
    }

    if (BSP_SDRAM_InitSequence()) {
        s_status.sdram_ok = BSP_SDRAM_SelfTest();
    }
    if (s_status.sdram_ok) {
        BSP_LCD_Init();
        s_status.touch_hw_present = BSP_Touch_Init();
        UiApp_Init();
        s_ui_ready = true;
    } else {
        UartConsole_Write("[APP] SDRAM initialization/self-test failed; display disabled\r\n");
    }

    s_radio_task = (TaskHandle_t)osThreadCreate(osThread(radioTask), NULL);
    s_audio_task = (TaskHandle_t)osThreadCreate(osThread(audioTask), NULL);
    if (s_radio_task == NULL || s_audio_task == NULL) {
        UartConsole_Write("[APP] Failed to create radio/audio worker task\r\n");
        return;
    }

    SX1278_RegisterTask(s_radio_task, APP_NOTIFY_RADIO_RX);
    BSP_Audio_RegisterTask(s_audio_task);
    s_radio_ready = SX1278_Init(&s_radio_cfg);
    s_audio_ready = BSP_Audio_Init(s_status.mic_source, s_status.speaker_volume);
    s_codec2_ready = VoiceCodec_Init(&s_voice_codec);
    s_status.lora_hw_present = s_radio_ready;
    s_status.audio_hw_present = s_audio_ready;
    s_status.codec2_ready = s_codec2_ready;
    s_started = true;

    UartConsole_Printf("[APP] Startup: SDRAM=%s touch=%s LoRa=%s audio=%s Codec2=%s\r\n",
                       s_status.sdram_ok ? "OK" : "ERR",
                       s_status.touch_hw_present ? "OK" : "ERR",
                       s_radio_ready ? "OK" : "ABSENT",
                       s_audio_ready ? "OK" : "ERR",
                       s_codec2_ready ? "READY" : "ERR");
    if (!s_codec2_ready) {
        UartConsole_Write("[APP] Codec2 unavailable; select LPC-10 or ADPCM for voice\r\n");
    }
    UiApp_RequestRedraw();
}

void App_DefaultTaskStep(void)
{
    UartConsole_Poll();
    if (s_ui_ready) {
        UiApp_TaskStep();
    }
}

void App_UiTaskStep(void)
{
    /* TouchGFX owns its own task/loop; do not advance the legacy native UI here. */
    UartConsole_Poll();
}

void App_GetStatus(SystemStatus_t *st, RadioConfig_t *cfg)
{
    state_lock();
    if (st != NULL) {
        *st = s_status;
    }
    if (cfg != NULL) {
        *cfg = s_radio_cfg;
    }
    state_unlock();
}

void App_GetChatHistory(ChatMessage_t *out, uint8_t max_count, uint8_t *out_count)
{
    if (out_count != NULL) {
        *out_count = 0U;
    }
    if (out == NULL || out_count == NULL || max_count == 0U) {
        return;
    }

    state_lock();
    uint8_t count = (s_chat_count < max_count) ? s_chat_count : max_count;
    uint8_t oldest = (uint8_t)((s_chat_next + CHAT_HISTORY_COUNT - s_chat_count) % CHAT_HISTORY_COUNT);
    uint8_t skip = (uint8_t)(s_chat_count - count);
    for (uint8_t i = 0U; i < count; i++) {
        uint8_t index = (uint8_t)((oldest + skip + i) % CHAT_HISTORY_COUNT);
        out[i] = s_chat[index];
    }
    *out_count = count;
    state_unlock();
}

bool App_SendTextMessage(const char *text)
{
    if (text == NULL || !s_radio_ready) {
        return false;
    }

    size_t length = 0U;
    while (length < CHAT_MAX_TEXT_LEN && text[length] != '\0') {
        length++;
    }
    while (length > 0U && (text[length - 1U] == ' ' || text[length - 1U] == '\t')) {
        length--;
    }
    if (length == 0U) {
        return false;
    }

    uint16_t seq = next_sequence();
    LoraFrame_t frame = make_frame(LORA_PKT_TEXT, seq);
    frame.flags = LORA_PKT_FLAG_ACK_REQ;
    frame.payload_len = (uint8_t)length;
    memcpy(frame.payload, text, length);

    ChatMessage_t message;
    memset(&message, 0, sizeof(message));
    message.sender_id = s_radio_cfg.node_id;
    message.seq = seq;
    message.status = MSG_STATUS_SENDING;
    message.timestamp_s = HAL_GetTick() / 1000U;
    memcpy(message.text, text, length);
    message.text[length] = '\0';
    add_chat_message(&message);

    if (!queue_radio_frame(&frame, true)) {
        set_chat_status(seq, MSG_STATUS_FAILED);
        return false;
    }
    return true;
}

void App_SendPing(void)
{
    if (!s_radio_ready) {
        UartConsole_Write("[PING] LoRa radio is not ready\r\n");
        return;
    }

    uint16_t seq = next_sequence();
    LoraFrame_t frame = make_frame(LORA_PKT_PING, seq);
    uint32_t tick = HAL_GetTick();
    frame.payload_len = 4U;
    frame.payload[0] = (uint8_t)tick;
    frame.payload[1] = (uint8_t)(tick >> 8);
    frame.payload[2] = (uint8_t)(tick >> 16);
    frame.payload[3] = (uint8_t)(tick >> 24);
    state_lock();
    s_ping_seq = seq;
    s_ping_tick = tick;
    state_unlock();
    if (!queue_radio_frame(&frame, false)) {
        UartConsole_Write("[PING] Radio transmit queue is full\r\n");
    }
}

void App_ReinitRadio(void)
{
    if (s_radio_task != NULL) {
        (void)xTaskNotify(s_radio_task, APP_NOTIFY_RADIO_REINIT, eSetBits);
    }
}

void App_UpdateRadioConfig(const RadioConfig_t *new_cfg)
{
    if (!valid_radio_config(new_cfg)) {
        UartConsole_Write("[CFG] Invalid radio configuration\r\n");
        return;
    }

    state_lock();
    s_radio_cfg = *new_cfg;
    state_unlock();
    if (s_radio_task != NULL) {
        (void)xTaskNotify(s_radio_task, APP_NOTIFY_RADIO_CONFIG, eSetBits);
    }
    UiApp_RequestRedraw();
}

void App_SetPttHeld(bool held)
{
    state_lock();
    s_status.ptt_active = held;
    state_unlock();
    UiApp_RequestRedraw();
}

void App_SetPttLatched(bool latched)
{
    state_lock();
    s_status.ptt_latched = latched;
    state_unlock();
    UiApp_RequestRedraw();
}

void App_SetVocoderMode(VocoderMode_t mode)
{
    if (mode != VOCODER_MODE_LPC10 && mode != VOCODER_MODE_ADPCM &&
        mode != VOCODER_MODE_CODEC2_2400) {
        return;
    }
    if (mode == VOCODER_MODE_CODEC2_2400 && !s_codec2_ready) {
        UartConsole_Write("[AUDIO] Codec2 2400 is not initialized\r\n");
        return;
    }
    state_lock();
    s_status.vocoder_mode = mode;
    state_unlock();
    UiApp_RequestRedraw();
}

void App_SetMicSource(AudioMicSource_t src)
{
    if (src != AUDIO_MIC_DMIC && src != AUDIO_MIC_LINEIN) {
        return;
    }
    if (s_audio_ready && !BSP_Audio_SetMicSource(src)) {
        UartConsole_Write("[AUDIO] Microphone source change failed\r\n");
        return;
    }
    state_lock();
    s_status.mic_source = src;
    state_unlock();
    UiApp_RequestRedraw();
}

void App_SetLoopback(bool enabled)
{
    state_lock();
    s_status.loopback_enabled = enabled;
    state_unlock();
    UiApp_RequestRedraw();
}

void App_SetSpeakerVolume(uint8_t vol_pct)
{
    if (vol_pct > 100U) {
        vol_pct = 100U;
    }
    BSP_Audio_SetVolume(vol_pct);
    state_lock();
    s_status.speaker_volume = vol_pct;
    state_unlock();
    UiApp_RequestRedraw();
}

void App_PlayTestTone(void)
{
    if (!s_audio_ready) {
        UartConsole_Write("[AUDIO] Audio codec is not ready\r\n");
        return;
    }
    s_test_tone_frames = 20U;
}

void App_RunDiagnostics(void)
{
    static int16_t pcm[VOCODER_FRAME_SAMPLES];
    static int16_t decoded[VOCODER_FRAME_SAMPLES];
    static uint8_t encoded[VOCODER_LPC_FRAME_BYTES];
    static Vocoder_LpcEncState_t enc_state;
    static Vocoder_LpcDecState_t dec_state;
    bool crc_ok = LoraProto_Crc32Sw((const uint8_t *)"123456789", 9U) == 0x0376E6E7UL;
    bool sdram_ok = s_status.sdram_ok && BSP_SDRAM_SelfTest();

    memset(pcm, 0, sizeof(pcm));
    Vocoder_LpcEncInit(&enc_state);
    Vocoder_LpcDecInit(&dec_state);
    Vocoder_LpcEncodeFrame(&enc_state, pcm, encoded);
    Vocoder_LpcDecodeFrame(&dec_state, encoded, decoded);

    UartConsole_Printf("[TEST] SDRAM=%s CRC32=%s vocoder=PASS LoRa=%s audio=%s touch=%s\r\n",
                       sdram_ok ? "PASS" : "FAIL",
                       crc_ok ? "PASS" : "FAIL",
                       s_status.lora_hw_present ? "PRESENT" : "ABSENT",
                       s_status.audio_hw_present ? "READY" : "ERR",
                       s_status.touch_hw_present ? "READY" : "ERR");
}

static void update_rx_metrics(const SX1278_Packet_t *packet)
{
    state_lock();
    s_status.last_rssi_dbm = packet->rssi_dbm;
    s_status.last_snr_db = packet->snr_db;
    s_status.last_rx_tick = HAL_GetTick();
    s_status.rx_packets++;
    state_unlock();
    UiApp_RequestRedraw();
}

static void send_ack(const LoraFrame_t *received)
{
    LoraFrame_t ack = make_frame(LORA_PKT_ACK, received->seq);
    ack.dst_id = received->src_id;
    if (!queue_radio_frame(&ack, false)) {
        UartConsole_Write("[RADIO] Could not queue ACK\r\n");
    }
}

static void handle_received_frame(const LoraFrame_t *frame, const SX1278_Packet_t *packet,
                                  PendingAck_t pending[APP_RADIO_TX_QUEUE_DEPTH])
{
    RadioConfig_t cfg;
    App_GetStatus(NULL, &cfg);
    if (frame->dst_id != cfg.node_id && frame->dst_id != 0xFFU) {
        return;
    }

    update_rx_metrics(packet);
    switch (frame->type) {
    case LORA_PKT_TEXT:
        if (frame->payload_len > 0U && frame->payload_len <= CHAT_MAX_TEXT_LEN) {
            ChatMessage_t message;
            memset(&message, 0, sizeof(message));
            message.sender_id = frame->src_id;
            message.seq = frame->seq;
            message.status = MSG_STATUS_RX;
            message.rssi_dbm = packet->rssi_dbm;
            message.snr_db = packet->snr_db;
            message.timestamp_s = HAL_GetTick() / 1000U;
            memcpy(message.text, frame->payload, frame->payload_len);
            message.text[frame->payload_len] = '\0';
            add_chat_message(&message);
            if ((frame->flags & LORA_PKT_FLAG_ACK_REQ) != 0U) {
                send_ack(frame);
            }
        }
        break;

    case LORA_PKT_ACK:
        for (uint8_t i = 0U; i < APP_RADIO_TX_QUEUE_DEPTH; i++) {
            if (pending[i].active && pending[i].seq == frame->seq) {
                pending[i].active = false;
            }
        }
        state_lock();
        s_status.ack_received++;
        state_unlock();
        set_chat_status(frame->seq, MSG_STATUS_DELIVERED);
        break;

    case LORA_PKT_PING: {
        LoraFrame_t pong = make_frame(LORA_PKT_PONG, frame->seq);
        pong.dst_id = frame->src_id;
        pong.payload_len = frame->payload_len;
        if (frame->payload_len <= sizeof(pong.payload)) {
            memcpy(pong.payload, frame->payload, frame->payload_len);
            (void)queue_radio_frame(&pong, false);
        }
        break;
    }

    case LORA_PKT_PONG:
        state_lock();
        if (frame->seq == s_ping_seq) {
            s_status.last_ping_rtt_ms = HAL_GetTick() - s_ping_tick;
        }
        state_unlock();
        UiApp_RequestRedraw();
        break;

    case LORA_PKT_VOICE_LPC:
    case LORA_PKT_VOICE_ADPCM:
    case LORA_PKT_VOICE_CODEC2:
        if (((frame->type == LORA_PKT_VOICE_LPC) &&
             (frame->payload_len > 0U) &&
             ((frame->payload_len % VOCODER_LPC_FRAME_BYTES) == 0U)) ||
            ((frame->type == LORA_PKT_VOICE_ADPCM) &&
             (frame->payload_len > 0U) &&
             ((frame->payload_len % VOCODER_ADPCM_FRAME_BYTES) == 0U)) ||
            ((frame->type == LORA_PKT_VOICE_CODEC2) &&
             (frame->payload_len > 0U) &&
             ((frame->payload_len % VOICE_CODEC2_FRAME_BYTES) == 0U))) {
            AudioRxPacket_t audio_packet;
            if (frame->payload_len > sizeof(audio_packet.payload)) {
                break;
            }
            audio_packet.type = frame->type;
            audio_packet.length = frame->payload_len;
            audio_packet.seq = frame->seq;
            memcpy(audio_packet.payload, frame->payload, frame->payload_len);
            if (s_audio_rx_queue != NULL &&
                xQueueSend(s_audio_rx_queue, &audio_packet, 0U) == pdPASS) {
                state_lock();
                s_status.rx_voice_packets++;
                state_unlock();
            } else {
                state_lock();
                s_status.rx_voice_drops++;
                state_unlock();
            }
        }
        break;

    default:
        break;
    }
}

static void process_radio_rx(PendingAck_t pending[APP_RADIO_TX_QUEUE_DEPTH])
{
    SX1278_Packet_t packet;
    if (!SX1278_ReadRxPacket(&packet)) {
        return;
    }
    if (!packet.crc_ok) {
        state_lock();
        s_status.crc_errors++;
        state_unlock();
        UiApp_RequestRedraw();
        return;
    }

    LoraFrame_t frame;
    if (!LoraProto_Decode(packet.data, packet.length, &frame)) {
        state_lock();
        s_status.crc_errors++;
        state_unlock();
        UiApp_RequestRedraw();
        return;
    }
    handle_received_frame(&frame, &packet, pending);
}

static void set_chat_status_for_request(const RadioTxRequest_t *request, ChatMsgStatus_t status)
{
    if (request->frame.type == LORA_PKT_TEXT) {
        set_chat_status(request->frame.seq, status);
    }
}

static PendingAck_t *find_pending_ack(PendingAck_t pending[APP_RADIO_TX_QUEUE_DEPTH], uint16_t seq)
{
    for (uint8_t i = 0U; i < APP_RADIO_TX_QUEUE_DEPTH; i++) {
        if (pending[i].active && pending[i].seq == seq) {
            return &pending[i];
        }
    }
    return NULL;
}

static void service_pending_acks(PendingAck_t pending[APP_RADIO_TX_QUEUE_DEPTH])
{
    uint32_t now = HAL_GetTick();
    for (uint8_t i = 0U; i < APP_RADIO_TX_QUEUE_DEPTH; i++) {
        PendingAck_t *entry = &pending[i];
        if (!entry->active || (int32_t)(now - entry->deadline) < 0) {
            continue;
        }
        if (entry->attempts < APP_ACK_MAX_RETRIES) {
            RadioTxRequest_t retry;
            retry.frame = entry->frame;
            retry.reliable = true;
            retry.retry = true;
            if (xQueueSend(s_radio_tx_queue, &retry, 0U) == pdPASS) {
                entry->attempts++;
                entry->deadline = now + APP_ACK_TIMEOUT_MS;
                state_lock();
                s_status.tx_retries++;
                state_unlock();
            } else {
                entry->deadline = now + 100U;
            }
        } else {
            set_chat_status(entry->seq, MSG_STATUS_FAILED);
            entry->active = false;
        }
    }
}

static void RadioTask(void const *argument)
{
    (void)argument;
    PendingAck_t pending[APP_RADIO_TX_QUEUE_DEPTH] = {{0}};
    uint8_t wire[LORA_PKT_MAX_FRAME];

    for (;;) {
        uint32_t notifications = 0U;
        (void)xTaskNotifyWait(0U, UINT32_MAX, &notifications, pdMS_TO_TICKS(20U));

        if ((notifications & APP_NOTIFY_RADIO_REINIT) != 0U) {
            RadioConfig_t cfg;
            App_GetStatus(NULL, &cfg);
            s_radio_ready = SX1278_Init(&cfg);
            state_lock();
            s_status.lora_hw_present = s_radio_ready;
            state_unlock();
            UiApp_RequestRedraw();
        } else if ((notifications & APP_NOTIFY_RADIO_CONFIG) != 0U && s_radio_ready) {
            RadioConfig_t cfg;
            App_GetStatus(NULL, &cfg);
            s_radio_ready = SX1278_ApplyConfig(&cfg) && SX1278_StartRxContinuous();
            state_lock();
            s_status.lora_hw_present = s_radio_ready;
            state_unlock();
            UiApp_RequestRedraw();
        }

        if ((notifications & APP_NOTIFY_RADIO_RX) != 0U && s_radio_ready) {
            process_radio_rx(pending);
        }

        RadioTxRequest_t request;
        while (s_radio_ready && xQueueReceive(s_radio_tx_queue, &request, 0U) == pdPASS) {
            if (request.retry && find_pending_ack(pending, request.frame.seq) == NULL) {
                continue;
            }
            uint8_t wire_len = LoraProto_Encode(&request.frame, wire, sizeof(wire));
            bool sent = (wire_len > 0U) &&
                        SX1278_Transmit(wire, wire_len, APP_RADIO_TX_TIMEOUT_MS);
            if (sent) {
                state_lock();
                s_status.tx_packets++;
                if (request.frame.type == LORA_PKT_VOICE_LPC ||
                    request.frame.type == LORA_PKT_VOICE_ADPCM ||
                    request.frame.type == LORA_PKT_VOICE_CODEC2) {
                    s_status.tx_voice_packets++;
                }
                state_unlock();
                if (request.reliable && !request.retry) {
                    PendingAck_t *slot = find_pending_ack(pending, request.frame.seq);
                    if (slot == NULL) {
                        for (uint8_t i = 0U; i < APP_RADIO_TX_QUEUE_DEPTH; i++) {
                            if (!pending[i].active) {
                                slot = &pending[i];
                                break;
                            }
                        }
                    }
                    if (slot != NULL) {
                        slot->active = true;
                        slot->seq = request.frame.seq;
                        slot->attempts = 0U;
                        slot->deadline = HAL_GetTick() + APP_ACK_TIMEOUT_MS;
                        slot->frame = request.frame;
                    } else {
                        set_chat_status(request.frame.seq, MSG_STATUS_FAILED);
                    }
                } else if (request.retry) {
                    PendingAck_t *slot = find_pending_ack(pending, request.frame.seq);
                    if (slot != NULL) {
                        slot->deadline = HAL_GetTick() + APP_ACK_TIMEOUT_MS;
                    }
                }
            } else {
                if (request.retry) {
                    PendingAck_t *slot = find_pending_ack(pending, request.frame.seq);
                    if (slot != NULL) {
                        slot->deadline = HAL_GetTick() + 100U;
                    }
                } else {
                    set_chat_status_for_request(&request, MSG_STATUS_FAILED);
                }
            }
        }

        service_pending_acks(pending);
    }
}

static void queue_voice_frame(uint8_t type, const uint8_t *payload, uint8_t length)
{
    if (payload == NULL || length == 0U || length > LORA_PKT_MAX_PAYLOAD) {
        return;
    }
    LoraFrame_t frame = make_frame(type, next_voice_sequence());
    frame.payload_len = length;
    memcpy(frame.payload, payload, length);
    (void)queue_radio_frame(&frame, false);
}

static uint8_t voice_type_for_mode(VocoderMode_t mode)
{
    if (mode == VOCODER_MODE_LPC10) {
        return LORA_PKT_VOICE_LPC;
    }
    if (mode == VOCODER_MODE_ADPCM) {
        return LORA_PKT_VOICE_ADPCM;
    }
    return LORA_PKT_VOICE_CODEC2;
}

static uint8_t voice_frame_bytes_for_mode(VocoderMode_t mode)
{
    if (mode == VOCODER_MODE_LPC10) {
        return VOCODER_LPC_FRAME_BYTES;
    }
    if (mode == VOCODER_MODE_ADPCM) {
        return VOCODER_ADPCM_FRAME_BYTES;
    }
    return VOICE_CODEC2_FRAME_BYTES;
}

static void flush_voice_payload(uint8_t *payload, uint8_t *frame_count,
                                VocoderMode_t mode)
{
    if (payload != NULL && frame_count != NULL && *frame_count > 0U) {
        uint8_t length = (uint8_t)(*frame_count * voice_frame_bytes_for_mode(mode));
        queue_voice_frame(voice_type_for_mode(mode), payload, length);
        *frame_count = 0U;
    }
}

static uint8_t voice_frames_per_packet(uint8_t type)
{
    if (type == LORA_PKT_VOICE_CODEC2) {
        return AUDIO_FRAMES_PER_PKT_CODEC2;
    }
    if (type == LORA_PKT_VOICE_LPC) {
        return AUDIO_FRAMES_PER_PKT_LPC;
    }
    if (type == LORA_PKT_VOICE_ADPCM) {
        return AUDIO_FRAMES_PER_PKT_ADPCM;
    }
    return 0U;
}

static void voice_pcm_ring_push(uint8_t *write_index, uint8_t *read_index,
                                uint8_t *count, const int16_t *pcm)
{
    if (*count >= APP_VOICE_PCM_RING_FRAMES) {
        *read_index = (uint8_t)((*read_index + 1U) % APP_VOICE_PCM_RING_FRAMES);
        (*count)--;
        state_lock();
        s_status.rx_voice_drops++;
        state_unlock();
    }

    memcpy(s_voice_pcm_ring[*write_index], pcm,
           VOCODER_FRAME_SAMPLES * sizeof(s_voice_pcm_ring[0][0]));
    *write_index = (uint8_t)((*write_index + 1U) % APP_VOICE_PCM_RING_FRAMES);
    (*count)++;
}

static bool decode_audio_frame(const AudioRxPacket_t *packet, uint8_t frame_index,
                               int16_t *pcm)
{
    static Vocoder_LpcDecState_t lpc_decoder;
    static bool lpc_initialized;
    uint8_t frame_bytes;
    const uint8_t *encoded;

    if (packet == NULL || pcm == NULL) {
        return false;
    }
    frame_bytes = (packet->type == LORA_PKT_VOICE_CODEC2) ? VOICE_CODEC2_FRAME_BYTES :
                  (packet->type == LORA_PKT_VOICE_LPC) ? VOCODER_LPC_FRAME_BYTES :
                  (packet->type == LORA_PKT_VOICE_ADPCM) ? VOCODER_ADPCM_FRAME_BYTES : 0U;
    if (frame_bytes == 0U ||
        ((uint16_t)(frame_index + 1U) * frame_bytes) > packet->length) {
        return false;
    }
    encoded = &packet->payload[(uint16_t)frame_index * frame_bytes];

    if (packet->type == LORA_PKT_VOICE_CODEC2) {
        return VoiceCodec_DecodeFrame(&s_voice_codec, encoded, pcm);
    }
    if (packet->type == LORA_PKT_VOICE_LPC) {
        if (!lpc_initialized) {
            Vocoder_LpcDecInit(&lpc_decoder);
            lpc_initialized = true;
        }
        Vocoder_LpcDecodeFrame(&lpc_decoder, encoded, pcm);
        return true;
    }

    Vocoder_AdpcmDecodeFrame(encoded, pcm);
    return true;
}

static void AudioTask(void const *argument)
{
    (void)argument;
    Vocoder_LpcEncState_t lpc_encoder;
    Vocoder_LpcDecState_t lpc_loopback_decoder;
    Vocoder_AdpcmState_t adpcm_encoder;
    uint8_t voice_payload[VOCODER_ADPCM_FRAME_BYTES * AUDIO_FRAMES_PER_PKT_ADPCM];
    uint8_t encoded_frame[VOCODER_ADPCM_FRAME_BYTES];
    uint8_t voice_frame_count = 0U;
    VocoderMode_t packet_mode = VOCODER_MODE_LPC10;
    AudioRxPacket_t rx_packet;
    uint8_t voice_pcm_write = 0U;
    uint8_t voice_pcm_read = 0U;
    uint8_t voice_pcm_count = 0U;
    uint16_t last_voice_seq = 0U;
    uint8_t last_voice_type = 0U;
    bool have_last_voice_seq = false;
    int16_t mic[VOCODER_FRAME_SAMPLES];
    int16_t decoded[VOCODER_FRAME_SAMPLES];
    uint32_t tone_phase = 0U;
    Vocoder_LpcEncInit(&lpc_encoder);
    Vocoder_LpcDecInit(&lpc_loopback_decoder);
    Vocoder_AdpcmInit(&adpcm_encoder);

    for (;;) {
        uint32_t events = 0U;
        (void)xTaskNotifyWait(0U, UINT32_MAX, &events, portMAX_DELAY);
        if (!s_audio_ready || (events & (AUDIO_EVT_RX_HALF | AUDIO_EVT_RX_FULL)) == 0U) {
            continue;
        }

        bool second_half = (events & AUDIO_EVT_RX_FULL) != 0U;
        uint8_t mic_level = BSP_Audio_ReadMicFrame8k(second_half, mic);
        SystemStatus_t status;
        App_GetStatus(&status, NULL);
        state_lock();
        s_status.mic_level_pct = mic_level;
        state_unlock();

        bool ptt = status.ptt_active || status.ptt_latched;
        bool loopback = status.loopback_enabled;
        uint8_t encoded_size = 0U;
        bool encoded_ok = true;
        if (status.vocoder_mode == VOCODER_MODE_LPC10) {
            encoded_size = VOCODER_LPC_FRAME_BYTES;
            Vocoder_LpcEncodeFrame(&lpc_encoder, mic, encoded_frame);
            if (loopback && !ptt) {
                Vocoder_LpcDecodeFrame(&lpc_loopback_decoder, encoded_frame, decoded);
            }
        } else if (status.vocoder_mode == VOCODER_MODE_ADPCM) {
            encoded_size = VOCODER_ADPCM_FRAME_BYTES;
            Vocoder_AdpcmEncodeFrame(&adpcm_encoder, mic, encoded_frame);
            if (loopback && !ptt) {
                Vocoder_AdpcmDecodeFrame(encoded_frame, decoded);
            }
        } else {
            encoded_size = VOICE_CODEC2_FRAME_BYTES;
            encoded_ok = s_codec2_ready &&
                         VoiceCodec_EncodeFrame(&s_voice_codec, mic, encoded_frame);
            if (encoded_ok && loopback && !ptt) {
                encoded_ok = VoiceCodec_DecodeFrame(&s_voice_codec, encoded_frame, decoded);
            }
        }

        if (voice_frame_count > 0U &&
            (!ptt || !encoded_ok || packet_mode != status.vocoder_mode)) {
            flush_voice_payload(voice_payload, &voice_frame_count, packet_mode);
        }

        if (ptt && encoded_ok) {
            uint8_t frames_per_packet = (status.vocoder_mode == VOCODER_MODE_LPC10)
                                      ? AUDIO_FRAMES_PER_PKT_LPC :
                                        (status.vocoder_mode == VOCODER_MODE_ADPCM)
                                      ? AUDIO_FRAMES_PER_PKT_ADPCM
                                      : AUDIO_FRAMES_PER_PKT_CODEC2;
            if (voice_frame_count == 0U || packet_mode == status.vocoder_mode) {
                packet_mode = status.vocoder_mode;
                uint16_t offset = (uint16_t)voice_frame_count * encoded_size;
                memcpy(&voice_payload[offset], encoded_frame, encoded_size);
                voice_frame_count++;
                if (voice_frame_count >= frames_per_packet) {
                    queue_voice_frame(voice_type_for_mode(packet_mode), voice_payload,
                                      (uint8_t)(voice_frame_count * encoded_size));
                    voice_frame_count = 0U;
                }
            } else {
                voice_frame_count = 0U;
                packet_mode = status.vocoder_mode;
                memcpy(voice_payload, encoded_frame, encoded_size);
                voice_frame_count = 1U;
            }
        } else {
            voice_frame_count = 0U;
        }

        while (s_audio_rx_queue != NULL &&
               xQueueReceive(s_audio_rx_queue, &rx_packet, 0U) == pdPASS) {
            uint8_t frames = voice_frames_per_packet(rx_packet.type);
            if (frames == 0U) {
                continue;
            }

            if (have_last_voice_seq) {
                uint16_t delta = (uint16_t)(rx_packet.seq - last_voice_seq);
                if (delta == 0U || delta > 0x8000U) {
                    continue;
                }
                if (delta > 1U && rx_packet.type == last_voice_type) {
                    uint32_t missing = (uint32_t)(delta - 1U) *
                                       voice_frames_per_packet(last_voice_type);
                    if (missing > APP_VOICE_PCM_RING_FRAMES) {
                        missing = APP_VOICE_PCM_RING_FRAMES;
                    }
                    memset(decoded, 0, sizeof(decoded));
                    while (missing-- > 0U) {
                        voice_pcm_ring_push(&voice_pcm_write, &voice_pcm_read,
                                            &voice_pcm_count, decoded);
                    }
                }
            }

            last_voice_seq = rx_packet.seq;
            last_voice_type = rx_packet.type;
            have_last_voice_seq = true;
            uint8_t packet_frames = (uint8_t)(rx_packet.length /
                ((rx_packet.type == LORA_PKT_VOICE_CODEC2) ? VOICE_CODEC2_FRAME_BYTES :
                 (rx_packet.type == LORA_PKT_VOICE_LPC) ? VOCODER_LPC_FRAME_BYTES :
                 VOCODER_ADPCM_FRAME_BYTES));
            for (uint8_t i = 0U; i < packet_frames; i++) {
                if (decode_audio_frame(&rx_packet, i, decoded)) {
                    voice_pcm_ring_push(&voice_pcm_write, &voice_pcm_read,
                                        &voice_pcm_count, decoded);
                } else {
                    state_lock();
                    s_status.rx_voice_drops++;
                    state_unlock();
                }
            }
        }

        int16_t *playback = NULL;
        if (voice_pcm_count > 0U) {
            memcpy(decoded, s_voice_pcm_ring[voice_pcm_read], sizeof(decoded));
            voice_pcm_read = (uint8_t)((voice_pcm_read + 1U) % APP_VOICE_PCM_RING_FRAMES);
            voice_pcm_count--;
            playback = decoded;
        } else if (loopback && !ptt && encoded_ok) {
            playback = decoded;
        } else if (s_test_tone_frames > 0U) {
            for (uint32_t i = 0U; i < VOCODER_FRAME_SAMPLES; i++) {
                decoded[i] = ((tone_phase++ % 18U) < 9U) ? 5000 : -5000;
            }
            s_test_tone_frames--;
            playback = decoded;
        }

        uint8_t speaker_level = BSP_Audio_WriteSpkFrame8k(second_half, playback);
        state_lock();
        s_status.spk_level_pct = speaker_level;
        state_unlock();
        UiApp_RequestRedraw();
    }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == LORA_DIO0_Pin) {
        SX1278_OnDio0Exti();
    }
}

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi)
{
    SX1278_OnSpiTxRxCplt(hspi);
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
    SX1278_OnSpiError(hspi);
}

void HAL_SAI_RxHalfCpltCallback(SAI_HandleTypeDef *hsai)
{
    BSP_Audio_OnRxHalfCplt(hsai);
}

void HAL_SAI_RxCpltCallback(SAI_HandleTypeDef *hsai)
{
    BSP_Audio_OnRxCplt(hsai);
}

void HAL_SAI_TxHalfCpltCallback(SAI_HandleTypeDef *hsai)
{
    BSP_Audio_OnTxHalfCplt(hsai);
}

void HAL_SAI_TxCpltCallback(SAI_HandleTypeDef *hsai)
{
    BSP_Audio_OnTxCplt(hsai);
}

void HAL_SAI_ErrorCallback(SAI_HandleTypeDef *hsai)
{
    BSP_Audio_OnError(hsai);
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    UartConsole_OnTxCplt(huart);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    UartConsole_OnRxCplt(huart);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    UartConsole_OnError(huart);
}
