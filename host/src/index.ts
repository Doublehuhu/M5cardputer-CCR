#!/usr/bin/env node

import { Command } from 'commander';
import { exec } from 'child_process';
import { readFileSync, watchFile } from 'fs';
import { join } from 'path';
import { SerialManager } from './serial';
import { ProtocolParser, serialize } from './protocol';
import { MsgType, StatusCode, NotifyType, ConfirmResponse, type AppConfig } from './types';

const STATUS_FILE = '/tmp/ccr-status.json';

function loadConfig(): AppConfig {
  const raw = readFileSync(join(__dirname, '..', 'config', 'default.json'), 'utf-8');
  return JSON.parse(raw) as AppConfig;
}

const program = new Command();

program
  .name('ccr-host')
  .description('M5Cardputer CCR Host Daemon - Claude Code Remote Control')
  .version('0.2.0')
  .option('-p, --port <path>', 'Serial port path (auto-scan if omitted)')
  .option('-b, --baud <rate>', 'Baud rate', '115200')
  .option('--no-scan', 'Disable auto-scanning for serial ports')
  .action(async (options) => {
    const config = loadConfig();
    console.log('CCR Host Daemon v0.2.0');
    console.log('Commands:', config.commands.map((c) => `${c.id}:${c.label}`).join(', '));
    console.log('━━━━━━━━━━━━━━━━━━━━━━━');

    let portPath = options.port;

    if (!portPath && options.scan !== false) {
      console.log('Scanning for serial ports...');
      const ports = await SerialManager.scan();
      if (ports.length === 0) {
        console.error('No serial ports found. Connect Cardputer via USB.');
        process.exit(1);
      }
      portPath = ports[0];
      console.log(`Found ${ports.length} port(s): ${ports.join(', ')}`);
      console.log(`Auto-selected: ${portPath}`);
    }

    if (!portPath) {
      console.error('No serial port specified. Use --port or enable scanning.');
      process.exit(1);
    }

    const baud = parseInt(options.baud, 10);
    const serial = new SerialManager(portPath, baud);
    const parser = new ProtocolParser();

    serial.on('connected', (path: string) => {
      console.log(`[Serial] Connected to ${path}`);
      sendStatus(serial, StatusCode.IDLE);
    });

    serial.on('disconnected', () => {
      console.log('[Serial] Disconnected. Reconnecting...');
    });

    serial.on('error', (err: Error) => {
      console.error('[Serial] Error:', err.message);
    });

    serial.on('data', (chunk: Buffer) => {
      const packets = parser.feed(chunk);
      for (const pkt of packets) {
        handlePacket(pkt, serial, config);
      }
    });

    try {
      await serial.connect();
      startStatusMonitor(serial);
    } catch (err: unknown) {
      const msg = err instanceof Error ? err.message : String(err);
      console.error('Failed to connect:', msg);
      process.exit(1);
    }

    const shutdown = async () => {
      console.log('\n[CCR] Shutting down...');
      await serial.disconnect();
      process.exit(0);
    };
    process.on('SIGINT', shutdown);
    process.on('SIGTERM', shutdown);
  });

function sendStatus(serial: SerialManager, code: StatusCode): void {
  const payload = Buffer.from([code]);
  const buf = serialize(MsgType.STATUS, payload);
  serial.write(buf).catch((e: Error) => console.error('Write error:', e));
}

function sendNotify(serial: SerialManager, type: NotifyType, text: string): void {
  const payload = Buffer.alloc(1 + text.length);
  payload[0] = type;
  Buffer.from(text).copy(payload, 1);
  const buf = serialize(MsgType.NOTIFY, payload);
  serial.write(buf).catch((e: Error) => console.error('Write error:', e));
}

function statusStringToCode(s: string): StatusCode | null {
  switch (s) {
    case 'IDLE': return StatusCode.IDLE;
    case 'THINKING': return StatusCode.THINKING;
    case 'STREAMING': return StatusCode.STREAMING;
    case 'ERROR': return StatusCode.ERROR;
    case 'WAITING': return StatusCode.WAITING;
    default: return null;
  }
}

let lastStatusTs = 0;

function startStatusMonitor(serial: SerialManager): void {
  watchFile(STATUS_FILE, { interval: 500 }, (curr) => {
    if (curr.mtimeMs <= lastStatusTs) return;
    lastStatusTs = curr.mtimeMs;

    try {
      const raw = readFileSync(STATUS_FILE, 'utf-8');
      const data = JSON.parse(raw) as { status: string; ts: number };
      const code = statusStringToCode(data.status);
      if (code !== null) {
        console.log(`[Status] Claude Code → ${data.status}`);
        sendStatus(serial, code);

        // Auto-trigger confirm mode when WAITING
        if (code === StatusCode.WAITING) {
          const prompt = 'Claude Code needs input?';
          const promptBuf = Buffer.from(prompt, 'utf-8');
          const pkt = Buffer.alloc(1 + promptBuf.length);
          pkt[0] = promptBuf.length;
          promptBuf.copy(pkt, 1);
          const buf = serialize(MsgType.CONFIRM, pkt);
          serial.write(buf).catch((e: Error) => console.error('Write error:', e));
        }
      }
    } catch {
      // file missing or malformed — ignore
    }
  });
}

