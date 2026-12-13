/**
 * @file    uart_console.c
 * @brief   USART1 VCP DMA-TX ring buffer & IT-RX CLI command processor.
 */

#include "uart_console.h"
#include "app_main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "cmsis_os.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern UART_HandleTypeDef huart1;

#define TX_RING_SIZE    2048U
#define TX_DMA_CHUNK    256U
#define RX_LINE_MAX     128U

static uint8_t s_tx_ring[TX_RING_SIZE];
static volatile uint16_t s_tx_head = 0U;
static volatile uint16_t s_tx_tail = 0U;
static uint8_t s_tx_dma_buf[TX_DMA_CHUNK] __attribute__((aligned(32)));
static volatile bool s_tx_busy = false;

static uint8_t s_rx_byte = 0U;
static char s_rx_line[RX_LINE_MAX];
static volatile uint16_t s_rx_pos = 0U;
static volatile bool s_rx_ready = false;

static osMutexId s_tx_mutex = NULL;
static osMutexDef(uart_tx_mutex);

static void kick_tx_dma(void)
{
    if (s_tx_busy || s_tx_head == s_tx_tail) {
        return;
    }

    uint16_t count = 0U;
    while (s_tx_tail != s_tx_head && count < TX_DMA_CHUNK) {
        s_tx_dma_buf[count++] = s_tx_ring[s_tx_tail];
        s_tx_tail = (uint16_t)((s_tx_tail + 1U) % TX_RING_SIZE);
    }

    if (count > 0U) {
        uint32_t cache_len = ((uint32_t)count + 31U) & ~31U;
        SCB_CleanDCache_by_Addr((uint32_t *)s_tx_dma_buf, (int32_t)cache_len);
        s_tx_busy = true;
        if (HAL_UART_Transmit_DMA(&huart1, s_tx_dma_buf, count) != HAL_OK) {
            s_tx_busy = false;
        }
    }
}

void UartConsole_Init(void)
{
    if (s_tx_mutex == NULL) {
        s_tx_mutex = osMutexCreate(osMutex(uart_tx_mutex));
    }
    s_tx_head = 0U;
    s_tx_tail = 0U;
    s_tx_busy = false;
    s_rx_pos = 0U;
    s_rx_ready = false;
    (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
}

void UartConsole_Write(const char *str)
{
    if (str == NULL) {
        return;
    }
    bool rtos = (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) && (s_tx_mutex != NULL);
    if (rtos) {
        (void)osMutexWait(s_tx_mutex, 50U);
    }

    taskENTER_CRITICAL();
    while (*str != '\0') {
        uint16_t next = (uint16_t)((s_tx_head + 1U) % TX_RING_SIZE);
        if (next == s_tx_tail) {
            break; /* Ring full */
        }
        s_tx_ring[s_tx_head] = (uint8_t)(*str++);
        s_tx_head = next;
    }
    kick_tx_dma();
    taskEXIT_CRITICAL();

    if (rtos) {
        (void)osMutexRelease(s_tx_mutex);
    }
}

void UartConsole_Printf(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        UartConsole_Write(buf);
    }
}

