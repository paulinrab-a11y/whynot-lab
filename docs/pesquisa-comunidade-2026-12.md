# WHYNOT LAB: o que a comunidade pede em DAWs (dez/2026)

Pesquisa feita em 07/12/2026 para cruzar pedidos de produtores (trap, funk, phonk, rap e beatmakers em geral) com o
que a WHYNOT LAB já tem em `main`, o que está em PR aberto e o que falta.

## 1. Método e fontes

**Comunidades lidas (só pedidos concretos de recurso, sem reclamação de bug):**

| Fonte | Como foi lida | Sinal de votos usado |
|---|---|---|
| Fórum da Image-Line (FL Studio, subfórum "To Do") | WebSearch + leitura das threads de 2025–2026 | respostas na thread e quantos postadores repetem o pedido. O fórum não mostra votos; sem login parte das respostas vem cortada |
| KVR (Hosts & Applications, subfórum do Bitwig) | leitura das threads | respostas e postadores que repetem o pedido |
| **Bitwish** (bitwish.top, fórum de votação de pedidos do Bitwig mantido pela comunidade, citado no KVR) | API pública do Discourse, ordenado por votos | **votos reais** (`vote_count`). Tópicos com "sem contagem" estão com a votação fechada (em geral porque o recurso saiu) |
| Fórum da Ableton | leitura | respostas e "+1" visíveis |
| GitHub LMMS/lmms | API de busca, issues abertas, ordenadas por reações 👍 | 👍 e número de comentários |
| GitLab do Zrythm (gitlab.zrythm.org) | API pública, issues abertas, `order_by=popularity` | upvotes (todos baixíssimos: o máximo é 2) |
| Reddit (r/FL_Studio, r/edmproduction, r/ableton, r/trapproduction) | **não lido**: o domínio bloqueia o agente de busca. Ver lacunas |

**Código da WHYNOT lido (só leitura, nada compilado):** `docs/pesquisa.md`, `docs/ideias.md`, `docs/como-rodar.md`,
os nomes de comando registrados em `src/commands/*.cpp`, `src/model/Project.h`, `src/model/NoteTools.h`,
`src/dsp/FxCatalog.cpp` e arquivos de `src/ui`.

**Como ler o estado:** "Já existe" cita o comando ou arquivo. "PR" = um dos PRs abertos que não entram nesta lista
(pastas/grupos, atualização automática, glide em VST3, plugin isolado em processo, stems por IA, tag de produtor no
export). "Falta" = não achei no código. **Tamanho:** P = até ~1 dia, poucos arquivos; M = 2–4 dias; G = semana ou mais.

## 2. Ranking dos pedidos

Ordem: primeiro os pedidos com mais voto medido, depois os que se repetem em várias fontes, depois os isolados.

