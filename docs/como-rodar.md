# Como compilar e abrir a WHYNOT LAB

Estado: entrega 3.4 (acabamento), o fim da Fase 3. Testado no Windows 11 com VS 2022 Build Tools 17.14, CMake 4.4 e Ninja 1.13.

## 1. O que precisa estar instalado

| Ferramenta | Versão testada | Como instalar |
|---|---|---|
| Visual Studio 2022 Build Tools, workload "Desenvolvimento para desktop com C++" | 17.14 | `winget install --id Microsoft.VisualStudio.2022.BuildTools -e --override "--passive --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"` (o `--override` já escolhe o workload C++) |
| CMake | 4.4.4 | `winget install --id Kitware.CMake -e` |
| Ninja | 1.13.2 | `winget install --id Ninja-build.Ninja -e` |
| git | 2.55 | `winget install --id Git.Git -e` |

## 2. Baixar as dependências (uma vez)

Na pasta do projeto:

```
git submodule update --init external/tracktion_engine
git -C external/tracktion_engine config submodule.modules/juce.url https://github.com/juce-framework/JUCE.git
git -C external/tracktion_engine submodule update --init --depth 1
```

O segundo comando troca o endereço do JUCE de SSH para HTTPS, para não precisar de chave SSH do GitHub.

### 2c. O Tracktion aparece modificado no git status

A configuração do CMake aplica as correções de `cmake/TracktionPatches.cmake` direto nos arquivos do submódulo, então
o `git status` mostra ` M external/tracktion_engine`. Isso é esperado e não vai em commit nenhum (o submódulo continua
no mesmo commit). O `tools/portatil/trocar-codigo.ps1` ignora essa mudança ao ver se o repositório está limpo.

Para trocar o commit do Tracktion, desfaça as correções antes, senão o checkout novo pode parar no arquivo mudado:

```
git -C external/tracktion_engine checkout -- .
git submodule update --init external/tracktion_engine
```

Depois, configure de novo: se o trecho corrigido mudou no Tracktion novo, a configuração para e diz qual correção rever.

### 2b. MP3 e ASIO (opcional, fora do git)

O app compila sem estes dois. Sem o LAME, o Exportar MP3 explica que o build não tem MP3. Sem o ASIO SDK, a lista de drivers fica só com o WASAPI. Para ligar os dois, baixe das fontes oficiais e extraia em `external/` (essas pastas estão no `.gitignore`). No PowerShell, na pasta do projeto:

```
New-Item -ItemType Directory -Force external, $env:TEMP\wnl | Out-Null
curl.exe -L -o $env:TEMP\wnl\lame-3.100.tar.gz https://sourceforge.net/projects/lame/files/lame/3.100/lame-3.100.tar.gz/download
curl.exe -L -o $env:TEMP\wnl\asio.zip https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.4_2025-10-15.zip
Get-FileHash $env:TEMP\wnl\lame-3.100.tar.gz, $env:TEMP\wnl\asio.zip
tar -xzf $env:TEMP\wnl\lame-3.100.tar.gz -C external
Expand-Archive $env:TEMP\wnl\asio.zip $env:TEMP\wnl\asio
Move-Item $env:TEMP\wnl\asio\ASIOSDK external\asiosdk
```

Confira os hashes antes de extrair:

| Arquivo | sha256 |
|---|---|
| `lame-3.100.tar.gz` | `ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e` |
| `ASIO-SDK_2.3.4_2025-10-15.zip` | `d5ebf0c20dd2c5f43771fd0c1418f4b361bf52434ee670097cfa6b3a335e2eca` |

Tem de ficar `external\lame-3.100\include\lame.h` e `external\asiosdk\common\iasiodrv.h`. Depois, rode de novo o primeiro comando da seção 3 (o `cmake -S . -B build`). A mensagem do CMake diz se achou cada um, e o primeiro build depois disso é cheio (de 15 a 20 min). As licenças estão em `docs/licencas.md`: o LAME é LGPL e o ASIO SDK é usado pela GPLv3.

**Separar stems (06/12).** O motor é o demucs.cpp (MIT) com o Eigen (MPL-2.0), também em `external/` e fora do git. Sem eles o app compila igual, e o "Separar stems" explica que o build não tem o motor. Use o commit do Eigen que o demucs.cpp fixa (o 3.4.0 não compila com ele):

```powershell
git clone https://github.com/sevagh/demucs.cpp.git external\demucs.cpp
git -C external\demucs.cpp checkout 4edae49
git clone https://gitlab.com/libeigen/eigen.git external\eigen
git -C external\eigen checkout dd8c71e62852b2fe429edb6682ac91fd1c578a26
```

O modelo (84 MB) não vem no pacote: o app baixa na primeira separação, depois de perguntar, para `%APPDATA%\WHYNOT LAB\Modelos\ggml-model-htdemucs-4s-f16.bin`. Para gerar esse arquivo a partir dos pesos oficiais da Meta, veja `tools/stems/converter-pesos.py` (precisa do PyTorch). O motor sai compilado com AVX2; num processador sem AVX2, o app recusa a separação com uma mensagem.

## 3. Compilar

