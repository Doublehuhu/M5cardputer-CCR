import { SerialPort } from 'serialport';
import { EventEmitter } from 'events';

export class SerialManager extends EventEmitter {
  private port: SerialPort | null = null;
  private buffer: Buffer = Buffer.alloc(0);
  private reconnectTimer: NodeJS.Timeout | null = null;
  private shouldReconnect = true;

  constructor(private devicePath: string, private baudRate: number = 115200) {
    super();
  }

  async connect(): Promise<void> {
    return new Promise((resolve, reject) => {
      this.port = new SerialPort({
        path: this.devicePath,
        baudRate: this.baudRate,
        autoOpen: false,
      });

      this.port.open((err) => {
        if (err) {
          this.emit('error', err);
          reject(err);
          return;
        }
        this.emit('connected', this.devicePath);
        this.setupListeners();
        resolve();
      });
    });
  }

  private setupListeners(): void {
    if (!this.port) return;

    this.port.on('data', (chunk: Buffer) => {
      this.buffer = Buffer.concat([this.buffer, chunk]);
      this.emit('data', chunk);
    });

    this.port.on('close', () => {
      this.emit('disconnected');
      if (this.shouldReconnect) {
        this.scheduleReconnect();
      }
    });

    this.port.on('error', (err: Error) => {
      this.emit('error', err);
    });
  }

  private scheduleReconnect(): void {
    if (this.reconnectTimer) return;
    this.reconnectTimer = setTimeout(() => {
      this.reconnectTimer = null;
      this.connect().catch(() => {
        this.scheduleReconnect();
      });
    }, 2000);
  }

  write(data: Buffer): Promise<void> {
    return new Promise((resolve, reject) => {
      if (!this.port || !this.port.isOpen) {
        reject(new Error('Serial port not open'));
        return;
      }
      this.port.write(data, (err) => {
        if (err) reject(err);
        else resolve();
      });
    });
  }

  async disconnect(): Promise<void> {
    this.shouldReconnect = false;
    if (this.reconnectTimer) {
      clearTimeout(this.reconnectTimer);
      this.reconnectTimer = null;
    }
    if (this.port && this.port.isOpen) {
      return new Promise((resolve) => {
        this.port!.close(() => resolve());
      });
    }
  }

  get isOpen(): boolean {
    return this.port?.isOpen ?? false;
  }

  static async scan(): Promise<string[]> {
    const ports = await SerialPort.list();
    const patterns = [/usbmodem/, /wchusbserial/, /ttyACM/, /ttyUSB/];
    return ports
      .filter((p) => patterns.some((r) => r.test(p.path)))
      .map((p) => p.path);
  }
}
