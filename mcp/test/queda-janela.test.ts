// A prova de queda com a janela do plugin aberta (26/12, item 2 do plugin isolado): o app de verdade, com janela, abre o
// editor de um plugin e é morto à força (TerminateProcess), como a pessoa faz quando o editor trava a tela. Ao reabrir,
// tem de oferecer "Bloquear" para aquele plugin, e o plugin não pode ficar bloqueado sozinho. Precisa do app compilado
// com WHYNOT_TEST_HOOKS e dos plugins de teste (build/test_plugins); sem eles, o teste é pulado.

import { spawn, type ChildProcess } from 'node:child_process';
import { existsSync, mkdtempSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { after, test } from 'node:test';
import assert from 'node:assert/strict';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const exe = process.env.WHYNOT_EXE ?? resolve(here, '..', '..', '..', 'build', 'whynot_lab_artefacts', 'Release', 'WHYNOT LAB.exe');
const testPlugins = resolve(dirname(exe), '..', '..', 'test_plugins');
const skip = !existsSync(exe) ? `sem o app compilado em ${exe}` : !existsSync(testPlugins) ? `sem os plugins de teste em ${testPlugins}` : false;

const sleep = (ms: number) => new Promise((done) => setTimeout(done, ms));
const alive = (pid: number) => { try { process.kill(pid, 0); return true; } catch { return false; } };
const list = (folder: string) => existsSync(folder) ? readdirSync(folder) : [];
let nextPort = 48100;
const opened = new Set<App>();

/** Um app com janela numa pasta de dados só dele, e a ponte JSON-RPC (o mesmo jeito do queda.test.ts). */
class App {
  proc: ChildProcess;
  ws: WebSocket | null = null;
  id = 0;
  pending = new Map<number, (reply: any) => void>();
  readonly controlFile: string;

  constructor(readonly data: string) {
    const port = nextPort++;
    this.controlFile = join(data, `control-${port}.json`);
    this.proc = spawn(exe, ['--control', String(port), '--data', data, '--control-file', this.controlFile],
                      { env: { ...process.env, WHYNOT_TESTE_CONFIRMA_NO_CLIENTE: '1' }, stdio: 'ignore' });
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

after(async () => { for (const app of [...opened]) await app.kill(); });

test('queda com a janela do plugin aberta: ao reabrir, oferece bloquear o plugin', { skip, timeout: 10 * 60000 }, async () => {
  const data = mkdtempSync(join(tmpdir(), 'whynot-queda-janela-'));
  // a pasta dos plugins de teste já no catálogo: pela ponte, mudar as pastas é só da pessoa (plugins.setFolders bloqueado)
  const xmlPath = testPlugins.replace(/&/g, '&amp;').replace(/"/g, '&quot;').replace(/</g, '&lt;');
  writeFileSync(join(data, 'plugins.xml'), `<?xml version="1.0" encoding="UTF-8"?>\n<WHYNOT_PLUGINS version="1"><FOLDERS><FOLDER path="${xmlPath}"/></FOLDERS></WHYNOT_PLUGINS>\n`);
  const app = new App(data);
  await app.connect();
  await app.run('plugins.scan', { wait: true, timeoutSeconds: 20 }, 180000);
  await app.run('project.new');
  const added = await app.run('channel.addPlugin', { plugin: 'WHYNOT Teste Synth' });
  const channel = added?.value?.channel ?? added?.channel;
  assert.ok(channel, `channel.addPlugin não devolveu o canal: ${JSON.stringify(added)}`);
  // o plugin abre no sync seguinte (o timer da tela), não dentro do channel.addPlugin
  for (let tries = 0; ; ++tries) {
    try { await app.run('plugin.openEditor', { channel }); break; } catch (e) {
      if (tries >= 30)
        throw new Error(`${e} (plugins: ${JSON.stringify(await app.run('plugins.list', { search: 'WHYNOT' }))})`);
      await sleep(500);
    }
  }
  await sleep(2000);

  const suspects = join(data, 'sessoes', `suspeitos-${app.proc.pid}.txt`);
  const before = existsSync(suspects) ? readFileSync(suspects, 'utf8') : '';
  assert.match(before, /^janela\t.*WHYNOT Teste Synth/m, `a janela aberta não ficou anotada em ${suspects}: ${JSON.stringify(before)}`);

  await app.kill();
  assert.ok(existsSync(suspects), 'a anotação da janela sumiu com o app morto à força');

  // reabre na mesma pasta de dados e lê o log da sessão nova: o que a pessoa viu
  const logs = join(data, 'logs');
  const seen = new Set(list(logs));
  const again = new App(data);
  await again.connect();
  await sleep(6000);   // as ofertas saem depois da primeira pintura
  await again.kill();
  const log = list(logs).filter((f) => !seen.has(f)).map((f) => readFileSync(join(logs, f), 'utf8')).join('\n');

  assert.match(log, /Ao abrir, ofereci bloquear: WHYNOT Teste Synth/, `a abertura não ofereceu bloquear. Log:\n${log.slice(-3000)}`);
  assert.ok(!existsSync(suspects), 'a anotação da sessão morta continua lá: a próxima abertura ofereceria de novo');
  // a caixa de bloquear fica aberta (ninguém clica), e a ponte recusa comandos com diálogo aberto: o catálogo é lido do disco
  const catalog = readFileSync(join(data, 'plugins.xml'), 'utf8');
  assert.doesNotMatch(catalog, /<BLOCKED[^>]*WHYNOT Teste Synth/, 'o plugin foi bloqueado sem ninguém clicar');
});
