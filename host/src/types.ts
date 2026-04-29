// ── Message Types (mirrors firmware/include/protocol.h) ───────
export const enum MsgType {
  PING        = 0x04,
  TEXT_INPUT  = 0x07,
  SPECIAL_KEY = 0x08,
  PONG        = 0x80,
  STATUS      = 0x81,
  NOTIFY      = 0x82,
  CMD_ACK     = 0x83,
  CMD_EXEC    = 0x84,
  CONFIG      = 0x85,
  PROGRESS      = 0x87,
  CONFIRM       = 0x88,
  CONFIRM_RESP  = 0x89,
}

export const enum ConfirmResponse {
  NO  = 0x00,
  YES = 0x01,
}

export const enum StatusCode {
  IDLE      = 0x00,
  THINKING  = 0x01,
  STREAMING = 0x02,
  ERROR     = 0x03,
  WAITING   = 0x04,
}

export const enum NotifyType {
  INFO    = 0x00,
  SUCCESS = 0x01,
  WARNING = 0x02,
  ERROR_  = 0x03,
}

export const enum SpecialKey {
  ENTER     = 0x0A,
  TAB       = 0x09,
  ESC       = 0x1B,
  BACKSPACE = 0x08,
  DELETE    = 0x7F,
  UP        = 0x80,
  DOWN      = 0x81,
  LEFT      = 0x82,
  RIGHT     = 0x83,
}

export const STX = 0x02;
export const ETX = 0x03;
export const MAX_PAYLOAD = 2048;

export interface Packet {
  type: MsgType;
  payload: Buffer;
}

export interface CommandDef {
  id: number;
  label: string;
  command: string;
}

export interface AppConfig {
  serial: {
    baud: number;
    autoScan: boolean;
    portPattern: string;
  };
  wifi: {
    enabled: boolean;
    port: number;
  };
  claude: {
    path: string;
    autoRestart: boolean;
  };
  commands: CommandDef[];
  display: {
    brightness: number;
    timeout: number;
  };
}
