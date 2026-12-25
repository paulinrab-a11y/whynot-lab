// A prova de queda (25/12): o app de verdade, com janela, morto à força (TerminateProcess) em quatro momentos, e o que
// ele oferece ao reabrir. Cada cenário tem a sua pasta de dados (--data) e o seu projeto (na pasta da IA, a única
// em que a ponte grava sem perguntar); o app nunca toca a pasta de dados de verdade. Precisa do app compilado
// (WHYNOT_EXE, ou o build/ do repositório); sem ele, o teste é pulado. Não assere o comportamento: mede e escreve a
// tabela (QUEDA_RELATORIO, ou queda-relatorio.md ao lado do exe). Só falha se o app não abre ou se um projeto fica
// ilegível (nem o .wnl nem o autosave oferecido abrem como JSON).

import { spawn, type ChildProcess } from 'node:child_process';
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, statSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, dirname, join, resolve } from 'node:path';
import { after, test } from 'node:test';
import assert from 'node:assert/strict';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const exe = process.env.WHYNOT_EXE ?? resolve(here, '..', '..', '..', 'build', 'whynot_lab_artefacts', 'Release', 'WHYNOT LAB.exe');
const fixture = resolve(here, '..', '..', 'test', 'fixtures', 'demo-synth.wnl');
const skip = existsSync(exe) ? false : `sem o app compilado em ${exe}`;
const report = process.env.QUEDA_RELATORIO ?? join(dirname(exe), 'queda-relatorio.md');

const sleep = (ms: number) => new Promise((done) => setTimeout(done, ms));
const alive = (pid: number) => { try { process.kill(pid, 0); return true; } catch { return false; } };
let nextPort = 47900;
const opened = new Set<App>();   // todo app que a prova abre é morto no fim, passe ou falhe (senão o node fica preso nele)
// a ponte com janela pergunta na tela; aqui ninguém clica, e a confirmação vai ao cliente, por ticket
const baseEnv = { WHYNOT_TESTE_CONFIRMA_NO_CLIENTE: '1' };

/** Um app com janela numa pasta de dados só dele, e a ligação JSON-RPC pela ponte. */
class App {
  proc: ChildProcess;
  ws: WebSocket | null = null;
  id = 0;
  pending = new Map<number, (reply: any) => void>();
  readonly controlFile: string;