static void process_command(char *cmd)
{
    while (*cmd == ' ' || *cmd == '\t') { cmd++; }
    if (*cmd == '\0') {
        return;
    }

    if (strcmp(cmd, "help") == 0) {
        UartConsole_Write(
            "\r\n--- STM32F746 LoRa Voice/Text Transceiver CLI ---\r\n"
            "  status                : Print system, radio, audio & link telemetry\r\n"
            "  send <message>        : Send reliable LoRa text message\r\n"
            "  ping                  : Send LoRa PING and measure RTT\r\n"
            "  cfg sf <7..12>        : Set Spreading Factor\r\n"
            "  cfg bw <125|250|500>  : Set Bandwidth (kHz)\r\n"
            "  cfg cr <5..8>         : Set Coding Rate (4/5..4/8)\r\n"
            "  cfg freq <hz>         : Set Frequency in Hz (e.g. 433000000)\r\n"
            "  cfg pwr <2..17>       : Set TX Power (dBm)\r\n"
            "  cfg id <src> <dst>    : Set Node & Peer IDs\r\n"
            "  codec <codec2|lpc|adpcm> : Select Codec2 2400, LPC-10, or IMA-ADPCM\r\n"
            "  mic <dmic|line>       : Select MEMS DMIC2 or Analog Line-In\r\n"
            "  loopback <on|off>     : Toggle local vocoder loopback\r\n"
            "  ptt <on|off>          : Toggle voice Push-To-Talk\r\n"
            "  test                  : Run self-tests (SDRAM, CRC, Vocoder, Radio)\r\n"
        );
    } else if (strcmp(cmd, "status") == 0) {
        SystemStatus_t st;
        RadioConfig_t cfg;
        App_GetStatus(&st, &cfg);
        UartConsole_Printf(
            "\r\n[STATUS] Node=%u->%u | Freq=%lu Hz SF%u BW=%lu CR=4/%u Pwr=%ddBm\r\n"
            "  HW: LoRa=%s Audio=%s Codec2=%s Touch=%s SDRAM=%s SD=%s\r\n"
            "  Link: RSSI=%d dBm SNR=%d dB RTT=%lu ms\r\n"
            "  Counters: TX=%lu RX=%lu VTX=%lu VRX=%lu VoiceDrop=%lu ACK=%lu Retries=%lu CRC_Err=%lu\r\n"
            "  Audio: Codec=%s Mic=%s Vol=%u%% Loopback=%s PTT=%s\r\n",
            cfg.node_id, cfg.peer_id, (unsigned long)cfg.freq_hz, cfg.sf,
            (unsigned long)cfg.bw_hz, cfg.cr, cfg.tx_power_dbm,
            st.lora_hw_present ? "OK" : "ABSENT",
            st.audio_hw_present ? "OK" : "ERR",
            st.codec2_ready ? "READY" : "ERR",
            st.touch_hw_present ? "OK" : "ERR",
            st.sdram_ok ? "OK" : "ERR",
            st.sd_card_present ? "PRESENT" : "NONE",
            st.last_rssi_dbm, st.last_snr_db, (unsigned long)st.last_ping_rtt_ms,
            (unsigned long)st.tx_packets, (unsigned long)st.rx_packets,
            (unsigned long)st.tx_voice_packets, (unsigned long)st.rx_voice_packets,
            (unsigned long)st.rx_voice_drops,
            (unsigned long)st.ack_received, (unsigned long)st.tx_retries,
            (unsigned long)st.crc_errors,
            (st.vocoder_mode == VOCODER_MODE_CODEC2_2400) ? "Codec2/2400" :
            (st.vocoder_mode == VOCODER_MODE_LPC10) ? "LPC-10" : "IMA-ADPCM",
            (st.mic_source == AUDIO_MIC_DMIC) ? "MEMS-DMIC2" : "LINE-IN",
            st.speaker_volume,
            st.loopback_enabled ? "ON" : "OFF",
            (st.ptt_active || st.ptt_latched) ? "ON" : "OFF"
        );
    } else if (strncmp(cmd, "send ", 5) == 0) {
        const char *msg = cmd + 5;
        if (App_SendTextMessage(msg)) {
            UartConsole_Printf("[TX] Queued: %s\r\n", msg);
        } else {
            UartConsole_Write("[ERR] Failed to queue text message\r\n");
        }
    } else if (strcmp(cmd, "ping") == 0) {
        App_SendPing();
        UartConsole_Write("[TX] PING sent\r\n");
    } else if (strncmp(cmd, "cfg ", 4) == 0) {
        SystemStatus_t st;
        RadioConfig_t cfg;
        App_GetStatus(&st, &cfg);
        char *arg = cmd + 4;
        if (strncmp(arg, "sf ", 3) == 0) {
            cfg.sf = (uint8_t)atoi(arg + 3);
        } else if (strncmp(arg, "bw ", 3) == 0) {
            uint32_t khz = (uint32_t)atol(arg + 3);
            cfg.bw_hz = (khz <= 1000UL) ? (khz * 1000UL) : khz;
        } else if (strncmp(arg, "cr ", 3) == 0) {
            cfg.cr = (uint8_t)atoi(arg + 3);
        } else if (strncmp(arg, "freq ", 5) == 0) {
            cfg.freq_hz = (uint32_t)strtoul(arg + 5, NULL, 10);
        } else if (strncmp(arg, "pwr ", 4) == 0) {
            cfg.tx_power_dbm = (int8_t)atoi(arg + 4);
        } else if (strncmp(arg, "id ", 3) == 0) {
            int s = 1, d = 2;
            if (sscanf(arg + 3, "%d %d", &s, &d) == 2) {
                cfg.node_id = (uint8_t)s;
                cfg.peer_id = (uint8_t)d;
            }
        } else {
            UartConsole_Write("[ERR] Unknown cfg subcommand\r\n");
            return;
        }
        App_UpdateRadioConfig(&cfg);
        UartConsole_Printf("[CFG] Updated: Freq=%lu SF%u BW=%lu CR=4/%u Pwr=%ddBm ID=%u->%u\r\n",
                           (unsigned long)cfg.freq_hz, cfg.sf, (unsigned long)cfg.bw_hz,
                           cfg.cr, cfg.tx_power_dbm, cfg.node_id, cfg.peer_id);
    } else if (strcmp(cmd, "codec lpc") == 0) {
        App_SetVocoderMode(VOCODER_MODE_LPC10);
        UartConsole_Write("[AUDIO] Codec = LPC-10 (2.8 kbps)\r\n");
    } else if (strcmp(cmd, "codec adpcm") == 0) {
        App_SetVocoderMode(VOCODER_MODE_ADPCM);
        UartConsole_Write("[AUDIO] Codec = IMA-ADPCM (32 kbps)\r\n");
    } else if (strcmp(cmd, "codec codec2") == 0) {
        App_SetVocoderMode(VOCODER_MODE_CODEC2_2400);
        UartConsole_Write("[AUDIO] Codec = Codec2 (2400 bps)\r\n");
    } else if (strcmp(cmd, "mic dmic") == 0) {
        App_SetMicSource(AUDIO_MIC_DMIC);
        UartConsole_Write("[AUDIO] Mic = MEMS DMIC2\r\n");
    } else if (strcmp(cmd, "mic line") == 0) {
        App_SetMicSource(AUDIO_MIC_LINEIN);
        UartConsole_Write("[AUDIO] Mic = Analog Line-In\r\n");
    } else if (strcmp(cmd, "loopback on") == 0) {
        App_SetLoopback(true);
        UartConsole_Write("[AUDIO] Local vocoder loopback ON\r\n");
    } else if (strcmp(cmd, "loopback off") == 0) {
        App_SetLoopback(false);
        UartConsole_Write("[AUDIO] Local vocoder loopback OFF\r\n");
    } else if (strcmp(cmd, "ptt on") == 0) {
        App_SetPttLatched(true);
        UartConsole_Write("[AUDIO] PTT latched ON\r\n");
    } else if (strcmp(cmd, "ptt off") == 0) {
        App_SetPttLatched(false);
        UartConsole_Write("[AUDIO] PTT latched OFF\r\n");
    } else if (strcmp(cmd, "test") == 0) {
        App_RunDiagnostics();
    } else {
        UartConsole_Printf("[ERR] Unknown command '%s' (type 'help')\r\n", cmd);
    }
}

void UartConsole_Poll(void)
{
    if (!s_rx_ready) {
        return;
    }
    char line[RX_LINE_MAX];
    taskENTER_CRITICAL();
    memcpy(line, s_rx_line, sizeof(line));
    s_rx_pos = 0U;
    s_rx_ready = false;
    taskEXIT_CRITICAL();

    process_command(line);
}

void UartConsole_OnTxCplt(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        s_tx_busy = false;
        kick_tx_dma();
    }
}

void UartConsole_OnRxCplt(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        uint8_t ch = s_rx_byte;
        if (!s_rx_ready) {
            if (ch == '\r' || ch == '\n') {
                if (s_rx_pos > 0U) {
                    s_rx_line[s_rx_pos] = '\0';
                    s_rx_ready = true;
                }
            } else if (ch == 0x08U || ch == 0x7FU) {
                if (s_rx_pos > 0U) {
                    s_rx_pos--;
                }
            } else if (ch >= 0x20U && ch <= 0x7EU) {
                if (s_rx_pos + 1U < RX_LINE_MAX) {
                    s_rx_line[s_rx_pos++] = (char)ch;
                }
            }
        }
        (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
    }
}

void UartConsole_OnError(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        s_tx_busy = false;
        (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
    }
}