// Inject keystrokes into frontmost app (macOS) — sends a Claude Code slash command
// Requires: System Preferences → Privacy & Security → Accessibility → grant your terminal app
function injectSlashCommand(command: string): Promise<string> {
  return new Promise((resolve, reject) => {
    const cmd =
      `osascript` +
      ` -e 'tell application "System Events" to keystroke "${command}"'` +
      ` -e 'tell application "System Events" to keystroke return'`;
    exec(cmd, (error, stdout, stderr) => {
      if (error) {
        reject(new Error(stderr || error.message));
      } else {
        resolve(stdout.trim());
      }
    });
  });
}

// Inject a single key + Return into frontmost app (macOS)
function injectKey(key: string): Promise<string> {
  return new Promise((resolve, reject) => {
    const cmd =
      `osascript` +
      ` -e 'tell application "System Events" to keystroke "${key}"'` +
      ` -e 'tell application "System Events" to keystroke return'`;
    exec(cmd, (error, stdout, stderr) => {
      if (error) {
        reject(new Error(stderr || error.message));
      } else {
        resolve(stdout.trim());
      }
    });
  });
}

function handlePacket(
  pkt: { type: MsgType; payload: Buffer },
  serial: SerialManager,
  config: AppConfig,
): void {
  switch (pkt.type) {
    case MsgType.PING: {
      const pong = serialize(MsgType.PONG, pkt.payload);
      serial.write(pong).catch((e: Error) => console.error('Write error:', e));
      break;
    }

    case MsgType.CMD_EXEC: {
      if (pkt.payload.length < 1) break;
      const cmdId = pkt.payload[0];

      // Manual confirm mode trigger (key 'm' on Cardputer)
      if (cmdId === 99) {
        console.log('[Confirm] Manual trigger → entering confirm mode');
        sendStatus(serial, StatusCode.WAITING);
        const prompt = 'Manual confirm — tilt or press key';
        const promptBuf = Buffer.from(prompt, 'utf-8');
        const pkt = Buffer.alloc(1 + promptBuf.length);
        pkt[0] = promptBuf.length;
        promptBuf.copy(pkt, 1);
        const buf = serialize(MsgType.CONFIRM, pkt);
        serial.write(buf).catch((e: Error) => console.error('Write error:', e));
        break;
      }

      const cmdDef = config.commands.find((c) => c.id === cmdId);

      if (!cmdDef) {
        console.log(`[CMD] Unknown ID: ${cmdId}`);
        sendNotify(serial, NotifyType.ERROR_, `Unknown command: ${cmdId}`);
        break;
      }

      const isSlash = cmdDef.command.startsWith('/');
      console.log(`[CMD] #${cmdId} "${cmdDef.label}" → ${cmdDef.command}${isSlash ? ' [inject]' : ' [shell]'}`);

      if (isSlash) {
        // Slash command → inject keystrokes into Claude Code
        // Status is managed by Claude Code hooks (UserPromptSubmit→THINKING, Stop→IDLE)
        injectSlashCommand(cmdDef.command)
          .then(() => {
            sendNotify(serial, NotifyType.SUCCESS, `Sent: ${cmdDef.command}`);
          })
          .catch((err: Error) => {
            console.error(`[CMD] Inject failed: ${err.message}`);
            sendNotify(serial, NotifyType.ERROR_, `Inject failed: ${err.message}`);
            sendStatus(serial, StatusCode.ERROR);
          });
      } else {
        // Regular shell command
        exec(cmdDef.command, { timeout: 30000, maxBuffer: 1024 * 1024 }, (error, stdout, stderr) => {
          if (error && !stdout && !stderr) {
            sendNotify(serial, NotifyType.ERROR_, `Failed: ${error.message}`);
            sendStatus(serial, StatusCode.ERROR);
            return;
          }

          const output = (stdout + stderr).trim().slice(0, 200);
          if (output) {
            console.log(`[CMD] Result: ${output.slice(0, 80)}...`);
            sendNotify(serial, NotifyType.INFO, output);
          } else {
            sendNotify(serial, NotifyType.SUCCESS, `Done: ${cmdDef.label}`);
          }
          sendStatus(serial, StatusCode.IDLE);
        });
      }
      break;
    }

    case MsgType.CONFIRM_RESP: {
      if (pkt.payload.length < 1) break;
      const resp = pkt.payload[0];
      const key = resp === ConfirmResponse.YES ? 'y' : 'n';
      console.log(`[Confirm] → ${resp === ConfirmResponse.YES ? 'YES' : 'NO'} (injecting '${key}')`);
      injectKey(key)
        .then(() => {
          sendNotify(serial, NotifyType.INFO, `Confirm: ${key}`);
          sendStatus(serial, StatusCode.IDLE);
        })
        .catch((err: Error) => {
          console.error(`[Confirm] Inject failed: ${err.message}`);
          sendNotify(serial, NotifyType.ERROR_, `Confirm inject failed`);
          sendStatus(serial, StatusCode.IDLE);
        });
      break;
    }

    default:
      break;
  }
}

program.parse();
