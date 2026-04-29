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
static uint8_t prevCcStatus = CCR_STATUS_IDLE;
static bool centerDirty = true;

// ── Sound & confirmation ──────────────────────────────────────
static bool confirmMode = false;
static uint8_t confirmSelection = 0xFF;  // 0xFF = nothing selected
static char confirmPrompt[64] = "";
static unsigned long confirmStartMs = 0;
static const unsigned long CONFIRM_TIMEOUT_MS = 30000;
static unsigned long lastSoundMs = 0;
static unsigned long tiltHoldStartMs = 0;
static int8_t tiltHoldDir = -1;  // -1=neutral, 0=NO, 1=YES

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

// ── Sound helpers ──────────────────────────────────────────────
static void playDoneSound() {
  M5.Speaker.tone(800, 100);
  delay(120);
  M5.Speaker.tone(1200, 150);
}

static void playAlertSound() {
  M5.Speaker.tone(600, 200);
  delay(250);
  M5.Speaker.tone(600, 200);
}

// ── IMU tilt detection (with hysteresis) ───────────────────────
// Returns 1 = YES (tilt right), 0 = NO (tilt left), -1 = neutral
static int8_t readConfirmTilt() {
  float ax, ay, az;
  M5.Imu.getAccel(&ax, &ay, &az);
  static int8_t lastTilt = -1;
  // Hysteresis: trigger at ±0.6g, release at ±0.3g
  if (ax < -0.6f)      { lastTilt = 1;  return 1; }  // tilt right → YES
  if (ax > 0.6f)       { lastTilt = 0;  return 0; }  // tilt left  → NO
  if (lastTilt == 1 && ax < -0.3f) return 1;
  if (lastTilt == 0 && ax > 0.3f)  return 0;
  lastTilt = -1;
  return -1;
}

