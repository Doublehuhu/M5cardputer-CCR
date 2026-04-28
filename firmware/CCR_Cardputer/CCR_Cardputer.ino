#include <M5Cardputer.h>
#include "protocol.h"

// ── Timing ─────────────────────────────────────────────────────
static unsigned long lastPingMs = 0;
static const unsigned long PING_INTERVAL_MS = 2000;
static const unsigned long PONG_TIMEOUT_MS = 5000;

// ── Connection state ───────────────────────────────────────────
static bool connected = false;
static unsigned long lastPongMs = 0;
static uint32_t pingSeq = 0;
static bool topBarDirty = true;

// ── Protocol rx ────────────────────────────────────────────────
static uint8_t rxType = 0;
static uint8_t rxBuffer[CCR_MAX_PAYLOAD + 1];
static uint16_t rxLen = 0;

// ── Claude Code status ─────────────────────────────────────────
static uint8_t ccStatus = CCR_STATUS_IDLE;
static bool centerDirty = true;

// ── Command system ─────────────────────────────────────────────
static const int CMD_COUNT = 10;
static const int CMDS_PER_PAGE = 5;
static const char* cmdLabels[CMD_COUNT] = {
    "PLAN", "REVW", "FIX", "CMT", "TEST",
    "SMPL", "RFCT", "STAT", "UNDO", "CSTM"
};
static int selectedCmd = 0;
static int cmdPage = 0;
static bool bottomBarDirty = true;

// ── Keyboard debounce ──────────────────────────────────────────
static unsigned long lastKeyMs = 0;
static const unsigned long KEY_DEBOUNCE_MS = 150;

// ── Battery ────────────────────────────────────────────────────
static int batteryLevel = -1;
static unsigned long lastBatteryMs = 0;
static const unsigned long BATTERY_INTERVAL_MS = 10000;

// ── Layout constants ───────────────────────────────────────────
static const int TOP_H = 14;
static const int BOT_H = 24;
static const int CENTER_Y = TOP_H;
static const int CENTER_H = 135 - TOP_H - BOT_H;

// ── Ping ───────────────────────────────────────────────────────
static void sendPing() {
    uint8_t ts[4];
    uint32_t now = millis();
    ts[0] = now & 0xFF;
    ts[1] = (now >> 8) & 0xFF;
    ts[2] = (now >> 16) & 0xFF;
    ts[3] = (now >> 24) & 0xFF;
    pingSeq = now;
    protocolSend(CCR_MSG_PING, ts, 4);
}

// ── Top bar: connection + battery ──────────────────────────────
static void drawTopBar() {
    int w = M5Cardputer.Display.width();

    M5Cardputer.Display.fillRect(0, 0, w, TOP_H, TFT_BLACK);
    M5Cardputer.Display.setTextSize(1);

    // Connection dot + label (left)
    if (connected) {
        M5Cardputer.Display.setTextColor(TFT_GREEN, TFT_BLACK);
    } else {
        M5Cardputer.Display.setTextColor(TFT_RED, TFT_BLACK);
    }
    M5Cardputer.Display.setCursor(3, 4);
    M5Cardputer.Display.print("CCR");

    // Battery (right)
    if (batteryLevel >= 0) {
        M5Cardputer.Display.setTextColor(TFT_WHITE, TFT_BLACK);
        M5Cardputer.Display.setCursor(w - 42, 4);
        M5Cardputer.Display.print("BT ");
        M5Cardputer.Display.print(batteryLevel);
        M5Cardputer.Display.print("%");
    }
}

