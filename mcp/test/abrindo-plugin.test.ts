// O aviso "Abrindo Nome (2 de 5)" (26/12): com a janela, um VST3 abre na thread da tela e a tela fica parada até ele
// abrir. O app de verdade abre um projeto com 3 plugins lentos (WNL_TESTE_ABRIR_MS no WHYNOT Teste Ganho) e tem de ter
// pintado o aviso de cada um antes de ele abrir; pôr mais um plugin avisa sem contagem. O app escreve no log o texto e
// se a janelinha do aviso pintou na hora (MainComponent::showPluginOpening). Precisa do app e dos plugins de teste.

import { copyFileSync, mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { after, test } from 'node:test';
import assert from 'node:assert/strict';
import { App, list, newLog, opened, seedPlugins, skip, sleep } from './app-janela.js';

after(async () => { for (const app of [...opened]) await app.kill(); });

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
  await maker.kill();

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
  await slow.run('project.open', { path: slowProject }, 120000);
  await sleep(1500);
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
});
