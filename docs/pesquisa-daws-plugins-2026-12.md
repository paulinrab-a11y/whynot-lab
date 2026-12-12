# WHYNOT LAB: o que falta frente ao FL e ao Ableton, plugins nativos e plugins grátis (dez/2026)

Feito em 08/12/2026. Código lido em `C:\Users\paulin\dev\wnl-ideias` (commit `8858a9c`), só leitura.

## 0. Método e regras

- **Clean-room.** Só fontes públicas: manuais, páginas de produto, notas de versão, imprensa, KVR, GitHub.
  Nada baixado, instalado, descompilado ou extraído. Os nomes de produto servem só para identificar o recurso.
  Nenhum deles é sugestão de nome de preset ou de efeito na LAB.
- **Parte do que já existe.** Não repete:
  - `docs/fl-x-whynot-2026-12.md`: o FL Studio área por área, até a 26.2.1, com os 12 itens de maior valor.
  - `docs/pesquisa-comunidade-2026-12.md`: o ranking de pedidos da comunidade (ARA, vídeo, CLAP, MPE etc.).
  - `docs/mixagem.md`, `docs/synth.md`, `docs/ideias.md`, `docs/licencas.md`, `docs/arquitetura.md`.
- **O foco aqui:** o Ableton Live (não coberto antes), o que mudou no FL depois do outro documento,
  os plugins nativos lado a lado e os plugins grátis de terceiros.
- **"Falta" quer dizer "não achei no código".** O app não foi aberto.
- **Licença não é parecer jurídico.** É o que os textos públicos dizem.

## 1. Versões atuais (conferidas nas fontes)