// ── Center: large Claude Code status ───────────────────────────
static void drawCenter() {
    int w = M5Cardputer.Display.width();

    // Clear center area
    M5Cardputer.Display.fillRect(0, CENTER_Y, w, CENTER_H, TFT_BLACK);

    // Map status to text + color
    const char* text;
    uint16_t color;
    switch (ccStatus) {
        case CCR_STATUS_IDLE:
            text = "IDLE";
            color = TFT_DARKGREY;
            break;
        case CCR_STATUS_THINKING:
            text = "THINKING";
            color = 0xFC60;  // Orange #FF6B2B approx on RGB565
            break;
        case CCR_STATUS_STREAMING:
            text = "STREAMING";
            color = 0xFC60;
            break;
        case CCR_STATUS_ERROR:
            text = "ERROR";
            color = TFT_RED;
            break;
        case CCR_STATUS_WAITING:
            text = "WAITING";
            color = TFT_YELLOW;
            break;
        default:
            text = "IDLE";
            color = TFT_DARKGREY;
            break;
    }

    // Large centered text
    M5Cardputer.Display.setTextColor(color, TFT_BLACK);
    M5Cardputer.Display.setTextSize(4);
    int tw = strlen(text) * 24;   // ~24px per char at size 4
    int tx = (w - tw) / 2;
    int ty = CENTER_Y + (CENTER_H - 32) / 2;
    M5Cardputer.Display.setCursor(tx, ty);
    M5Cardputer.Display.print(text);
}

// ── Bottom bar: command shortcuts ──────────────────────────────
static void drawBottomBar() {
    int w = M5Cardputer.Display.width();
    int y = 135 - BOT_H;

    M5Cardputer.Display.fillRect(0, y, w, BOT_H, TFT_BLACK);
    M5Cardputer.Display.setTextSize(1);

    // ── Page indicator ──
    // Show arrows if there are more pages
    M5Cardputer.Display.setTextColor(0x7BEF, TFT_BLACK);  // dim grey
    if (cmdPage > 0) {
        M5Cardputer.Display.setCursor(0, y + 8);
        M5Cardputer.Display.print("<");
    }

    // ── Command tags ──
    int startIdx = cmdPage * CMDS_PER_PAGE;
    int endIdx = startIdx + CMDS_PER_PAGE;
    if (endIdx > CMD_COUNT) endIdx = CMD_COUNT;

    int tagW = 46;  // each tag width
    int startX = cmdPage > 0 ? 8 : 2;

    for (int i = startIdx; i < endIdx; i++) {
        int ci = i - startIdx;
        int tx = startX + ci * tagW;
        bool isSel = (i == selectedCmd);

        // Tag background
        if (isSel) {
            M5Cardputer.Display.fillRect(tx, y + 3, tagW - 2, BOT_H - 6, 0xFC60);
            M5Cardputer.Display.setTextColor(TFT_BLACK, 0xFC60);
        } else {
            M5Cardputer.Display.drawRect(tx, y + 3, tagW - 2, BOT_H - 6, 0x39C7);
            M5Cardputer.Display.setTextColor(0x39C7, TFT_BLACK);
        }

        M5Cardputer.Display.setCursor(tx + 3, y + 8);
        M5Cardputer.Display.print(i);
        M5Cardputer.Display.print(":");
        M5Cardputer.Display.print(cmdLabels[i]);
    }

    // Right arrow
    if (cmdPage < (CMD_COUNT - 1) / CMDS_PER_PAGE) {
        M5Cardputer.Display.setTextColor(0x7BEF, TFT_BLACK);
        M5Cardputer.Display.setCursor(w - 8, y + 8);
        M5Cardputer.Display.print(">");
    }
}

// ── Full screen redraw ─────────────────────────────────────────
static void redrawAll() {
    M5Cardputer.Display.fillScreen(TFT_BLACK);
    drawTopBar();
    drawCenter();
    drawBottomBar();
}

