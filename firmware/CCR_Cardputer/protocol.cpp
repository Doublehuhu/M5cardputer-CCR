#include "protocol.h"
#include <HardwareSerial.h>

static uint8_t calcChecksum(uint8_t type, const uint8_t* payload, uint16_t len) {
    uint8_t cs = type;
    for (uint16_t i = 0; i < len; i++) {
        cs ^= payload[i];
    }
    return cs;
}

void protocolSend(uint8_t type, const uint8_t* payload, uint16_t len) {
    if (len > CCR_MAX_PAYLOAD) return;

    Serial.write(CCR_STX);
    Serial.write(type);
    Serial.write(len & 0xFF);
    Serial.write((len >> 8) & 0xFF);
    if (len > 0) {
        Serial.write(payload, len);
    }
    uint8_t cs = calcChecksum(type, payload, len);
    Serial.write(cs);
    Serial.write(CCR_ETX);
}

enum RxState {
    RX_IDLE,
    RX_TYPE,
    RX_LEN_LO,
    RX_LEN_HI,
    RX_DATA,
    RX_CHK,
    RX_ETX
};

static RxState rxState = RX_IDLE;
static uint8_t rxType = 0;
static uint16_t rxLen = 0;
static uint16_t rxPos = 0;
static uint8_t rxData[CCR_MAX_PAYLOAD];
static uint8_t rxChk = 0;

bool protocolRead(uint8_t* outType, uint8_t* outData, uint16_t* outLen) {
    while (Serial.available() > 0) {
        uint8_t b = Serial.read();

        switch (rxState) {
            case RX_IDLE:
                if (b == CCR_STX) {
                    rxState = RX_TYPE;
                }
                break;

            case RX_TYPE:
                rxType = b;
                rxChk = b;
                rxState = RX_LEN_LO;
                break;

            case RX_LEN_LO:
                rxLen = b;
                rxState = RX_LEN_HI;
                break;

            case RX_LEN_HI:
                rxLen |= (uint16_t)b << 8;
                if (rxLen > CCR_MAX_PAYLOAD) {
                    rxState = RX_IDLE;
                    return false;
                }
                rxPos = 0;
                rxState = (rxLen > 0) ? RX_DATA : RX_CHK;
                break;

            case RX_DATA:
                rxData[rxPos++] = b;
                rxChk ^= b;
                if (rxPos >= rxLen) {
                    rxState = RX_CHK;
                }
                break;

            case RX_CHK:
                if (b == rxChk) {
                    rxState = RX_ETX;
                } else {
                    rxState = RX_IDLE;
                }
                break;

            case RX_ETX:
                rxState = RX_IDLE;
                if (b == CCR_ETX) {
                    *outType = rxType;
                    *outLen = rxLen;
                    if (outData && rxLen > 0) {
                        memcpy(outData, rxData, rxLen);
                    }
                    return true;
                }
                break;
        }
    }
    return false;
}

const uint8_t* protocolData() {
    return rxData;
}
