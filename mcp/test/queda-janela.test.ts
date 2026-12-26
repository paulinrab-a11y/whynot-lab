// A prova de queda com a janela do plugin aberta (26/12, item 2 do plugin isolado): o app de verdade, com janela, abre o
// editor de um plugin e é morto à força (TerminateProcess), como a pessoa faz quando o editor trava a tela. Ao reabrir,
// tem de oferecer "Bloquear" para aquele plugin, e o plugin não pode ficar bloqueado sozinho. Precisa do app compilado
// com WHYNOT_TEST_HOOKS e dos plugins de teste (build/test_plugins); sem eles, o teste é pulado.

import { existsSync, mkdtempSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { after, test } from 'node:test';
import assert from 'node:assert/strict';
import { App, list, newLog, opened, seedPlugins, skip, sleep } from './app-janela.js';

after(async () => { for (const app of [...opened]) await app.kill(); });

test('queda com a janela do plugin aberta: ao reabrir, oferece bloquear o plugin', { skip, timeout: 10 * 60000 }, async () => {
  const data = mkdtempSync(join(tmpdir(), 'whynot-queda-janela-'));
  seedPlugins(data);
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
  const seen = new Set(list(join(data, 'logs')));
  const again = new App(data);
  await again.connect();
  await sleep(6000);   // as ofertas saem depois da primeira pintura
  await again.kill();
  const log = newLog(data, seen);

  assert.match(log, /Ao abrir, ofereci bloquear: WHYNOT Teste Synth/, `a abertura não ofereceu bloquear. Log:\n${log.slice(-3000)}`);
  assert.ok(!existsSync(suspects), 'a anotação da sessão morta continua lá: a próxima abertura ofereceria de novo');
  // a caixa de bloquear fica aberta (ninguém clica), e a ponte recusa comandos com diálogo aberto: o catálogo é lido do disco
  const catalog = readFileSync(join(data, 'plugins.xml'), 'utf8');
  assert.doesNotMatch(catalog, /<BLOCKED[^>]*WHYNOT Teste Synth/, 'o plugin foi bloqueado sem ninguém clicar');
});