// ── Keyboard handler (M5Cardputer.update() is called once in loop()) ──
static void handleKeyboard() {
    if (!M5Cardputer.Keyboard.isChange()) return;
    if (!M5Cardputer.Keyboard.isPressed()) return;

    unsigned long now = millis();
    if (now - lastKeyMs < KEY_DEBOUNCE_MS) return;
    lastKeyMs = now;

    Keyboard_Class::KeysState state = M5Cardputer.Keyboard.keysState();

    // Number keys 0-9: direct command trigger
    int wordLen = state.word.size();
    for (int i = 0; i < wordLen; i++) {
        char c = state.word[i];
        if (c >= '0' && c <= '9') {
            int idx = c - '0';
            if (idx < CMD_COUNT) {
                selectedCmd = idx;
                cmdPage = idx / CMDS_PER_PAGE;
                uint8_t payload = (uint8_t)idx;
                protocolSend(CCR_MSG_CMD_EXEC, &payload, 1);
                bottomBarDirty = true;
                return;
            }
        }
    }

    // Direction navigation: ; , . /  (up left down right on Cardputer keyboard)
    int wordLen2 = state.word.size();
    for (int i = 0; i < wordLen2; i++) {
        char c = state.word[i];
        switch (c) {
            case ';':  // up
                if (selectedCmd > 0) {
                    selectedCmd--;
                    if (selectedCmd < cmdPage * CMDS_PER_PAGE) {
                        cmdPage--;
                    }
                }
                bottomBarDirty = true;
                return;
            case '.':  // down
                if (selectedCmd < CMD_COUNT - 1) {
                    selectedCmd++;
                    if (selectedCmd >= (cmdPage + 1) * CMDS_PER_PAGE) {
                        cmdPage++;
                    }
                }
                bottomBarDirty = true;
                return;
            case ',':  // left
                if (cmdPage > 0) {
                    cmdPage--;
                    selectedCmd = cmdPage * CMDS_PER_PAGE;
                }
                bottomBarDirty = true;
                return;
            case '/':  // right
                if (cmdPage < (CMD_COUNT - 1) / CMDS_PER_PAGE) {
                    cmdPage++;
                    selectedCmd = cmdPage * CMDS_PER_PAGE;
                }
                bottomBarDirty = true;
                return;
            default:
                break;
        }
    }

    // Enter: execute selected command
    if (state.enter) {
        uint8_t payload = (uint8_t)selectedCmd;
        protocolSend(CCR_MSG_CMD_EXEC, &payload, 1);
    }
}

// ── Setup ──────────────────────────────────────────────────────
void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);

    M5Cardputer.Display.setRotation(1);
    M5Cardputer.Display.fillScreen(TFT_BLACK);

    // Initial boot screen (full redraw will replace this)
    M5Cardputer.Display.setTextColor(TFT_WHITE, TFT_BLACK);
    M5Cardputer.Display.setTextSize(2);
    M5Cardputer.Display.setCursor(50, 50);
    M5Cardputer.Display.print("CCR v0.2.0");

    M5Cardputer.Display.setTextSize(1);
    M5Cardputer.Display.setCursor(65, 80);
    M5Cardputer.Display.print("Starting...");

    Serial.begin(115200);
    sendPing();
    lastPingMs = millis();
    lastBatteryMs = millis();
}

// ── Loop ───────────────────────────────────────────────────────
void loop() {
    unsigned long now = millis();
    M5Cardputer.update();

    // ── Protocol rx ──
    rxLen = CCR_MAX_PAYLOAD;
    if (protocolRead(&rxType, rxBuffer, &rxLen)) {
        switch (rxType) {
            case CCR_MSG_PONG:
                lastPongMs = now;
                if (!connected) {
                    connected = true;
                    topBarDirty = true;
                }
                break;
            case CCR_MSG_STATUS:
                if (rxLen >= 1 && rxBuffer[0] != ccStatus) {
                    ccStatus = rxBuffer[0];
                    centerDirty = true;
                }
                break;
            case CCR_MSG_NOTIFY:
                // Show notification for a brief moment — for now, redraw center
                centerDirty = true;
                break;
            default:
                break;
        }
    }

    // ── Connection timeout ──
    if (connected && (now - lastPongMs > PONG_TIMEOUT_MS)) {
        connected = false;
        topBarDirty = true;
        ccStatus = CCR_STATUS_IDLE;
        centerDirty = true;
    }

    // ── PING keepalive ──
    if (now - lastPingMs >= PING_INTERVAL_MS) {
        sendPing();
        lastPingMs = now;
    }

    // ── Battery polling ──
    if (now - lastBatteryMs >= BATTERY_INTERVAL_MS) {
        int newBatt = M5Cardputer.Power.getBatteryLevel();
        if (newBatt != batteryLevel) {
            batteryLevel = newBatt;
            topBarDirty = true;
        }
        lastBatteryMs = now;
    }

    // ── Keyboard ──
    handleKeyboard();

    // ── Screen updates (draw only what changed) ──
    if (topBarDirty) {
        drawTopBar();
        topBarDirty = false;
    }
    if (centerDirty) {
        drawCenter();
        centerDirty = false;
    }
    if (bottomBarDirty) {
        drawBottomBar();
        bottomBarDirty = false;
    }
}