| # | Pedido | Fontes | Sinal de votos | Estado na WHYNOT LAB | Tam. |
|---|---|---|---|---|---|
| 1 | Capturar MIDI tocado sem estar gravando | [Bitwish](https://bitwish.top/t/midi-capture/40); abertura do ["speculate 6.0"](https://www.kvraudio.com/forum/viewtopic.php?p=9085958) | 267 votos, 55 posts, 11.791 views | **Já existe**: `record.captureMidi` (RecordCommands.cpp) | — |
| 2 | Comping de MIDI (várias passadas em loop, escolher a melhor) | [Bitwish](https://bitwish.top/t/midi-comping/12); ["speculate 6.0"](https://www.kvraudio.com/forum/viewtopic.php?p=9085958) | 240 votos | **Falta** para MIDI. Para áudio já existe (`takes.list/choose/cut`) | M |
| 3 | Temas / skin | [Bitwish](https://bitwish.top/t/theme-skin-support/555); [KVR Bitwig](https://www.kvraudio.com/forum/viewtopic.php?p=9024277); [IL "Manifesto 2026"](https://forum.image-line.com/viewtopic.php?p=2057554) | 171 votos; 14.600 views | **Já existe**: 4 temas (`ColourScheme` em src/ui/Theme.h, chave "theme") | — |
| 4 | Áudio para MIDI | [Bitwish](https://bitwish.top/t/audio-to-midi-converter/32) | 145 votos | **Já existe**: `audio.toMidi` | — |
| 5 | Suporte a vídeo na timeline | [Bitwish](https://bitwish.top/t/video-support/80); [IL film scoring](https://forum.image-line.com/viewtopic.php?p=1994985) | 144 votos | Falta. Fora do foco (beat) | G |
| 6 | ARA 2 (Melodyne etc. dentro do clipe) | [Bitwish](https://bitwish.top/t/audio-random-access-ara2-support/105); [Ableton](https://forum.ableton.com/viewtopic.php?p=1836661); [IL mixagem](https://forum.image-line.com/viewtopic.php?p=1985127); [IL "Name 5"](https://forum.image-line.com/viewtopic.php?p=2071198) | 132 votos (Bitwish); ~293 respostas no fórum da Ableton, várias "+1" | Falta. A afinação nota a nota própria (`audio.setNoteTune`) cobre o uso principal | G |
| 7 | Clipes ligados / "make unique" | [Bitwish](https://bitwish.top/t/alias-clips-linked-clips/20); [LMMS #3100](https://github.com/LMMS/lmms/issues/3100); [IL mixagem](https://forum.image-line.com/viewtopic.php?p=1985127) | sem contagem (Bitwish, votação fechada; 38 posts); LMMS 8 👍 | **Já existe**: padrões são ligados por natureza; `pattern.clone` = make unique | — |
| 8 | Fatiar áudio no sampler | [Bitwish](https://bitwish.top/t/chopping-slicing-audio-in-the-sampler/33); ["speculate 6.0"](https://www.kvraudio.com/forum/viewtopic.php?p=9085958) | sem contagem (Bitwish, 6.177 views); 5 postadores pedem sampler melhor no KVR | **Já existe**: `channel.addSlicer`, `channel.slice`, `channel.slicesToPianoRoll` | — |
| 9 | Destacar a escala no piano roll | [Bitwish](https://bitwish.top/t/select-highlight-the-scale-to-work-with-on-the-piano-roll/2611) | sem contagem (6.192 views) | **Já existe**: `project.setKey` + destaque e `toScale` | — |
| 10 | Time-stretch no sampler | [Bitwish](https://bitwish.top/t/time-stretching-in-the-sampler/196) | 107 votos | **Parcial**: blocos de áudio têm warp (`audio.warpToProject`, `playlist.stretchItem`); o canal sampler toca no tom (repitch) | M |
| 11 | Quantizar áudio | [Bitwish](https://bitwish.top/t/audio-quantize/24); [IL "Industry-standard"](https://forum.image-line.com/viewtopic.php?p=2030904) (quantizar várias trilhas) | sem contagem (Bitwish, 3.059 views); IL: 5 respostas, "+1" | **Falta** (há detecção de BPM e warp, não há encaixe por transiente na grade) | M |
| 12 | Acordes como unidade / trilha de acordes | [Bitwish](https://bitwish.top/t/introduce-chords-as-musical-units/50); [KVR Waveform](https://www.kvraudio.com/forum/viewtopic.php?p=9070445); ["speculate 6.0"](https://www.kvraudio.com/forum/viewtopic.php?p=9085958) | 68 votos | **Parcial**: carimbo de acorde (`NoteTools::chordKeys`), progressões das Ideias e `ideas.detectChords` | — |
| 13 | Looper / gravar em loop ao vivo | [Bitwish](https://bitwish.top/t/looper-live-looping-functions/4610); [LMMS #5044](https://github.com/LMMS/lmms/issues/5044) | 70 votos; LMMS 7 👍 | Falta. Pouco uso em beat | M |
| 14 | Snapshots / várias versões do arranjo no mesmo projeto | [Bitwish snapshots](https://bitwish.top/t/snapshot-system/2971); [Bitwish arranjos](https://bitwish.top/t/multiple-arranger-timelines-to-be-able-to-switch-between-or-test-multiple-arrangements/3264) | 49 + 38 votos | **Parcial**: `project.saveNewVersion` e versões na biblioteca; não há dois arranjos no mesmo arquivo | M |
| 15 | Congelar trilha | [Bitwish](https://bitwish.top/t/freeze-tracks-to-save-cpu/3299); [IL "Industry-standard"](https://forum.image-line.com/viewtopic.php?p=2030904) | 45 votos; IL: 1 postador "muito interessado" | **Já existe**: `channel.setFrozen`, `mixer.setFrozen`, `channel.renderInPlace` | — |
| 16 | Separar bateria em trilhas | [Bitwish](https://bitwish.top/t/splitting-drum-machine-into-separate-tracks/2937) | 45 votos | **Já existe**: kit vira canais com trilha própria (`channel.addKit`) | — |
| 17 | Gravação passo a passo (step record) | [Bitwish](https://bitwish.top/t/step-recording/3270); [Zrythm #4847](https://gitlab.zrythm.org/zrythm/zrythm/-/issues/4847) | sem contagem (Bitwish, 1.650 views); Zrythm 1 upvote | **Falta** | P |
| 18 | Duração padrão da nota nova no piano roll | [Bitwish](https://bitwish.top/t/piano-roll-setting-for-new-note-length/174) | 42 votos | **Já existe**: lembra a última duração (`lastLength`, PianoRoll.h) | — |
| 19 | Correção de tom editando o clipe de áudio | [Bitwish](https://bitwish.top/t/pitch-correction-while-editing-audio-clips/302) | 37 votos | **Já existe**: `audio.setNoteTune`, `audio.tuneToScale`, NoteTuneEditor | — |
| 20 | Exportar MIDI de um clipe só | [Bitwish](https://bitwish.top/t/individual-midi-clip-export/209) | 32 votos | **Parcial**: `project.exportMidi` exporta padrão ou song, não um canal só | P |
| 21 | Mudar parâmetro com a roda do mouse | [Bitwish](https://bitwish.top/t/change-parameters-using-the-mouse-wheel/2739) | 30 votos | **Parcial**: automação e propriedades do bloco aceitam; não conferi todos os knobs | P |
| 22 | Aleatoriedade com semente fixa no projeto | [Bitwish](https://bitwish.top/t/all-randomness-should-repeat-within-a-project-seed-of-randomness/2943) | 28 votos | **Já existe**: chance por passo e humanizar com sorteio fixo (Project.h); Ideias com semente | — |
| 23 | VST3 / CLAP / LV2 | [LMMS #4715](https://github.com/LMMS/lmms/issues/4715), [#6560](https://github.com/LMMS/lmms/issues/6560), [#562](https://github.com/LMMS/lmms/issues/562) | 31 / 25 / 34 👍 | VST3 **já existe**; CLAP **falta** (G, o JUCE não hospeda); LV2 cortado (quase nada no Windows) | G (CLAP) |
| 24 | Formato de projeto em JSON | [LMMS #3981](https://github.com/LMMS/lmms/issues/3981) | 15 👍, 32 coment. | **Já existe**: `.wnl` em JSON com chaves em ordem fixa (WnlFormat.h) | — |
| 25 | Humanizar tempo, força e tom por instrumento | [LMMS #1165](https://github.com/LMMS/lmms/issues/1165) | 13 👍, 28 coment. | **Já existe**: `humanize` por canal (Project.h) e `pianoroll.transform op=humanize` | — |
| 26 | Grupos recolhíveis na playlist / pastas | [LMMS #735](https://github.com/LMMS/lmms/issues/735); [IL "Name 5"](https://forum.image-line.com/viewtopic.php?p=2071198); [IL "Manifesto 2026"](https://forum.image-line.com/viewtopic.php?p=2057554); [IL mixer FL25](https://forum.image-line.com/viewtopic.php?p=2011161) | LMMS 12 👍, 44 coment.; 3 threads no IL | **PR** (pastas/grupos de faixas) | — |
| 27 | Escala da interface em tela HiDPI | [LMMS #2510](https://github.com/LMMS/lmms/issues/2510) | 7 👍, 100 coment. | **Já existe**: `setUiScale` (MainComponent.h) | — |
| 28 | Arpejador | [LMMS #3880](https://github.com/LMMS/lmms/issues/3880) | 7 👍, 15 coment. | **Falta** (as Ideias geram arpejo por gênero, mas não há "arpejar estas notas") | P |
| 29 | Modo mono e portamento por instrumento | [LMMS #6516](https://github.com/LMMS/lmms/issues/6516); [IL "Name 5", _DNL_](https://forum.image-line.com/viewtopic.php?p=2071869) | 5 👍 | **Já existe**: `channel.setMono`, `channel.setGlide` (glide em VST3 em PR) | — |
| 30 | Compensação de latência (PDC) | [LMMS #4510](https://github.com/LMMS/lmms/issues/4510) | 6 👍 | **Já existe** (Tracktion Engine) | — |
| 31 | Solo dentro da cadeia de efeitos | [LMMS #4949](https://github.com/LMMS/lmms/issues/4949) | 6 👍 | **Parcial**: bypass por insert (`mixer.setInsertBypass`) e `mixer.compare`; sem "solo de um insert" | P |
| 32 | Comping de áudio e takes por volta do loop | [IL "Name 5" (Umziky, windas)](https://forum.image-line.com/viewtopic.php?p=2071869); [IL "Industry-standard"](https://forum.image-line.com/viewtopic.php?p=2030904) | 2 postadores no "Name 5"; thread de 5 respostas com "+1" | **Já existe**: `takes.list/choose/cut`, `record.commitTake` | — |
| 33 | Warp de áudio na playlist | [IL "Name 5" (windas)](https://forum.image-line.com/viewtopic.php?p=2071869) | 1 postador | **Já existe**: `audio.warpToProject`, `playlist.stretchItem` | — |
| 34 | Automação de ganho por clipe (envelope de volume no bloco) | [IL mixagem](https://forum.image-line.com/viewtopic.php?p=1985127); [IL "Name 5" (dgv)](https://forum.image-line.com/viewtopic.php?p=2071198) | 2 threads, 1 postador cada, sem respostas visíveis | **Parcial**: ganho fixo e fades (`audio.setGain`, `audio.setFades`); sem curva | M |
| 35 | Efeitos no clipe (clip FX) | [IL mixagem](https://forum.image-line.com/viewtopic.php?p=1985127) | 1 postador | Falta | G |
| 36 | LFO / formas como automação | [IL "FL 26 Wish List"](https://forum.image-line.com/viewtopic.php?p=2033934); [IL "Name 5" (Igro, modulação estilo Bitwig)](https://forum.image-line.com/viewtopic.php?p=2071198); [Bitwish MSEG](https://bitwish.top/t/mseg/27) | IL: 4 respostas; Bitwish MSEG sem contagem (4.977 views) | **Falta**: raias de automação só por pontos (`automation.setPoints`) | P (forma desenhada) / M (LFO ao vivo) |
| 37 | Fixar janela de plugin na frente | [IL "FL 26 Wish List"](https://forum.image-line.com/viewtopic.php?p=2033934) | 1 postador, 4 respostas | **Falta**: `PluginWindow` não usa `setAlwaysOnTop` | P |
| 38 | Backup que espera o play parar | [IL "FL 26 Wish List"](https://forum.image-line.com/viewtopic.php?p=2033934) | 1 postador | **Parcial**: autosave por minutos no timer (AppController.cpp:155), sem esperar o transporte parar | P |
| 39 | Medidor de LUFS / true peak | [IL "My FL Wish List"](https://forum.image-line.com/viewtopic.php?p=2040383); [KVR](https://www.kvraudio.com/forum/viewtopic.php?p=9210275) | 1 "+1" (nihilist_hippie) | **Já existe**: LoudnessMeter, efeito "meter", `mixer.compare matched` | — |
| 40 | Rota automática de cada canal novo para uma trilha do mixer | [IL "My FL Wish List"](https://forum.image-line.com/viewtopic.php?p=2040383); [IL "Name 5" (rota absoluta)](https://forum.image-line.com/viewtopic.php?p=2071198) | 1 "+1"; 2 postadores | **Já existe** (rota por ID, trilha própria por canal) | — |
| 41 | Cor automática nos canais novos | [IL "My FL Wish List"](https://forum.image-line.com/viewtopic.php?p=2040383) | 1 "+1" | **Falta**: canal nasce cinza (`colour {"#A6A6A6"}`, Project.h:130) e não há comando para mudar | P |
| 42 | Nome do acorde ao vivo enquanto toca | [IL "My FL Wish List"](https://forum.image-line.com/viewtopic.php?p=2040383) | 1 "+1" | **Parcial**: `ideas.detectChords` acha acordes nas notas; nada ao vivo | P |
| 43 | Plugins de calor, ruído de fita e ambiência | [IL "My FL Wish List"](https://forum.image-line.com/viewtopic.php?p=2040383) | 1 "+1" | **Já existe**: `sat master-tape`, lo-fi, vintage EQ, console, reverbs | — |
| 44 | Medidor de redução de ganho na trilha do mixer | [IL mixer FL25](https://forum.image-line.com/viewtopic.php?p=2011161) | 4 respostas; 1 concorda (prévia cortada) | **Parcial**: o medidor existe dentro da janela do compressor (FxVisuals.cpp:370), não na trilha | P |
| 45 | Bypass do EQ / A-B rápido | [IL mixer FL25](https://forum.image-line.com/viewtopic.php?p=2011161) | 4 respostas, 1 contesta | **Já existe**: `mixer.setInsertBypass`, `mixer.compare` | — |
| 46 | EQ dinâmico | [IL mixer FL25](https://forum.image-line.com/viewtopic.php?p=2011161) | idem | **Já existe** (dynEq) | — |
| 47 | Roteamento de sidechain visível | [IL "Manifesto 2026"](https://forum.image-line.com/viewtopic.php?p=2057554) | 29 respostas, sem contagem por item | **Parcial**: `mixer.setInsertSidechain` no slot; sem desenho das ligações | M |
| 48 | Marcadores selecionáveis e móveis | [IL "Name 5" (BinaryBorn)](https://forum.image-line.com/viewtopic.php?p=2071869) | 1 postador | **Já existe**: `playlist.selectMarkers`, `playlist.updateMarker` | — |
| 49 | MPE / aftertouch polifônico | [IL "Name 5"](https://forum.image-line.com/viewtopic.php?p=2071198) | 2 postadores | Falta | G |
| 50 | Plugin de hardware (outboard) | [IL "Name 5" (SirHissBristol)](https://forum.image-line.com/viewtopic.php?p=2071869) | 1 postador | Falta | M |
| 51 | Limpar o projeto (apagar trilhas vazias, canais sem uso, salvar cópia limpa) | [KVR "DAW features"](https://www.kvraudio.com/forum/viewtopic.php?p=9210236) | 1 postador (thread de 34 posts) | **Falta** | P |
| 52 | Velocity direto na nota | [KVR "DAW features"](https://www.kvraudio.com/forum/viewtopic.php?p=9210236) | 1 postador (autor) | **Já existe**: raia de velocity no piano roll | — |
| 53 | Exportar sem sofrimento | [KVR](https://www.kvraudio.com/forum/viewtopic.php?p=9210275) | 1 postador | **Já existe**: `project.exportPack` (WAV + MP3 com tag + stems + zip) | — |
| 54 | Teclado MIDI virtual | [Zrythm #4398](https://gitlab.zrythm.org/zrythm/zrythm/-/issues/4398) | 2 upvotes | **Já existe**: teclado do computador como MIDI (como-rodar 7e) | — |
| 55 | Gravar macros de ações | [Zrythm #4450](https://gitlab.zrythm.org/zrythm/zrythm/-/issues/4450) | 1 upvote | **Já existe** (macros) | — |
| 56 | Modelos de trilha | [Zrythm #4366](https://gitlab.zrythm.org/zrythm/zrythm/-/issues/4366) | 1 upvote | **Parcial**: cadeias de efeito salvas (`mixer.saveChain`) | P |
| 57 | Atalhos configuráveis | [Ableton](https://forum.ableton.com/viewtopic.php?p=1837301); [Zrythm #4495](https://gitlab.zrythm.org/zrythm/zrythm/-/issues/4495) | sem contagem; 1 upvote | **Já existe**: `shortcuts.set`, ShortcutEditor | — |
| 58 | Player de SFZ | [LMMS #3277](https://github.com/LMMS/lmms/issues/3277) | 11 👍 | Falta | M |
| 59 | Separador de stems embutido | [Bitwish](https://bitwish.top/) (tópico "Built-in Stem Separator") | sem contagem (8 respostas) | **PR** | — |

## 3. O que a tabela diz

- A WHYNOT já cobre a maior parte do que tem mais voto e que importa para beat: captura de MIDI, áudio para MIDI,
  fatiar, escala, temas, congelar, comping de áudio, afinação nota a nota, humanizar e semente fixa.
- Os buracos grandes (vídeo, ARA, CLAP, MPE, clip FX) são G e pouco ligados a trap/funk/phonk.
- Sobra uma faixa de pedidos **P/M** que estão em várias fontes, se reaproveitam de código que já existe e não
  dependem de serviço pago nem de licença nova. São os candidatos abaixo.

## 4. Top candidatos P/M que faltam

1. **Arpejador como transformação do piano roll (P).** Nova operação `arp` no `pianoroll.transform` (taxa, sobe/desce/
   vai-e-volta, oitavas), escrita como função pura em `src/model/NoteTools.h` ao lado de `strum` e `legato`. A lista de
   ops e a validação estão em `src/commands/CompositionCommands.cpp:319`; o teste segue o modelo de
   `src/app/selftest/Community.cpp` (bloco do `pianoroll.transform`).
2. **Gravação passo a passo no piano roll (P).** Com o modo ligado, cada nota do teclado/controlador vira nota na
   agulha com a duração `lastLength` e a agulha anda um passo; acorde = notas que chegam juntas. Entrada pelo mesmo
   caminho de `live.note` (`src/commands/DeviceCommands.cpp`) e de `record.captureMidi` (`src/commands/RecordCommands.cpp:1036`);
   UI em `src/ui/PianoRoll.cpp` e atalho em `src/app/KeyMap.cpp`.
3. **Formas na raia de automação: seno, triângulo, rampa, quadrada, aleatória com semente (P).** Gera pontos sincronizados
   à grade num trecho selecionado e grava com o mesmo caminho do `automation.setPoints` (`src/commands/AutomationCommands.cpp`);
   menu na `src/ui/AutomationLanes.cpp`. Cobre o uso de "LFO de automação" e de volume/filtro em phonk sem motor novo.
4. **Medidor de redução de ganho na trilha do mixer (P).** O valor já sai do processador:
   `proc.meter (dsp::CompressorProcessor::gainReduction)` em `src/ui/fx/FxVisuals.cpp:370` e `processor().meter(0)` em
   `src/ui/fx/FxEditor.cpp:386`. Basta a trilha em `src/ui/MixerView.cpp` ler o maior GR dos inserts e desenhar uma barra
   ao lado do `src/ui/LevelMeter.h`.
5. **Fixar janela de plugin na frente (P).** Botão de alfinete no título da `src/ui/PluginWindow.cpp` chamando
   `setAlwaysOnTop` (a `src/ui/SplashWindow.cpp` já usa), guardado nas preferências como a chave "theme" em `src/ui/Theme.cpp`.
   **Feito em 09/12 (branch `extra-fixar`):** o título é o do Windows, então o botão "Na frente" fica numa faixa fina em
   cima do editor (`PluginFrame`). A escolha vale para as próximas janelas (preferência `pluginOnTop`). Pela IA:
   `plugin.setOnTop { on }`. Autoteste `src/app/selftest/PluginOnTop.cpp`.
   **Backup que espera o play parar, feito em 09/12 (branch `extra-backup`):** o `autosave::Schedule` espera o play
   parar e grava no tick seguinte; tocando mais de 10 minutos sem parar, grava o projeto sem reler os plugins.
   Testes em `tests/app/test_autosave_policy.cpp` e `src/app/selftest/AutosavePlay.cpp`.
   **Nome do acorde ao vivo, feito em 10/12 (branch `extra-acorde`):** `ideas::liveChordName` sobre as teclas apertadas
   (teclado do computador, `live.note` e controlador MIDI); o visor do transporte mostra o acorde no lugar da POSIÇÃO
   enquanto as teclas estão apertadas. Autoteste `src/app/selftest/LiveChord.cpp`.
   **Solo de um insert, feito em 10/12 (branch `extra-solo-insert`):** `mixer.soloInsert { track, insert, on }` e o
   item "Solo" no botão direito do efeito; os outros efeitos da trilha ficam em bypass só no motor (o projeto não
   muda, como a comparação A/B). Autoteste `src/app/selftest/InsertSolo.cpp`.
   **Curva de ganho no bloco, feita em 10/12 (branch `extra-curva-ganho`):** `PlaylistItem::gainCurve` (ms, dB) e
   `audio.setGainCurve { item, points: [{ ms, db }] }`; o motor põe um volume dentro do clipe com a curva no fader (o
   export segue); a playlist desenha a linha e o menu do bloco tira a curva. O .wnl marca "playlist.gainCurve" em
   app.features. Com o mouse (10/12, `extra-curva-mouse`): o menu do bloco cria a curva reta,
   o clique na linha cria um ponto, arrastar move, duplo clique ou botão direito apaga. Autoteste `src/app/selftest/GainCurve.cpp`.
   **Quantizar áudio, feito em 10/12 (branch `extra-quantizar-audio`):** `audio.quantize { item, grid, strength,
   sensitivity }` picota o bloco nos ataques (o mesmo detector do `playlist.chopItem`) e puxa cada pedaço para a grade,
   com força de 0 a 100; o pedaço de antes estica até o seguinte, com 4 ms de fade no corte. Menu do bloco:
   "Quantizar nas batidas (grade de 1/16)". Autoteste `src/app/selftest/AudioQuantize.cpp`.
   **Comping de MIDI, feito em 10/12 (branch `extra-comping-midi`):** gravando MIDI em loop, cada volta vira um take do
   canal no padrão (`Pattern::midiTakes`, até 16, no .wnl como "takes" da raia, recurso `pattern.midiTakes`); o padrão
   soma todas, como antes. `pianoroll.loopTakes` lista as voltas e `pianoroll.compTake { take, fromBar?, toBar? }` troca o padrão inteiro
   ou um trecho pela volta escolhida. Piano roll: Editar > "Voltas gravadas em loop (comping)". Autoteste
   `src/app/selftest/MidiComping.cpp`.
6. **Limpar projeto (P).** Comando `project.cleanup` com prévia ("3 canais sem notas, 2 trilhas de mixer vazias, 1 raia
   vazia") e um único passo de desfazer. Reaproveita `channel.remove` (`src/commands/CoreCommands.cpp`),
   `mixer.removeTrack` (`src/commands/MixCommands.cpp`) e `playlist.removeTrack` (`src/commands/CompositionCommands.cpp`);
   salvar a cópia limpa pelo `project.saveNewVersion`.
7. **Cor automática e comando de cor do canal (P).** O modelo já tem `colour` (`src/model/Project.h:130`) e a playlist já
   tem cor por raia (`playlist.setTrack`, Project.h:381). Falta `channel.setColour` no molde de `channel.rename`
   (`src/commands/CoreCommands.cpp`) e sortear a próxima cor da paleta do tema (`src/ui/Theme.h`) ao criar o canal;
   a trilha de mixer criada junto herda a cor.
8. **Envelope de ganho no bloco de áudio (M).** Curva de pontos no bloco, no formato de `CurvePoint` já usado nas notas
   (`src/model/NoteCurves.h`), aplicada junto com `audio.setGain`/`audio.setFades` (`src/commands/RecordCommands.cpp`)
   e editada na `src/ui/BlockProperties.cpp` ou sobre o bloco na `src/ui/Playlist.cpp`. Útil para vocal de rap e sample
   de funk sem abrir automação.

Ficaram de fora dos candidatos, mas são P e baratos: exportar MIDI de um canal só (escolhido mesmo assim, ver a seção 6) (parâmetro `channel` no
`project.exportMidi`, `src/commands/ExportCommands.cpp:106`), autosave que espera o play parar (condição no timer de
`src/app/AppController.cpp:155`) e nome do acorde ao vivo (usa `ideas.detectChords` sobre as notas que estão soando).

## 5. Lacunas

- **Reddit não foi lido**: o domínio bloqueia o agente de busca (erro 400 nas buscas restritas a reddit.com). Os
  subreddits pedidos (r/FL_Studio, r/edmproduction, r/ableton, r/trapproduction) ficaram sem cobertura. Se você colar
  links de threads, eu incluo.
- Nenhuma fonte lida era específica de trap/funk/phonk; os pedidos são de beatmakers em geral (FL e Bitwig).
- O fórum da Image-Line não mostra votos e, sem login, corta parte das respostas: os números de "postadores" são
  mínimos, não totais.
- Bitwish é um fórum de comunidade, não da Bitwig. Os tópicos com "sem contagem" estão com votação fechada; não
  conferi se foi porque o recurso saiu.
- Zrythm: os upvotes são de 0 a 2, então não servem para ranking.
- Não abri o fórum oficial do Bitwig (a comunidade usa KVR e Bitwish).
- Estado na WHYNOT conferido por nome de comando e busca no código, sem compilar nem abrir o app. "Parcial" na roda do
  mouse e no velocity da nota merece conferência na tela.

## 6. O que entrou (07/12)

Três melhorias P, cada uma num branch e num PR próprio a partir da `main`, com comando, autoteste e captura da tela.
Nenhuma precisa de serviço pago nem de licença nova.

| Melhoria | Por que | Branch |
|---|---|---|
| **Arpejador no piano roll** (`pianoroll.transform op=arp`; Editar > Arpejar os acordes) | Pedido com voto medido (LMMS #3880). Arpejo é base de trap melódico e phonk, e as Ideias só geram arpejo novo, não arpejam o acorde que já está no piano roll | `extra-arpejador` |
| **Formas prontas (LFO) na automação** (`automation.shape`; botão direito no nome da curva) | Aparece em várias fontes (FL 26 Wish List e "Name 5" na Image-Line, MSEG no Bitwish). Dá o volume que "bombeia" e o filtro que abre e fecha em 2 cliques, sem motor novo | `extra-formas` |
| **MIDI de um canal só** (`project.exportMidi` com `channels`; botão direito no canal > Exportar o MIDI só deste canal) | 32 votos no Bitwish. Serve para mandar só a melodia ou o 808 para outro produtor ou para o cantor | `extra-midicanal` |

Ficam como próximos candidatos, na ordem: gravação passo a passo, limpar projeto, medidor de redução de ganho na
trilha, fixar a janela do plugin na frente e cor automática nos canais. Comping de MIDI (240 votos) é o pedido mais
votado que falta, mas é M e precisa de um desenho próprio.
