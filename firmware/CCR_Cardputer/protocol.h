#pragma once
#include <cstdint>

// Packet Framing
#define CCR_STX 0x02
#define CCR_ETX 0x03

// Max payload size (2KB)
#define CCR_MAX_PAYLOAD 2048

// ── Message Types ──────────────────────────────────────────────
// Host → Cardputer
#define CCR_MSG_PING         0x04  // PING: uint32 LE ms timestamp
#define CCR_MSG_TEXT_INPUT   0x07  // Text input from cardputer
#define CCR_MSG_SPECIAL_KEY  0x08  // Special key (enter, backspace, etc.)

// Cardputer → Host
#define CCR_MSG_PONG         0x80  // PONG: echoes the timestamp
#define CCR_MSG_STATUS       0x81  // Status update (idle/thinking/...)
#define CCR_MSG_NOTIFY       0x82  // Notification (info/success/warn/error)
#define CCR_MSG_CMD_ACK      0x83  // Command acknowledgement
#define CCR_MSG_CMD_EXEC     0x84  // Execute predefined command
#define CCR_MSG_CONFIG       0x85  // Config key-value pair
#define CCR_MSG_PROGRESS     0x87  // Progress (percent + text)
#define CCR_MSG_CONFIRM      0x88  // Host→Cardputer: Enter confirm mode
#define CCR_MSG_CONFIRM_RESP 0x89  // Cardputer→Host: User YES/NO response

// ── Status Codes ───────────────────────────────────────────────
#define CCR_STATUS_IDLE       0x00
#define CCR_STATUS_THINKING   0x01
#define CCR_STATUS_STREAMING  0x02
#define CCR_STATUS_ERROR      0x03
#define CCR_STATUS_WAITING    0x04

// ── Notification Types ─────────────────────────────────────────
#define CCR_NOTIFY_INFO       0x00
#define CCR_NOTIFY_SUCCESS    0x01
#define CCR_NOTIFY_WARNING    0x02
#define CCR_NOTIFY_ERROR      0x03
#define CCR_CONFIRM_NO        0x00
#define CCR_CONFIRM_YES       0x01

// ── Special Key Codes ──────────────────────────────────────────
#define CCR_KEY_ENTER         0x0A
#define CCR_KEY_TAB           0x09
#define CCR_KEY_ESC           0x1B
#define CCR_KEY_BACKSPACE     0x08
#define CCR_KEY_DELETE        0x7F
#define CCR_KEY_UP            0x80
#define CCR_KEY_DOWN          0x81
#define CCR_KEY_LEFT          0x82
#define CCR_KEY_RIGHT         0x83

// ── Protocol Functions ─────────────────────────────────────────
void protocolSend(uint8_t type, const uint8_t* payload, uint16_t len);
bool protocolRead(uint8_t* outType, uint8_t* outData, uint16_t* outLen);
const uint8_t* protocolData();