Abra o "x64 Native Tools Command Prompt for VS 2022" (ou rode `vcvars64.bat`) e, na pasta do projeto:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target whynot_test_plugins whynot_lab whynot_audio_tests whynot_dsp_tests -j 3
```

Os alvos `whynot_audio_tests` e `whynot_dsp_tests` são os testes do `ctest` (seção 10). O alvo `whynot_test_plugins` compila quatro plugins VST3 próprios em `build\test_plugins` (um efeito, um instrumento e dois quebrados de propósito), usados pelo autoteste. Para pular: `-DWHYNOT_BUILD_TEST_PLUGINS=OFF` no primeiro comando.

- O primeiro build leva de **15 a 20 minutos** nesta máquina com `-j 3`, porque compila o JUCE, o Tracktion, o LAME e o ASIO. Com a RAM apertada e `-j 2`, já levou 37 minutos. Os seguintes levam de segundos a poucos minutos.
- Use **no máximo 3 jobs** (`-j 3`). Com 7,6 GB de RAM a memória livre chega a zero no pico; feche o navegador antes do primeiro build. Se travar, use `-j 2`.

## 4. Abrir

```
build\whynot_lab_artefacts\Release\WHYNOT LAB.exe
```

Para abrir um projeto direto: `"WHYNOT LAB.exe" "C:\caminho\MeuBeat\MeuBeat.wnl"`.

O app abre com o **kit WHYNOT** já no channel rack: kick, clap, hat, open hat, 808 e Bell (um sino para melodias), todos sintetizados pelo próprio app. O 808 vem em mono com glide e com a raiz em Dó 2, e o Bell em Dó 5: a nota que aparece no piano roll é a que soa.

Em cima ficam as abas **Playlist (F5)**, **Channel rack (F6)** e **Piano roll (F7)**, uma por vez; o **mixer (F9)** fica embaixo. Em tela baixa (notebook), o mixer sai sozinho quando você abre o piano roll ou a playlist e volta quando você volta ao channel rack; F9 traz ele de volta a qualquer hora.

## 4b. Abrir no Mac

O app de Mac sai do GitHub Actions (`.github/workflows/mac.yml`), sem conta paga da Apple: um `.app` universal (Apple Silicon e Intel, macOS 11 ou mais novo) com assinatura ad hoc e sem notarização. Por isso o macOS bloqueia a primeira abertura, e você libera uma vez.

1. Baixe o `WHYNOT-LAB-mac.zip` (artifact do workflow **Mac**, ou o anexo da release) e dê duplo clique para descompactar.
2. Arraste o **WHYNOT LAB.app** para a pasta **Aplicativos**.
3. Abra o app. O macOS avisa que não pode verificar o desenvolvedor: clique em **OK** (ou **Concluído**).
4. Abra **Ajustes do Sistema > Privacidade e Segurança**, desça até **Segurança** e clique em **Abrir Mesmo Assim** ao lado do aviso do WHYNOT LAB. Confirme com a senha do Mac.
5. Abra o app de novo e clique em **Abrir**. Das próximas vezes ele abre direto.

No macOS 15 (Sequoia) ou mais novo, o atalho antigo, **botão direito > Abrir**, não libera mais: tem de ser pelo passo 4. O botão **Abrir Mesmo Assim** só aparece por cerca de uma hora depois da tentativa do passo 3.

Se o macOS disser que o app "está danificado" (acontece quando o zip foi baixado por alguns navegadores), rode no Terminal e abra de novo:

```
xattr -dr com.apple.quarantine "/Applications/WHYNOT LAB.app"
```

**WHYNOT Piano no Mac.** A biblioteca (uns 600 MB) não vem no zip. Copie a pasta dela (a que tem o `whynot-piano.json`) para `~/Library/WHYNOT LAB/Bibliotecas/` (no Finder: Ir > Ir para a Pasta, `~/Library`) e reabra o app.

Na primeira gravação, o macOS pergunta se a WHYNOT LAB pode usar o microfone: responda **OK**. Se negou sem querer, libere em Ajustes do Sistema > Privacidade e Segurança > Microfone.

**Plugins no Mac.** O app procura VST3 e AU. Os AU vêm do sistema sempre que uma pasta `Components` (`~/Library/Audio/Plug-Ins/Components` ou `/Library/Audio/Plug-Ins/Components`) estiver na lista de pastas, que já vem assim. Para não carregar AU, tire essas pastas da lista. Um AU atualizado não é aberto de novo pelo scan: bloqueie e desbloqueie para ler de novo.

**Separar stems no Mac.** O mesmo motor do Windows, sem exigir AVX2 (roda no chip da Apple e no Intel). O modelo (84 MB) é baixado na primeira separação, como no Windows.

O que ainda não existe no Mac: ASIO (no Mac o áudio é o Core Audio, sem nada a instalar), registro de queda com dump e o atualizador automático (baixe o zip novo e troque o app).

## 5. Primeiro beat

1. Clique nos passos para ligar; arraste para pintar; botão direito apaga.
   **Passos em tercina (07/12):** botão direito no nome do canal, **Grade dos passos**: 1/16, **1/16 tercina** (6 passos por tempo,
   o hi-hat de 3 do trap e do drill) ou **1/8 tercina** (3 por tempo). Cada linha tem a sua grade, na mesma largura das outras;
   os passos ligados vão para o tempo mais perto (Ctrl+Z volta). Pela IA: `steps.setResolution {channel, grid: "1/16"|"1/16t"|"1/8t"}`.
   No `.wnl`, a raia ganha `"grid": 160` ou `320` (sem o campo, 1/16).
   **Preencher e girar passos (10/12):** botão direito no nome do canal, **Preencher e girar passos**: **a cada 2, 3, 4 ou 8
   passos** (a linha fica só com esses passos ligados: o hat a cada 2, o kick a cada 4) e **girar um passo** para a direita ou
   para a esquerda (o que sai de um lado volta do outro, com força, roll, chance, tom e pan junto). Ctrl+Z volta. Vale na grade
   de tercina também. Pela IA: `steps.fill {channel, every, offset?, velocity?}` e `steps.shift {channel, by}` (by negativo = esquerda).
   **Rampa de força (11/12):** no mesmo submenu, **Crescendo na força** (40 a 127) e **Decrescendo** (127 a 40) mudam a força dos
   passos ligados em linha reta, na ordem da linha: o hat que cresce antes do drop. Os desligados não mudam. Pela IA:
   `steps.ramp {channel, from, to}` com qualquer força de 1 a 127.
   **Espelhar e inverter (11/12):** no mesmo submenu, **Espelhar** põe a linha de trás para frente (cada passo leva força,
   roll, chance, tom e pan junto) e **Inverter** liga os desligados e desliga os ligados (o contratempo do kick vira hat).
   Ctrl+Z volta. Pela IA: `steps.transform {channel, mode: "reverse" | "invert"}`.
2. **Ctrl + roda do mouse** sobre um passo muda a força (velocity); **Alt + roda** faz roll (2, 3, 4, 6 ou 8 batidas no passo).
   **Teste de carga (12/12):** o autoteste monta um projeto de 100 canais e 50 padrões (4600 passos, 3200 notas, 100
   blocos) e mede: montar, toJson, salvar, abrir com outro projeto aberto antes, os comandos do dia a dia (passo, nota,
   trocar de padrão, volume, duplicar canal, desfazer) com o motor, de onde vem o tempo de um comando, o channel rack e a
   playlist em 1920x1080 e a memória do processo depois de abrir e fechar o projeto 6 vezes (vazamento). Os números
   ficam na seção "Carga" do relatório. O autoteste falha se o normalise (que roda em todo comando) voltar a custar
   três quartos de uma foto do desfazer. Um comando que não muda nada não tira foto do desfazer, e a foto do antes sai
   da do comando anterior quando o projeto continua igual a ela (o relatório conta quantas vezes).
   As fotos escrevem de novo só o padrão que mudou: o texto dos outros sai do guardado, igual byte a byte (o relatório
   mostra quantos), e o relatório traz o tempo de cada etapa do motor reconciliando o projeto.
   O motor recebe o que mudou: mexer só no mixer (fader, pan, efeito) não reconcilia os canais.
   A carga do áudio: o render do SONG inteiro do projeto grande, pelo mesmo grafo do Tracktion que toca ao vivo, diz
   quanto de um núcleo ele pede em média (falha se passar de 50%). O autoteste roda sem placa de som; as falhas de
   buffer ao vivo aparecem no medidor de CPU do app (comando audio.performance) tocando o projeto com a placa.
   **O play que não toca nada (12/12):** apertou play e nada vai tocar? O pé da tela diz por quê e o que fazer: o padrão
   está vazio, os canais estão no mudo, ou o modo é SONG com a playlist vazia (aperte PAT ou arraste o padrão para a
   playlist).
   **Dicas para começar (12/12):** menu **Ajuda > Dicas para começar...**: as 8 coisas que mais confundem na primeira
   hora (PAT e SONG, não ouvir nada, o exemplo, o channel rack, o piano roll, o Ideias, o Ctrl+Z e o Checar a mix), uma
   linha cada. **Ajuda > Mostrar o "Comece aqui"** traz de volta o cartão da primeira vez, mesmo depois do "Não mostrar
   de novo".
   **Tour da primeira abertura (22/12):** na primeira vez que o app abre, 5 cartões curtos mostram o transporte, o
   trilho, o channel rack, a playlist e o "Comece aqui". **Pular o tour** ou Esc fecha de vez; **Ajuda > Tour rápido**
   mostra de novo.
   **Projetos de exemplo (12/12):** menu **Arquivo > Abrir exemplo**, Trap ou Funk: um beat de 4 compassos que já toca
   (bateria, 808 e melodia do WHYNOT Ideias, a partir do template do gênero, com o BPM e a mixagem dele). Aperte espaço
   para ouvir e mexa à vontade; o exemplo é sempre o mesmo. Abrir troca o projeto aberto (o app pergunta se quer salvar).
   **Checar a mix (12/12):** menu **Arquivo > Checar a mix (volume e mono)...**, antes de exportar: renderiza a música
   (a playlist no modo SONG, o padrão no PAT) e mostra numa janela o volume contra o alvo do streaming (-14 LUFS) e o
   mono, cada um com o que fazer. Pela IA: `project.checkMix {target?, song?}`, que dá as duas partes e o relatório
   em texto com um render só.
   **Checar o volume (12/12):** `project.checkLoudness {target?, song?}` renderiza a música como ela sai no export e mede
   o LUFS integrado, o trecho mais alto e o pico real, contra o alvo do streaming (-14 LUFS por padrão). Devolve o
   veredito (baixo, no alvo ou alto), quantos dB faltam ou sobram e o que fazer no limitador do master, em palavras de
   iniciante; avisa quando o pico passa de -1 dBTP. Não muda o projeto.
   **Checar o mono e a fase (12/12):** `project.checkMono {song?}` renderiza a música e mede a correlação entre os lados
   (-1 = fase invertida, 1 = mono), a do grave abaixo de 150 Hz e quanto o volume cai somando os lados (o celular, a
   caixa de som). Devolve ok e o que fazer: fase invertida, mais de 3 dB de queda em mono ou o grave aberto em estéreo
   (o 808 e o kick fora do centro). Não muda o projeto. Para ouvir em mono, use o botão Mono do master.
   **Cortar sobreposições (12/12):** no piano roll, menu **Editar > Cortar sobreposições**: a nota que passa do começo da
   seguinte termina nele, e as curtas ficam como estão (o legato esticaria todas). Limpa o 808 gravado ao vivo, uma nota
   por vez; as notas de um acorde vão juntas. Ctrl+Z desfaz. Pela IA: `pianoroll.transform {channel, op: "trim", ids?}`.
   **Embaralhar as teclas (12/12):** no piano roll, menu **Editar > Embaralhar as teclas**: as notas (ou as escolhidas)
   trocam de tecla entre si, ao acaso, sem sair do lugar no tempo. Num beat fatiado, cada tecla é uma fatia: é o flip
   do sample do trap e do funk, a cada clique uma ordem nova. Ctrl+Z desfaz. Pela IA:
   `pianoroll.transform {channel, op: "shuffle", ids?, seed?}`.
   **O 808 no ritmo do kick (12/12):** botão direito no canal do 808, **Notas no ritmo de outro canal** e escolha o kick:
   o 808 ganha uma nota em cada batida do kick (os passos ligados e as notas dele), cada uma até a próxima batida, com a
   força da batida. As notas que o 808 tinha no padrão são trocadas. Depois é só subir ou descer as notas no piano roll.
   Ctrl+Z desfaz. Pela IA: `pianoroll.followRhythm {channel, from, key?}`.
   **Sidechain em um clique (12/12):** botão direito no canal do 808, **Sidechain: abaixar quando outro canal toca** e
   escolha o kick (os canais com "kick" no nome vêm primeiro; **Leve** dá o discreto). O compressor de sidechain entra na
   trilha do mixer do 808, já disparado pela trilha do kick. Repetir troca a força do mesmo compressor, sem pôr outro.
   Os dois canais precisam de trilhas próprias no mixer (as que o app cria sozinho servem). Ctrl+Z desfaz. Pela IA:
   `mixer.duck {channel, source?, strength?}` (sem source, o canal com "kick" no nome; strength forte ou leve).
   **Humanizar a força dos passos (12/12):** botão direito no canal, **Preencher e girar passos > Humanizar a força**:
   cada passo ligado ganha ou perde até 20 de força, ao acaso, para o hat de trap não soar de máquina. Ctrl+Z desfaz. Pela
   IA: `steps.transform {channel, mode: "humanize", amount?, seed?}` (amount de 1 a 60; a mesma seed repete o resultado).
   **Vocoder, a voz robô do funk (12/12):** no mixer, efeito **Vocoder** (categoria Voz) na trilha da voz, preset
   **Robô do funk**: a voz fala numa nota no tom do projeto. **Coral de robôs** usa o acorde; **Sussurro**, ruído.
   Para a voz falar no som do synth: portadora **Outra trilha** e o sidechain do vocoder na trilha do synth.
   O **Volume automático** (ligado) deixa o robô no mesmo volume da voz que entra.
   Detalhes em `docs/mixagem.md`.
   **Auto pan e tremolo no BPM (12/12):** no mixer, efeito **Picote** na trilha do hat (ou do pad), preset **Hat que
   passeia** (vai de um lado ao outro a cada 1/2 compasso) ou **Tremolo em colcheia**. Modo, grade e profundidade ficam na
   janela do efeito; o movimento segue a música e só anda com ela tocando. Detalhes em `docs/mixagem.md`.
   **Filtro que segue (12/12):** no mixer, efeito **Filtro que segue** (categoria Cor). Preset **Auto-wah do funk** na
   guitarra ou no baixo: a palhetada abre o filtro. Preset **Kick fecha o 808** na trilha do 808, com o sidechain ligado na
   trilha do kick: cada batida fecha o agudo do 808, que reabre na soltura. O autoteste mede o corte subindo quase 3 oitavas
   com o som e o agudo de 2 kHz caindo 27 dB enquanto o kick bate.
   **Controlador de pico (12/12):** ponha o efeito **Controlador de pico** (categoria Controle) na trilha; para o kick
   mandar, ligue o sidechain dele na trilha do kick e escolha a fonte Sidechain. Depois, botão direito em qualquer knob de
   outro efeito da mesma trilha, **Ligar ao controlador de pico**: o knob passa a andar com o nível, do valor de agora até o
   máximo (Inverter troca o sentido). O autoteste prova no render: ligado ao corte de um filtro, o ruído alto sai mais de 3
   vezes mais brilhante que o baixo; desligado, os dois saem iguais.
   Um controlador não move outro controlador. As ligações chegam ao áudio por uma fila (20/12): a lista velha só sai da
   memória depois que o áudio pegou a nova, mesmo com muitas trocas seguidas.
   **Controlador de fórmula (20/12):** o mesmo, mas quem manda é uma conta, escrita no topo da janela do efeito (Enter
   aplica; a borda fica vermelha e a dica diz onde está o erro). `t` conta os tempos da música, `in` é o nível do som,
   `a`, `b` e `c` são os knobs. O autoteste prova no render que `floor(t/8)` no corte de um filtro deixa os 8 primeiros
   tempos escuros e o resto claro.
   **Sem zíper (21/12):** o autoteste renderiza um seno de 110 Hz com o pico e a fórmula `frac(t)` (que salta de 0 a -18 dB
   a cada tempo) no ganho do Estéreo, o filtro que segue e a forma no pan, e mede no WAV o maior salto entre duas amostras
   contra o de um seno limpo. O limite é 1,6 vezes; um degrau de 12 dB dá 52. Todos ficaram entre 1,00 e 1,27: os
   parâmetros já deslizam, e não precisou suavizar mais nada.
   **Orçamento de CPU (21/12):** o autoteste mede o custo de cada efeito sozinho e um projeto de 40 trilhas com EQ,
   compressor, saturador, filtro e Estéreo (8 com reverb, 8 com delay, limitador no master). A medida é o tempo de CPU da
   thread, e não o do relógio, para aguentar a máquina cheia de builds.
   - Metas, pelo limite do tempo real:
     - cada efeito abaixo de 5% de um núcleo;
     - as 40 trilhas numa thread só cabem num núcleo, e o bloco p99 termina antes do próximo;
     - no render do app, os efeitos não custam mais que o dobro do que custam sozinhos.
   - Medido com a CPU em 100%:
     - o efeito mais caro foi a afinação (1,3 a 2,4%);
     - as 40 trilhas, 44 a 74% de um núcleo, com o p99 de 2,7 a 4,5 ms num bloco de 5,33 ms;
     - no grafo, os efeitos custam 1,24 vez o que custam sozinhos.
   - O saturador é o efeito mais caro da cadeia, por causa da sobreamostragem de 4x. A tanh dele passou a ser uma
     aproximação própria (`fastTanh`, erro de no máximo 1e-7), uns 10% mais barata que a da biblioteca.
   **Nomes de nota (12/12):** no piano roll, botão direito numa tecla do teclado abre "Nome da tecla": escreva Kick, Caixa,
   Hat... O nome aparece no teclado e nas notas daquele canal (nome vazio volta ao Dó, Ré...) e vai no `.wnl`. Pela IA:
   `channel.setNoteName {channel, key, name}`.
   **Dobrar o padrão repetindo (12/12):** no menu do tamanho do padrão (canto direito do rack), **Dobrar, repetindo o que
   já tem**: o padrão fica com o dobro de passos e a segunda metade sai igual à primeira (passos com força e tudo, a grade
   de tercina e as notas do piano roll). É o loop de 1 compasso que vira 2 para variar o fim. Ctrl+Z desfaz. Pela IA:
   `pattern.setLength {steps, repeat: true}`.
   **Duplicar canal (12/12):** botão direito no nome do canal, **Duplicar canal (com os passos e as notas)**: a cópia
   ("Hat 2") fica logo abaixo, com o mesmo som, os passos e as notas em todos os padrões, e uma trilha de mixer própria
   com os mesmos efeitos. Para fazer a variação do hat ou dobrar o clap sem montar tudo de novo. Ctrl+Z desfaz. Pela IA:
   `channel.duplicate {channel, name?}`. Os blocos da playlist e as raias de automação do original não são copiados.
   **Filtrar canais (11/12):** a caixa com a lupa no rodapé, ao lado de "Adicionar canal", mostra só os canais com o texto
   no nome ("hat" acha Hat e Open hat). É só a tela: o projeto não muda, e Esc limpa. O rodapé diz quantos aparecem.
   **Passos mais ricos (26/10):** **Ctrl+Shift + roda** muda o tom do passo (semitons sobre a nota do canal). **Shift + botão direito**
   num passo abre o menu dele: **chance de tocar** (100% a 10%), **tom** e **pan** (só nos canais de sample). O passo mostra o tom
   em cima à esquerda, a chance em cima à direita e o pan num traço embaixo. Pela IA: `steps.set` com `chance`, `pitch` e `pan`.
   - **Atraso (10/12):** no mesmo menu, **Atraso (fora da grade)** tira o passo do tempo exato: **atrasado** (o hat ou o snare
     "atrás do tempo") ou **adiantado**, de 5% a 25% do passo (pela IA, de -50 a 50 com `steps.set shift`). O roll anda junto, e o
     passo mostra um traço na borda para onde andou. O passo 1 adiantado começa no começo do padrão. "Voltar ao padrão" zera o atraso.
   - **Ajuste fino (11/12):** no mesmo menu, **Ajuste fino do tom** sobe ou desce o passo de 5 a 50 cents (pela IA, de -100 a
     100 com `steps.set fine`): o hat um pouco mais agudo, o 808 que encaixa no tom. Vai pela curva de pitch da nota, como o
     pitch bend desenhado, então segue o alcance de bend do canal. "Voltar ao padrão" zera o ajuste.
   - **Mod (11/12):** no mesmo menu, **Mod (roda de mod, CC1)** põe a roda de mod do passo em 25 a 100% (pela IA, de 0 a
     100 com `steps.set mod`). Serve no WHYNOT Synth (a roda é uma fonte da matriz de modulação) e nos plugins que leem a
     roda, como o filtro ou o vibrato só naquele passo. Sai também no MIDI exportado. "Voltar ao padrão" zera o mod.
   - **Duração (11/12):** no mesmo menu, **Duração (gate)** faz a nota do passo durar 10 a 100% do passo (pela IA, de 1 a
     100 com `steps.set gate`): o baixo curto e seco, o pad que respira. **Automática** (0) é o de sempre: até o próximo
     passo, ou o one-shot. No roll, vale para cada golpe. "Voltar ao padrão" volta para automática.
   - **Chance:** cada volta do padrão sorteia o passo inteiro (o roll junto). O sorteio é fixo: o play, o WAV e o MIDI exportado
     saem iguais, e cada bloco da playlist sorteia do seu jeito (as duas metades de um bloco cortado, como o bloco inteiro). No PAT
     com o loop ligado, um padrão com chance toca 8 voltas antes de repetir o sorteio (o relógio conta até lá). No 808, o passo que
     não saiu não corta a nota anterior.
   - **Pan:** só no sampler (no synth e no VST3 o comando recusa). Cada nota leva o seu: no centro o som sai bit a bit igual.
   - **Passar para o piano roll** leva o tom; a chance e o pan ficam de fora (a nota do piano roll ainda não tem esses campos).
3. **Barra de espaço** toca e para. O padrão repete enquanto o loop (botão ao lado do metrônomo) estiver ligado.
4. Arraste o BPM para cima ou para baixo (Shift: ajuste fino), use a rodinha, ou dê duplo clique para digitar.
5. Arraste samples do Explorer para o channel rack para criar canais. Solte em cima do nome de um canal para trocar o sample dele. O app **acha a nota do sample** sozinho (808, baixo, melodia) e a barra de status mostra qual foi; bateria sem nota definida fica em C4 (60).
6. Clique na saída de um canal ("→ Kick") ou de uma trilha do mixer para mudar para onde o som vai.
   - **Redução de ganho**: numa trilha com compressor, limitador, de-esser, console ou multibanda, a barra laranja fina ao lado do medidor desce do alto e mostra quantos dB os efeitos estão abaixando agora (até 24 dB; a soma da cadeia, sem os efeitos em bypass). O gate fica de fora.
7. Botão direito no nome do canal: ajustes do sampler, renomear, trocar sample, **cortar a si mesmo** (nota nova corta a anterior, ligado no 808 e no open hat) e remover. **Duplo clique no nome** abre os ajustes do sampler (seção 5b).
8. **Ctrl+S** salva. O projeto vira uma pasta com o `.wnl`, a subpasta `samples/` (cópias dos samples) e `renders/`.
9. **Ctrl+R** abre o Exportar já em WAV (48 kHz, 24 bits), com a pasta `renders/` sugerida. Por padrão segue o transporte: em **PAT**, o padrão 4 vezes; em **SONG**, a playlist inteira. Veja a seção 7c.

**Tempo com a máquina carregada (22/12).** Com builds de outras sessões e a CPU em 100%, as checagens de tempo falhavam sem defeito nenhum:
- **Carga (100 canais):** o limite de cada comando, de salvar, abrir e atualizar a tela vale para o tempo de CPU da thread (`selftest/CpuClock.h`). O relógio da parede pode chegar a 5 vezes o limite, e continua pegando trava de verdade (espera por outra thread ou pelo disco). O render do SONG usa o menor entre a parede e a CPU do processo.
- **Fechar no meio da exportação:** o prazo é 10 s ou 3 vezes o tempo de fechar o mesmo app sem exportação, mais 2 s.
- **Deck:** o autoteste chama o callback ~10 vezes mais rápido que a placa. Agora ele espera a leitura ter 3 blocos prontos à frente (até 2 s) antes de cada bloco. A "diferença 0,61" na prévia vinha das faltas: na falta, o deck cala o resto do bloco e retoma do mesmo ponto (ao vivo, é o certo), e a saída escorrega contra o arquivo.
- **Orçamento de CPU:** o render do app com e sem efeitos é o melhor de 3 de cada lado (uma rodada só deu 2,09 vezes com builds no fundo, contra 1,24 com a máquina calma).
- **ctest:** a thread do log espera até 15 s pela linha, o filho do teste de crash tem 3 min, e a velocidade das tags é a melhor de 3 rodadas.

## 5b. Ajustes do sampler (afinação, envelope, queda de tom)

**Camadas por força** (bloco 4f, como os pads de uma bateria eletrônica): no painel do sampler, a linha de baixo, **+ Camada**, põe outro sample que toca quando a nota é mais forte (o kick suave e o kick forte). São até 3 camadas: a primeira começa na força 100, e um clique na camada escolhe a força mínima, troca o arquivo ou tira. Abaixo da primeira camada toca o sample do canal. As camadas usam a nota de raiz, a afinação, o envelope, o início e o laço do canal: servem para o mesmo som em outra força (o kick suave e o forte), não para outro instrumento. Cada canal do rack já é um pad: tem a trilha de mixer, os efeitos, o grupo de corte e o swing dele. Fatiar o canal tira as camadas (fatiado, cada tecla é uma fatia). Salvar com os samples copia as camadas para `samples/`. Pela IA: `channel.layers`, `channel.addLayer`, `channel.setLayer` e `channel.removeLayer`.

Duplo clique no nome de um canal do sampler (ou botão direito, "Ajustes do sampler") abre um cartão sobre o channel rack. Clique fora para fechar. Cada arrasto de knob é um passo de desfazer, e tudo vai para o `.wnl`.

| Controle | O que faz |
|---|---|
| **Raiz** + **Detectar** | Em que nota o sample soa. "Detectar" ouve o sample e acha a nota e os cents: um sample 30 cents acima toca afinado. Escolher a raiz à mão zera os cents |
| **Afinação** | Transpõe o canal em semitons, com fração (+0,50 st = 50 cents) |
| **Ataque, Decay, Sustain** | Envelope. Sustain 100% = sem decaimento. Sustain 0% com decay curto = o "decay" do 808: a nota some sozinha, mesmo segurada |
| **Queda** e **Tempo** | A nota começa tantos semitons acima e cai até ela (o "drop" do 808). Um slide não reinicia a queda |
| **Início** | Onde a leitura do sample começa: pula silêncio ou o ataque |
| **Corte** e **Resson.** (grupo FILTRO) | Filtro passa-baixa por nota, antes do mixer: abaixe o corte para escurecer o sample (um hat mais abafado, um 808 sem o estalo) e suba a ressonância para um pico no corte. Com 20 kHz e 0% o filtro sai do caminho e o som é bit a bit o de antes |
| **Alvo**, **Veloc.** e **Quant.** (grupo LFO) | Um movimento que vai e volta, recomeçando a cada nota (o slide continua): no **Tom** é o vibrato (até ±2 semitons), no **Volume** o tremolo, no **Corte** o "wobble" do filtro (até ±3 oitavas em volta do corte). De 0,05 a 20 Hz. Com quantidade 0 o som é bit a bit o de antes |
| **Tempo** (grupo LFO) | Prende o LFO ao andamento da música: uma volta a cada 1/16, 1/8, 1/4, 1/2, 1, 2 ou 4 compassos, e mudar o BPM leva o LFO junto (o wobble do dubstep em 1/8). Em **Livre (Hz)** vale a velocidade em Hz. Por enquanto segue o BPM do projeto, não as mudanças de andamento no meio da música |

Para a IA: `channel.setSampler {channel, rootKey?, rootCents?, tune?, attackMs?, decayMs?, sustain?, pitchDrop?, pitchDropMs?, start?, filterHz?, filterReso?, lfoTarget?, lfoHz?, lfoAmount?}` (`filterHz` de 20 a 20000 Hz, `filterReso` de 0 a 1; `lfoTarget` off, pitch, volume ou cutoff; `lfoSync` off, 1/16, 1/8, 1/4, 1/2, 1bar, 2bar ou 4bar) e `channel.detectRoot {channel, apply?}`. `channel.addSampler` e `channel.setSample` acham a nota sozinhos (`detectRoot: false` desliga; um `rootKey` dado vence).

## 6. Melodia e 808 com glide (piano roll)

1. Clique no nome de um canal no channel rack (ele fica destacado) e aperte **F7**. Também dá para clicar na miniatura de notas de um canal ou usar o menu do nome, "Abrir no piano roll". A lista no canto esquerdo do piano roll troca o canal.
2. **Desenhar (P)**: clique na grade cria uma nota com a duração e a força da última nota que você tocou; o mesmo arrasto já move a nota. Arraste a **borda direita** para mudar a duração. **Botão direito** apaga (arrastando, apaga várias).
3. **Pintar (B)**: arraste para encher de notas, uma a cada duração da última nota.
4. **Selecionar (E)**, ou **Ctrl+arraste** em qualquer ferramenta: caixa de seleção. Com notas selecionadas: **Delete** ou **Backspace** apaga, **Esc** limpa a seleção, **setas ↑↓** transpõem (Ctrl ou Shift: oitava), **setas ←→** andam um passo da grade, **Ctrl+A** seleciona tudo, **Shift+arraste** arrasta uma cópia.
5. **Grade**: passo, 1/2 e 1/3 de passo, tempo, compasso ou sem grade. Segure **Alt** enquanto arrasta para ignorar a grade.
6. **Glide do 808**: ligue **Slide** (ou aperte **S** sem nada selecionado) e desenhe a nota de destino. Ela desliza da nota que estava soando, e a curva branca mostra o caminho e o tempo do glide. Com notas selecionadas, **S** liga ou desliga o slide delas. O slide precisa do canal em **Mono**; se não estiver, o app liga e avisa na barra de status. **Glide** escolhe o tempo (0 a 600 ms). No mesmo menu, **Glide em toda nota ligada (porta)** dispensa o slide nota a nota: toda nota que encosta na anterior (ou entra antes de ela acabar) desliza, e depois de uma pausa a nota volta a atacar. A porta liga o Mono junto; o botão mostra "porta". Pela IA: `channel.setGlide {channel, porta: true}`.
7. **Força**: na faixa de baixo, arraste para cima ou para baixo sobre as hastes. Com seleção, só as notas selecionadas mudam.
8. **Tom**: tônica e escala do projeto. As linhas da grade seguem o teclado em qualquer escala: a da tecla preta escura e a da branca clara. A escala fica num fio na beira esquerda da grade: as notas dela marcadas e a tônica em laranja. As notas dos outros canais do padrão aparecem de fundo, em cinza.
9. Passos do channel rack aparecem no piano roll como notas e viram notas de verdade na primeira edição (um passo de desfazer só).
10. Clique no teclado à esquerda para ouvir a nota. **Roda** rola na vertical, **Shift+roda** na horizontal, **Ctrl+roda** dá zoom no tempo e **Alt+roda** muda a altura das linhas.
11. **Editar** (na barra do piano roll), como no FL. Vale nas notas selecionadas; sem seleção, em todas:
    - **Legato (Ctrl+L)**: cada nota vai até a próxima; as de um acorde vão juntas.
    - **Juntar (Ctrl+G)**: notas da mesma tecla que se encostam ou se cruzam viram uma.
    - **Mudo (Alt+M)** e **Tirar o mudo (Alt+Shift+M)**: a nota fica no piano roll, apagada, mas não toca nem sai no MIDI.
    - **Humanizar** (leve, médio ou forte): o tempo e a força mudam um pouco ao acaso.
    - **Strum** (leve, médio ou forte): nas notas que começam juntas, cada uma entra um pouco depois da de baixo, como um violão dedilhado; o fim fica no lugar.
    - **Arpejar os acordes** (07/12): escolha o modo (sobe, desce, sobe e desce, ao acaso) e a velocidade (1/8, 1/16, 1/16 tercina, 1/32), com 1 ou 2 oitavas. Cada acorde (notas que começam juntas) vira uma nota por vez até o fim da nota mais longa; nota solta e notas mudas ficam. Ctrl+Z volta o acorde. Pela IA: `pianoroll.transform` com `op: "arp"`, `mode`, `rate`, `octaves`, `gate` e `seed`.
    - **Quantizar com força** (10/12): puxa as notas para a grade de 1/16, 1/8 ou 1/16 tercina com 50 %, 75 % ou 100 % do caminho; com menos de 100 % o tempo aperta sem perder o balanço de quem tocou. "Início e fim" leva o fim das notas para a grade também. O **Alt+Q** continua encaixando o início de vez na grade da tela. Pela IA: `pianoroll.transform { op: "quantize", rate, amount, ends }`.
    - **Picotar** (1/8, 1/16, 1/16 tercina, 1/32, 1/32 tercina, e três "sumindo"): cada nota vira repetições da mesma tecla, do tamanho escolhido, até onde ela acabava. É o rolo de hi-hat do trap. Nas "sumindo", a força cai até 30 % na última. Nota menor que a repetição fica como está. Pela IA: `pianoroll.transform { op: "chop", rate, amount }`.
    - **Note repeat** (12/12; 1/8, 1/16, 1/16 tercina, 1/32, 1/32 tercina, 1/64, ou Tirar): como o Picotar, mas a nota fica inteira no piano roll, com um risco em cada golpe, e toca em golpes no rate escolhido. Esticar a nota estica o rolo; trocar o rate não refaz nada. Vai no `.wnl`. Pela IA: `pianoroll.transform { op: "repeat", rate }` (`rate: "off"` tira).
    - **Flam** (curto, médio ou largo): uma nota da mesma tecla, com 60 % da força, 20, 40 ou 80 ticks antes de cada nota (o "tchá" do snare e do clap). Nota no começo do padrão anda para frente para caber o flam. Pela IA: `op: "flam"`.
    - **Espelhar: a grave vira a aguda** e **Espelhar no tempo** (08/12): nas teclas, cada nota troca de lugar em torno do meio entre a mais grave e a mais aguda (nenhuma sai da faixa); no tempo, a frase toca de trás para frente no mesmo trecho. Pela IA: `op: "flip", axis: "keys" | "time"`. As curvas de pitch e mod da nota não viram junto no espelho do tempo.
    - **Meia velocidade** e **Dobro da velocidade** (12/12): o começo e a duração das notas (as escolhidas, ou todas) dobram ou caem pela metade a partir da primeira nota: o half-time do trap sem redesenhar a melodia. As curvas de pitch e mod esticam junto e o padrão cresce para caber. Pela IA: `op: "stretch", factor` de 0,25 a 4.
    - **Duração igual: todas as notas com** 1/32, 1/16, 1/8, 1/4 ou 1/2 (12/12): as notas escolhidas, ou todas, passam a durar isso, sem mudar o começo: o staccato do pluck, o 808 de um tempo. Pela IA: `op: "lengths", rate` (1/32, 1/16t, 1/16, 1/8t, 1/8, 1/4, 1/2 ou 1 compasso).
    - **Rarear: ficar com menos notas** (12/12): uma a cada 2, 3 ou 4 das notas escolhidas (ou de todas); as notas do mesmo começo, um acorde, contam como uma e saem ou ficam juntas. Para o hi-hat cheio demais ou o riff corrido. Pela IA: `op: "thin", every` (2 a 8) e `offset` (qual delas fica).
    - **Limitar a duas oitavas** (Dó2, Dó3 ou Dó4 até o Si duas oitavas acima): a nota fora da faixa muda de oitava até caber. Pela IA: `op: "limit", low, high` (a faixa precisa de pelo menos uma oitava).
    - **Gravar passo a passo**: com o som parado, cada nota que você toca no controlador MIDI ou no teclado-piano (Ctrl+T) entra no cursor laranja, com a força do toque e o tamanho da grade, e o cursor anda um passo. Teclas apertadas juntas viram acorde no mesmo passo. Começa no início do padrão; Ctrl+Z tira a última nota. Clique de novo no item para desligar. Pela IA: `pianoroll.stepRecord { on, channel, at, length }`.
    - **Forma da força** (subindo, descendo, onda em cada tempo, meio tempo ou compasso, e ao acaso): a força das notas segue a forma, a partir da nota mais forte, que fica como está. A onda de meio tempo no hi-hat de 1/16 dá o balanço forte-fraco. Feita de novo, dá o mesmo resultado (menos o ao acaso). Pela IA: `pianoroll.transform { op: "velocity", shape: "up" | "down" | "wave" | "random", amount, rate }`. **No pan também (12/12):** o mesmo menu tem as formas do pan (da esquerda para a direita, onda em cada tempo ou compasso, ao acaso), o hat que passeia de um lado para o outro nota a nota; toca no sampler. Pela IA, o mesmo comando com `lane: "pan"` (amount 1 = de -100 a 100).
    - **Capturar o que eu toquei agora (Capture MIDI)**: o app guarda o que você tocou no teclado-piano ou no controlador, mesmo sem gravar. A última frase (depois da última pausa de 2,5 s) vira notas do canal: tocada com o padrão rodando, cada nota fica onde caiu; parado, ela começa no início do padrão. Também é uma ação no editor de atalhos, sem tecla de fábrica. Comando: `record.captureMidi`.
    - **Gravador sempre ligado (07/12, o "audio logger")**: ligado, ele guarda os últimos 2 minutos da entrada escolhida para gravar (a mesma do `record.setInput`), mesmo sem apertar gravar. **Salvar o áudio que acabou de passar** põe os últimos 30 s num WAV na pasta de gravações, num canal de áudio novo e numa raia livre (Ctrl+Z volta). As duas são ações da paleta de comandos e do editor de atalhos, sem tecla de fábrica. Ele começa desligado e guarda só o que passou depois de ligado. Comandos: `record.setLogger {on, seconds}` e `record.captureAudio {seconds, at}`.
    - **Gravador do master (23/12)**: o que sai do master fica sempre na memória, os últimos 60 s, desde que o app abre. **Arquivo > Salvar os últimos 60 s do master (WAV)** grava um WAV de 24 bits na pasta de gravações, com o nome "Master" e a data. Serve para guardar o take bom que tocou sem ninguém apertar gravar. Não muda o projeto. Também é ação da paleta e do editor de atalhos, sem tecla de fábrica. A memória usa ~23 MB e, a 96 kHz, guarda ~30 s. Pela IA: `record.saveMaster {seconds}`.
    - **Levar para a escala**: cada nota fora do tom vai para a nota do tom mais perto.
    - **Encaixar na escala ao desenhar e mover**: desenhar, arrastar e as setas só caem em notas do tom.
    - **Carimbo de acorde**: escolha um acorde e cada clique do Desenhar põe o acorde inteiro, com o baixo na nota clicada. Os "da escala" usam as notas do tom (tríade, com 7ª, com 9ª); as formas fixas são maior, menor, quinta, sus2, sus4, 7ª e outras. **Esc** desliga. Enquanto o carimbo ou o encaixe estão ligados, um aviso fica no canto da grade.
    - **Virar acorde** (23/12): as notas que já estão viram acordes. Use o menu **Editar → Virar acorde** e escolha a forma: com notas selecionadas, vale para elas; sem seleção, para todas. Em cada começo, a nota mais grave é o baixo; as outras entram com a mesma duração e força, e uma tecla que já toca ali não se repete. Com o **carimbo ligado**, o **botão direito numa nota selecionada** transforma a seleção no acorde do carimbo; fora da seleção, o botão direito continua apagando. Pela IA: `pianoroll.transform` com `op: chord` e `shape`.
12. **Importar MIDI**: arraste um `.mid` tipo 0 ou 1 (pacote de acordes, melodia) para o piano roll, ou use Arquivo > Importar MIDI ou Editar > Importar MIDI no piano roll. Um cartão pergunta quais trilhas entram (todas ou uma; no tipo 0, uma por canal MIDI), se as notas trocam ou somam ao que o canal toca no padrão atual, e se começam no começo do padrão ou no compasso da agulha (no PAT, tocando ou pausado com Ctrl+Espaço). Enter importa e Esc cancela. Tom, força e duração vêm convertidos para 960 ticks por tempo; uma nota de força 0 no arquivo é o fim da nota anterior. Compassos vazios no começo do arquivo saem, o padrão cresce até 16 compassos, e o app avisa se o arquivo foi feito em outro BPM. Um Ctrl+Z desfaz tudo. Pela IA: `pianoroll.inspectMidi` lista as trilhas e `pianoroll.importMidi` aceita `track`, `replace` e `at`. O pitch bend e o mod wheel (CC1) do arquivo voltam como as curvas das notas (item 13).
    - **Exportar o MIDI só de um canal** (07/12): botão direito no nome do canal, no channel rack, > **Exportar o MIDI só deste canal...**. Sai um `.mid` com uma faixa só, a desse canal: o padrão atual no PAT, a música inteira no SONG (para mandar a melodia ou o 808 para outro produtor). Pela IA: `project.exportMidi` com `channels` (ids ou nomes); sem `channels`, todos os canais, como antes.
13. **Pitch bend e mod wheel na nota**: a faixa de baixo tem quatro abas, à esquerda, embaixo do teclado: **Força**, **Pitch**, **Mod** e **Pan** (12/12).
    - **Pitch**: desenhe a curva de cada nota, do começo ao fim dela. O meio da faixa é o tom da nota e as bordas são o alcance do instrumento (o número embaixo das abas, como ±2 st). O valor cai em semitons inteiros; com **Alt**, fica livre (em cents). Desenhar numa nota sem curva sai do tom dela e segura até onde o arrasto começou (clicar no fim da nota e puxar faz o bend só no fim). **Botão direito** apaga pontos (arrastando, apaga vários) e o **duplo clique** tira a curva da nota. Com notas selecionadas, só elas mudam.
    - **O alcance**: clique no ±2 st para trocar entre 2, 7, 12 e 24 semitons. No WHYNOT Synth é o parâmetro Pitch bend dele; no sampler e no WHYNOT Piano é o alcance do canal (eles também aceitam o RPN 0 de um MIDI que chega). Num instrumento VST3, deixe o mesmo valor que o plugin usa (o padrão dos plugins é 2).
    - **Mod**: a roda de modulação (CC1), de 0 embaixo até a roda toda em cima. O que ela faz depende do instrumento: no WHYNOT Synth, a fonte Mod wheel da matriz; no sampler e no WHYNOT Piano, um vibrato leve (5,5 Hz, até ±0,5 semitom com a roda toda).
    - O pitch wheel e o CC1 valem para o canal inteiro: quando duas notas soam juntas, manda a curva da que começou por último (num acorde que começa junto, a que tem curva). Toda nota manda o valor dela no começo, então a nota sem curva depois de um dive volta ao tom, inclusive na volta do loop; depois do fim de uma nota, o valor fica até a próxima (a cauda do release não pula de volta). Cortar uma nota leva a curva para o pedaço da direita; copiar e colar, esticar a seleção, juntar (Ctrl+G) e o strum levam a curva junto.
    - Tocar, renderizar e exportar mandam os mesmos eventos ao instrumento. Desde 27/10 o sampler e o WHYNOT Piano também dobram o tom: a leitura do sample acelera ou freia, numa rampa de 5 ms entre um valor e outro (sem clique), e a nota que começa já sai no valor dela. O glide do 808 continua o mesmo, e o bend soma por cima dele (o slide chega na nota mais o bend). No fatiador o bend muda o tom da fatia; no piano, o barulho do martelo (a zona que não segue a tecla) não dobra. Sem curva, o som é bit a bit o de antes.
    - **Pan** (12/12): o pan de cada nota, para espalhar o hi-hat e a percussão. O meio da faixa é o centro, em cima a esquerda e embaixo a direita; perto do meio encaixa no centro. Arraste por cima das notas (com seleção, só as selecionadas). Toca no **sampler** (como o pan do passo); num synth ou VST3 fica guardado e não toca, porque o pan do MIDI moveria o instrumento inteiro. Vai no `.wnl`. Pela IA: `pan` (-100 a 100) no `pianoroll.addNotes` e no `pianoroll.updateNotes`.
    - **Release da nota** (12/12): menu Editar → "Release da nota", de 20 ms a 4 s, ou "O do canal". É quanto a nota demora a sumir depois de solta, só nela: o 808 que segura a cauda numa nota e corta seco na outra. Toca no **sampler** que respeita o fim da nota (no one-shot o sample toca inteiro e o release não muda nada); num synth ou VST3 fica guardado e não toca. Vai no `.wnl`. Pela IA: `release` (ms, 5 a 5000, 0 = o do canal) nas notas, ou `pianoroll.transform { op: "release", ms }`.
    - Pela IA: `pianoroll.setNoteCurve` (`curve` "pitch" ou "mod", `points` [{ t, v }] desde o começo da nota, `unit` como nas notas) e `channel.setBendRange`. O `pianoroll.addNotes` e o `pianoroll.updateNotes` também aceitam `pitch` e `mod` em cada nota.

## 6b. WHYNOT Piano

1. No channel rack, **+** → "WHYNOT Piano". O canal novo toca um piano de cauda gravado (o Salamander Grand Piano, 8 camadas de força) e ganha a própria trilha de mixer.
2. **Duplo clique** no nome abre o piano roll. **Botão direito** troca o timbre: **Cauda** (o piano como foi gravado), **Suave** (mais escuro e macio, soltura mais longa) e **Lo-fi** (abafado, quase mono e saturado, sem o ruído do martelo).
3. A nota respeita a força e a duração: soltar a tecla toca a ressonância das cordas e o martelo voltando. O pedal (CC64) de um teclado MIDI segura as notas até soltar o pedal.
4. A biblioteca fica em `%APPDATA%\WHYNOT LAB\Bibliotecas\Salamander` (592 MB). Sem ela, o canal fica vermelho com o motivo. Para montar de novo a partir do arquivo original: `python -I tools\piano\salamander_para_whynot.py <pasta extraída> "%APPDATA%\WHYNOT LAB\Bibliotecas\Salamander"`.
5. Para a IA: `channel.addPiano`, `piano.setPreset`, `piano.listPresets` e `piano.status`. Os créditos estão em Arquivo → "Sobre a WHYNOT LAB".

## 6c. Tom do beat e dicas do 808

1. Ponha o beat (WAV ou MP3) na playlist ou num canal de áudio. Um sample de 8 s ou mais num sampler também conta. O app ouve os primeiros 2 min 30 s numa thread de fundo, sem travar a tela, e em cerca de 1 s a barra de status mostra, por exemplo, "Tom do beat: Lá menor (84%)". Abaixo de 50% ele diz "talvez".
2. **Usar no projeto** muda o tom do projeto, e o piano roll marca as notas da escala no fio da beira da grade. **Agora não** esconde o aviso. Com o mouse em cima do aviso aparecem as 3 alternativas e o relativo: Lá menor e Dó maior usam as mesmas notas, então a escala e as dicas servem para os dois. Se o tom do projeto já é o do beat, só aparece uma mensagem.
3. No piano roll, **Dicas do beat** liga e desliga as dicas. O botão só aparece com um beat analisado no projeto. Em cada compasso, a linha mais clara é a fundamental do acorde do beat, onde o 808 casa, e ela fica mais clara ainda de Dó 1 a Si 2. As linhas mais fracas são a terça e a quinta. O nome do acorde fica na régua, com "?" quando a confiança é menor que 50%.
4. O padrão conta a partir do primeiro bloco dele na playlist. Sem bloco, ele conta junto com o beat.
5. Os acordes por compasso usam o BPM do projeto: acerte o BPM para o do beat antes. É uma estimativa, só com tríades maiores e menores: confira de ouvido.
6. Para a IA: `audio.detectKey { channel | path, start?, wait? }` devolve o tom, a escala, a confiança, a afinação em cents, as alternativas, o relativo e `bars`, com o acorde, a fundamental e a confiança de cada compasso. O campo `setKey` da resposta vai direto no `project.setKey`.
7. Teste sem JUCE: `whynot_key_tests` mede a taxa de acerto em áudio sintético. `whynot_key_tests --wav <arquivo.wav> <bpm>` analisa um WAV seu.

## 7. Arranjar (playlist e modo song)

1. **F5** abre a playlist. "Clique coloca" mostra o que um clique na grade coloca: o padrão escolhido no transporte, ou o último bloco em que você clicou.
2. Clique numa raia para colocar o bloco, encaixado no compasso. Arraste para mover (inclusive para outra raia); arraste a **borda direita** para mudar a duração: um padrão mais longo que o bloco repete. **Shift+arraste** copia, **botão direito** apaga, **Delete** apaga o bloco selecionado.
3. Arraste arquivos de áudio do Explorer para a playlist: cada um vira um clipe com a forma de onda, num canal de áudio próprio (com trilha de mixer). No clipe de áudio as duas bordas aparam: a esquerda corta o começo do arquivo.
4. **Duplo clique** num bloco de padrão abre esse padrão no channel rack; num áudio, abre as **propriedades** dele (nome e cor, ganho, pan, tom e fina, fades com curva, inverter, mudo e travar; detalhes em `docs/voz-playlist.md`). Duplo clique no nome de uma raia renomeia.
5. **PAT / SONG** (no transporte, ou a tecla **L**): PAT toca o padrão atual em loop; SONG toca a playlist. Em SONG, o bloco que está tocando ganha uma marca laranja em cima.
6. **Marcadores** (intro, verso, refrão): botão direito na régua > Marcador aqui, ou **Alt+T** na agulha. Clique no marcador leva a agulha para ele; **duplo clique** seleciona o trecho até o próximo marcador (vira o loop e o trecho que o Exportar oferece); arraste para mover; botão direito renomeia ou apaga. **Alt+→ / Alt+←** pulam para o próximo e o anterior; **Shift+clique** num segundo marcador seleciona o trecho entre os dois, e **Ctrl+Shift+clique** faz o laço (SONG e loop ligados).
7. **Tap tempo**: clique no **TAP** do transporte no ritmo da música (4 vezes ou mais). O BPM segue as batidas; uma pausa de 2 s fecha a conta, e as batidas seguidas são um passo de desfazer só.
8. **Warp do loop**: solte um loop (até 32 s) na playlist, e ele entra no BPM do projeto sem mudar o tom, pelo BPM do nome do arquivo ("Loop 90bpm.wav") ou pela análise. Entre a metade e o dobro, vale o mais perto do projeto (um loop de 70 num projeto de 140 não estica). O beat inteiro continua acertando o BPM do projeto quando chega num projeto vazio. A setinha do bloco tem "Esticar para o BPM do projeto" e "Voltar ao tempo do arquivo". Comando: `audio.warpToProject`.
9. **Pegar o swing de um loop** (setinha do bloco de áudio): mede o atraso dos contratempos de um loop de bateria, já no tempo do projeto, e põe o mesmo swing nos canais com passos do padrão atual. Comando: `audio.extractGroove`.
10. **Reamostrar** (botão direito na régua): a música inteira, ou o trecho selecionado, com o mixer e o master, vira um áudio no compasso depois do fim, numa raia vazia, para picotar, inverter ou esticar. Comando: `project.resample`.
11. **Renderizar no lugar** (botão direito no nome do canal, no channel rack): o que o canal toca na música vira um WAV, num canal de áudio novo na primeira raia vazia da playlist, e o canal original fica mudo. A música soa igual, e a CPU folga.
   - **Com os efeitos da trilha**: o áudio já sai com os efeitos, o volume e o pan da trilha do mixer; ele vai para uma trilha nova e limpa, que segue para o mesmo lugar e manda os mesmos envios (o reverb do bus continua ao vivo). Sobra um compasso no fim para o reverb e o delay acabarem.
   - **Seco**: só o instrumento; o áudio sai pela mesma trilha, e os efeitos dela continuam ao vivo.
   - O canal precisa tocar na playlist (no SONG). Ctrl+Z desfaz tudo num passo. Comando: `channel.renderInPlace` (`effects`, `mute`).
12. **Organizar as raias**: o ponto à direita do nome da raia é o mudo (cheio toca, vazado está mudo). **Ctrl+clique** nele põe a raia em **solo**: com alguma raia em solo, só as em solo tocam, e as outras ficam apagadas, com "fora do solo". O mudo sempre vence. O botão direito no nome da raia tem a **cor** (uma faixa na beira, para achar a voz, a bateria, o 808), mover para cima e para baixo (os blocos vão junto), renomear e a entrada para gravar. O mudo e o solo valem para tocar e para exportar. Comandos: `playlist.setTrack` (`color`, `muted`, `solo`) e `playlist.moveTrack`.
13. **Um canal só por bloco** (montar o arranjo: a melodia entra sozinha, depois o kick...): um bloco de padrão pode tocar **só um canal** do padrão, sem clonar o padrão. Ele continua ligado ao padrão: editar o padrão muda o bloco.
   - **Setinha no cabeçalho do bloco de padrão** (o botão direito na grade apaga, como no FL): **Tocar só o canal** (a lista dos canais com notas ou passos no padrão, e "Todos os canais" para voltar) e **Separar por canal**, que troca o bloco por um para cada canal, um embaixo do outro, nas primeiras raias livres naquele trecho (cria raias se faltar; não pisa nos blocos que já estão lá). Depois é só apagar, mover ou aparar o bloco de cada canal. Com vários blocos de padrão selecionados, vale para todos, num Ctrl+Z só.
   - O bloco de um canal mostra **"Canal · Padrão"** (o canal primeiro, para continuar visível num bloco curto), a pílula com a cor do canal e a miniatura só dele. Copiar, colar, duplicar, cortar e o carimbo (clicar num bloco e depois na grade) levam o canal junto.
   - **No channel rack**, botão direito no nome do canal > **Pôr na playlist (só este canal)**: um bloco do padrão atual só com esse canal, na agulha (ou no começo do trecho selecionado), na primeira raia livre.
   - Apagar o canal no rack tira os blocos que só tocavam ele (Ctrl+Z traz o canal e os blocos). O export WAV, MIDI e os stems seguem o que cada bloco toca. "Separar por canal" também é uma ação sem tecla no editor de atalhos (grupo Playlist).
   - Comandos: `playlist.addItem` e `playlist.updateItem` com `channel` (`""` volta a tocar todos) e `playlist.splitByChannel` (`item`).

### Áudio para MIDI (bloco 4e)

Na setinha do cabeçalho de um bloco de áudio da playlist, **Virar MIDI**:
- **Bateria**: o beatbox do MC (ou um loop de bateria) vira um padrão novo no kit: cada batida ganha o papel pelo timbre (o grave é o kick, o agudo e curto é o chimbal, o resto é a caixa, ou a palma se o rack não tiver caixa), encaixada no 1/16 do BPM do projeto, com a força da batida.
- **Melodia**: uma voz ou um instrumento só (sem a bateria por baixo) vira notas no piano roll do primeiro synth ou plugin do rack (ou do 808), encaixadas no 1/16.
- O áudio fica como estava, e o padrão novo fica escolhido (Ctrl+Z desfaz). Pela IA: `audio.toMidi` (com `item` ou `path`, `mode` drums ou melody, `channel` e `quantize`).

## 7b. Plugins VST3

1. **F8** (ou "Plugins" no trilho da esquerda) abre o navegador de plugins.
2. **Pastas**: por padrão, `C:\Program Files\Common Files\VST3`, onde os instaladores colocam os VST3. "Adicionar pasta..." inclui outra (um plugin portátil, por exemplo).
3. **Escanear**: cada arquivo `.vst3` novo ou alterado é aberto num **processo separado**, com limite de 30 s. Plugin que trava ou derruba esse processo vai para **Bloqueados**, com o motivo, e o app continua de pé. Arquivo que não mudou vem do cache e não é aberto de novo.
4. **Instrumento**: arraste do navegador para o channel rack, ou dê duplo clique nele. O canal novo ganha uma trilha de mixer, como os samples. Passos e piano roll tocam o instrumento normalmente.
5. **Duplo clique no nome** de um canal VST3 abre a janela do plugin. Renomear passa para o menu do botão direito.
6. **Estado**: o que você ajusta no plugin vai para o `.wnl` ao salvar (e para o WAV ao exportar). Mexer num plugin conta como alteração não salva. O estado do plugin não entra no desfazer (Ctrl+Z), como no FL.
7. **Plugin que falta**: um projeto aberto num PC sem o plugin abre normalmente. O canal fica marcado em vermelho, e a dica diz qual plugin falta. Instale ou escaneie e o canal volta a tocar, sem reabrir o projeto.
8. **Se um plugin derrubar o app**: na próxima abertura ele vem bloqueado e a barra de status avisa. Para tentar de novo: Plugins, Bloqueados, "Desbloquear e escanear de novo".
9. **Efeitos VST3** vão nos inserts do mixer: no painel de inserts da trilha, "Adicionar efeito", seção "Plugins VST3", ou arraste o efeito do navegador para um slot. "Abrir" mostra a janela do plugin; o bypass e a ordem funcionam como nos efeitos nativos, e o estado do plugin também vai para o `.wnl`.

Para testar sem instalar nada no Windows, o Surge XT tem uma versão portátil oficial (`surge-xt-win64-…-portable-install.zip`, em github.com/surge-synthesizer/releases-xt). Extraia numa pasta e adicione essa pasta em Pastas.

**Voz pronta (12/12):** o botão **Gravar voz** cria a trilha "Voz" já com a cadeia de voz do estilo de mixagem do projeto
(o aplicado no master; sem nenhum, a de trap): a primeira gravação já sai com EQ, compressor e de-esser. Detalhes em
`docs/gravacao.md`; pela IA, `record.voice {chain: false}` cria a trilha crua.

## 7c. Exportar: WAV, MP3, MIDI e stems

Um diálogo só, como o render do FL. **Ctrl+R** abre em WAV, **Ctrl+Shift+R** em MP3 e **Ctrl+Shift+M** em MIDI; o menu Arquivo tem os quatro.

| Formato | O que sai |
|---|---|
| WAV | 48 kHz / 24 bits, com os efeitos do mixer e do master |
| FLAC | O mesmo som do WAV, sem perdas, num arquivo menor: 44,1, 48 ou 96 kHz, 16 bits (com dither) ou 24 bits (o "32 float" vira 24, o máximo do FLAC). Pela IA: `project.exportFlac {path, what?, loops?, sampleRate?, bitDepth?, background?}` |
| OGG | OGG Vorbis, com perda como o MP3, mas o formato aberto dos jogos e da web: qualidade de cerca de 128, 192, 256 ou 320 kbps e 44,1 a 96 kHz. Pela IA: `project.exportOgg {path, what?, loops?, sampleRate?, quality?, background?}` (`quality` de 0 a 10, padrão 6) |
| MP3 | 44,1 kHz, codificado com o LAME: 128, 192, 256 ou 320 kbps (padrão 320), ou taxa variável (VBR V0). Leva o título do projeto na tag e toca sem silêncio a mais no começo nos players que leem o quadro do LAME |
| MIDI | Uma faixa por canal, com o nome do canal, mais o andamento e o compasso. As notas saem como o motor toca: passos viram notas, o padrão repete e o mono/slide do 808 vale. O glide do 808 sai como uma nota só com pitch bend (não mais notas sobrepostas), e as curvas de pitch e mod desenhadas saem como pitch wheel e CC1; com bend maior que 2 semitons, a faixa começa com o alcance (RPN 0). Canais de áudio ficam de fora |
| Stems | Um WAV por trilha do mixer, escolhendo quais. Vêm marcadas as que recebem som de um canal que toca. Cada stem é a saída da própria trilha, como no FL: o envio para o bus de reverb sai no stem do bus, não no da trilha. Por padrão os efeitos do master ficam de fora (volume e pan do master continuam), como nos stems para mixar ou masterizar em outro lugar. Assim, somando os stems de trilhas paralelas, dá a mixagem sem a cadeia do master. A caixa "Com os efeitos do master" (ou `masterChain: true` no comando) passa cada stem pela cadeia do master, sozinho |

**Tag de produtor no MP3** (item 31, 07/12): na aba MP3, a linha "Tag" liga a sua tag (WAV ou MP3, até 30 s), a cada 2, 4, 8 ou 16 compassos e no volume escolhido. Ela entra no começo do MP3 e volta a cada N compassos (pelo BPM e pela fórmula de compasso do projeto), para mandar o beat a cliente sem risco de roubo. Fica guardada no projeto (.wnl) e tem desfazer. Ligada e sem o arquivo, o MP3 é recusado, para o beat nunca sair sem a proteção sem você saber. O WAV sai sempre limpo. Pelos comandos: `project.setProducerTag` (`on`, `path`, `everyBars`, `gainDb`) e `project.producerTag`. A tag do pacote "Para vender" continua a dela, em segundos.

"O que sai" escolhe entre **Padrão atual** (repetido 1, 2, 4, 8 ou 16 vezes) e **Música inteira** (a playlist até o fim do último bloco).

**Para vender** (a quinta aba, bloco 2 de 23/10) monta o pacote de quem vende beat numa ação só, em segundo plano. Escolha a pasta, e o app cria dentro dela uma pasta com o nome do beat, o BPM e o tom ("Noite 140bpm Cm"):
- o **WAV limpo**, 44,1 kHz / 24 bits, a música inteira, sem tag;
- o **MP3 com a tag**, 320 kbps: a sua tag de produtor (WAV ou MP3, até 30 s) toca logo no começo e depois a cada 15, 20, 30, 45 ou 60 s. A tag escolhida fica guardada para as próximas vezes ("Sem tag" tira);
- os **stems**, se marcados: um WAV por trilha do mixer que recebe som, na subpasta Stems;
- o **zip** da pasta, ao lado dela, pronto para mandar ao comprador.

Pelos comandos: `project.exportPack` (pasta, `wav`, `mp3`, `stems`, `zip`, `tag`, `tagEvery`, `tagGainDb`) e `export.setProducerTag` / `export.producerTag`.

## 7d. Navegador de sons (Alt+F8)

**Alt+F8**, ou "Sons" no trilho, abre o navegador no lugar do de plugins. As pastas:
- o Kit WHYNOT;
- a sua **Biblioteca**, em `Músicas\WHYNOT LAB\Biblioteca`, onde você põe drum kits, loops e one-shots;
- as pastas que você adicionar.

Como usar:
- **Clique** num som: ouve a prévia, por cima da música (as setas também).
- **Arquivos MIDI** (.mid e .midi, 12/12) aparecem nas pastas com o ícone de nota. Clicar toca as notas num timbre
  simples, no andamento do arquivo, para ouvir a ideia antes de usar. Enter, duplo clique ou "Abrir num canal synth novo"
  (botão direito) cria um canal synth com o nome do arquivo e as notas no piano roll (um Ctrl+Z desfaz). A busca do
  navegador continua só com áudio.
- **Duplo clique** ou **Enter**: cria um canal.
- **Arraste** para o channel rack: cria um canal, ou troca o sample se soltar no nome de um canal.
- **Arraste** para a playlist: vira um clipe de áudio na raia e na posição soltas.
- A **busca** procura em todas as pastas.
- **BPM e tom**: cada som mostra o andamento e o tom ("120 BPM · Lá menor"), ou a nota de um one-shot (o 808 em "Fá"). Vêm do nome do arquivo ("Loop Am 140bpm", "C#min", "F minor", "Lá menor"), e, sem nome, da leitura do áudio em segundo plano. Um loop curto é repetido até dar o andamento, e o tamanho dele precisa fechar em tempos inteiros. Bateria de um toque só (kick, caixa, prato) não ganha nota. A dica da linha diz de onde veio cada um. No nome, a forma por extenso vence ("Loop Em Lá Menor" é Lá menor), e "AM" só vale num nome todo em maiúsculas ("LOOP_AM_120", Lá menor); "FM" e "GM" não são tom. A leitura fica guardada em `sons-analise.json`, na pasta de dados, e um arquivo que não mudou não é lido de novo. Um arquivo que só está na nuvem (o OneDrive com "Arquivos sob demanda") não é lido, porque abrir baixaria o arquivo: baixe a pasta antes, se quiser o BPM e o tom dele.
- **Filtro** (a nota musical no cabeçalho): mostra, de todas as pastas, só os sons com **as mesmas notas do projeto** (o mesmo tom ou o relativo; num modo, os tons dele: Ré dórico aceita Dó maior e Lá menor; e o one-shot cuja nota está na escala) ou que **combinam** (também os vizinhos, uma quinta acima e abaixo). O menu diz quais tons entram em cada um; com o **BPM perto do projeto** (4% para mais ou para menos, ou a metade e o dobro); e só **loops** ou só **one-shots**. Os sons ainda não lidos entram na fila e aparecem quando a leitura disser que combinam. A busca continua valendo junto. Pela IA: `browser.info` e `browser.find`.
- **Sons parecidos** (botão direito num som > Sons parecidos com este, 08/12): a lista mostra os sons das pastas do navegador mais parecidos com ele, o mais parecido primeiro. A comparação usa uma "impressão" dos primeiros 3 s, lida junto com o BPM e o tom: o envelope (o ataque e a queda), a energia em 8 bandas e o brilho. Soma com a busca e os outros filtros; "Tirar os filtros" volta ao normal. Pela IA: `browser.find { similarTo: "<caminho>" }`, com a `distance` de cada som. Na primeira abertura depois desta versão, os sons já lidos são lidos de novo uma vez, para ganhar a impressão.
- **Arranjos** (seletor no topo da playlist, 08/12): versões da mesma música (a curta, a estendida, a do clipe) com os mesmos padrões, canais, mixer e automação. Cada arranjo tem a própria playlist e os próprios marcadores. No seletor: trocar, "Novo arranjo" (playlist vazia, as mesmas raias), "Duplicar este arranjo", renomear e apagar. Desfazer volta cada passo. Pela IA: `arrangement.list`, `arrangement.add { name, clone }`, `arrangement.select { index | name }`, `arrangement.rename { index, to }`, `arrangement.delete { index | name }`.
- **Plugin na frente** (09/12): na faixa de cima da janela de um plugin, "Na frente" deixa a janela por cima do app enquanto você mexe na playlist ou no piano roll. A escolha vale para as próximas janelas. Pela IA: `plugin.setOnTop { on }`.
- **Nome do acorde ao vivo** (10/12): segurando três notas ou mais (no teclado do computador ou no controlador MIDI), o visor do transporte mostra o nome do acorde ("Am7", "C/E") no lugar da POSIÇÃO. Soltou, a posição volta.
- **Solo de um efeito** (10/12): botão direito num efeito do mixer → "Solo (ouvir só este efeito da trilha)". Os outros efeitos daquela trilha calam (aparecem apagados) e o do solo ganha um "S". De novo no mesmo item tira o solo. Não muda o projeto nem o export. Pela IA: `mixer.soloInsert { track, insert, on }`.
- **Curva de ganho no bloco de áudio** (10/12): pontos de volume dentro de um bloco de áudio (abaixar uma respiração, subir uma palavra), sem abrir a automação. Pela IA: `audio.setGainCurve { item, points: [{ ms, db }] }`, com ms desde o começo do bloco e dB de -60 a +6. A linha aparece laranja sobre a onda; botão direito no bloco → "Tirar a curva de ganho".
  - Com o mouse: na setinha do bloco, "Curva de ganho" cria a linha reta em 0 dB. Clique na linha laranja põe um ponto, arrastar move (para baixo abaixa), duplo clique ou botão direito num ponto apaga. Ctrl+Z desfaz.
- **Quantizar áudio** (10/12): botão direito num bloco de áudio → "Quantizar nas batidas (grade de 1/16)". O bloco vira um pedaço por batida e cada batida vai para a linha da grade mais perto; o pedaço de antes estica até a seguinte. Ctrl+Z volta o bloco inteiro. Pela IA: `audio.quantize { item, grid: "1/4" | "1/8" | "1/16" | "1/32", strength: 0-100 }`.
- **Tirar o estouro** (declip, 12/12): botão direito num bloco de áudio → "Tirar o estouro (picos chapados da voz)". Os picos que ficaram chapados no teto (a voz gravada com o ganho no talo) são redesenhados numa curva que segue a onda de antes e de depois, num WAV ao lado do original ("Voz_sem-clip.wav"), e o bloco passa a tocar ele. O volume desce o necessário para o pico novo caber onde estava o antigo. O original não muda; Ctrl+Z volta a ele. Só conserta estouro digital (o teto chapado); a distorção do pré da placa ou do microfone não sai. Pela IA: `audio.declip { item }`.
- **Tirar o eco do quarto** (deverb, 12/12): botão direito num bloco de áudio → "Tirar o eco do quarto (voz gravada em casa)". A cauda do quarto (o eco que fica soando depois de cada frase) cai num WAV ao lado do original ("Voz_sem-eco.wav"); o som direto e as primeiras reflexões, até 50 ms, ficam. O bloco passa a tocar o arquivo novo; o original não muda e o Ctrl+Z volta a ele. O padrão é 70 de força para um eco de 0,6 s. O ganho é alisado entre faixas vizinhas e não desce de -14 dB, para não deixar a voz com som de "água" (o ruído musical, medido no autoteste) mesmo na força 100. Pela IA: `audio.deverb { item, amount: 0-100, room: 0,2-2 s }`.
- **Comping de MIDI** (10/12): grave notas com o loop ligado; cada volta vira um take (o padrão soma todas, como antes). No piano roll, Editar → "Voltas gravadas em loop (comping)" troca o padrão por outra volta. Por compasso, pela IA: `pianoroll.compTake { take: 2, fromBar: 3, toBar: 4 }`; `pianoroll.loopTakes` lista as voltas.

## 7d2. Projetos (F11): ouvir sem abrir

**F11**, ou "Projetos" no trilho, mostra os seus projetos: os da pasta `Músicas\WHYNOT LAB` e os que você abriu ou salvou por último.
Só o projeto aberto fica carregado no motor. Os outros você ouve pela **prévia**, um FLAC que fica em `preview\<nome>.flac`, na pasta de cada projeto.

- **Ctrl+S** renderiza a prévia em segundo plano. Dar play na música pausa o render, que volta quando ela para.
- **Renderizar** faz a prévia do projeto escolhido; **Pendentes** faz a de todos os que não têm prévia ou estão desatualizados.
- O **▶** da linha toca a prévia no deck que soa, embaixo. **Shift+▶** põe no outro deck, alinhado com o que toca.
- **A/B:** os dois decks andam juntos e a troca (**Tab**, ou o A | B) é só de volume, em 20 ms.
  - **Igualar volume** (ligado) deixa os dois no mesmo LUFS: o mais alto desce até o outro, e a raia mostra quanto.
  - **Mesmo compasso** (o padrão) põe o outro deck no mesmo compasso, pelo BPM de cada projeto. Também há **Mesmo segundo** e **Livre**.
  - **Loop** repete 1, 2, 4, 8 ou 16 compassos a partir de onde está, nos dois decks.
  - **Referência** carrega no B uma música de fora (WAV, MP3, FLAC); o LUFS dela é medido ao carregar.
- Clique na onda de um deck para ir a um ponto (o outro vai junto); clique na letra para ouvir aquele deck.
- **Organizar:** a estrela da linha marca o favorito. O botão direito numa linha dá a cor, o status (Ideia, Em produção,
  Mix, Pronto) e as tags. Isso fica no `biblioteca.json` da pasta de dados, não no projeto.
- **Barra lateral:** Todos, Recentes, Favoritos, cada status, cada tag e as pastas. "Adicionar pasta" põe outra pasta na
  varredura (botão direito tira).
- **Busca:** texto livre (nome e tags) e `bpm:140-150` (acha também 70-75, o meio-tempo), `tom:Am`, `tag:sombrio`,
  `status:mix` e `fav`. As palavras se somam. Esc limpa.
- **Versões:** `Beat`, `Beat_2` e `Beat_3` da mesma pasta ficam numa linha só, com a mais nova em cima; a seta abre a pilha.
- **Combos:** listas com ordem (um show, um álbum, as faixas para um cliente). "Novo combo" na barra lateral; arraste uma
  linha da lista para o combo, ou use o botão direito → Adicionar ao combo. Na vista do combo, o botão direito numa linha dá
  a nota, Subir, Descer, "Seguir a versão mais nova" (o item toca sempre o `_N` mais novo) e Tirar do combo.
  O botão direito no combo, na barra lateral, toca em sequência (o item sem prévia é pulado), renomeia ou apaga (vai para a
  lixeira). Cada combo é um arquivo `combos\<nome>.wnlcombo` na pasta de dados; uma referência externa também pode entrar.
- **Importar de outro projeto:** botão direito numa linha → "Importar daqui...". Marque os padrões (cada um mostra os
  canais que tocam nele) e escolha: trazer as trilhas do mixer com os efeitos (desligado, só o volume e o pan) e levar as
  notas para o tom do projeto aberto. Os padrões e os canais entram com ids novos; o que já existe ganha "(de X)"; os
  samples apontam para o outro projeto até o próximo Ctrl+S, que os copia para a pasta deste. Ctrl+Z desfaz tudo de uma vez.
  A automação e a playlist do outro projeto não vêm.
- **Duplo clique** ou **Enter** abre o projeto (pergunta se salva o atual).
- A coluna Prévia diz: Pronta, Desatualizada (o projeto mudou depois dela), Sem prévia, Na fila, a porcentagem do render ou Falhou.

Pela IA ou pelo terminal: `library.list`, `library.refresh`, `library.renderPreview`, `library.renderPending`, `library.play`, `library.pause`, `library.stop`, `library.seek`, `library.deck`, `library.loadDeck`, `library.setActive`, `library.switchDeck`, `library.setSync`, `library.matchLoudness`, `library.loop`, `library.setMeta`, `library.search`, `library.toggleVersions`, `library.addFolder`, `library.removeFolder`, `library.combos`, `library.comboCreate`, `library.comboRename`, `library.comboDelete`, `library.comboAdd`, `library.comboRemove`, `library.comboMove`, `library.comboNote`, `library.comboLatest`, `library.comboPlay` e `project.importFrom` (este muda o projeto aberto e vira um passo de desfazer).

## 7e. Controlador MIDI e teclado do computador

- **Controlador**: em **F10** (Áudio e MIDI), seção "Controladores MIDI", ligue a entrada. O controlador toca o canal escolhido no channel rack (clique no nome do canal para escolher), como no FL. Conectou depois de abrir? Clique em "Procurar de novo".
- **Knobs e faders do controlador (MIDI learn)**: botão direito no fader ou no pan de uma trilha do mixer, num knob da janela de um efeito ou num macro do rack → **Aprender do controlador MIDI** → mexa o knob ou fader do controlador (em até 20 s; o pé da janela avisa). Pronto: ele move aquele controle, e uma mexida inteira é um passo de desfazer. Cada knob do controlador move um controle só, e cada controle tem um knob só: aprender de novo troca. **Esquecer o controlador** desfaz a ligação. As ligações ficam no projeto. Pela IA: `midi.learn`, `midi.map`, `midi.unmap` e `midi.mappings`.
- **Teclado-piano (Ctrl+T)**: a fileira Z S X D C V G B H N J M é uma oitava, e a vírgula dá o Dó seguinte. A de cima, Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P, vai do Dó central (Q, igual à vírgula) até o Mi 5 (P). Ligado, ele aparece aceso no pé da janela.
  - Os atalhos de uma tecla só (como o L do PAT/SONG) ficam desligados, como no FL. Espaço, as teclas F e os atalhos com Ctrl ou Alt continuam.
  - Num campo de texto (a busca, por exemplo) as letras escrevem, não tocam.
- **Encaixar na escala ao tocar** (paleta Ctrl+Shift+P, "escala ao tocar", ou `live.setScaleSnap { on? }`; sem `on`, alterna): as notas do teclado-piano, do `live.note` e (12/12) do teclado MIDI físico caem na escala do projeto, na nota mais perto (empate: a de baixo). O som, a gravação e o Capture MIDI recebem a nota já encaixada, e a soltura vai para a nota que soou mesmo se o tom mudar no meio. Vale até fechar o app. Com o encaixe ligado, o teclado MIDI físico passa pela thread de mensagem em vez de tocar direto: some alguns ms de atraso; desligue para tocar sem atraso.
  - O teclado MIDI físico não encaixa: ele toca pelo motor direto, e encaixar ali atrasaria o som. Use o "Levar as notas para a escala do tom" do piano roll depois de gravar.

## 7f. Versões, autosave e recuperação

- **Salvar nova versão** (Ctrl+N no preset FL): grava `Beat_2.wnl` ao lado de `Beat.wnl`, depois `Beat_3.wnl`, e passa a trabalhar na versão nova. Projeto nunca salvo pergunta onde salvar.
- **Limpar o projeto** (Arquivo > Limpar o projeto, ou o comando `project.cleanup`): tira o que não toca nem é usado. Sai o canal sem passo ligado, sem nota, sem bloco na playlist e sem curva de automação; o padrão vazio que não está na playlist (o atual fica); e a trilha de mixer sem nada entrando nela e sem efeito (em cadeia). Antes, a janela mostra a lista do que sai (`dryRun: true` no comando). Um Ctrl+Z volta tudo.
- **Cor do canal**: botão direito no nome do canal > Cor. São as 8 cores da paleta, cada uma pintada no menu, e a automática (a paleta pela posição do canal). Pelo comando: `channel.setColour { channel, colour: "#RRGGBB" | "auto" }`. A trilha de mixer criada para o canal muda junto, se ainda estava com a cor dele.
- **Autosave**: a cada 2 minutos, se houve mudança desde o último salvar, vai uma cópia para `autosave\` dentro da pasta do projeto. Projeto nunca salvo vai para `%APPDATA%\WHYNOT LAB\Autosave`.
  - Tocando, o autosave espera o play parar e grava logo depois (ler os plugins no meio do play pode engasgar o som). Tocando mais de 10 minutos sem parar, ele grava o projeto sem reler os plugins.
  - Ficam os 10 mais novos de cada projeto.
  - O autosave não marca o projeto como salvo e guarda os samples por caminho absoluto, então abre de qualquer pasta.
- **Recuperação**: se o app fechar sem ser pelo Sair (queda, falta de luz, processo morto), na abertura seguinte ele oferece abrir o último autosave. Aceitando, o Salvar grava no projeto de onde o autosave veio.

## 8. Atalhos (preset estilo FL)

Os atalhos são configuráveis em **Arquivo → Atalhos de teclado**. Há dois presets:
- **Estilo FL Studio** (padrão): as teclas que o FL usa para as mesmas ações.
- **WHYNOT**: o costume dos outros programas.

Além do preset, dá para trocar a tecla de qualquer ação: clique na ação e aperte a tecla nova. Uma tecla só dispara uma ação; se já estava em outra, sai de lá (a mesma tecla pode valer na playlist e no piano roll, cada um com a sua ação: o P é o lápis nos dois). As trocas ficam em `%APPDATA%\WHYNOT LAB\atalhos.json`.

As ferramentas e a edição da **playlist** e do **piano roll** (P, B, C, D, E, T, S, Y, Z, Ctrl+C/X/V/B, Delete, setas, Alt+Q...) também estão no editor, nos grupos **Playlist** e **Piano roll**, com as mesmas teclas nos dois presets; valem com o teclado no editor. Continuam **fixas** só o Esc, o Alt de ignorar a grade e o A de segurar para esticar o áudio. Na tabela abaixo, onde está "fixa" leia "de fábrica": dá para trocar.

**Seguir a reprodução** (tecla **F**, ou o botão da setinha na barra da playlist e do piano roll): tocando, quando a agulha sai da vista a tela pula uma página e deixa a agulha perto da borda esquerda. Vem ligado. Rolar, dar zoom ou arrastar a barra de rolagem desliga sozinho (o botão apaga) até você tocar de novo ou clicar no botão; com o mouse apertado na grade a tela não anda. A escolha fica em `%APPDATA%\WHYNOT LAB\Editores.settings`.

Algumas ações não têm tecla no preset FL e ficam só no menu: **Novo projeto** e **Exportar stems**. **Atalhos de teclado** não tem tecla em nenhum dos dois presets; dá para pôr uma no editor.

| Tecla (preset FL) | Ação |
|---|---|
| Espaço | Tocar ou parar (volta ao início) |
| Ctrl+Espaço | Tocar ou pausar (continua de onde parou) |
| Ctrl+N | Salvar nova versão (`Beat_2.wnl`) |
| Ctrl+O | Abrir |
| Ctrl+S / Ctrl+Shift+S | Salvar / Salvar como |
| Ctrl+R / Ctrl+Shift+R / Ctrl+Shift+M | Exportar WAV / MP3 / MIDI |
| Ctrl+Z ou Ctrl+Alt+Z | Desfazer passo a passo (cada toque volta mais um) |
| Ctrl+Y ou Ctrl+Shift+Z | Refazer |
| Ctrl+T (ou o botão do teclado na barra de cima) | Teclado do computador como piano. Ligado: Z a M e Q a U tocam, - e = mudam a oitava, [ e ] a força |
| Ctrl+M | Metrônomo |
| L | Alternar PAT e SONG |
| F4 | Próximo padrão vazio depois do atual (cria um se não houver) |
| Ctrl+Shift+C | Clonar o padrão atual (passos e notas; o clone entra logo depois e fica escolhido) |
| + / - do teclado numérico | Próximo padrão / padrão anterior |
| F5 / F6 / F7 | Playlist / Channel rack / Piano roll (a tecla da tela aberta esconde ela, se o mixer estiver à vista) |
| F9 | Mostrar ou esconder o mixer |
| Alt+F8 | Navegador de sons |
| F8 | Navegador de plugins |
| P / B / E / C (fixas) | Piano roll: desenhar / pintar / selecionar / cortar a nota |
| P / B / C / D / E / T / S / Y / Z (fixas) | Playlist: desenhar / pintar / cortar / apagar / selecionar / mudo / slip (o conteúdo anda dentro do bloco) / tocar daqui / zoom (arrastar uma caixa enquadra o trecho; botão direito volta) |
| Shift+Z / Alt+Z (fixas) | Playlist: zoom na seleção (o trecho ou os blocos) / a música inteira |
| Alt+→ / Alt+← (fixas) | Playlist: pular para o próximo / o anterior marcador |
| Ctrl+arrastar (fixa) | Playlist e piano roll: caixa de seleção (Shift soma). Na régua da playlist: seleção de tempo, que a janela Exportar oferece como "Trecho"; duplo clique limpa |
| Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+B (fixas) | Playlist e piano roll: copiar / recortar / colar onde o mouse está / repetir a seleção logo à direita. No piano roll, o que foi copiado num canal cola em outro, com as mesmas durações e o mesmo espaço |
| Alt+Q (fixa) | Piano roll: quantizar os inícios na grade de agora (sem seleção, todas as notas) |
| Ctrl+L / Ctrl+G (fixas) | Piano roll: legato / juntar notas (sem seleção, todas) |
| Alt+M / Alt+Shift+M (fixas) | Piano roll: deixar as notas mudas / tirar o mudo |
| Alt+T | Marcador na agulha (na régua da playlist) |
| Shift+setas (fixa) | Playlist: mover os blocos selecionados pela grade ou de raia |
| A alça na régua (fixa) | Piano roll: com notas selecionadas, o triângulo no fim da seleção estica tudo no tempo |
| S (fixa) | Piano roll: slide nas notas selecionadas (sem seleção: liga ou desliga o modo Slide) |
| Delete ou Backspace, setas, Ctrl+A, Esc (fixas) | Piano roll: apagar, transpor e mover, selecionar tudo, limpar a seleção |
| Alt durante o arrasto (fixa) | Ignorar a grade |
| F10 | Áudio e MIDI |
| F11 | Projetos (ouvir a prévia sem abrir) |
| Tab | Projetos: trocar entre os decks A e B |
| Ctrl+= / Ctrl+- / Ctrl+0 | Aumentar / diminuir / 100% da interface |

No preset **WHYNOT** muda isto:

| Tecla | Ação |
|---|---|
| Ctrl+N | Novo projeto |
| Ctrl+Alt+N | Salvar nova versão |
| Ctrl+Alt+R | Exportar stems |

## 8b. Paleta de comandos (buscar uma ação)

A paleta acha qualquer ação pelo nome, sem decorar o atalho nem procurar no menu. A ação se chama **Paleta de comandos** (`view.commandPalette`) e fica no editor de atalhos, no grupo Telas; a tecla prevista é **Ctrl+Shift+P**.

- Ela abre no alto da janela. Digite um pedaço do nome: "exportar", "bpm", "mixer". Acento e maiúscula não importam, e as letras não precisam estar coladas ("exwav" acha Exportar WAV). Também vale o id da ação, que aparece apagado ao lado do nome.
- À direita de cada linha fica o atalho da ação, quando ela tem um.
- **Setas** escolhem a linha (Page Up e Page Down pulam uma tela; Ctrl+Home e Ctrl+End vão à primeira e à última). **Enter** ou um clique executa e fecha. **Esc**, um clique fora ou a mesma tecla de novo fecham sem fazer nada.
- Com a busca vazia, as ações que você usou por último nesta sessão vêm primeiro.
- Aparecem as ações do editor de atalhos e os comandos que rodam sem pedir nada (Parar, Novo padrão, Limpar playlist...). O que precisa de um valor (mudar o BPM, renomear) ainda não entra.
- Se o comando falhar, o motivo aparece na barra de status, como nas outras telas.

## 9. Áudio

**F10** (ou Arquivo → Áudio e MIDI) abre quatro coisas:
- a escolha de driver, aparelho, taxa de amostragem e buffer;
- a gravação: qual **entrada** da placa grava (uma em mono ou um par em estéreo) e o **ajuste da latência** em ms. Embaixo aparece quanto o take recua: entrada + saída da placa + motor + o seu ajuste. Se o take gravado sai atrasado em relação ao beat, aumente o ajuste; se sai adiantado, diminua. A entrada abre quando você arma uma trilha do mixer;
- os controladores MIDI (seção 7e);
- o teclado-piano.

Numa tela baixa, a janela rola em vez de passar da borda.

O padrão é **WASAPI** ("Windows Audio"). Com o ASIO SDK no build (seção 2b), o tipo **ASIO** aparece na lista. Os aparelhos ASIO aparecem quando há um driver ASIO instalado: o da sua placa de som, ou um genérico como o ASIO4ALL ou o FlexASIO. O botão do painel de controle do driver abre as opções dele. Buffer menor dá menos atraso e gasta mais CPU.

## 10. Autoteste e linha de comando

```
"build\whynot_lab_artefacts\Release\WHYNOT LAB.exe" --self-test build\selftest\relatorio.txt
```

Monta um beat por comandos, exporta, salva, reabre, exporta de novo e compara os dois WAVs amostra por amostra, além de desfazer/refazer, roteamento, mute/solo, volume do master e arquivos inválidos. Da 3.2: mede a frequência do 808 antes e depois do slide (65,4 → 98,0 Hz) e confere que ele não reinicia; mede o Bell (C5 = 523,3 Hz); testa mover, apagar e desfazer notas, padrão que cresce, passos que viram notas e tonalidade; exporta a música em modo song com um compasso vazio e um clipe de áudio; e confere que o beat completo com os faders padrão não clipa. No fim deixa um projeto de demonstração em `build\selftest\selftest_work\Demo 3.2\`. Da 3.4:
- exporta MP3 a 320 kbps e em VBR e decodifica de volta (tag ID3, 44,1 kHz, duração, pico e nível RMS iguais aos do WAV, tamanho de 320 kbps);
- exporta MIDI e relê (960 PPQ, notas do kick nos passos certos, 140 BPM);
- exporta stems e confere que a soma dá a mixagem, e que um bus de reverb sai só com o envio;
- grava versões `_2` e `_3`, faz autosave (com e sem mudança, guardando 10) e simula a recuperação depois de uma queda;
- testa os dois presets de atalhos, a troca de tecla, o arquivo `atalhos.json` e o Ctrl+Z que volta vários passos;
- confere que o ASIO aparece entre os drivers;
- testa a prévia do navegador chamando o callback de áudio à mão.

O código de saída é o número de falhas. Com o projeto como está no `main` (d335198), o relatório tem 205 linhas de ok.

O autoteste é dividido por área, um arquivo por área em `src/app/selftest/`. Cada frente acrescenta o seu arquivo. A ordem é esta:
- Core (3.1);
- Composition (3.2);
- Mixing: os efeitos nativos, o estilo trap e salvar e reabrir a mixagem;
- Plugins (3.3);
- Finishing (3.4);
- ... e as áreas das outras frentes, na ordem do `SelfTest.cpp`;
- PitchBend (26/10): as contas das curvas, os comandos e o desfazer, o `.wnl` igual nos dois escritores, o render medido (a nota com +2 st toca 123,47 Hz em vez de 110, igual à nota 2 st acima), o glide do 808 que sai como uma nota com pitch bend no MIDI, a curva que vai e volta pelo MIDI, e a raia desenhada com o mouse (capturas `pitch-raia.png` e `pitch-raia-mod.png`);
- "Arquivos inválidos", sempre por último.

O `ctest --test-dir build` roda os testes, todos sem JUCE e sem abrir o app (a lista está em `tests/CMakeLists.txt`):
- núcleo e som: `audio_core` (tempo real), `dsp` (efeitos da mixagem e o sobreamostrador), `pitch`, `notetune`,
  `synth`, `perf` e `rt_bench --check` (nenhuma alocação no `process`);
- composição: `ideas`, `key`, `automation`, `record` (inclusive o conserto do take que ficou sem fechar);
- formato e IA: `control` (a ponte, as pastas permitidas e a cobertura da tabela de risco), `params` (a conferência
  dos parâmetros dos comandos), `wnl_paths` (caminhos de um `.wnl` de terceiros);
- app: `crash`, `autosave`, `sample_loads`, `ui_logic`, `palette`, `editors` (atalhos com contexto) e `lane_stack`;
- autoteste: `selftest_pointers` (12/12) lê os `src/app/selftest/*.cpp` e acusa um ponteiro para dentro do projeto (`findItem`, `findChannel`, `currentPatternPtr`...) usado depois de um `app.run` que pode mover a lista (desfazer, projeto novo, ou um comando que acrescenta). Foi o que fez o autoteste do declip falhar às vezes. Pegue o valor antes do comando, ou o ponteiro de novo depois; quando o uso é seguro de propósito, ponha `ponteiro-ok` na linha.

Um `cmake --build build` compila todos junto com o app.

O alvo `whynot_crash_tests` (teste `crash`) confere o registro de queda e o log da sessão: derruba processos filhos de propósito, sem abrir janela, e olha se o `.dmp` e o `.txt` nasceram.

Outros modos:

```
"WHYNOT LAB.exe" --render "C:\caminho\Beat.wnl" saida.wav [repetições]
"WHYNOT LAB.exe" --screenshot tela.png ["C:\caminho\Beat.wnl"] [playlist|channelRack|pianoRoll|projects|sounds|plugins|mixer:<trilha>]
"WHYNOT LAB.exe" --screenshot-fx efeito.png "C:\caminho\Beat.wnl" <trilha> <slot 1-10>
```

- `--render` exporta sem abrir janela, seguindo o modo salvo no projeto (SONG = música inteira). Em PAT, o padrão repete 4 vezes se você não disser quantas. Se der errado, grava o motivo em `saida.erro.txt` e sai com código 1.
- `--screenshot` abre a janela, grava um PNG e fecha.
- `--screenshot-fx` grava um PNG da janela do efeito nativo que está no slot (de 1 a 10) da trilha.

A IA (Fase 4):

```
"WHYNOT LAB.exe" --control 47830 ["C:\caminho\Beat.wnl"]
"WHYNOT LAB.exe" --headless --control 0 [--control-file <json>] [--data <pasta>] [--parent-pid <pid>]
```

- `--control <porta>` abre a janela com a ponte da IA em 127.0.0.1. O aviso "IA conectada" aparece no pé, com "Desligar a IA".
- `--headless` abre sem janela, só a ponte. Quem usa é o servidor MCP (`mcp/`); ele abre e fecha o app sozinho.
- Como ligar uma IA, as tools e a segurança: `docs/mcp.md`.

A parte de plugins do autoteste usa os plugins de `build\test_plugins` (compile o alvo `whynot_test_plugins` antes). Ela confere o scan isolado (o plugin que derruba o processo e o que trava são bloqueados, com o motivo), o cache, o instrumento tocando as notas certas (440 Hz e 659 Hz), um parâmetro do plugin mudando o volume em 12 dB, o estado voltando do arquivo, o aviso de plugin ausente e o bloqueio depois de uma queda. O catálogo do autoteste fica numa pasta própria e não mexe no seu.

Validação dos plugins com o pluginval (Tracktion, GitHub oficial):

```
pluginval.exe --strictness-level 5 --validate "build\test_plugins\WHYNOT Teste Synth.vst3"
```

Os dois plugins de teste, o Surge XT 1.3.4 e o Surge XT Effects passam no nível 5.

## 11. Onde as coisas ficam

| O quê | Onde |
|---|---|
| Projetos (sugestão padrão) | `Músicas\WHYNOT LAB\` |
| Kit WHYNOT gerado | `%APPDATA%\WHYNOT LAB\Kit\` |
| Preferências da interface | `%APPDATA%\WHYNOT LAB\WHYNOT LAB.settings` |
| Configuração de áudio | gravada pelo Tracktion em `%APPDATA%\WHYNOT LAB\Settings.xml`; os arquivos temporários dele ficam em `%APPDATA%\WHYNOT LAB\Temporary\` |
| Plugins conhecidos, pastas e bloqueados | `%APPDATA%\WHYNOT LAB\plugins.xml` |
| Registro de "plugin abrindo" (recuperação após queda) | `%APPDATA%\WHYNOT LAB\carregando-plugin.txt`; só existe enquanto um plugin abre |
| Atalhos de teclado (preset e trocas) | `%APPDATA%\WHYNOT LAB\atalhos.json` |
| Cópia de um projeto antigo antes de converter para o esquema novo | `history\` dentro da pasta do projeto (uma por esquema) |
| Autosaves | `autosave\` dentro da pasta do projeto; os de projeto nunca salvo em `%APPDATA%\WHYNOT LAB\Autosave\` |
| Marca de sessão aberta (para achar autosave depois de uma queda) | `%APPDATA%\WHYNOT LAB\sessoes\sessao-<pid>.txt`; some ao fechar pelo Sair |
| Registro de queda (minidump e texto com o módulo culpado; seção 11b) | `%APPDATA%\WHYNOT LAB\quedas\`; ficam as 10 mais novas |
| Log da sessão (seção 11b) | `%APPDATA%\WHYNOT LAB\logs\`; um arquivo por abertura, ficam os 10 mais novos |
| Biblioteca de sons | `Músicas\WHYNOT LAB\Biblioteca\` |
| Samples do WHYNOT Piano (Salamander) | `%APPDATA%\WHYNOT LAB\Bibliotecas\Salamander\` (`whynot-piano.json`, `CREDITOS.txt` e `samples\`) |
| Pastas extras e abertas do navegador de sons | `%APPDATA%\WHYNOT LAB\Navegador.settings` |
| Ponte da IA: arquivo de controle (porta e token) | `%APPDATA%\WHYNOT LAB\control\<porta>.json`; só existe com o app aberto com `--control` |
| O que a IA fez | `%APPDATA%\WHYNOT LAB\control\ia.log` (e `ia.anterior.log`) |
| Prévias e capturas da IA | `%LOCALAPPDATA%\WHYNOT LAB\IA\`; o que tem mais de 24 h sai sozinho |

## 11b. Quando o app cai: registro de queda e log

Nada disso sai da sua máquina: a WHYNOT LAB não envia relatório nem telemetria. São arquivos locais, para você (ou quem for ajudar) descobrir o que houve.

- **Registro de queda**, em `%APPDATA%\WHYNOT LAB\quedas\`. Cada queda deixa dois arquivos com o mesmo nome (`<data>-<hora>-<pid>`):
  - o `.txt`, para ler no Bloco de Notas: versão e commit do app, data, versão do Windows, placa de áudio em uso, código e descrição da exceção, endereço, **módulo** (a DLL ou o `.vst3` onde o endereço cai), a pilha da thread que caiu e o **suspeito**, que é o primeiro módulo da pilha que não é o app nem o Windows. Se um plugin derrubou o app, é o nome dele que aparece ali;
  - o `.dmp`, um minidump pequeno (em geral de 1 a 5 MB) com as pilhas de todas as threads.
  - No fim do `.txt` vêm as últimas 50 linhas do log da sessão.
  - Ficam as 10 quedas mais novas; as mais antigas saem na abertura seguinte do app.
- **Aviso na abertura seguinte**: se há registro novo, a WHYNOT abre a janela "A WHYNOT LAB fechou sozinha da última vez", com **Abrir a pasta** (para mandar o `.txt` e o `.dmp` ao suporte) e **Fechar**. Nada é enviado sozinho. O aviso aparece uma vez por registro; as capturas (`--screenshot`) e o autoteste não mostram nem gastam o aviso.
- **Log da sessão**, em `%APPDATA%\WHYNOT LAB\logs\`, um arquivo de texto por abertura do app (ficam os 10 mais novos; cada um para de crescer em 4 MB). Tem o início e o fim da sessão, a versão, o aparelho de áudio aberto e o que o motor avisou. Se o app caiu, a última linha começa com `QUEDA:` e diz qual registro olhar. O autoteste, o `--render` e as capturas não escrevem log.
- **Como abrir o `.dmp`**:
  - no Visual Studio: Arquivo > Abrir > Arquivo, escolha o `.dmp` e clique em "Depurar com Somente Nativo". Com o `WHYNOT LAB.pdb` do mesmo build ao lado do `.exe` (ou apontado em Depurar > Opções > Símbolos), a pilha sai com nome de função e linha;
  - no WinDbg: abra o `.dmp` e digite `.ecxr` e depois `k` para ver a pilha da queda, ou `!analyze -v` para o resumo.
  - Sem o `.pdb`, o `.txt` já dá o módulo e o deslocamento (`Plugin.vst3+0x1234`), que é o que o fabricante do plugin precisa.
- **O que não gera registro**: processo morto pelo Gerenciador de Tarefas, falta de luz, e as falhas que o Windows encerra sem avisar o programa (proteção de pilha, parte dos erros de heap). Nesses casos sobra o log da sessão, sem a linha `QUEDA:`.
- O processo do scan de plugins (`--scan-plugin`) não grava registro: plugin que cai no scan vai para Bloqueados com o motivo, como sempre.

## 12. Problemas comuns

- **Sem som**: aperte F10 e escolha a saída certa; confira se o volume do master não está em -inf.
- **Apertei play e a playlist não tocou**: o transporte está em PAT. Clique em SONG (ou aperte L).
- **O slide não desliza**: o canal precisa estar em Mono (botão no piano roll ou menu do nome do canal).
- **O mixer sumiu ao abrir o piano roll**: em tela baixa ele sai para dar espaço; F9 traz de volta.
- **O plugin não aparece no navegador**: confira em Pastas se a pasta dele está na lista e clique em Escanear. Se estiver em Bloqueados, o motivo aparece ali.
- **Canal VST3 em vermelho**: o plugin falta neste PC ou foi bloqueado. A dica do nome do canal diz qual dos dois.
- **Build sem memória**: feche outros programas e use `-j 2`. O Docker Desktop ligado, com o WSL, ocupa uns 4 GB (o processo `vmmemWSL`): feche ele antes do build.
- **Exportar MP3 diz que o build não tem o LAME**: faltou a seção 2b (ou rodar o `cmake -S . -B build` de novo depois dela).
- **ASIO aparece mas sem aparelho**: não há driver ASIO instalado. A placa de som traz o dela; sem placa dedicada, use o WASAPI.
- **O controlador não toca**: ligue a entrada em F10 e clique no nome do canal que deve tocar. O controlador toca o canal escolhido.
- **As letras pararam de funcionar como atalho**: o teclado-piano está ligado (aceso no pé da janela). Ctrl+T desliga.
- **"git@github.com: Permission denied"** ao baixar o JUCE: rode o segundo comando da seção 2.

## 13. CI (GitHub Actions)

Quatro arquivos em `.github/workflows/`. Os três primeiros rodam na imagem `windows-2022` (VS 2022, o mesmo compilador da seção 1), só com permissão de leitura, e uma execução nova no mesmo branch cancela a anterior.

| Arquivo | Quando roda | O que faz |
|---|---|---|
| `ci.yml` | push no `main`, todo pull request e à mão | os três jobs abaixo |
| `asan.yml` | toda segunda de madrugada e à mão | os testes sem JUCE com o AddressSanitizer |
| `release.yml` | push de uma tag `v*` e à mão | compila, testa, monta o pacote e cria a release em rascunho (`docs/portatil.md`, seção 2f). Chama o `mac.yml` e põe junto o `WHYNOT-LAB-mac-<versão>.zip`, com o sha256 no mesmo `SHA256SUMS.txt`; sem runner de Mac, a release sai só com o Windows |
| `mac.yml` | push no `main` e à mão (numa PR, só quando disparado no ramo dela: `gh workflow run mac.yml --ref <ramo>`) | roda no `macos-latest`: build universal (arm64 e x86_64, macOS 11+), `ctest`, assinatura ad hoc, zip e `--self-test`. O zip sai como artifact `WHYNOT-LAB-mac` (seção 4b) |

Os jobs do `ci.yml`:

| Job | O que roda | Tempo esperado |
|---|---|---|
| **Testes sem JUCE** | `cmake -DWHYNOT_TESTS_ONLY=ON -DWHYNOT_WERROR=ON`, os alvos de `tests/CMakeLists.txt` e o `ctest` inteiro. Não baixa o Tracktion nem o JUCE | uns 5 min |
| **App, autoteste e MCP com o app** | os submódulos como na seção 2, o LAME e o ASIO SDK com o sha256 conferido, o build Release com `-DWHYNOT_WERROR=ON`, o `ctest`, o `--self-test` (o relatório sai como artifact `autoteste-relatorio`) e o `npm test` do `mcp/` com o `WHYNOT_EXE` apontando para o app | do zero, o tempo do build; com o cache, só o que mudou |
| **MCP (sem o app)** | Node 24 (o `mcp/package.json` pede `>=24`), `npm ci` e `npm test`. Os testes de integração se pulam sozinhos sem o exe | 1 a 2 min |

O `ctest` roda sem lista de nomes: um alvo novo com `add_test` em `tests/CMakeLists.txt` entra no CI sem mexer no workflow.

**O autoteste no runner.** Ele não precisa de placa de som nem de janela: o app abre no modo sem janela, não inicia o aparelho de áudio, e as telas das capturas são desenhadas fora da área de trabalho. Precisa dos plugins de `build\test_plugins`, que o job compila. As áreas que medem tempo (Fluidity, Performance, HeavyProject) nunca rodaram numa máquina virtual: se uma delas falhar só no CI, o relatório do artifact diz a linha. As checagens que comparam dois tempos (a foto guardada contra a inteira, o normalise contra a foto, o comando que não muda nada, o toJson novo contra o de referência) medem os dois lados intercalados, na mesma rodada, e usam a mediana da razão (`src/app/selftest/TimingKit.h`, 12/12): uma carga no meio da medida pesa nos dois lados e se cancela. A seção "Medidas de tempo sob carga" prova isso ocupando todos os núcleos. As esperas por exportação em segundo plano (`ExportWait.h`) contam só o tempo parado: enquanto o render anda, a espera continua, até 10 vezes o prazo. Se estourar, a exportação é cancelada e a checagem diz "prazo estourado", com a etapa, o passo e a porcentagem onde parou; se falhar, diz a mensagem do erro.

**Opções do CMake para o CI.** Todas desligadas por padrão; sem elas, o build é o da seção 3.

| Opção | O que faz |
|---|---|
| `-DWHYNOT_TESTS_ONLY=ON` | configura só `tests/`, sem o JUCE nem o Tracktion (o submódulo pode estar vazio) |
| `-DWHYNOT_WERROR=ON` | aviso vira erro (`/WX`) nos fontes da WHYNOT e nos testes; o JUCE, o Tracktion e o LAME ficam de fora |
| `-DWHYNOT_ASAN=ON` | `/fsanitize=address` em tudo o que o build compila. Só com Release ou RelWithDebInfo. Rode os testes num prompt com o `vcvars64`: a DLL do ASan fica na pasta do compilador |
| `-DWHYNOT_GUARD_CF=ON` | Control Flow Guard (`/guard:cf`). Nenhum workflow liga ainda: falta medir o custo no áudio |

O `/Qspectre` ficou de fora: pede as bibliotecas "Spectre-mitigated" do Visual Studio, instaladas à parte, e custa CPU nos laços do áudio.

Para rodar em casa o mesmo que o job dos testes, num prompt do VS:

```
cmake -S . -B build-testes -G Ninja -DCMAKE_BUILD_TYPE=Release -DWHYNOT_TESTS_ONLY=ON -DWHYNOT_WERROR=ON
cmake --build build-testes
ctest --test-dir build-testes --output-on-failure
```

**Scripts do CI** (`tools/ci/`, PowerShell 5.1 ou 7):

| Script | O que faz |
|---|---|
| `ambiente-msvc.ps1` | acha o VS 2022 pelo `vswhere`, roda o `vcvars64.bat` e passa o ambiente para os passos seguintes |
| `terceiros.ps1` | confere `external\lame-3.100` e `external\asiosdk`, arquivo por arquivo, com `tools/ci/terceiros.sha256`. Pasta que não existe não é erro. Com `-Baixar`, baixa os dois das fontes da seção 2b, confere o sha256 do arquivo baixado com o de `docs/licencas.md` antes de extrair e não sobrescreve nada. Serve também no seu PC: `powershell -ExecutionPolicy Bypass -File tools\ci\terceiros.ps1` |
| `datas-do-cache.ps1` | faz o cache da pasta `build` valer: o fonte com o mesmo conteúdo do build guardado recebe de volta a data daquele build, e o Ninja recompila só o que mudou |
| `autoteste.ps1` | roda o `--self-test`, espera, mostra as falhas e sai com o número delas |

**Cache do build.** Só o `main` grava; os pull requests leem o do `main`. A chave tem a versão do MSVC e do SDK do Windows, o commit do Tracktion e o hash dos três `CMakeLists.txt`. Para jogar o cache fora, troque `build-v1` por `build-v2` no `ci.yml`.

**ASan.** Roda à parte para não dobrar o tempo de cada push. Com ele os testes ficam bem mais lentos, e os que medem tempo podem falhar por isso: no disparo manual, o campo "excluir" tira testes pelo nome (a expressão do `ctest -E`).