| Produto | Versão estável | Novidade recente | Fonte |
|---|---|---|---|
| FL Studio | 2026 / 26.2 (01/12/2026) | 25 efeitos por trilha (eram 10), stems mais rápidos (6 stems na All Plugins), PitchHiker (afinação em tempo real), Pressure (compressor com 10 algoritmos), Nebula (navegador de presets de todos os instrumentos) | [SonicState](https://sonicstate.com/news/2026/12/03/whats-new-in-fl-studio-262/), [fórum IL](https://forum.image-line.com/viewtopic.php?p=2086282) |
| Ableton Live 12 | 12.4.16 (30/10/2026) | 12.4: Link Audio, Erosion e Chorus-Ensemble refeitos, stems por seleção de tempo, Learn View | [release notes](https://www.ableton.com/en/release-notes/live-12/), [blog 12.4](https://www.ableton.com/en/blog/live-12-4-is-out-now/) |
| Ableton Live 13 | beta pública; lançamento "início de 2027" | Step Sequencer no clipe, ARA 2, Drum Synth, Looplet, Transient Shaper, Clipper, racks Multiband e Mid-Side, 32 macros, Capture Automation, Envelope Clips | [Synthtopia](https://www.synthtopia.com/content/2026/11/11/ableton-announces-live-13-adding-step-sequencing-ara-2-support-new-sound-design-tools/), [ableton.com/live/all-new-features](https://www.ableton.com/live/all-new-features/) |

Notas:
- A página de edições do Ableton já mostra o Live 13. A lista de devices da seção 3 vem dela.
- O Live 12.3 trouxe stems locais na Suite (vocais, bateria, baixo, outros; modos rápido e alta qualidade).
  O post do blog cita três stems; as release notes citam quatro. Fico com as release notes.
- O texto completo das notas do FL 26.2 não foi lido (só a SonicState e o título do fórum).

## 2. O que ainda falta frente ao FL e ao Ableton

Só o que **não** está no `fl-x-whynot-2026-12.md`, ou o que mudou desde ele.
Para o FL, a lista longa já existe; aqui entram só as mudanças da 26.2.

Legenda: **tem** / **parcial** / **falta**. Prioridade: **A** (alta), **M**, **B**.
Esforço: P (dias), M (1 a 2 semanas), G (mais que isso).

| Recurso | FL | Ableton | LAB tem? | Prior. | Esforço | Nota |
|---|---|---|---|---|---|---|
| Escala global do projeto, com edição presa à escala | sim (snap de escala) | sim (Scale Mode, 12.0) | tem (`project.setKey`, snap ao desenhar) | — | — | Falta só o snap na entrada MIDI, já listado no doc do FL (item 8) |
| Ferramentas MIDI de transformação (arpejar, strum, ornamento, ligar notas, recombinar) | parcial (ferramentas do piano roll) | sim (MIDI Transformations, 12.0) | tem quase tudo: arp, strum, flam, glue, legato, humanize (`NoteTools.h`) | B | P | Faltam "recombinar" (embaralhar tom/tempo/força entre notas) e "ornamento" (apojatura) |
| Geradores MIDI (ritmo, acordes empilhados, notas aleatórias, forma) | parcial (riff machine) | sim (Rhythm, Seed, Shape, Stacks; Euclidean no 13) | tem, com outro desenho (Ideias por gênero) | B | P | Um gerador euclidiano no channel rack seria barato e útil para percussão de funk |
| Sistemas de afinação (microtonal) | não verificado | sim (tuning systems, MIDI Tools) | falta | B | M | Pouco pedido em trap/funk |
| Busca por sons parecidos | sim (24.2/25.2) | sim (Sound Similarity, 12.0) | falta | M | M | Já é o item 10 do doc do FL |
| Session View: grade de clipes, cenas, lançar ao vivo | parcial (Performance mode) | sim (núcleo do Live) | falta | B | G | Valor alto só para quem toca ao vivo; o doc do FL deixou de fora de propósito |
| Follow Actions (clipe dispara o próximo sozinho) | não | sim | falta | B | M | Depende da Session View |
| Mixer visível no arranjo | sim | sim (12.0) | tem (mixer em painel) | — | — | — |
| Stem separation | sim, 6 stems (26.2, All Plugins) | sim, 4 stems, local (12.3, Suite); por seleção de tempo (12.4) | tem (`src/engine/StemDemucs.*`, demucs.cpp MIT; compila só se `external/demucs.cpp` existir) | M | P | Falta: separar só um trecho e "tirar a voz e juntar o resto numa faixa" (12.4) |
| Bounce de grupo no lugar / colar o áudio renderizado | sim (consolidar) | sim (12.2/12.3) | parcial (`channel.renderInPlace`, `setFrozen`; grupos de 04/12) | M | P | Render de **grupo** no lugar: não achei |
| A/B de ajustes do device | não verificado | sim (12.3) | parcial (comparar sem efeitos no mesmo volume, `mixagem.md`) | M | P | Falta guardar duas versões do mesmo efeito e alternar |
| Racks com macros | Patcher | Racks; 32 macros, curvas e modulação no 13 | parcial (cadeias salvas e 8 macros por trilha) | B | M | Subir para 16 macros só se alguém pedir |
| Rack Multiband e Mid-Side (qualquer efeito por banda ou só no lado) | Patcher | sim (Live 13) | falta (o multibanda é só de dinâmica) | M | M | Útil para saturar só o grave do 808 ou abrir só o lado |
| Capture Automation (gravar o que o botão fez sem estar gravando) | não verificado | sim (Live 13) | parcial (`automation.recordPass` grava armado; `record.captureMidi` só para notas) | M | P | Mesmo molde do `captureMidi`, com o buffer dos movimentos |
| Envelope Clips (automação em blocos que se copiam) | sim (clipes de automação) | sim (Live 13) | parcial (raias) | — | — | Já está no doc do FL |
| Step sequencer dentro do clipe, com linhas de tamanhos diferentes (polirritmo) | sim (channel rack) | sim (Live 13) | parcial (channel rack com comprimento por padrão, não por linha) | M | M | Comprimento por canal deixa o hat de 3 contra 4 sem tercina |
| Drum synth (bateria sintetizada em tempo real) | sim (plugins de bateria) | sim (Drum Synth, 20+ motores, Live 13) | parcial (`KitGenerator` gera o kit como sample; não é instrumento ao vivo) | B | M | O kit atual já resolve o beat |
| ARA 2 | sim | sim (Live 13) | falta | B | G | Já está no ranking da comunidade (#6) |
| Max for Live / scripting de devices | Patcher + Python para controladores | Max for Live | parcial, com outro desenho (todos os comandos pela ponte MCP, `docs/mcp.md`) | B | G | Não copiar o modelo; a ponte da IA cumpre parte do papel |
| Ableton Link (sincronia de tempo pela rede) | sim | sim; Link Audio no 12.4 | falta (nada no código) | M | M | SDK dual GPLv2+ ou proprietário ([GitHub](https://github.com/Ableton/link)); GPLv2+ casa com a AGPL da LAB |
| MPE | sim | sim | falta | B | G | Já está no ranking da comunidade |
| Assistente de IA no app | Gopher | não (Live 13 sem IA nova) | parcial (ponte MCP) | — | — | Já está no doc do FL |
| Biblioteca na nuvem (Splice, FL Cloud) | FL Cloud, Loop Starter | Splice no navegador (12.3) | falta | B | G | Serviço pago e conteúdo de terceiros; não é trabalho de código |
| Aulas guiadas no app | guided tutorials (26.1) | Learn View (12.4) | parcial (WelcomeCard) | B | P | — |
| Até 25 efeitos por trilha | sim (26.2) | sem limite | 10 por trilha (`Project.h maxInserts`) | B | P | 10 basta para beat; subir é barato se a UI aguentar |
| Afinação de voz em tempo real com harmonia e arpejo | PitchHiker (26.2) | não nativo | tem (tune, voicepitch, harmony) | — | — | O arpejo de vozes não existe; B |
| Compressor com vários "modelos" | Pressure (26.2) | Compressor, Glue, Color Limiter | tem (comp, opto, FET) | — | — | — |

**O que a tabela diz:**
- Do Ableton, quase tudo que importa para beat a LAB já cobre de outro jeito (escala, ferramentas MIDI, Ideias, stems).
- Os buracos reais do Ableton são de **performance** (Session View, Follow Actions, Link) e de **roteamento de efeitos** (racks Multiband/Mid-Side).
- Do FL 26.2 não surge nada novo de valor alto: os itens grandes já estavam no doc anterior.

## 3. Plugins nativos

### 3.1 O que a LAB tem (lido no código)

**Efeitos: 30** no main (31 com o Picote do PR #20), todos em `src/dsp`, registrados em `allEffects()` de `src/dsp/FxCatalog.cpp`.
Os presets ficam no mesmo arquivo (cerca de 340 entradas; os mais numerosos: EQ 71, comp 41, sat 26, stereo 25, transient 15, reverb 12).

| Categoria | Efeitos |
|---|---|
| Voz | Tune (afinação), VoicePitch, Harmony, Denoise (limpa-voz), Leveler, Console, Doubler, De-esser |
| Equalização | EQ (com espectro), EQ vintage, EQ dinâmico |
| Dinâmica | Gate (com sidechain), Compressor, Opto, FET, Multibanda, Transiente, Clipper, Limiter |
| Cor | Saturador, Bass enhancer, Filtro (SVF), Lo-fi |
| Modulação | Chorus, Flanger, Phaser |
| Espaço | Reverb (algorítmico, com modos), Delay (no BPM, pingue-pongue), Stereo |
| Medição | Meter (LUFS e pico) |

**Instrumentos:**

| Instrumento | Arquivo | O que é |
|---|---|---|
| WHYNOT Synth | `src/synth/`, `src/engine/WhynotSynth.*` | 4 camadas (analógico, wavetable, FM, ruído), unison até 8, sub, SVF, 3 envelopes, 2 LFOs, matriz de 8 rotas, efeitos internos |
| WHYNOT Sampler | `src/engine/WhynotSampler.*` | Um sample por canal: afinação, ADSR, queda de tom, início, laço com crossfade, camadas por força (`channel.addLayer`) |
| WHYNOT Piano | `src/engine/WhynotPiano.*`, `PianoLibrary.*` | Piano gravado |
| Kit WHYNOT | `src/engine/KitGenerator.*` | Kick, clap, hats, 808 e sino sintetizados pelo app e carregados como samples |
| Stems | `src/engine/StemDemucs.*` | Separação por IA (demucs.cpp, MIT), opcional no build |
| Ideias | `src/ideas/` | Gerador de acordes, melodia, baixo, 808 e bateria por gênero |

**Hospedagem de plugins (lido no código):**
- **Só VST3.** `CMakeLists.txt:409` liga `JUCE_PLUGINHOST_VST3=1`. `src/plugins/PluginCatalog.cpp` e `IsolatedPlugin.cpp` usam só `juce::VST3PluginFormat`.
- **Plugin isolado em processo:** tem. O app relança a si mesmo com `--wnl-isolado:<pipe>` e o plugin roda num processo filho (`src/plugins/IsolatedPlugin.h`).
- **CLAP: não.** O JUCE não hospeda CLAP; `docs/arquitetura.md` prevê um `AudioPluginFormat` próprio sobre a API C do CLAP (MIT). Não achei prova de que o JUCE 9 mudou isso (não verificado).
- **AU:** não (não há build de Mac). **LV2:** não. **VST2:** não, e não há caminho legal (`docs/licencas.md` §4).

### 3.2 O que falta frente ao pacote nativo do FL e do Ableton

Nomes do Ableton conferidos na [página de edições](https://www.ableton.com/en/live/compare-editions/) (Live 13).
Nomes do FL no [manual de plugins](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/).

| Tipo | FL | Ableton | LAB | Prior. | Esforço | Nota |
|---|---|---|---|---|---|---|
| Vocoder | Vocodex | Vocoder | **feito em 12/12** (extra-vocoder; `src/dsp/Vocoder.cpp`) | A | M | Voz robô do funk e do phonk |
| Stutter, tape stop, meia-velocidade em grade | Gross Beat | Beat Repeat | **em PR** (#20, efeito Picote, aberto) | A | — | Item 5 do doc do FL; falta só o merge do #20 |
| Auto pan / tremolo | Fruity Panomatic, Fruity Stereo Shaper | Auto Pan-Tremolo (12.3) | **falta** (o LFO de pan só existe dentro do synth) | A | P | Barato: o LFO no BPM já existe no synth |
| Gate rítmico (trance gate) | Transporter, Gross Beat | Gated Delay, Auto Pan-Tremolo | parcial (gate com sidechain) | M | P | Sai junto do item de tremolo |
| Afinador (tuner) | Fruity Tuner (não verificado o nome atual) | Tuner | **falta** (há `PitchDetect.cpp`, sem tela de afinador) | M | P | Para gravar violão, baixo e voz; o detector já existe |
| Analisador: espectro, osciloscópio, vetorscópio | Wave Candy | Spectrum | parcial (espectro dentro do EQ, LUFS no Meter) | M | P | Um efeito "só olhar" com espectro e fase estéreo |
| Sampler multi-zona (mapa de teclas e de força, vários samples por instrumento) | DirectWave | Sampler, Simpler | parcial (um sample por canal, camadas por força) | M | G | Sem isso não dá para usar bibliotecas de instrumento (piano, cordas) que vêm em pastas de samples |
| Drum rack com pads, cada um com cadeia de efeitos | FPC | Drum Rack, Drum Sampler | parcial (o kit vira canais com mixer próprio) | B | — | O channel rack já faz o papel |
| Granular | Granulizer, Fruity Granulizer | Granulator III, Looplet (13) | **falta** | B | M | Texturas e pads; pouco usado em trap/funk |
| Reverb por convolução | Fruity Convolver | Convolution Reverb, Hybrid Reverb | **falta** | M | M | Só com IR do usuário ou IR gerada pelo app (nada de IR comercial embutida) |
| Multibanda genérico (qualquer efeito por banda) | Patcher + Fruity Multiband | Multiband Rack (13) | parcial (só a dinâmica multibanda) | M | M | Ver racks na seção 2 |
| Mid-side (qualquer efeito só no meio ou no lado) | Patcher | Mid-Side Rack (13) | parcial (`Stereo` mexe na largura) | M | M | — |
| De-esser | Maximus (bandas) | não dedicado | **tem** | — | — | — |
| Transient shaper | Transient Processor | Transient Shaper (13) | **tem** | — | — | — |
| Saturação, distorção multiestágio | Fruity Blood Overdrive, Distructor | Saturator, Roar, Overdrive | tem (Sat com 26 presets, Lo-fi, Clipper) | B | M | O Roar tem estágios em série, paralelo e M/S com matriz de modulação; a LAB tem um estágio |
| Chorus, flanger, phaser | sim | Chorus-Ensemble, Phaser-Flanger | **tem** | — | — | — |
| Limiter | Fruity Limiter, Maximus | Limiter, Color Limiter | **tem** | — | — | — |
| EQ dinâmico | Parametric EQ 2 (não dinâmico), Maximus | não dedicado | **tem** | — | — | A LAB está à frente aqui |
| Clipper | Fruity Soft Clipper | Clipper (13) | **tem** | — | — | — |
| Delay com grão / pitch no eco | Fruity Delay 3 | Grain Delay, Echo, Filter Delay | parcial (delay sem pitch) | B | P | — |
| Pitch shifter como efeito (shift fixo, formante) | Pitcher, PitchHiker | Shifter, Pitch Hack | parcial (VoicePitch é para voz) | B | P | — |
| Ressonadores, corpo físico | — | Corpus, Resonators, Spectral Resonator | falta | B | M | Sound design; baixo para beat |
| Amp e caixa de guitarra | Fruity Amp (não verificado) | Amp, Cabinet, Pedal | falta | B | M | Plugins grátis cobrem bem (seção 4) |
| Vinyl / lo-fi de disco | Vinyl (não verificado) | Vinyl Distortion, Redux, Erosion | tem (Lo-fi) | — | — | — |
| Looper ao vivo | não verificado | Looper | falta | B | M | Ranking da comunidade #13 |
| Utilitário (ganho, mono, inverter fase, trocar L/R) | Fruity Balance, Stereo Shaper | Utility | parcial (Stereo e o fader) | B | P | Falta inverter fase por canal (não achei) |
| Efeitos MIDI ao vivo (acorde, escala, arpejo em tempo real, eco de nota) | VFX | Chord, Scale, Arpeggiator, Note Echo | parcial (arp e acordes são edições no piano roll, não ao vivo) | B | M | — |
| Seguidor de envelope / LFO como modulador | Peak Controller | Envelope Follower, LFO, Shaper | falta | M | M | Item 12 do doc do FL |
| Synth subtrativo / wavetable / FM | 3x Osc, Sytrus, Kepler | Drift, Wavetable, Operator, Meld | **tem** (WHYNOT Synth com as três) | — | — | — |
| Baixo ácido com sequenciador | Transistor Bass | Bass (13, não verificado o conteúdo) | parcial | B | M | — |
| Modelagem física (cordas, sopro, elétrico) | — | Collision, Tension, Electric | falta | B | G | Fora do foco |

## 4. Plugins externos grátis (VST3 / CLAP)

### 4.1 Regras de licença que valem para todos

- **Recomendar e linkar a página oficial: pode sempre.** Não envolve redistribuir nada.
- **Empacotar (pôr o binário no instalador da LAB):**
  - **Freeware fechado** (Valhalla, TDR, Melda, TAL, Analog Obsession, Decent Sampler): **não**, sem permissão por escrito do autor.
    Freeware dá direito de usar, não de redistribuir. Nenhuma página lida autoriza redistribuição.
  - **GPLv3:** pode, desde que o binário vá com o fonte dele (ou oferta do fonte), a licença e os avisos.
    A LAB, se for distribuída, já sai AGPL-3.0 (`docs/licencas.md` §1 e §5). A GPLv3 §13 permite combinar com AGPLv3.
    Então não há conflito de licença nem se o plugin fosse considerado parte do programa.
  - **Distribuir um plugin GPL ao lado da LAB, como arquivo à parte** (outro .vst3 na mesma pasta do instalador)
    é o que a FAQ da GPL chama de agregação: cada programa segue com a sua licença.
    A FAQ diz que a linha entre agregação e programa combinado depende de como eles se comunicam
    (processos separados e pipes tendem a ser agregação; linkar e dividir memória tende a ser um programa só).
    Um host que carrega um plugin na mesma memória fica na zona cinza. Com a LAB em AGPL, isso não muda nada na prática.
    Fonte: [GNU GPL FAQ](https://www.gnu.org/licenses/gpl-faq.html#MereAggregation) e [plugins](https://www.gnu.org/licenses/gpl-faq.html#GPLPlugins).
    **A página devolveu erro 429 nesta sessão:** o resumo acima é o conhecido da FAQ, não foi relido hoje. Conferir antes de decidir.
  - **Se a LAB um dia for vendida fechada** (licenças comerciais do JUCE e do Tracktion), empacotar GPL dentro do instalador continua possível como agregação, mas aí vale um advogado.
  - **MIT / BSD / LGPL:** pode empacotar mantendo os avisos de copyright. A LGPL pede também o fonte da biblioteca e permitir trocá-la.
  - **Marca.** Um build próprio de código GPL não dá direito ao nome nem aos serviços do produto (caso do Vital).
- **Clean-room:** a LAB não copia código, preset, wavetable ou sample de nenhum deles. Recomendar não é copiar.

### 4.2 Dá para usar hoje na LAB (têm VST3 para Windows)

"Empacotar?" = pôr o binário no instalador da LAB.

| Plugin | Tipo | Formatos no Windows | Licença | Exige conta / instalador próprio | Recomendar e linkar | Empacotar? | Fonte da licença |
|---|---|---|---|---|---|---|---|
| Surge XT | synth híbrido | VST3, CLAP | GPL-3.0 | não | sim | sim, com fonte e licença | [GitHub surge](https://github.com/surge-synthesizer/surge), [site](https://surge-synthesizer.github.io/) |
| Odin 2 | synth | VST3, CLAP (README: "VST3, CLAP, AU and LV2") | GPL-3.0 (fonte Aldrich: OFL 1.1) | não | sim | sim, com fonte | [LICENSE](https://github.com/TheWaveWarden/odin2/blob/master/LICENSE) |
| Dexed | FM estilo DX7 | VST3, CLAP (versão 1.1.1) | GPL-3.0 (motor msfa: Apache 2.0) | não | sim | sim, com fonte | [GitHub dexed](https://github.com/asb2m10/dexed) |
| OB-Xf (Surge Synth Team) | analógico polifônico | VST3, CLAP, LV2 (fontes de terceiros) | GPL-3.0-or-later (KVR) | não | sim | sim, com fonte (licença lida em terceiros: conferir o LICENSE) | [KVR](https://www.kvraudio.com/product/ob-xf-by-surge-synth-team), [BPB](https://bedroomproducersblog.com/2025/09/23/surge-synth-team-ob-xf/) |
| OB-Xd (discoDSP) | analógico polifônico | VST2, VST3, AAX | freeware com registro opcional; versão "premium" paga | registro para extras | sim | **não** (freeware; licença atual não lida) | [discoDSP](https://www.discodsp.com/obxd/) |
| Vital (grátis) | wavetable | VST3; CLAP existe segundo usuários (bugs relatados no 1.5.x) | binário: EULA proprietária; fonte: GPL-3.0 | **conta grátis** para baixar e ativar | sim | **não** (EULA; o nome e os serviços não vêm com a GPL) | [vital.audio](https://vital.audio/), [BPB](https://bedroomproducersblog.com/2020/11/24/vital/), [fórum Vital CLAP](https://forum.vital.audio/t/clap-version-issue/14118) |
| Cardinal | modular (VCV Rack livre) | VST3, CLAP (em andamento), VST2, LV2 | GPL-3.0-or-later | não (builds sem assinatura: o Windows avisa) | sim | sim, com fonte | [GitHub Cardinal](https://github.com/DISTRHO/Cardinal) |
| Airwindows Consolidated | ~400 efeitos num plugin | VST3, CLAP (nativos), AU, LV2 | MIT | não | sim | sim, com o aviso MIT | [airwindows.com/consolidated](https://www.airwindows.com/consolidated/), [GitHub](https://github.com/airwindows/airwindows) |
| TAL-NoiseMaker 5 | synth virtual analógico | VST2, VST3, AAX, CLAP | freeware (as versões antigas eram GPL; a 5.x: termos não achados) | não | sim | **não** (termos atuais não verificados) | [tal-software.com](https://tal-software.com/products/tal-noisemaker), [KVR](https://www.kvraudio.com/product/tal-noisemaker-by-tal-software) |
| Valhalla Supermassive | reverb/delay | VST2, VST3, AAX (CLAP: nenhuma fonte confirma) | freeware | não | sim | **não** | [KVR](https://www.kvraudio.com/product/valhallasupermassive-by-valhalla-dsp/details), [MusicRadar](https://musicradar.com/news/valhalla-supermassive-could-be-the-best-free-reverbdelay-plugin-you-download-this-year) (página oficial deu 403) |
| LABS (Spitfire, agora Splice) | instrumentos sampleados | não verificado | grátis, com termos da Splice | **conta Splice e app próprio** | sim | **não** | [splice.com/instrument/labs-instrument](https://splice.com/instrument/labs-instrument) |
| Decent Sampler | tocador de bibliotecas sampleadas | VST, VST3, AAX (CLAP não listado) | freeware com EULA | **e-mail** para baixar | sim | **não** | [decentsamples.com](https://www.decentsamples.com/product/decent-sampler-plugin/) |
| MeldaProduction MFreeFXBundle | 30+ efeitos | não verificado nesta pesquisa | freeware (versão paga a €19 libera recursos) | instalador próprio da Melda | sim | **não** (página de licença deu 404) | [meldaproduction.com/MFreeFXBundle](https://www.meldaproduction.com/MFreeFXBundle) |
| TDR Nova | EQ dinâmico | VST2, VST3, AAX (CLAP não listado) | freeware | não (há o TDR Collector, opcional) | sim | **não** | [tokyodawn.net/tdr-nova](https://www.tokyodawn.net/tdr-nova/) |
| TDR Kotelnikov | compressor de bus | VST2, VST3, AAX | freeware | não | sim | **não** | [tokyodawn.net/tdr-kotelnikov](https://www.tokyodawn.net/tdr-kotelnikov/) |
| Analog Obsession | EQs, compressores, prés | VST3, AAX (e AU no Mac); sem CLAP | gratuito, doação no Patreon | baixa pelo Patreon, sem registro (segundo a imprensa) | sim | **não** (sem licença publicada) | [FAQ](https://analog-obsession.pages.dev/faq), [BPB](https://bedroomproducersblog.com/2020/02/23/analog-obsession-vst/) |
| LSP Plugins | dezenas de efeitos (EQ, comp, analisador) | o build oferece VST2, VST3, CLAP, LV2; binário de Windows: não verificado | LGPL-3.0 | não | sim | sim, com fonte e avisos (LGPL) | [lsp-plug.in](https://lsp-plug.in/?page=download) |
| CHOW Tape Model | fita | VST, VST3, CLAP, LV2, AU, AAX | GPL-3.0 | não | sim | sim, com fonte | [GitHub AnalogTapeModel](https://github.com/jatinchowdhury18/AnalogTapeModel) |
| Dragonfly Reverb 3.2.10 | 4 reverbs (hall, room, plate, reflexões) | VST2, VST3, CLAP, LV2 (KVR) | GPL-3.0 | não | sim | sim, com fonte | [GitHub dragonfly-reverb](https://github.com/michaelwillis/dragonfly-reverb), [KVR](https://www.kvraudio.com/product/dragonfly-reverb-by-dragonfly-reverb/details) |

**Na prática:** a LAB já pode usar todos os da tabela, porque todos têm VST3 no Windows (o LABS e o MFree: formato não verificado; a Melda e a Splice entregam VST3 há anos, mas não conferi hoje).
O plugin isolado em processo ajuda com os que travam (relatos de bugs no Vital e no Cardinal).

**Candidatos a empacotar** (licença permite e cobrem buracos da seção 3): Surge XT (synth), Dragonfly Reverb (reverb),
Airwindows Consolidated (cerca de 400 efeitos), CHOW Tape (fita), LSP (analisador e utilitários), OB-Xf.
Cada um aumenta o instalador e traz o dever de mandar o fonte. **Recomendação:** não empacotar agora. Linkar numa tela "plugins grátis recomendados" e deixar o usuário instalar.

### 4.3 Ainda NÃO dá para usar na LAB, e por quê

| Plugin | Por que não | O que resolveria |
|---|---|---|
| Helm (Matt Tytel) | Repositório arquivado em 08/02/2025; a página lista LV2, VST, AU e AAX, e o VST3 para Windows não é confirmado (fontes divergem) | Usar o Surge XT ou o Vital no lugar. Não verificado se há um .vst3 no instalador |
| Qualquer plugin só VST2 (muitos freewares antigos) | A LAB não hospeda VST2 e não há caminho legal (`docs/licencas.md` §4) | Um plugin ponte comercial, ou a versão VST3 do autor |
| ChowCentaur | Formatos listados: VST, AU, LV2 e app; VST3 não aparece na página | Conferir o release no chowdsp.com (não verificado) |
| Plugins só AU (Mac) | A LAB não tem build de Mac | Build de Mac no futuro (o JUCE hospeda AU) |
| Plugins só LV2 (muitos do Linux; o Cardinal "Mini") | A LAB não hospeda LV2 | Fora do plano (`docs/arquitetura.md`) |
| Plugins só CLAP (raros hoje) | **A LAB não hospeda CLAP** | O formato próprio sobre a API C do CLAP (MIT); esforço G |
| Recursos que só existem no CLAP de um plugin (modulação por nota, poli-modulação) | Mesmo motivo: o VST3 do mesmo plugin não tem | Idem |
| Plugins AAX | Formato exclusivo do Pro Tools | Nunca |

**Sobre o CLAP:** dos 19 da tabela 4.2, nenhum é só CLAP. Todos têm VST3. Então a falta do CLAP **não bloqueia** nenhum plugin grátis importante hoje.
O ganho do CLAP seria multithread do plugin, modulação por nota e menos bugs de VST3 em alguns plugins livres. Prioridade B até aparecer um plugin relevante só em CLAP.

## 5. Prioridades (top 10)

Ordem: valor para trap/funk/phonk/rap dividido pelo esforço.
Os itens já ordenados no `fl-x-whynot-2026-12.md` §3 (chop, forma da força, gravador sempre ligado, tercina, automação de BPM etc.) continuam valendo. A lista abaixo é o que esta pesquisa acrescenta, com o stutter repetido porque os dois concorrentes o têm.

1. **Tela "plugins grátis recomendados" (P, alto).**
   Uma lista com nome, para que serve, link oficial e licença (a tabela 4.2). Abre do navegador de plugins.
   Fecha o buraco de granular, amp, modular e synths extras sem escrever DSP. Zero risco de licença: só links.
2. **Efeito de stutter / tape stop / meia-velocidade em grade (feito, falta o merge).**
   FL (Gross Beat) e Ableton (Beat Repeat) têm. Já está no PR #20 (efeito Picote), aberto. Esta pesquisa só confirma que vale entrar.
3. **Vocoder nativo (M, alto para funk e phonk). Feito em 12/12 (branch extra-vocoder),** com portadora própria (nota,
   acorde ou ruído no tom do projeto) e, na branch extra-vocoder-sidechain, a portadora vinda de outra trilha (o synth
   pelo sidechain); veja `docs/mixagem.md`.
   Os dois concorrentes têm. Portador: o WHYNOT Synth pelo sidechain que já existe (`mixer.setInsertSidechain`). Bancos de filtro com o `Svf.h`.
4. **Auto pan / tremolo / gate rítmico no BPM (P, alto).**
   Um efeito só, com o LFO sincronizado que já existe no synth. Barato e muito usado em hats, pads e vozes.
5. **Afinador (P, médio).**
   O detector (`src/dsp/PitchDetect.cpp`) já existe. Falta a tela. Para quem grava violão, baixo ou canta.
6. **Analisador "só olhar": espectro, osciloscópio e correlação estéreo (P, médio).**
   Reaproveita `SpectrumTap.h` e o desenho do EQ. Ajuda a mixar o 808 contra o kick.
7. **Capture Automation (P-M, médio).**
   Guardar os movimentos de botão dos últimos minutos e transformar em automação, no molde do `record.captureMidi`.
8. **Separar só um trecho e "tirar a voz, juntar o resto" (P, médio).**
   Sobre o `StemDemucs` que já existe. O Ableton 12.4 e o FL 26.2 fizeram isso; para remix e para tirar a voz de um sample.
9. **Racks Multiband e Mid-Side para qualquer efeito (M, médio).**
   Saturar só o grave do 808, alargar só o lado. O Live 13 trouxe agora; o FL faz pelo Patcher.
10. **Sampler multi-zona (G, médio).**
    Vários samples mapeados por tecla e força num instrumento. Destrava bibliotecas de instrumento sampleado.
    Grande; só depois dos nove acima.

**Fora da lista, de propósito:** CLAP (nenhum plugin grátis relevante é só CLAP), Session View e Follow Actions (G, valor só ao vivo),
Ableton Link (M; vale quando houver pedido de tocar junto com celular ou outro app), granular, convolução, ARA 2, MPE, biblioteca na nuvem.

## 6. Lacunas

- Reddit e Gearspace não foram lidos (o outro documento já registrou que o Reddit bloqueia o agente). Vídeos também não.
- Páginas que falharam: Valhalla (403), licença da Melda (404), FAQ da GPL (429), MusicTech sobre o FL 2026 (403).
- Formatos **não verificados**: LABS, MFreeFX, binário de Windows do LSP, VST3 do Helm e do ChowCentaur, CLAP do Vital (só relatos de usuários).
- Licença do TAL-NoiseMaker 5 e do OB-Xd atual: não achei o texto.
- Os nomes de alguns plugins do FL marcados "não verificado" vieram da memória, não do manual.
- O estado da LAB foi lido no código e nos docs, sem abrir o app. Os esforços são estimativas.

## 7. Fontes

**Ableton**
- https://www.ableton.com/en/release-notes/live-12/
- https://www.ableton.com/en/blog/live-12-3-is-here/
- https://www.ableton.com/en/blog/live-12-4-is-out-now/
- https://www.ableton.com/en/live/compare-editions/
- https://www.ableton.com/live/all-new-features/
- https://musicradar.com/news/ableton-live-12-need-to-know
- https://www.synthtopia.com/content/2026/11/11/ableton-announces-live-13-adding-step-sequencing-ara-2-support-new-sound-design-tools/
- https://www.kvraudio.com/news/ableton-announces-live-12-3-with-stem-separation-and-splice-integration-64694
- https://github.com/Ableton/link

**FL Studio**
- https://sonicstate.com/news/2026/12/03/whats-new-in-fl-studio-262/
- https://forum.image-line.com/viewtopic.php?p=2086282
- https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/
- O resto do FL: as fontes do `docs/fl-x-whynot-2026-12.md`.

**Plugins e licenças**
- https://surge-synthesizer.github.io/ e https://github.com/surge-synthesizer/surge
- https://github.com/TheWaveWarden/odin2 e https://github.com/TheWaveWarden/odin2/blob/master/LICENSE
- https://github.com/asb2m10/dexed
- https://www.kvraudio.com/product/ob-xf-by-surge-synth-team
- https://bedroomproducersblog.com/2025/09/23/surge-synth-team-ob-xf/
- https://www.discodsp.com/obxd/
- https://vital.audio/
- https://bedroomproducersblog.com/2020/11/24/vital/
- https://forum.vital.audio/t/clap-version-issue/14118
- https://github.com/mtytel/helm
- https://www.kvraudio.com/product/helm-by-matt-tytel
- https://github.com/DISTRHO/Cardinal
- https://www.airwindows.com/consolidated/ e https://github.com/airwindows/airwindows
- https://tal-software.com/products/tal-noisemaker
- https://www.kvraudio.com/product/tal-noisemaker-by-tal-software
- https://www.kvraudio.com/product/valhallasupermassive-by-valhalla-dsp/details
- https://musicradar.com/news/valhalla-supermassive-could-be-the-best-free-reverbdelay-plugin-you-download-this-year
- https://splice.com/instrument/labs-instrument
- https://www.decentsamples.com/product/decent-sampler-plugin/
- https://www.meldaproduction.com/MFreeFXBundle
- https://www.tokyodawn.net/tdr-nova/
- https://www.tokyodawn.net/tdr-kotelnikov/
- https://analog-obsession.pages.dev/faq
- https://bedroomproducersblog.com/2020/02/23/analog-obsession-vst/
- https://lsp-plug.in/?page=download
- https://github.com/jatinchowdhury18/AnalogTapeModel
- https://github.com/jatinchowdhury18/KlonCentaur
- https://github.com/michaelwillis/dragonfly-reverb
- https://www.kvraudio.com/product/dragonfly-reverb-by-dragonfly-reverb/details
- https://www.gnu.org/licenses/gpl-faq.html (não carregou nesta sessão: erro 429)

**Hospedagem de CLAP no JUCE**
- https://forum.juce.com/t/fr-support-clap-for-plugins-host-client/51860
- https://github.com/spotify/pedalboard/issues/270
