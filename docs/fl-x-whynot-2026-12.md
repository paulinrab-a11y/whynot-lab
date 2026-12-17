# FL Studio (2025/2026) x WHYNOT LAB: o que o FL tem e a WHYNOT ainda não tem

Feito em 07/12/2026. **Atualizado em 12/12/2026:** a coluna WHYNOT foi conferida de novo no código da main bbd3944 e das PRs #88 e #89 (vocoder); 22 linhas estavam atrasadas. Código lido em `C:\Users\paulin\dev\wnl-formas` (branch extra-formas, base origin/main 43ebbbf), só leitura: nada editado e nada compilado.

## 1. Método e fontes

**Regra clean-room.** O FL foi estudado só por fora: o manual online da Image-Line, as páginas de novidades e as notas de versão. Nada foi baixado, instalado nem descompilado. Os nomes de produto aparecem aqui só para identificar o recurso do FL. Nenhum deles é sugestão de nome na interface da WHYNOT.

**Fontes do FL** (base: `https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/`, abreviada como `M/`):
- O que há de novo, com todas as versões até a 26.2.1 (04/12/2026): [M/WhatsNew.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/WhatsNew.htm)
- Novidades do FL Studio 2025: [fl-studio-2025](https://www.image-line.com/fl-studio-news/history/fl-studio-2025) (Gopher, Loop Starter, trilhas de mixer dinâmicas, stretch/pitch/reverse e deverb por clipe, Emphasis, Transporter)
- Novidades do FL Studio 2024: [fl-studio-2024](https://www.image-line.com/fl-studio-news/history/fl-studio-2024) (note repeat, snap de escala na entrada MIDI, CLAP, Kepler Exo, Spreader, Low Lifter)
- Páginas do manual: channel rack, piano roll e as ferramentas dele, playlist, automação, mixer, plugins (links na tabela). Todos os links de `M/` foram conferidos com HTTP 200 em 07/12/2026. Loop Starter, Gopher e FL Cloud não têm página própria no manual, então a fonte deles é a página de novidades.
- Para o contexto de pedidos da comunidade: `docs/pesquisa.md` §3.1 e §4, e a pesquisa da comunidade de dez/2026. Esta última **não está** em `wnl-formas/docs` nem no disco de `wnl-arpejador` (lá o checkout é `extra-limpar`), então foi lida do branch com `git show extra-arpejador:docs/pesquisa-comunidade-2026-12.md`.

**Como o estado da WHYNOT foi conferido:** `docs/pesquisa.md`, `docs/ideias.md`, `docs/como-rodar.md`, `docs/gravacao.md`, `docs/mixagem.md`, os 270 comandos registrados (`grep 'r.add ({ "' src/commands/*.cpp`), `src/dsp/FxCatalog.cpp` (30 efeitos e cerca de 210 presets), `src/model/Project.h`, `src/model/NoteTools.h`, `src/automation/AutomationTarget.h` e `src/ui/*`. Também entrou o quadro `C:\Users\paulin\dev\wnl-quadro.md`, para os PRs.

**Legenda.**
- **WHYNOT:** **tem** = já existe em main. **parcial** = cobre parte do uso. **PR** = está num PR aberto (#1 pastas/grupos, #2 atualização automática, #3 glide em VST3, #4 plugin isolado, #5 stems por IA, #6 tag de produtor, #8 arpejador, #9 MIDI de um canal, #10 formas LFO na automação). **and.** = em andamento (limpar projeto, gravação passo a passo, medidor de GR na trilha, fixar janela do plugin, cor automática dos canais). **falta** = não achei no código.
- **Tam.:** P = até uns dias; M = 1 a 2 semanas; G = mais de 2 semanas.
- **Valor:** para trap/funk/phonk/rap, alto, médio ou baixo.

## 2. Tabela por área

### 2.1 Channel Rack e step sequencer ([M/channelrack.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/channelrack.htm))

| Recurso do FL | WHYNOT | Onde no código | Tam. | Valor |
|---|---|---|---|---|
| Padrões que dividem os mesmos canais; padrão vira clipe | tem | `pattern.add/clone/select`, Project.h `Pattern` | — | alto |
| Passo com velocity, pan, pitch, chance (Graph editor) | tem | Project.h `Step` (velocity, roll, chance, pitch, pan); `steps.set` | — | alto |
| Graph editor: release, mod X/Y, fine pitch e shift por passo | **shift feito em 10/12** (extra-passo-atraso): `steps.set shift` (-50 a 50 % do passo) e "Atraso (fora da grade)" no menu do passo; **fine pitch feito em 11/12** (extra-passo-fino): `steps.set fine` (-100 a 100 cents) e "Ajuste fino do tom" no menu do passo; **mod feito em 11/12** (extra-passo-mod): `steps.set mod` (0 a 100 % da roda de mod, CC1) e "Mod" no menu do passo; **rampa de força feita em 11/12** (extra-passos-rampa): `steps.ramp` e Crescendo/Decrescendo no menu do canal; **duração (gate) por passo feita em 11/12** (extra-passo-gate): `steps.set gate` e "Duração (gate)" no menu do passo, a parte de nota do "release por passo"; o release do envelope por passo ainda falta | Project.h `Step`, Projector.cpp, ChannelRack.cpp | P | baixo |
| Note repeat / roll no passo | tem | `Step.roll` (2, 3, 4, 6, 8); Alt+roda | — | alto |
| Swing por canal e global | tem | `channel.setSwing`, `project.setSwing`, `channel.setGroove` | — | alto |
| **Passos em tercina (grade de 1/3 no step seq)** | **feito em 07/12**: a grade dos passos em tercina (`steps.setResolution`) | Project.h `Pattern.lengthSteps`, ChannelRack.cpp | M | alto |
| Fill each 2/4/8 steps, girar os passos (shift) | **feito em 10/12** (extra-passos-preencher): `steps.fill`, `steps.shift`, menu do canal; **espelhar e inverter em 11/12** (extra-passos-espelho): `steps.transform` | model/StepTools.h, CoreCommands.cpp, ChannelRack.cpp | P | médio |
| Choke / cut itself | tem | `channel.setChoke`, `channel.setCutItself` | — | alto |
| Rota canal → trilha do mixer (Ctrl+L), trilha automática | tem | `channel.setOutput`, `MixerTrack.autoFor` | — | alto |
| Layer (disparar vários canais juntos) | parcial (camadas por força dentro do sampler) | `channel.addLayer` (LayerCommands.cpp) | P | médio |
| Grupos/filtro de canais no rack | **filtro feito em 11/12** (extra-rack-filtro): a caixa "Filtrar canais" no rodapé do rack mostra só os canais com o texto no nome (só a tela); grupos de canais ainda faltam (pastas e grupos de **faixas** estão no PR #1) | ChannelRack.cpp | P | baixo |
| Duplicar canal (clonar o canal com os passos) | **feito em 12/12** (extra-canal-duplicar): `channel.duplicate` e "Duplicar canal" no menu do canal, com a trilha e os efeitos | CoreCommands.cpp, ChannelRack.cpp | P | alto |
| Dobrar o padrão repetindo o conteúdo | **feito em 12/12** (extra-padrao-dobrar): `pattern.setLength repeat` e "Dobrar, repetindo o que já tem" no menu do tamanho | CoreCommands.cpp, ChannelRack.cpp | P | alto |
| Humanizar a força dos passos (variação ao acaso) | **feito em 12/12** (extra-passos-humanizar): `steps.transform humanize` e "Humanizar a força" no menu de preencher | StepTools.h, CoreCommands.cpp, ChannelRack.cpp | P | médio |
| O 808 no ritmo do kick (notas no ritmo de outro canal) | **feito em 12/12** (extra-808-segue-kick): `pianoroll.followRhythm` e "Notas no ritmo de outro canal" no menu do canal | CompositionCommands.cpp, ChannelRack.cpp | P | alto |
| Embaralhar as fatias (as teclas trocam entre si) | **feito em 12/12** (extra-fatias-embaralhar): `pianoroll.transform shuffle` e "Embaralhar as teclas" no menu Editar | NoteTools.h, CompositionCommands.cpp, PianoRoll.cpp | P | alto |
| Cortar sobreposições (legato que não estica) | **feito em 12/12** (extra-notas-cortar): `pianoroll.transform trim` e "Cortar sobreposições" no menu Editar | NoteTools.h, CompositionCommands.cpp, PianoRoll.cpp | P | médio |
| Checar o volume contra o alvo do streaming (-14 LUFS) | **feito em 12/12** (extra-checar-volume): `project.checkLoudness` com veredito e conselho | MixCommands.cpp, dsp/MixCheck.h, AppController.cpp | P | alto |
| Checar o mono e a fase (correlação, queda em mono, grave em estéreo) | **feito em 12/12** (extra-checar-mono): `project.checkMono` com conselho | MixCommands.cpp, dsp/MixCheck.h | P | alto |
| Painel "Checar a mix" para o iniciante (volume e mono num relatório) | **feito em 12/12** (extra-checar-mix): `project.checkMix` e Arquivo > Checar a mix | MixCommands.cpp, MixReport.h, MainComponent.cpp | P | alto |
| Projetos de exemplo que já tocam (trap e funk) | **feito em 12/12** (extra-exemplos): Arquivo > Abrir exemplo (library/Examples) | Examples.cpp, MainComponent.cpp | P | alto |
| Dicas para começar e o "Comece aqui" de volta | **feito em 12/12** (extra-dicas): Ajuda > Dicas para começar e Mostrar o "Comece aqui" | BeginnerTips.h, MainComponent.cpp | P | médio |
| Aviso quando o play não toca nada (padrão vazio, mudo, SONG sem playlist) | **feito em 12/12** (extra-aviso-silencio): o pé da tela explica ao apertar play | PlayHint.h, MainComponent.cpp | P | alto |
| Teste de carga: 100 canais, 50 padrões, com tempo e memória | **feito em 12/12** (extra-carga): seção "Carga" do autoteste; base: 20 ms por comando, abrir 150 ms, memória estável | selftest/Load.cpp, library/SystemMemory | P | alto |
| normalise sem busca quadrática de canal (todo comando) | **feito em 12/12** (extra-normalise-rapido): ids dos canais num conjunto; 4,8 -> 2,6 ms no projeto de carga | WnlFormat.cpp | P | médio |
| Fotos do desfazer: sem foto quando nada muda, o antes reaproveitado | **feito em 12/12** (extra-foto-desfazer): comando sem mudança ~13 -> 3,7 ms; com mudança um toJson a menos | CommandRegistry.cpp | P | médio |
| Foto do desfazer por padrão (o texto dos padrões que não mudaram é guardado) | **feito em 12/12** (extra-foto-por-parte): toJson com o guardado 4,6 -> 2,7 ms; passo 16,2 -> 13,1 ms | WnlFormat.cpp, CommandRegistry.cpp | P | médio |
| Aviso por parte ao motor (o fader não reconcilia os canais) | **feito em 12/12** (extra-aviso-por-parte): Projector::sync com a máscara; volume 17,5 -> 14,8 ms, aviso de mixer 3,5 -> 1,8 ms | Projector.cpp, AppController | P | médio |
| Carga do áudio no projeto grande (render pelo grafo de tempo real) | **feito em 12/12** (extra-xruns): 34 s de áudio em 4,6 s, 13,5% de um núcleo; xrun ao vivo só com placa (audio.performance) | selftest/Load.cpp | P | baixo |
| Cor do canal | and. (cor automática) | Project.h:130 `colour` | — | baixo |
| Sampler: raiz, envelope, loop com crossfade, início, reverso | tem (reverso do canal: parcial, só no bloco de áudio) | `channel.setSampler`, `channel.detectRoot`, Project.h:144-169 | — | alto |
| Sampler: filtro e LFO do canal (aba "Instrument") | **filtro feito em 10/12** (extra-filtro-sampler): passa-baixa com ressonância por voz, `channel.setSampler filterHz/filterReso`, grupo FILTRO no painel; **LFO feito em 10/12** (extra-lfo-sampler): no tom, no volume ou no corte, `channel.setSampler lfoTarget/lfoHz/lfoAmount`, grupo LFO no painel; **LFO no tempo em 10/12** (extra-lfo-bpm): `lfoSync` de 1/16 a 4 compassos | SampleVoice.h, WhynotSampler.cpp, SamplerPanel.cpp | P | médio |
| Ignorar a nota raiz / afinação automática do sample | tem | `channel.detectRoot` | — | alto |
| Render in place / freeze | tem | `channel.renderInPlace`, `channel.setFrozen` | — | alto |

### 2.2 Piano roll ([M/pianoroll.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll.htm), [menu](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_menu.htm))

| Recurso do FL | WHYNOT | Onde no código | Tam. | Valor |
|---|---|---|---|---|
| Desenhar, pintar, cortar, selecionar, duplicar (Ctrl+B) | tem | PianoRoll.cpp; como-rodar §6 | — | alto |
| Ghost channels | tem (notas dos outros canais de fundo) | PianoRoll.cpp:724 | — | alto |
| Slide / glide por nota | tem (sampler, synth e VST3: `channel.setGlide` com `mode` bend ou cc, e `porta`) | Project.h `mono`, `glideMs`; `channel.setGlide` | — | alto |
| Porta notes (glide automático em toda nota) | **feito em 10/12** (extra-porta): `channel.setGlide {porta: true}` e "Glide em toda nota ligada (porta)" no menu do glide do piano roll; a nota que encosta na anterior desliza, depois de uma pausa não | `channel.setGlide`, Projector.cpp `notesFor` | P | médio |
| Quick quantize / quantize ([M/pianoroll_qnt.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_qnt.htm)) | **feito em 10/12** (extra-quantizar-forca): força de 50 a 100 % e o fim junto, `op: "quantize"`; quantizar pelo groove ainda falta | NoteTools.h `quantize`, PianoRoll.cpp | P | médio |
| Glue / quick legato / articulate | tem (glue, legato) | NoteTools.h `glue`, `legato`; `pianoroll.transform` | — | médio |
| **Chop** ([M/pianoroll_chp.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_chp.htm)) | **feito em 07/12**: `pianoroll.transform op=chop` (picota cada nota) | NoteTools.h | P | alto |
| Arpeggiate ([M/pianoroll_arpeggiate.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_arpeggiate.htm)) | tem: `pianoroll.transform op=arp` | NoteTools.h, `pianoroll.transform op=arp` | — | médio |
| Strum ([M/pianoroll_strum.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_strum.htm)) | tem | NoteTools.h `strum` | — | médio |
| Flam ([M/pianoroll_flam.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_flam.htm)) | **feito em 07/12**: `pianoroll.transform op=flam` | NoteTools.h | P | médio |
| Flip ([M/pianoroll_flip.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_flip.htm)) | **feito em 08/12** (extra-espelhar): `op: "flip"`, teclas e tempo | NoteTools.h `flipKeys`/`flipTime` | P | médio |
| Limit ([M/pianoroll_limit.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_limit.htm)) | **feito em 08/12** (extra-espelhar): `op: "limit"` | NoteTools.h `limitRange` | P | baixo |
| Randomize ([M/pianoroll_random.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_random.htm)) | parcial (humanizar com semente; as Ideias geram partes inteiras) | NoteTools.h `humanize`; src/ideas | P | médio |
| Scale levels e LFO na força/pan ([M/pianoroll_scale.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_scale.htm), [M/pianoroll_lfo.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_lfo.htm)) | **feito**: forma da força em 07/12 e no pan em 12/12 (crescendo, onda no período, ao acaso com semente; menu Editar do piano roll, "Forma da força e do pan") | NoteTools.h `shapeVelocity`; `pianoroll.transform` op `velocity`, `lane` | P | alto (rampa de força nos hats) |
| Claw machine ([M/pianoroll_claw.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_claw.htm)) | **feito em 12/12** (extra-notas-rarear): `op: "thin", every, offset` e o submenu "Rarear" no menu Editar (o acorde conta como uma nota) | NoteTools.h | P | baixo |
| Esticar no tempo (meia velocidade / dobro), como o "Scale" do tempo no piano roll | **feito em 12/12** (extra-notas-esticar): `op: "stretch", factor` e dois itens no menu Editar do piano roll | NoteTools.h | P | médio |
| Duração igual nas notas (articular: todas com 1/16, 1/8...) | **feito em 12/12** (extra-notas-duracao): `op: "lengths", rate` e o submenu "Duração igual" no menu Editar do piano roll | NoteTools.h | P | médio |
| Riff machine ([M/pianoroll_riff.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_riff.htm)) | tem, com outro desenho (Ideias: melodia, arpejo, baixo, 808, bateria por gênero) | src/ideas; `ideas.generate` | — | alto |
| Chord progression tool ([M/pianoroll_chordprogression.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_chordprogression.htm)) | tem (60 progressões por gênero/clima) | `ideas.progressions` | — | alto |
| Chord stamp, inclusive com condução de vozes (26.1) | tem (carimbo; a condução de vozes só nas Ideias) | NoteTools.h `chordKeys` | — | médio |
| Acordes a partir da seleção (26.1.99) | parcial (`ideas.detectChords` lê os acordes) | IdeasCommands.cpp | P | baixo |
| Nome do acorde ao vivo enquanto toca (26.1) | **feito em 10/12**: o nome do acorde das teclas apertadas, no visor (`liveChordName`) | `audio.detectKey`, BeatKey.cpp | P | baixo |
| Destaque de escala e snap na escala | tem | `project.setKey`, PianoRoll.cpp | — | alto |
| Snap da **entrada MIDI** na escala (24.1) | **feito em 12/12**: `live.setScaleSnap` vale para o teclado do computador, o `live.note` e o teclado MIDI físico | AppController.cpp (entrada MIDI ao vivo, ~2456) | P | médio |
| Note repeat no piano roll (24.1) | **feito em 12/12**: `pianoroll.transform op=repeat` (a nota fica inteira e toca em golpes no rate; menu Ferramentas do piano roll) | NoteTools.h | P | médio |
| Pitch bend, mod e pan por nota; release por nota | feito (pitch e mod: tem; **pan e release por nota feitos em 12/12**: raia Pan e menu "Release da nota", tocam no sampler) | Project.h `Note`; `pianoroll.setNoteCurve` | P | baixo |
| Mudo de nota | tem | `pianoroll.transform op=mute` | — | baixo |
| Importar e exportar MIDI | tem, inclusive o MIDI de um canal só (botão direito no canal do rack) | `pianoroll.importMidi`, `project.exportMidi` | — | alto |
| Gravação passo a passo (step edit) | and. | — | — | médio |
| Nome de nota personalizável (26.1) | **feito em 12/12**: botão direito numa tecla do piano roll dá o nome (Kick, Caixa); aparece no teclado e nas notas, por canal, e vai no .wnl | `Channel::noteNames`, `channel.setNoteName` | P | baixo |

### 2.3 Playlist ([M/playlist.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist.htm))

| Recurso do FL | WHYNOT | Onde no código | Tam. | Valor |
|---|---|---|---|---|
| Clipes de padrão ([M/playlist_patterns.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_patterns.htm)) | tem | `playlist.addItem` (kind pattern) | — | alto |
| Clipes de áudio com stretch, pitch, reverse, pan e ganho por clipe ([M/playlist_audioclip.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_audioclip.htm)) | tem | Project.h `PlaylistItem` (stretch, tape, pitch, reversed, pan, gainDb, fades) | — | alto |
| Clipes de automação ([M/playlist_automationclip.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_automationclip.htm)) | parcial: raias de automação embaixo da playlist; desde 22/12, um trecho repete como clip ligado (`automation.repeat`), mas não é um bloco que se arrasta | AutomationLanes.cpp; `automation.*` | M | médio |
| Make unique / clonar padrão | tem | `pattern.clone` | — | médio |
| Slip, cortar, mudo por bloco, travar | tem | PlaylistEditCommands.cpp; `playlist.splitItem` | — | alto |
| Marcadores ([M/playlist.htm#Playlist_TimeMarkers](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist.htm#Playlist_TimeMarkers)) | tem | `playlist.addMarker`, `gotoMarker`, `selectMarkers` | — | médio |
| Marcadores de mudança de compasso e de andamento | parcial: o BPM muda ao longo da música pela automação de andamento (08/12); o compasso continua um só | `transport.setBpm`, `setTimeSignature` | M | médio |
| Seleção de tempo ([M/playlist.htm#playwithtime](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist.htm#playwithtime)) | tem | AppController.cpp:805 `setTimeSelection` | — | alto |
| Inserir e apagar espaço | tem | `playlist.insertSpace`, `playlist.removeSpace` | — | médio |
| **Playlist Arrangements** (várias versões do arranjo no mesmo projeto) | **feito em 08/12**: arranjos alternativos no mesmo projeto (`Project::arrangements`) | Project.h (playlist única) | M | médio |
| **Performance mode** ([M/playlist_performance.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_performance.htm)) | falta | — | G | baixo |
| Grupos e pastas de faixas | tem (04/12: `playlist.groupLanes`, `playlist.setLaneFolder`, `mixer.group`) | — | — | médio |
| Split by channel (um padrão vira um bloco por canal) | tem: `playlist.splitByChannel` | — | P | médio |
| Stem separation ([M/playlist_stemseparation.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_stemseparation.htm)), com 6 stems na 26.1.99 | tem (`audio.separateStems`, separação local) | — | — | alto |
| Deverb e declip por clipe (25.1, 26.1.99) | **feito em 12/12**: declip (`audio.declip`) e deverb (`audio.deverb`), os dois no menu do bloco (há também o denoise de ventilador, chiado e rua) | src/dsp/Denoise.cpp | M | médio |
| Áudio → MIDI | tem | `audio.toMidi` | — | médio |
| Fatiar o clipe por ataque | tem | `playlist.chopItem` | — | alto |
| Detecção do tom da música | tem | `audio.detectKey` | — | alto |

### 2.4 Mixer ([M/mixer.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer.htm), [M/mixer_iorouting.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer_iorouting.htm))

| Recurso do FL | WHYNOT | Onde no código | Tam. | Valor |
|---|---|---|---|---|
| Trilhas dinâmicas (até 500), roteamento absoluto | tem (rota por id) | `mixer.addTrack`, `mixer.setOutput` | — | alto |
| Envios pré e pós-fader ([Fruity Send](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Send.htm)) | tem | `mixer.setSend` (preFader) | — | alto |
| Sidechain | tem (escolhido no slot) | `mixer.setInsertSidechain` | — | alto |
| Sidechain em um clique (o 808 abaixa no kick, sem abrir o mixer) | **feito em 12/12** (extra-sidechain-clique): menu do canal no rack | `mixer.duck`, ChannelRack.cpp | P | alto |
| 10 slots por trilha; slots dinâmicos (26.1.99) | tem (10) | Project.h `maxInserts` | — | médio |
| PDC | tem (Tracktion Engine) | — | — | médio |
| Exportar stems / split mixer tracks | tem | `project.exportStems` | — | alto |
| Gravar em disco pela trilha | tem | `record.arm`, `MixerTrack.armed` | — | alto |
| Apagar trilhas sem uso (25.2) | and. (limpar projeto) | — | — | médio |
| EQ no inspetor da trilha (26.2) | parcial (EQ nativo no insert) | InsertPanel.cpp | P | baixo |
| Medidor de GR na trilha | and. | — | — | médio |
| Mastering window (pré-escuta de masterização na nuvem) | parcial (`mixer.applyStyle`, presets de master, LUFS sempre à vista) | MixCommands.cpp | M | médio |
| Patcher ([M/plugins/Patcher.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Patcher.htm)) | parcial (cadeias salvas e 8 macros; sem grafo livre) | `mixer.saveChain`, `mixer.setMacro` | G | baixo |

### 2.5 Plugins nativos importantes para beat

| Recurso do FL | WHYNOT | Onde no código | Tam. | Valor |
|---|---|---|---|---|
| [Edison](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Edison.htm) (editor de áudio no slot: cortar, gravar, deverb, declip, espectro) | parcial (edição não destrutiva no bloco, normalizar, inverter, consolidar, tirar silêncio, denoise) | RecordCommands.cpp `audio.*`; `audio.removeSilence` | G | médio |
| [Slicex](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Slicex.htm), [Fruity Slicer](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Slicer.htm), [Slicer 2](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Slicer%202.htm) | tem | `channel.addSlicer`, `channel.slice`, `channel.slicesToPianoRoll` | — | alto |
| [Gross Beat](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Gross%20Beat.htm) (volume e tempo em grade: stutter, tape stop, meia-velocidade) | **feito em 08/12**: efeito Picote (gate rítmico, picote, freio de fita, meia velocidade; auto pan e tremolo em 12/12) | src/dsp/Gate.cpp, FxCatalog.cpp:421 | M | alto |
| [Transporter](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Transporter.htm) (gate e trance com disparo por transiente ou tempo) | **feito em 21/12**: o Gate de passos abre e fecha num padrão de 16 passos na grade (1/32 a 1/8) ou a cada ataque do som ou do sidechain, com ataque, soltura e profundidade. Fica de fora o desenho livre dos passos e das curvas de volume e de filtro | Rhythm.cpp `PatternGateProcessor` | P | médio |
| [Vocodex](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Vocodex.htm) | **feito em 12/12**: efeito Vocoder (nota, acorde ou ruído no tom do projeto, ou outra trilha pelo sidechain; PRs #88 e #89), com volume automático (extra-vocoder-ganho) | — | M | médio-baixo |
| [NewTone](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Newtone.htm) | tem | `audio.analyzeNotes`, `audio.setNoteTune`, NoteTuneEditor | — | alto |
| [Pitcher](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Pitcher.htm), [PitchHiker](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/PitchHiker.htm) | tem (tune, voicepitch, harmony) | src/dsp/Tune.cpp, VoicePitch.cpp | — | alto |
| [Fruity Limiter](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Limiter.htm), [Emphasis](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Emphasis.htm), [Pressure](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Pressure.htm) | tem (comp, opto, fet, multiband, clipper, limiter) | FxCatalog.cpp | — | alto |
| [Parametric EQ 2](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Parametric%20EQ%202.htm) | tem (EQ com espectro, EQ vintage, EQ dinâmico) | EqProcessor.cpp, FxVisuals.cpp:80 | — | alto |
| [Fruity Delay 3](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Delay%203.htm), [Delay Bank](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Delay%20Bank.htm) | tem (delay; sem banco de vários ecos) | Space.cpp | — | alto |
| [Love Philter](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Love%20Philter.htm) (filtro com envelopes desenhados) | parcial (filtro + automação/formas) | Grit/Color, `filter` | P | médio |
| [Wave Candy](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Wave%20Candy.htm) | parcial: medidor LUFS/pico, espectro no EQ; desde 22/12, osciloscópio e vetorscópio no Medidor (`meter`) | LoudnessMeter.cpp, `meter` | P | baixo |
| [Stereo Shaper](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Stereo%20Shaper.htm), Spreader, Low Lifter | tem (stereo, bassplus) | FxCatalog.cpp | — | médio |
| [Sytrus](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Sytrus.htm), [3x Osc](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/3x%20Osc.htm), [Kepler](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Kepler.htm) | tem (WHYNOT Synth com wavetables e presets por gênero) | src/synth | — | alto |
| [FLEX](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/FLEX.htm) (tocador de presets) | tem (navegador de presets do synth, favoritos e aleatório) | SynthBrowser.cpp; `synth.randomize` | — | médio |
| [Transistor Bass](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Transistor%20Bass.htm) (sequenciador de baixo ácido) | parcial (presets de baixo/808; sem o sequenciador próprio) | Presets808Bass.cpp | M | baixo |
| [FPC](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/FPC.htm) (pads com camadas) | tem (kit vira canais; camadas por força) | `channel.addKit`, `channel.addLayer` | — | alto |
| Piano gravado | tem (WHYNOT Piano) | `channel.addPiano` | — | médio |
| [VFX Sequencer](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/VFX%20Sequencer.htm) / [Fruity Keyboard Controller](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Keyboard%20Controller.htm) | falta | — | M | baixo |

### 2.6 Automação ([M/automation_linking.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/automation_linking.htm))

| Recurso do FL | WHYNOT | Onde no código | Tam. | Valor |
|---|---|---|---|---|
| Curvas com tensão; gravar automação | tem | `automation.setPoints`, `setTension`, `recordPass` | — | alto |
| Formas LFO na automação (o que se faz com o LFO do clipe ou um plugin de LFO) | tem (`automation.shape`) | automation/Shapes.h, `automation.shape` | — | alto |
| Link to controller / MIDI learn | tem | `midi.learn`, `midi.map` | — | médio |
| Macros | tem (8 por trilha) | Macros.h, `mixer.setMacro` | — | médio |
| [Event editor](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/automation_eventeditor.htm) | **feito em 20/12** para a automação: os pontos de uma curva numa tabela (posição em compasso.tempo.tick, valor na unidade do parâmetro, curva), com edição por duplo clique, novo ponto e apagar; botão direito no nome da curva, "Editar os pontos em lista". As notas continuam no piano roll | EventList.cpp; `automation.setPoints` | M | baixo |
| **Automação de BPM e de compasso** | **BPM feito em 08/12** (o alvo `tempo` da automação); o compasso ainda não | AutomationTarget.h | M | médio-alto |
| [Formula Controller](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Formula%20Controller.htm) | **feito em 20/12**: o efeito "Controlador de fórmula" (t = tempos da música, in = nível do som, a, b, c = knobs; + - * / ^, sin cos abs floor frac sqrt min max) move qualquer parâmetro dos efeitos nativos da trilha, pelo mesmo caminho do controlador de pico | Formula.h, Color.cpp `FormulaControllerProcessor`, `mixer.setFormula` | M | baixo |
| [Peak Controller](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Peak%20Controller.htm) / [Envelope Controller](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Envelope%20Controller.htm) (o nível de uma trilha move um parâmetro) | **feito em 12/12**: o efeito "Controlador de pico" (próprio som ou sidechain) move qualquer parâmetro dos efeitos nativos da trilha, cada um na sua faixa, na thread de áudio (botão direito no knob, "Ligar ao controlador de pico"); o "Filtro que segue" é o atalho para o filtro. O Envelope Controller (curva desenhada) fica de fora | Color.cpp `PeakControllerProcessor`, WhynotFx `setModulations`, `mixer.linkController` | M | médio |

### 2.7 Navegador, gravação e exportação ([M/browser.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/browser.htm), [M/recording.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/recording.htm), [M/fformats_save.htm](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/fformats_save.htm))

| Recurso do FL | WHYNOT | Onde no código | Tam. | Valor |
|---|---|---|---|---|
| Navegador de samples com prévia, busca e favoritos | tem (com BPM, tom e filtro "combina com o projeto") | SampleBrowser.cpp, `browser.find` | — | alto |
| Prévia de MIDI no navegador (26.2) | **feito em 12/12**: o .mid aparece nas pastas, toca a prévia ao clicar e abre num canal synth novo | SampleBrowser.cpp | P | baixo |
| "Find similar" (sons parecidos, 24.2/25.2) | **feito em 08/12** (extra-parecidos) | SoundInfo.cpp, SampleAnalysis.cpp | M | médio |
| Gravar áudio com takes em loop, punch, contagem | tem | `record.*`, `takes.*` | — | alto |
| Voz gravada já com a cadeia de voz (a primeira gravação não sai crua) | **feito em 12/12** (extra-voz-pronta): a trilha "Voz" nova do Gravar voz nasce com a receita vocal do estilo do projeto | `record.voice`, `vocalChainFor` (MixCommands.cpp) | P | alto |
| Capturar o MIDI tocado sem gravar | tem | `record.captureMidi` | — | médio |
| **Audio logger** (26.1: a entrada da placa gravada o tempo todo, para recuperar o que passou) | tem (`record.setLogger`: a entrada fica gravada, para recuperar o que passou) | RecordEngine.cpp, InputRecorder.cpp | P-M | alto (freestyle de rap) |
| Mapa de andamento em tempo real ao gravar MIDI (26.1) | falta | — | M | baixo |
| WAV, MP3, MIDI, stems, trecho | tem | `project.export*` | — | alto |
| FLAC/OGG no export | **FLAC feito em 10/12** (extra-flac): `project.exportFlac` (16 ou 24 bits, 44,1 a 96 kHz, em segundo plano) e a aba FLAC do Exportar; **OGG feito em 10/12** (extra-ogg): `project.exportOgg` (qualidade 0 a 10 do Vorbis, 44,1 a 96 kHz) e a aba OGG | FlacExport.h, ExportCommands.cpp, ExportDialogs.cpp | P | baixo |
| Backup e versões; backup com os samples (26.1) | tem (`project.saveNewVersion`, autosave, coletar samples na pasta) | — | — | alto |
| Pacote para vender / tag de produtor | tem (`project.exportPack`, `export.setProducerTag`; tag também no MP3 avulso) | ExportCommands.cpp | — | alto |

### 2.8 Ferramentas novas (2024 a 2026)

| Recurso do FL | WHYNOT | Onde no código | Tam. | Valor |
|---|---|---|---|---|
| Gopher (assistente de IA dentro do app, que já mexe em funções do FL na 26.1) | parcial, com outro desenho (todos os comandos ficam expostos para a IA pela ponte MCP) | AiBridgeUi.cpp, docs/mcp.md | — | médio |
| Loop Starter (loops da nuvem para começar o beat, com tom) | parcial (Ideias gera acordes, melodia, 808 e bateria sem internet; não há banco de loops) | src/ideas | G (exige conteúdo) | médio |
| FL Cloud Sounds / Sound Content | falta (só o Kit WHYNOT e a biblioteca do usuário) | — | G | baixo (serviço pago) |
| Remix a song (26.1: stems + Loop Starter) | parcial (stems com `audio.separateStems`; depois é montar à mão) | — | M | baixo |
| Plugins da nuvem (masterização online) | parcial (estilos de master locais) | `mixer.applyStyle` | — | baixo |
| Guided tutorials no menu Ajuda (26.1) | parcial (WelcomeCard) | WelcomeCard.cpp | P | baixo |
| Gamepad / roteiros de controlador em Python | falta (há MIDI learn) | — | G | baixo |
| Atualização automática | tem (aviso de versão nova ao abrir; desligado no Mac) | — | — | médio |
| CLAP | falta (VST3 e plugin isolado: tem) | — | G | baixo |

## 3. O que falta e vale mais

**O que de fato ainda falta, conferido em 20/12:** o compasso que muda ao longo da música,
performance mode e CLAP. A lista numerada abaixo é a de 07/12; os itens marcados como feitos ficam para o histórico.

Ordenado pelo valor para trap/funk/phonk/rap dividido pelo tamanho. Ficam de fora o que já está em PR ou em andamento.

1. **Ferramentas rítmicas de notas: picotar (chop), flam e repetir nota no piano roll (P, alto).**
   Funções puras novas em `src/model/NoteTools.h`, ao lado de `strum` e `glue`, e novas ops no `pianoroll.transform` (`src/commands/CompositionCommands.cpp:316`). Item no menu Editar da `src/ui/PianoRoll.cpp`, teste no molde do bloco `pianoroll.transform` de `src/app/selftest/Community.cpp`.
2. **Forma da força: rampa, LFO e aleatório com semente nas notas selecionadas (scale levels + randomize) (P, alto).**
   Reaproveitar `automation::shapePoints` (`src/automation/Shapes.h`, PR #10) para gerar valores de força e pan por posição, numa op `velocityShape` do `pianoroll.transform`. O sorteio segue o `humanize` de `NoteTools.h` (semente fixa). O menu fica na raia Força da `PianoRoll.cpp`.
3. **Gravador de entrada sempre ligado: "salvar o que acabei de cantar" (P-M, alto).**
   Um buffer circular de alguns minutos no `src/record/InputRecorder.cpp` enquanto a entrada está armada ou monitorada. O comando `record.captureAudio` segue o molde do `record.captureMidi` (`src/commands/RecordCommands.cpp`) e entrega o trecho como take pelo caminho do `record.commitTake`.
4. **Passos em tercina no channel rack (M, alto para drill e trap).**
   Um campo opcional de grade por padrão ou canal (`stepsPerBeat` 4 ou 3) em `Pattern`/`Step` (`src/model/Project.h`), no `.wnl` como os campos opcionais de `WnlFormat.cpp`. O tempo dos passos é calculado no `src/engine/Projector.cpp` (o mesmo lugar do roll e do swing). O desenho fica na `src/ui/ChannelRack.cpp`, e `steps.setGrid` ganha o parâmetro.
5. **Efeito de volume e tempo em grade: stutter, tape stop, meia-velocidade, gate rítmico (M, alto para phonk e trap).**
   Um processador novo em `src/dsp` (molde: `Gate.cpp` + `DelayLine.h` para o buffer de repetição), sincronizado pelo BPM do transporte e registrado em `allEffects()` de `src/dsp/FxCatalog.cpp`, com presets no mesmo arquivo. A UI de desenho de forma reaproveita `src/ui/fx/FxWidgets.cpp`. Nome próprio, sem nome comercial.
   **Feito em 08/12 (branch extra-picote):** o efeito Picote, categoria Ritmo, com seis presets; veja `docs/mixagem.md`.
   **Auto pan e tremolo no BPM, feitos em 12/12 (branch extra-autopan):** modos 4 e 5 do Picote, com os presets "Hat que
   passeia" e "Tremolo em colcheia" (a pesquisa de DAWs e plugins marcava os dois como falta, prioridade A).
6. **Dividir um padrão por canal (P, médio).**
   Comando `pattern.splitByChannel`: para cada canal com notas ou passos, um `pattern.clone` só com aquele canal e um `playlist.addItem` em raias seguidas, num único desfazer. O molde está em `CoreCommands.cpp` (`pattern.clone`) e `CompositionCommands.cpp` (`playlist.addItem`).
7. **Automação de BPM: beat switch, desaceleração do phonk (M, médio-alto).**
   Novo `kind "tempo"` em `src/automation/AutomationTarget.h`, listado em `automation.targets`. O `src/engine/Projector.cpp` escreve a curva na `TempoSequence` do Tracktion, e `MidiExport.cpp`/`Exporter.cpp` passam a levar o mapa de andamento. O PDC e o warp dos clipes precisam de teste.
   **Feito em 08/12 (branch extra-andamento):** alvo "Andamento" no master; veja `docs/gravacao.md`. O áudio não estica com a curva.
8. **Snap na escala da entrada MIDI e do teclado do computador (P, médio).**
   No caminho das notas ao vivo (`AppController.cpp`, perto da entrada MIDI ~2456, e `live.note` em `DeviceCommands.cpp`), aplicar `nearestInScale` de `NoteTools.h` quando a chave "encaixar na escala" estiver ligada. A chave já existe no piano roll. A gravação e o `record.captureMidi` recebem a nota já encaixada.
   **Feito em 08/12 (branch extra-escala), em parte:** o teclado do computador e o `live.note` (`live.setScaleSnap`); o teclado MIDI físico não, porque toca pelo motor direto; veja `docs/como-rodar.md` 7e.
9. **Flip e limitar a uma faixa de teclas (P, médio-baixo).**
   Mais duas funções puras em `NoteTools.h` (espelhar em torno de uma tecla ou no tempo; dobrar as notas para dentro de uma faixa de oitavas) e ops no `pianoroll.transform`. Como o item 1, é só modelo e menu, sem motor novo.
   **Feito em 08/12 (branch extra-espelhar):** `op: "flip"` e `op: "limit"`, no menu Editar do piano roll.
10. **Sons parecidos no navegador (M, médio).**
    Uma "impressão" curta por arquivo (envelope, brilho e centróide espectral) calculada junto da leitura de BPM e tom de `src/engine/SoundInfo.cpp`/`SampleAnalysis.cpp` e guardada no `sons-analise.json`. A ordem por distância vira um filtro a mais em `SampleBrowser.cpp` e um parâmetro `similarTo` em `browser.find`.
    **Feito em 08/12 (branch extra-parecidos):** `soundinfo::fingerprint`/`distance`, o "Sons parecidos com este" no menu do som e o `similarTo` do `browser.find`.
11. **Arranjos alternativos no mesmo projeto (M, médio).**
    Em `Project.h`, uma lista de arranjos, cada um com os próprios `PlaylistItem`, raias e marcadores, mais o id do ativo, no `.wnl` como campo opcional. Comandos `arrangement.add/clone/select/rename` no molde de `pattern.add/clone/select/rename`, e um seletor no topo da `src/ui/Playlist.cpp`.
    **Feito em 08/12 (branch `extra-arranjos`):** `Project::arrangements` e `activeArrangement`; o ativo mora nos campos da playlist. Comandos `arrangement.list/add/select/rename/delete` (`add` com `clone` duplica). Seletor ao lado das ferramentas da playlist. No `.wnl`, `arrangements` e `activeArrangement` só quando há mais de um arranjo (ou o único foi renomeado), com o recurso `arrangements` em `app.features`. Autoteste `src/app/selftest/Arrangements.cpp`.
12. **Seguidor de nível: o volume de uma trilha move um parâmetro (M, médio).**
    Uma fonte de macro nova em `src/automation/Macros.h` que lê o nível de uma trilha pelo mesmo caminho do `Insert.sidechain` (`mixer.setInsertSidechain`), com ataque e soltura. Os destinos são os `MacroLink` que já existem (`mixer.mapMacro`), e com isso o filtro abre com o kick sem desenhar automação.

**Fora da lista, de propósito:** modo performance (G, baixo), banco de loops e sons na nuvem (precisa de conteúdo e serviço pago), CLAP (G), vocoder (M, médio-baixo, o próximo da fila se a voz robô do funk pedir mais que o preset "Robô grosso"), editor de áudio estilo Edison (G; a edição no bloco já cobre o uso comum), event editor e Formula Controller (baixo para beat).

## 4. Lacunas

- Reddit e vídeos não foram lidos. As fontes do FL são o manual e as notas de versão (o texto do WhatsNew foi lido até a 24.2, porque a página tem 950 mil caracteres).
- O estado da WHYNOT foi conferido por comando, documento e busca no código, sem abrir o app. "Falta" quer dizer "não achei".
- Os tamanhos são estimativas pela base atual. A tercina (4) e a automação de BPM (7) mexem no tempo do motor e podem crescer.