// ── Top bar: connection + battery ──────────────────────────────
static void drawTopBar() {
    int w = M5Cardputer.Display.width();

    M5Cardputer.Display.fillRect(0, 0, w, TOP_H, TFT_BLACK);
    M5Cardputer.Display.setTextSize(1);

    if (connected) {
        M5Cardputer.Display.setTextColor(TFT_GREEN, TFT_BLACK);
    } else {
        M5Cardputer.Display.setTextColor(TFT_RED, TFT_BLACK);
    }
    M5Cardputer.Display.setCursor(3, 4);
    M5Cardputer.Display.print("CCR");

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
    if (confirmMode) {
        drawConfirmUI();
        return;
    }

    int w = M5Cardputer.Display.width();
    M5Cardputer.Display.fillRect(0, CENTER_Y, w, CENTER_H, TFT_BLACK);

    const char* text;
    uint16_t color;
    switch (ccStatus) {
        case CCR_STATUS_IDLE:
            text = "IDLE";   color = TFT_DARKGREY; break;
        case CCR_STATUS_THINKING:
            text = "THINKING"; color = 0xFC60; break;
        case CCR_STATUS_STREAMING:
            text = "STREAMING"; color = 0xFC60; break;
        case CCR_STATUS_ERROR:
            text = "ERROR";  color = TFT_RED; break;
        case CCR_STATUS_WAITING:
            text = "WAITING"; color = TFT_YELLOW; break;
        default:
            text = "IDLE";   color = TFT_DARKGREY; break;
    }

    M5Cardputer.Display.setTextColor(color, TFT_BLACK);
    M5Cardputer.Display.setTextSize(4);
    int tw = strlen(text) * 24;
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

    M5Cardputer.Display.setTextColor(0x7BEF, TFT_BLACK);
    if (cmdPage > 0) {
        M5Cardputer.Display.setCursor(0, y + 8);
        M5Cardputer.Display.print("<");
    }

    int startIdx = cmdPage * CMDS_PER_PAGE;
    int endIdx = startIdx + CMDS_PER_PAGE;
    if (endIdx > CMD_COUNT) endIdx = CMD_COUNT;

    int tagW = 46;
    int startX = cmdPage > 0 ? 8 : 2;

    for (int i = startIdx; i < endIdx; i++) {
        int ci = i - startIdx;
        int tx = startX + ci * tagW;
        bool isSel = (i == selectedCmd);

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

    if (cmdPage < (CMD_COUNT - 1) / CMDS_PER_PAGE) {
        M5Cardputer.Display.setTextColor(0x7BEF, TFT_BLACK);
        M5Cardputer.Display.setCursor(w - 8, y + 8);
        M5Cardputer.Display.print(">");
    }
}

// ── Confirmation overlay ──────────────────────────────────────
static void drawConfirmUI() {
  int w = M5Cardputer.Display.width();

  // Background: black out center area
  M5Cardputer.Display.fillRect(0, CENTER_Y, w, CENTER_H, TFT_BLACK);

  // Prompt text
  M5Cardputer.Display.setTextSize(1);
  M5Cardputer.Display.setTextColor(TFT_WHITE, TFT_BLACK);
  M5Cardputer.Display.setCursor(4, CENTER_Y + 4);
  if (confirmPrompt[0]) {
    M5Cardputer.Display.print(confirmPrompt);
  } else {
    M5Cardputer.Display.print("Confirm?");
  }

  // YES / NO buttons
  int btnW = 72;
  int btnH = 28;
  int btnY = CENTER_Y + 38;
  int yesX = w / 2 + 10;
  int noX  = w / 2 - btnW - 10;

  bool isYes = (confirmSelection == CCR_CONFIRM_YES);
  bool isNo  = (confirmSelection == CCR_CONFIRM_NO);
  bool noSel = (!isYes && !isNo);

  // NO button
  uint16_t noBg = isNo ? TFT_RED : TFT_BLACK;
  uint16_t noBd = isNo ? TFT_RED : (noSel ? TFT_DARKGREY : 0x4208);
  uint16_t noFg = isNo ? TFT_WHITE : (noSel ? TFT_DARKGREY : 0x7BEF);
  M5Cardputer.Display.fillRect(noX, btnY, btnW, btnH, noBg);
  M5Cardputer.Display.drawRect(noX, btnY, btnW, btnH, noBd);
  M5Cardputer.Display.setTextColor(noFg, noBg);
  M5Cardputer.Display.setTextSize(2);
  M5Cardputer.Display.setCursor(noX + 16, btnY + 5);
  M5Cardputer.Display.print("NO");

  // YES button
  uint16_t yesBg = isYes ? TFT_GREEN : TFT_BLACK;
  uint16_t yesBd = isYes ? TFT_GREEN : (noSel ? TFT_DARKGREY : 0x4208);
  uint16_t yesFg = isYes ? TFT_WHITE : (noSel ? TFT_DARKGREY : 0x7BEF);
  M5Cardputer.Display.fillRect(yesX, btnY, btnW, btnH, yesBg);
  M5Cardputer.Display.drawRect(yesX, btnY, btnW, btnH, yesBd);
  M5Cardputer.Display.setTextColor(yesFg, yesBg);
  M5Cardputer.Display.setTextSize(2);
  M5Cardputer.Display.setCursor(yesX + 12, btnY + 5);
  M5Cardputer.Display.print("YES");

  // Arrow indicators (only when selected)
  if (isNo) {
    M5Cardputer.Display.setTextColor(TFT_WHITE, TFT_RED);
    M5Cardputer.Display.setCursor(noX + 2, btnY + 5);
    M5Cardputer.Display.print("<");
  }
  if (isYes) {
    M5Cardputer.Display.setTextColor(TFT_WHITE, TFT_GREEN);
    M5Cardputer.Display.setCursor(yesX + btnW - 14, btnY + 5);
    M5Cardputer.Display.print(">");
  }

  // Timeout hint
  int remaining = (CONFIRM_TIMEOUT_MS - (millis() - confirmStartMs)) / 1000;
  if (remaining < 0) remaining = 0;
  M5Cardputer.Display.setTextSize(1);
  M5Cardputer.Display.setTextColor(TFT_DARKGREY, TFT_BLACK);
  M5Cardputer.Display.setCursor(4, CENTER_Y + CENTER_H - 14);
  M5Cardputer.Display.print(remaining);
  M5Cardputer.Display.print("s N=NO Y=YES C=cancel");
  static int lastDrawnSec = -1;
  lastDrawnSec = remaining;
}

// ── Timer-only update (no flicker) ────────────────────────────
static int lastTimerSec = -1;
static void updateConfirmTimer() {
  int remaining = (CONFIRM_TIMEOUT_MS - (millis() - confirmStartMs)) / 1000;
  if (remaining < 0) remaining = 0;
  if (remaining == lastTimerSec) return;
  lastTimerSec = remaining;
  // Only redraw the timer text line, not the whole UI
  M5Cardputer.Display.fillRect(0, CENTER_Y + CENTER_H - 14, 240, 14, TFT_BLACK);
  M5Cardputer.Display.setTextSize(1);
  M5Cardputer.Display.setTextColor(TFT_DARKGREY, TFT_BLACK);
  M5Cardputer.Display.setCursor(4, CENTER_Y + CENTER_H - 14);
  M5Cardputer.Display.print(remaining);
  M5Cardputer.Display.print("s N=NO Y=YES C=cancel");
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

    // ── Confirm mode: intercept keyboard ──
    if (confirmMode) {
        for (int i = 0; i < state.word.size(); i++) {
            char c = state.word[i];
            if (c == 'n' || c == 'N') {
                confirmSelection = CCR_CONFIRM_NO;
                centerDirty = true;
                drawCenter();  // show highlight
                delay(400);
                uint8_t resp = CCR_CONFIRM_NO;
                protocolSend(CCR_MSG_CONFIRM_RESP, &resp, 1);
                confirmMode = false;
                confirmSelection = 0xFF;
                centerDirty = true;
                topBarDirty = true;
                return;
            }
            if (c == 'y' || c == 'Y') {
                confirmSelection = CCR_CONFIRM_YES;
                centerDirty = true;
                drawCenter();  // show highlight
                delay(400);
                uint8_t resp = CCR_CONFIRM_YES;
                protocolSend(CCR_MSG_CONFIRM_RESP, &resp, 1);
                confirmMode = false;
                confirmSelection = 0xFF;
                centerDirty = true;
                topBarDirty = true;
                return;
            }
            if (c == 'c' || c == 'C') {
                confirmMode = false;
                confirmSelection = 0xFF;
                centerDirty = true;
                topBarDirty = true;
                return;
            }
        }
        if (state.enter) {
            uint8_t resp = (uint8_t)confirmSelection;
            protocolSend(CCR_MSG_CONFIRM_RESP, &resp, 1);
            confirmMode = false;
            confirmSelection = 0xFF;
            centerDirty = true;
            topBarDirty = true;
            return;
        }
        return;
    }

    // Number keys 0-9: direct command trigger
    int wordLen = state.word.size();
    for (int i = 0; i < wordLen; i++) {
        char c = state.word[i];
        if (c == 'm' || c == 'M') {
            uint8_t payload = 99;
            protocolSend(CCR_MSG_CMD_EXEC, &payload, 1);
            return;
        }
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
                    if (selectedCmd < cmdPage * CMDS_PER_PAGE) cmdPage--;
                }
                bottomBarDirty = true;
                return;
            case '.':  // down
                if (selectedCmd < CMD_COUNT - 1) {
                    selectedCmd++;
                    if (selectedCmd >= (cmdPage + 1) * CMDS_PER_PAGE) cmdPage++;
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
                    prevCcStatus = ccStatus;
                    ccStatus = rxBuffer[0];
                    centerDirty = true;
                }
                break;
            case CCR_MSG_CONFIRM:
                if (rxLen > 0) {
                    uint8_t plen = rxBuffer[0];
                    if (plen > 0 && plen < sizeof(confirmPrompt) && rxLen >= 1 + plen) {
                        memcpy(confirmPrompt, rxBuffer + 1, plen);
                        confirmPrompt[plen] = '\0';
                    } else {
                        confirmPrompt[0] = '\0';
                    }
                }
                break;
            case CCR_MSG_NOTIFY:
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

    // ── Status transition sounds ──
    if (prevCcStatus != ccStatus) {
        // THINKING → IDLE: completion chime
        if (prevCcStatus == CCR_STATUS_THINKING &&
            (ccStatus == CCR_STATUS_IDLE || ccStatus == CCR_STATUS_STREAMING)) {
            if (now - lastSoundMs > 1000) {
                playDoneSound();
                lastSoundMs = now;
            }
        }
        // Enter WAITING: alert sound + confirm mode
        if (ccStatus == CCR_STATUS_WAITING && !confirmMode) {
            confirmMode = true;
            confirmStartMs = now;
            confirmSelection = 0xFF;  // nothing selected initially
            tiltHoldDir = -1;
            lastTimerSec = -1;
            confirmPrompt[0] = '\0';
            centerDirty = true;
            topBarDirty = true;
            playAlertSound();
            lastSoundMs = now;
        }
        // Exit WAITING: dismiss confirm mode
        if (ccStatus != CCR_STATUS_WAITING && confirmMode) {
            confirmMode = false;
            centerDirty = true;
            topBarDirty = true;
        }
        prevCcStatus = ccStatus;
    }

    // ── Confirm mode: IMU polling + timeout ──
    if (confirmMode) {
        int8_t tilt = readConfirmTilt();

        // Tilt hold tracking: 0.5s in same direction → direct confirm
        if (tilt >= 0 && tilt == tiltHoldDir) {
            if (now - tiltHoldStartMs >= 500) {
                uint8_t resp = (uint8_t)tilt;  // 0=NO, 1=YES
                protocolSend(CCR_MSG_CONFIRM_RESP, &resp, 1);
                confirmMode = false;
                confirmSelection = 0xFF;
                tiltHoldDir = -1;
                centerDirty = true;
                topBarDirty = true;
            }
        } else if (tilt >= 0) {
            // Started tilting new direction
            tiltHoldDir = tilt;
            tiltHoldStartMs = now;
            confirmSelection = (uint8_t)tilt;
            centerDirty = true;
        } else {
            // Neutral — reset hold timer but keep selection
            tiltHoldDir = -1;
        }

        // Redraw timer text only (no full UI redraw → no flicker)
        updateConfirmTimer();
        // Timeout
        if (now - confirmStartMs >= CONFIRM_TIMEOUT_MS) {
            confirmMode = false;
            tiltHoldDir = -1;
            lastTimerSec = -1;
            centerDirty = true;
            topBarDirty = true;
        }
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

    // ── Screen updates ──
    if (topBarDirty)    { drawTopBar();    topBarDirty = false; }
    if (centerDirty)    { drawCenter();    centerDirty = false; }
    if (bottomBarDirty) { drawBottomBar(); bottomBarDirty = false; }
}