  constructor(readonly data: string, env: Record<string, string> = {}) {
    const port = nextPort++;
    this.controlFile = join(data, `control-${port}.json`);
    this.proc = spawn(exe, ['--control', String(port), '--data', data, '--control-file', this.controlFile],
                      { env: { ...process.env, ...baseEnv, ...env }, stdio: 'ignore' });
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
          await this.call('hello', { client: 'queda', version: '1', protocol: 1 });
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

  /** Manda e não espera (para matar no meio). */
  send(method: string, params: object = {}): Promise<any> {
    const id = ++this.id;
    const done = new Promise<any>((ok) => this.pending.set(id, ok));
    this.ws!.send(JSON.stringify({ jsonrpc: '2.0', id, method, params }));
    return done;
  }

  async call(method: string, params: object = {}, ms = 60000): Promise<any> {
    const reply = await Promise.race([this.send(method, params), sleep(ms).then(() => ({ error: { message: `sem resposta em ${ms / 1000} s` } }))]);

    if (reply.error)
      throw new Error(`${method}: ${reply.error.message}`);

    return reply.result;
  }

  /** Só para comando que pede confirmação: devolve o pedido com o ticket (a pessoa disse sim), sem rodar. Um comando
      livre roda já aqui, inteiro, e volta null. */
  async confirmed(id: string, params: object = {}, ms = 60000) {
    const r = await this.call('command.run', { id, params }, ms);
    const ticket = r?.needsConfirmation?.ticket;
    return ticket ? { id, params, confirm: ticket } : null;
  }

  async run(id: string, params: object = {}, ms = 60000) {
    let r = await this.call('command.run', { id, params }, ms);   // uma vez só: sem pergunta, já rodou

    if (r?.needsConfirmation?.ticket)
      r = await this.call('command.run', { id, params, confirm: r.needsConfirmation.ticket }, ms);

    if (r?.ok === false)
      throw new Error(`${id}: ${r.error ?? JSON.stringify(r)}`);

    return r;
  }

  /** TerminateProcess: nada de fechar direito. */
  async kill() {
    opened.delete(this);
    this.ws?.close();
    this.proc.kill('SIGKILL');
    const until = Date.now() + 15000;

    while (alive(this.proc.pid!) && Date.now() < until)
      await sleep(100);
  }
}

const bpmOf = (file: string): number | null => {
  try {
    const text = readFileSync(file, 'utf8');
    JSON.parse(text);   // ilegível = null
    const m = /"bpm"\s*:\s*([\d.]+)/.exec(text);
    return m ? Number(m[1]) : null;
  } catch {
    return null;
  }
};

const list = (folder: string) => existsSync(folder) ? readdirSync(folder) : [];

/** O que a pessoa vê ao reabrir: abre o app na mesma pasta de dados, espera a tela e lê o log da sessão nova. */
async function reopen(data: string) {
  const logs = join(data, 'logs');
  const before = new Set(list(logs));
  const app = new App(data);
  await app.connect();
  await sleep(6000);   // a oferta sai depois da primeira pintura
  const fresh = list(logs).filter((f) => !before.has(f)).map((f) => join(logs, f));
  const log = fresh.map((f) => readFileSync(f, 'utf8')).join('\n');
  await app.kill();
  const offer = /Ao abrir, ofereci recuperar: (.*?) \| (.*)/.exec(log);
  const crash = /Ao abrir, aviso de queda: (.*)/.exec(log);
  return { autosave: offer?.[1] ?? null, text: offer?.[2]?.trim() ?? null, crash: crash?.[1] ?? null };
}

interface Row { moment: string; killedAfter: string; project: string; offered: string; lost: string; leftovers: string; message: string; }
const rows: Row[] = [];

/** Prepara um projeto salvo (bpm 100) e um autosave (bpm 101), e uma mudança depois (bpm 102). */
async function prepare(app: App, name: string) {
  const hello = await app.call('hello', { client: 'queda', version: '1', protocol: 1 });
  // sem os ganchos (build sem WHYNOT_TEST_HOOKS), a confirmação ficaria esperando um clique na janela
  assert.equal(hello.confirmations, 'client', 'o exe precisa de -DWHYNOT_TEST_HOOKS=ON (a confirmação foi para a janela)');
  const folder = join(hello.scratch, `queda-${name}-${Date.now()}`);
  mkdirSync(folder, { recursive: true });
  const project = join(folder, 'Beat.wnl');
  copyFileSync(fixture, project);
  const edits: { bpm: number; at: number }[] = [];
  const edit = async (bpm: number) => { await app.run('transport.setBpm', { bpm }); edits.push({ bpm, at: Date.now() }); };
  await app.run('project.open', { path: project });
  await edit(100);
  await app.run('project.save', { path: project }, 120000);
  await edit(101);
  await app.run('project.autosave', {}, 120000);
  await edit(102);
  return { folder, project, edits, edit };
}

/** O que voltou para a pessoa e quanto se perdeu: o melhor entre o .wnl e o autosave oferecido, pelo bpm de cada mudança. */
function measure(moment: string, killedAfter: string, p: { folder: string; project: string; edits: { bpm: number; at: number }[] },
                 killedAt: number, offer: Awaited<ReturnType<typeof reopen>>) {
  const onDisk = bpmOf(p.project);
  const fromAutosave = offer.autosave ? bpmOf(offer.autosave) : null;
  const best = Math.max(onDisk ?? -1, fromAutosave ?? -1);
  const kept = p.edits.find((e) => e.bpm === best);
  const lastEdit = p.edits[p.edits.length - 1];
  const lostSeconds = kept ? (killedAt - kept.at) / 1000 : NaN;
  const lostEdits = p.edits.filter((e) => e.bpm > best).map((e) => e.bpm);
  const leftovers = [...list(p.folder), ...list(join(p.folder, 'autosave')).map((f) => `autosave/${f}`)]
    .filter((f) => /gravando|\.tmp$|\.part|~/.test(f) || /\.wav$/.test(f));

  rows.push({
    moment,
    killedAfter,
    project: onDisk === null ? 'Beat.wnl ILEGÍVEL ou sumido' : `Beat.wnl inteiro (mudança bpm ${onDisk})`,
    offered: offer.autosave ? `autosave ${basename(offer.autosave)} (bpm ${fromAutosave ?? 'ILEGÍVEL'})` : 'nada',
    lost: lostEdits.length === 0 ? 'nada' : `mudanças ${lostEdits.join(', ')} (a última foi ${((killedAt - lastEdit.at) / 1000).toFixed(0)} s antes da queda); volta ao estado de ${lostSeconds.toFixed(0)} s antes`,
    leftovers: leftovers.length ? leftovers.join(', ') : 'nenhuma',
    message: [offer.crash ? `aviso de queda: ${offer.crash}` : '', offer.text ?? '(nenhuma mensagem)'].filter(Boolean).join(' / '),
  });

  assert.ok(onDisk !== null || fromAutosave !== null, `${moment}: nem o projeto nem um autosave abrem`);
}

after(async () => { for (const app of [...opened]) await app.kill(); });

test('queda: o app morto em quatro momentos e o que ele oferece ao reabrir', { skip, timeout: 30 * 60000 }, async () => {
  try {
  // 1. Tocando, com mudança não salva, com o autosave do relógio (2 min) de verdade
  {
    const data = mkdtempSync(join(tmpdir(), 'whynot-queda-'));
    const app = new App(data);
    await app.connect();
    const p = await prepare(app, 'tocando');
    const play = await app.call('command.run', { id: 'transport.play', params: {} });
    const timerStart = Date.now();
    const autosaves = () => list(join(p.folder, 'autosave')).filter((f) => f.endsWith('.wnl')).length;
    const had = autosaves();

    while (autosaves() === had && Date.now() - timerStart < 200000)
      await sleep(1000);

    const timerSeconds = (Date.now() - timerStart) / 1000;
    await p.edit(103);
    await sleep(30000);
    const killedAt = Date.now();
    await app.kill();
    measure('tocando, mudança não salva', `30 s depois da última mudança; o autosave do relógio saiu ${autosaves() > had ? `${timerSeconds.toFixed(0)} s` : 'NUNCA (200 s)'} depois de tocar`
              + (play?.ok === false ? ` (tocar recusou: ${play.error})` : ''), p, killedAt, await reopen(data));
  }

  // 2 e 3. No meio do Ctrl+S: com metade do .wnl escrita, e com o temporário inteiro antes da troca
  for (const where of ['meio', 'troca']) {
    const data = mkdtempSync(join(tmpdir(), 'whynot-queda-'));
    const app = new App(data, { WHYNOT_TESTE_PAUSA_GRAVAR: `${where}:6000` });
    await app.connect();
    const p = await prepare(app, `salvar-${where}`);
    await p.edit(104);
    const save = await app.confirmed('project.save', {});
    assert.ok(save, 'o salvar por cima do projeto aberto devia pedir confirmação (senão já rodou inteiro, e a queda não cai no meio)');
    app.send('command.run', save);   // o "sim" chega, e o salvar começa (e para no meio)
    await sleep(2000);
    const killedAt = Date.now();
    await app.kill();
    measure(`no meio do Ctrl+S (${where === 'meio' ? 'metade escrita' : 'temporário inteiro, antes da troca'})`, '2 s depois do salvar', p, killedAt, await reopen(data));
  }

  // 4. No meio do autosave, com metade escrita
  {
    const data = mkdtempSync(join(tmpdir(), 'whynot-queda-'));
    const app = new App(data, { WHYNOT_TESTE_PAUSA_GRAVAR: 'meio:6000' });
    await app.connect();
    const p = await prepare(app, 'autosave');
    await p.edit(105);
    app.send('command.run', { id: 'project.autosave', params: {} });   // livre: começa na hora (e para no meio)
    await sleep(2000);
    const killedAt = Date.now();
    await app.kill();
    measure('no meio do autosave (metade escrita)', '2 s depois do autosave', p, killedAt, await reopen(data));
  }

  // 5. No meio de uma exportação WAV longa, em segundo plano
  {
    const data = mkdtempSync(join(tmpdir(), 'whynot-queda-'));
    const app = new App(data);
    await app.connect();
    const p = await prepare(app, 'exportar');
    await app.run('project.exportWav', { path: join(p.folder, 'Beat.wav'), loops: 400, what: 'pattern', background: true });
    let status: any = null;
    const until = Date.now() + 60000;

    while (Date.now() < until) {
      status = (await app.call('command.run', { id: 'export.status', params: {} }))?.value;   // o comando devolve { ok, value }

      if (status?.running && (status?.progress ?? 0) > 0.05)
        break;

      await sleep(250);
    }

    const killedAt = Date.now();
    await app.kill();
    measure('no meio de uma exportação WAV', `com a exportação em ${Math.round((status?.progress ?? 0) * 100)}%`, p, killedAt, await reopen(data));
  }

  } finally {
  const lines = [
    '| Momento | Quando caiu | O projeto no disco | O que oferece ao reabrir | O que se perde | Sobras na pasta | A mensagem |',
    '|---|---|---|---|---|---|---|',
    ...rows.map((r) => `| ${r.moment} | ${r.killedAfter} | ${r.project} | ${r.offered} | ${r.lost} | ${r.leftovers} | ${r.message.replace(/\|/g, '/')} |`),
  ];
  writeFileSync(report, lines.join('\n') + '\n');
  console.log(`\nPROVA DE QUEDA (${report}, ${statSync(report).size} bytes)\n` + lines.join('\n'));
  }   // a tabela sai mesmo se um cenário falhar: o que já se mediu não se perde

  // (25/12) a mensagem diz o que a queda cortou, e só quando cortou
  const said = (moment: string) => rows.find((r) => r.moment.startsWith(moment))?.message ?? '';
  for (const where of ['no meio do Ctrl+S (metade', 'no meio do Ctrl+S (temporário'])
    assert.match(said(where), /O último salvar de "Beat" não terminou; o arquivo está como em \d\d\/\d\d \d\d:\d\d\./, where);
  assert.match(said('no meio de uma exportação'), /A exportação de Beat\.wav não terminou\. O que ficou pela metade está em .*Beat\.parcial\.wav\./);
  for (const where of ['tocando', 'no meio do autosave'])
    assert.doesNotMatch(said(where), /não terminou/, where);
});
