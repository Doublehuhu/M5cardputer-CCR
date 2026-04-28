import { STX, ETX, MAX_PAYLOAD, MsgType, type Packet } from './types';

function calcChecksum(type: number, payload: Buffer): number {
  let cs = type;
  for (let i = 0; i < payload.length; i++) {
    cs ^= payload[i];
  }
  return cs & 0xFF;
}

export function serialize(type: MsgType, payload: Buffer = Buffer.alloc(0)): Buffer {
  if (payload.length > MAX_PAYLOAD) {
    throw new Error(`Payload too large: ${payload.length} > ${MAX_PAYLOAD}`);
  }

  const len = Buffer.alloc(2);
  len.writeUInt16LE(payload.length, 0);

  const cs = calcChecksum(type, payload);

  return Buffer.concat([
    Buffer.from([STX]),
    Buffer.from([type]),
    len,
    payload,
    Buffer.from([cs]),
    Buffer.from([ETX]),
  ]);
}

enum ParseState {
  IDLE,
  TYPE,
  LEN_LO,
  LEN_HI,
  DATA,
  CHK,
  ETX_,
}

export class ProtocolParser {
  private state: ParseState = ParseState.IDLE;
  private msgType = 0;
  private chk = 0;
  private len = 0;
  private pos = 0;
  private data: Buffer = Buffer.alloc(0);

  feed(chunk: Buffer): Packet[] {
    const packets: Packet[] = [];

    for (let i = 0; i < chunk.length; i++) {
      const b = chunk[i];

      switch (this.state) {
        case ParseState.IDLE:
          if (b === STX) this.state = ParseState.TYPE;
          break;

        case ParseState.TYPE:
          this.msgType = b;
          this.chk = b;
          this.state = ParseState.LEN_LO;
          break;

        case ParseState.LEN_LO:
          this.len = b;
          this.state = ParseState.LEN_HI;
          break;

        case ParseState.LEN_HI:
          this.len |= b << 8;
          if (this.len > MAX_PAYLOAD) {
            this.state = ParseState.IDLE;
            break;
          }
          this.pos = 0;
          this.data = Buffer.alloc(this.len);
          this.state = this.len > 0 ? ParseState.DATA : ParseState.CHK;
          break;

        case ParseState.DATA:
          this.data[this.pos++] = b;
          this.chk ^= b;
          if (this.pos >= this.len) {
            this.state = ParseState.CHK;
          }
          break;

        case ParseState.CHK:
          if (b === this.chk) {
            this.state = ParseState.ETX_;
          } else {
            this.state = ParseState.IDLE;
          }
          break;

        case ParseState.ETX_:
          this.state = ParseState.IDLE;
          if (b === ETX) {
            packets.push({
              type: this.msgType as MsgType,
              payload: this.data,
            });
          }
          break;
      }
    }

    return packets;
  }

  reset(): void {
    this.state = ParseState.IDLE;
  }
}
