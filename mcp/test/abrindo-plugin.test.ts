// O aviso "Abrindo Nome (2 de 5)" (26/12): com a janela, um VST3 abre na thread da tela e a tela fica parada até ele
// abrir. O app de verdade abre um projeto com 3 plugins lentos (WNL_TESTE_ABRIR_MS no WHYNOT Teste Ganho) e tem de ter
// pintado o aviso de cada um antes de ele abrir; pôr mais um plugin avisa sem contagem. O app escreve no log o texto e
// se a janelinha do aviso pintou na hora (MainComponent::showPluginOpening). Precisa do app e dos plugins de teste.

import { copyFileSync, mkdtempSync, readFileSync, writeFileSync } from 'node:fs';
import { spawn } from 'node:child_process';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { after, test } from 'node:test';
import assert from 'node:assert/strict';
import { App, list, newLog, opened, seedPlugins, skip, sleep } from './app-janela.js';

after(async () => { for (const app of [...opened]) await app.kill(); });

// De fora do app (EnumWindows): a cada ~15 ms, as janelas visíveis do processo e qual está na frente. A janelinha do aviso
// é a baixa (44 px); a prova não depende do que o próprio app diz dela.
function watchWindows(pid: number, seconds: number, out: string) {
  const script = join(mkdtempSync(join(tmpdir(), 'whynot-janelas-')), 'janelas.ps1');
  writeFileSync(script, `
Add-Type @"
using System; using System.Runtime.InteropServices; using System.Text; using System.Collections.Generic;
public static class W {
  public delegate bool P(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(P p, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  public struct R { public int L, T, Rt, B; }
  public static string Sample(uint want) {
    var notes = new List<string>(); string main = "";
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p);
      if (p == want && IsWindowVisible(h)) { R r; GetWindowRect(h, out r); int ht = r.B - r.T;
        if (ht > 20 && ht < 120 && r.Rt - r.L >= 200) notes.Add(h.ToString()); else if (ht >= 200) main = h.ToString(); }
      return true; }, IntPtr.Zero);
    return notes.Count + ";" + string.Join(",", notes) + ";" + GetForegroundWindow() + ";" + main;
  }
}
"@
$until = (Get-Date).AddSeconds(${seconds})
$lines = New-Object System.Collections.Generic.List[string]
while ((Get-Date) -lt $until) { $lines.Add([W]::Sample(${pid})); Start-Sleep -Milliseconds 15 }
[IO.File]::WriteAllLines('${out.replace(/'/g, "''")}', $lines)
`);
  const ps = spawn('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', script], { stdio: 'ignore' });
  return new Promise<string[]>((done) => ps.on('exit', () => done(readFileSync(out, 'utf8').split(/\r?\n/).filter(Boolean))));
}

