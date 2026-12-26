// O app de verdade, com janela, numa pasta de dados só dele, e a ponte JSON-RPC (o mesmo jeito do queda.test.ts).
// Usado pelas provas com janela (queda-janela, abrindo-plugin). Não é teste: não termina em .test.ts.

import { spawn, type ChildProcess } from 'node:child_process';
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
export const exe = process.env.WHYNOT_EXE ?? resolve(here, '..', '..', '..', 'build', 'whynot_lab_artefacts', 'Release', 'WHYNOT LAB.exe');
export const testPlugins = resolve(dirname(exe), '..', '..', 'test_plugins');
export const skip = !existsSync(exe) ? `sem o app compilado em ${exe}` : !existsSync(testPlugins) ? `sem os plugins de teste em ${testPlugins}` : false;

export const sleep = (ms: number) => new Promise((done) => setTimeout(done, ms));
const alive = (pid: number) => { try { process.kill(pid, 0); return true; } catch { return false; } };
export const list = (folder: string) => existsSync(folder) ? readdirSync(folder) : [];
let nextPort = 48100 + Math.floor(Math.random() * 500);
export const opened = new Set<App>();

/** A pasta dos plugins de teste já no catálogo: pela ponte, mudar as pastas é só da pessoa (plugins.setFolders bloqueado). */
export function seedPlugins(data: string) {
  const xmlPath = testPlugins.replace(/&/g, '&amp;').replace(/"/g, '&quot;').replace(/</g, '&lt;');
  writeFileSync(join(data, 'plugins.xml'), `<?xml version="1.0" encoding="UTF-8"?>\n<WHYNOT_PLUGINS version="1"><FOLDERS><FOLDER path="${xmlPath}"/></FOLDERS></WHYNOT_PLUGINS>\n`);
}

/** O texto dos logs que a sessão escreveu depois de `seen` (os nomes de antes). */
export function newLog(data: string, seen: Set<string>) {
  const logs = join(data, 'logs');
  return list(logs).filter((f) => !seen.has(f)).map((f) => readFileSync(join(logs, f), 'utf8')).join('\n');
}

/** Um app com janela numa pasta de dados só dele, e a ponte JSON-RPC (o mesmo jeito do queda.test.ts). */
export class App {
  proc: ChildProcess;
  ws: WebSocket | null = null;
  id = 0;
  pending = new Map<number, (reply: any) => void>();
  readonly controlFile: string;

  constructor(readonly data: string, env: Record<string, string> = {}) {
    const port = nextPort++;
    this.controlFile = join(data, `control-${port}.json`);
    this.proc = spawn(exe, ['--control', String(port), '--data', data, '--control-file', this.controlFile],
                      { env: { ...process.env, WHYNOT_TESTE_CONFIRMA_NO_CLIENTE: '1', ...env }, stdio: 'ignore' });
    opened.add(this);
  }

  async connect(ms = 90000) {
    const until = Date.now() + ms;

    for (;;) {
      if (existsSync(this.controlFile)) {
        try {
          const { port, token } = JSON.parse(readFileSync(this.controlFile, 'utf8'));
          const ws = new WebSocket(`ws://127.0.0.1:${port}/`, { headers: { Authorization: `Bearer ${token}` } } as any);
          await new Promise<void>((ok, fail) => { ws.onopen = () => ok(); ws.onerror = () => fail(new Error('ws')); });
          ws.onmessage = (e: any) => {
            const reply = JSON.parse(String(e.data));
            this.pending.get(reply.id)?.(reply);
            this.pending.delete(reply.id);
          };
          this.ws = ws;
          await this.call('hello', { client: 'queda-janela', version: '1', protocol: 1 });
          return;
        } catch {
          this.ws = null;
        }
      }

      if (Date.now() > until || this.proc.exitCode !== null)
        throw new Error(`o app com janela não ligou a ponte em ${ms / 1000} s (saiu: ${this.proc.exitCode})`);

      await sleep(500);
    }
  }

  async call(method: string, params: object = {}, ms = 60000): Promise<any> {
    const id = ++this.id;
    const done = new Promise<any>((ok) => this.pending.set(id, ok));
    this.ws!.send(JSON.stringify({ jsonrpc: '2.0', id, method, params }));
    const reply = await Promise.race([done, sleep(ms).then(() => ({ error: { message: `sem resposta em ${ms / 1000} s` } }))]);

    if (reply.error)
      throw new Error(`${method}: ${reply.error.message}`);

    return reply.result;
  }

  async run(id: string, params: object = {}, ms = 60000) {
    let r = await this.call('command.run', { id, params }, ms);

    if (r?.needsConfirmation?.ticket)
      r = await this.call('command.run', { id, params, confirm: r.needsConfirmation.ticket }, ms);

    if (r?.ok === false)
      throw new Error(`${id}: ${r.error ?? JSON.stringify(r)}`);

    return r;
  }

  async kill() {
    opened.delete(this);
    this.ws?.close();
    this.proc.kill('SIGKILL');
    const until = Date.now() + 15000;

    while (alive(this.proc.pid!) && Date.now() < until)
      await sleep(100);
  }
}