test('abrir um projeto com plugins lentos pinta "Abrindo Nome (k de 3)" antes de cada um', { skip, timeout: 15 * 60000 }, async () => {
  const data = mkdtempSync(join(tmpdir(), 'whynot-abrindo-'));
  seedPlugins(data);

  // o projeto, com os plugins abrindo na hora
  const maker = new App(data);
  await maker.connect();
  const hello = await maker.call('hello', { client: 'abrindo', version: '1', protocol: 1 });
  const project = join(hello.scratch, `abrindo-${Date.now()}.wnl`);
  await maker.run('plugins.scan', { wait: true, timeoutSeconds: 20 }, 180000);
  await maker.run('project.new');
  const synth = await maker.run('channel.addSynth');
  const track = synth?.value?.mixerTrack ?? synth?.mixerTrack;
  assert.ok(track, `channel.addSynth não devolveu a trilha: ${JSON.stringify(synth)}`);

  for (let i = 0; i < 3; ++i)
    await maker.run('mixer.addPluginInsert', { track, plugin: 'WHYNOT Teste Ganho' });

  await maker.run('project.save', { path: project }, 120000);
  await sleep(2000);   // o log grava antes do kill
  await maker.kill();

  // o piscar: cada um desses inserts abriu sozinho, um plugin leve; o log diz quanto a caixa ficou na tela
  const makerLog = newLog(data, new Set());
  const flicker = [...makerLog.matchAll(/ficou (\d+) ms na tela/g)].map((m) => Number(m[1]));
  console.log(`aviso com plugin leve sozinho: ${JSON.stringify(flicker)} ms na tela`);
  assert.equal(flicker.length, 3, `cada insert leve devia mostrar e esconder o aviso uma vez: ${JSON.stringify(makerLog.split('\n').filter((l) => /Abrindo|Aviso|aviso/.test(l)))}`);

  // o mesmo projeto num app em que cada plugin leva 800 ms para abrir, noutra pasta de dados: na do app morto acima, a
  // abertura ofereceria recuperar (caixa aberta, e a ponte recusa comandos com diálogo aberto)
  const slowData = mkdtempSync(join(tmpdir(), 'whynot-abrindo-lento-'));
  seedPlugins(slowData);
  const seen = new Set(list(join(slowData, 'logs')));
  const slow = new App(slowData, { WNL_TESTE_ABRIR_MS: '800' });
  await slow.connect();
  await slow.run('plugins.scan', { wait: true, timeoutSeconds: 20 }, 180000);
  const slowHello = await slow.call('hello', { client: 'abrindo', version: '1', protocol: 1 });
  const slowProject = join(slowHello.scratch, 'abrindo.wnl');   // na pasta da IA deste app
  copyFileSync(project, slowProject);
  await sleep(3000);   // a primeira pintura
  const windows = watchWindows(slow.proc.pid!, 12, join(slowData, 'janelas.txt'));
  await sleep(2500);   // o PowerShell compila o Add-Type
  await slow.run('project.open', { path: slowProject }, 120000);
  await sleep(1500);
  const samples = (await windows).map((l) => l.split(';'));
  await slow.run('mixer.addPluginInsert', { track, plugin: 'WHYNOT Teste Ganho' });
  await sleep(3000);   // o insert abre no sync seguinte
  await slow.kill();
  const log = newLog(slowData, seen);
  const lines = log.split('\n').filter((l) => /Abrindo WHYNOT Teste Ganho/.test(l));

  for (let k = 1; k <= 3; ++k)
    assert.ok(lines.some((l) => l.includes(`Abrindo WHYNOT Teste Ganho (${k} de 3) (aviso pintado na hora)`)),
              `faltou o aviso pintado do plugin ${k} de 3. Linhas: ${JSON.stringify(lines)}`);

  assert.ok(lines.some((l) => /Abrindo WHYNOT Teste Ganho \(aviso pintado na hora\)/.test(l)),
            `pôr mais um plugin não avisou sem contagem. Linhas: ${JSON.stringify(lines)}`);
  assert.ok(!lines.some((l) => l.includes('NÃO pintou')), `um aviso não pintou na hora: ${JSON.stringify(lines)}`);

  // de fora: a janelinha apareceu durante a abertura, sumiu no fim e nunca tomou a frente da janela principal
  const during = samples.filter((s) => s[0] !== '0');
  const notes = new Set(during.flatMap((s) => s[1].split(',')));
  const tail = samples.slice(-20);
  assert.ok(during.length > 0, `a janelinha do aviso não apareceu na tela (${samples.length} amostras)`);
  assert.ok(tail.length > 0 && tail.every((s) => s[0] === '0'), `a janelinha do aviso não sumiu no fim: ${JSON.stringify(tail.slice(-3))}`);
  assert.ok(!samples.some((s) => notes.has(s[2])), 'a janelinha do aviso tomou a frente');
  assert.ok(during.every((s) => s[2] === s[3] || s[3] === ''), `com o aviso na tela, a janela da frente não era a principal: ${JSON.stringify(during.slice(0, 3))}`);
});
