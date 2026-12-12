# WHYNOT LAB no Android: plano

Frente `extra-android`, worktree `C:\dev\wnl-android`, base `main` 70d6424.
O iPhone fica para depois. Ele depende da conta de desenvolvedor da Apple.

## 1. O que existe hoje

- JUCE 8.0.13 e Tracktion Engine (commit 38d5a27). O Tracktion lista o Android como plataforma suportada.
- O build é pelo CMake (`juce_add_gui_app`). O CMake do JUCE **não gera o APK**: o `docs/CMake API.md` do JUCE diz "Android targets are not currently supported". Mas, chamado pelo Gradle com o NDK, o `juce_add_gui_app` já gera uma `.so` e liga o `cpufeatures` e o Oboe (`JUCEUtils.cmake` e `JUCEModuleSupport.cmake`). É isso que a gente usa.
- O exemplo Android do JUCE é `modules/juce/examples/DemoRunner/Builds/Android` (AGP 8.13.2, Gradle 8.13, NDK 28.1.13356709, compileSdk 35, minSdk 24, `c++_static`). As versões vêm dele.
- O código já separa quase todo o Windows com `#if JUCE_WINDOWS` / `_WIN32` e tem `#else`: `Session`, `WindowsPower`, `ControlPlatform`, `SoundInfo`, `SystemMemory`, `PluginCatalog`, `WindowOwner`.

## 2. Como compilar

Projeto Gradle em `android/`, escrito à mão a partir do DemoRunner. Não uso o Projucer.

- `android/app/build.gradle`: `externalNativeBuild` aponta para `android/app/CMakeLists.txt`.
- Esse CMake usa o `juce_add_gui_app` do JUCE e gera a `libjuce_jni.so` (o JUCE carrega por esse nome), com:
  - os módulos do JUCE e do Tracktion (os mesmos do app);
  - o Oboe e o `cpufeatures`, que o próprio CMake do JUCE liga no Android;
  - os nossos `src/`, com `JUCE_ANDROID=1`.
- As classes Java do JUCE (`com.rmsl.juce.*`) entram por `sourceSets`, direto da pasta do JUCE. Nada é copiado.
- ABIs: `arm64-v8a` (celular) e `x86_64` (emulador), na propriedade `abis` do `gradle.properties`. Cada ABI compila o JUCE inteiro de novo; para só uma, `-Pabis=x86_64`.
- No máximo 3 compilações nativas ao mesmo tempo (`CMAKE_JOB_POOLS`).
- A lista de fontes não fica duplicada: o `android/app/CMakeLists.txt` lê `WHYNOT_SOURCES` e os recursos do `whynot_assets` direto do `CMakeLists.txt` raiz. Assim a raiz não muda. Se o formato de lá mudar, trocar por um `.cmake` incluído pelos dois (pede o ok do núcleo).
- O JUCE compila o `juceaide` para o Windows ao configurar, por isso o build roda dentro do `vcvars64`.
- Comando: `android\compilar.cmd` (ou `android\compilar.cmd -Pabis=x86_64`). Ele carrega o `vcvars64`, o JDK 21 e o SDK.
- Instalar: `adb install -r android\app\build\outputs\apk\debug\app-debug.apk`.

## 3. O que fica de fora na primeira versão

| Recurso | Por quê | Como fica |
|---|---|---|
| Plugins VST3 | Não existe VST3 no Android | `JUCE_PLUGINHOST_VST3=0`; o navegador de plugins some |
| Varredura de plugins em processo filho (`ChildProcess`) | Só serve para VST3 | Desligada |
| ASIO | Só Windows | O áudio vai pelo Oboe (AAudio / OpenSL ES) |
| Exportar MP3 (LAME) | O build do LAME usa `configMS.h`, do MSVC | Voltou no marco 5, com `android/app/lame/config.h` para clang |
| Ponte da IA (`--control`) e MCP | Não há linha de comando no Android; abrir porta no celular é outro assunto | Desligada. Volta só se o Paulo quiser |
| Gravação | Pede a permissão `RECORD_AUDIO`, e a latência muda de um celular para outro | Entrou no marco 3 (ver "Estado do marco 3"). A recusa da ponte da IA a ligar a gravação continua como está |
| `--render`, `--screenshot`, `--self-test` | São argumentos de linha de comando | O autoteste roda por um extra de `Intent` (`adb shell am start ... --es selftest <arquivo>`) |
| Controlador MIDI | O JUCE tem MIDI USB e Bluetooth no Android, mas precisa de teste com aparelho | Entrou no marco 5. Falta testar com um controlador de verdade |
| Caixas modais síncronas | O Android não tem modal loop: `JUCE_MODAL_LOOPS_PERMITTED` precisa ser 0 | Só uma é síncrona: a de "Exportação em andamento" ao fechar (`Main.cpp`, `NativeMessageBox::showOkCancelBox` sem callback). No Android ela vira assíncrona, e o pedido de fechar só termina na resposta. As outras já são assíncronas |

O que fica: rack de canais, piano roll, playlist, mixer, synth, sampler, efeitos nativos, Ideias (é local, não usa rede), autosave, abrir e salvar `.wnl`.

## 4. Arquivos no Android

- O app escreve em `Documents/WHYNOT LAB` (`userDocumentsDirectory`). O estado real está no "Estado do marco 4", abaixo.
- Importar e exportar usa o seletor do sistema (`FileChooser` assíncrono). Ele devolve `content://`, que o JUCE lê como `URL`/stream. Sample importado é copiado para a pasta do projeto.
- Exportar WAV termina com "Compartilhar" (`ContentSharer`), para mandar no WhatsApp ou no Drive.
- O projeto de demonstração é o "Pôr um beat de exemplo": ele é montado em código com o Kit embutido no APK, sem arquivo `.wnl` à parte.

## 5. Interface para toque e tela pequena

A UI de hoje foi feita para mouse e teclado: há cerca de 280 usos de clique direito, roda do mouse, duplo clique, modificadores e atalhos. O plano:

- **Celular só em paisagem.** Uma tela de cada vez, com abas embaixo: Rack, Piano Roll, Playlist, Mixer. Sem janelas flutuantes.
- **Transporte sempre visível no topo:** play, stop, BPM, PAT/SONG.
- **Alvo de toque com 44 a 48 dp no mínimo.** A escala vem de `Desktop::setGlobalScaleFactor` pela densidade da tela.
- **Gestos no lugar do mouse:**
  - segurar = clique direito (menu);
  - dois dedos = rolar e dar zoom na playlist e no piano roll;
  - toque duplo = duplo clique;
  - os modificadores viram um botão de modo na barra: desenhar, apagar, selecionar, fatiar.
- **Sem hover:** dicas e estados que dependem do mouse por cima viram toque longo ou somem.
- **Tablet** (lado menor acima de 600 dp): usa o layout do desktop com a escala maior.
- Tudo com os tokens do `Theme`, os ícones do `Icons` e os controles do `Controls` (`docs/design.md`). Nada de componente novo fora do sistema.

## 6. Marcos

1. **APK de debug que abre e toca o projeto de demonstração.** UI de desktop como está, só escalada. Prova: o APK instala, a tela aparece, o play soa no celular, e o autoteste por `Intent` sai com 0 falhas.
2. **Interface de toque:** abas, transporte, gestos, alvos grandes.
3. **Gravação de voz** (o Paulo pediu cedo, 09/12):
   - pedir a permissão do microfone e tratar o "não";
   - entrada pelo microfone do celular, pelo fone com microfone ou por placa USB;
   - medir a latência de ida e volta e compensar no take, para a voz cair no tempo;
   - o botão "Gravar voz" da playlist, com contagem, e o medidor com alvo;
   - o assistente de gravação com texto de celular (sem ASIO, XLR nem 48V).
4. **Arquivos:** abrir e salvar pelo seletor, importar sample, exportar WAV e compartilhar.
5. **Resto:** MIDI USB e Bluetooth, gravação de MIDI e de automação, MP3, ajuste fino da latência do Oboe.

### Estado do marco 1 (09/12/2026)

Feito e conferido no emulador (Android 35, x86_64, sem janela):
- o APK de debug (88 MB, só x86_64) instala e abre;
- o áudio abre pelo Oboe/AAudio a 48 kHz;
- "Pôr um beat de exemplo" funciona pelo toque, o play também, e o cursor anda pelos passos;
- o Android mostra o stream AAudio do app tocando.

Não conferido:
- o som em si (o emulador sem janela não toca no alto-falante);
- num celular de verdade;
- o build arm64-v8a (só o x86_64 foi compilado).

O que mudou no caminho:
- **Autoteste:** só no Windows. Ele gira o loop de mensagens por dentro (`runDispatchLoopUntil`), e o JUCE força `JUCE_MODAL_LOOPS_PERMITTED=0` no Android. As fontes do autoteste saem do build Android, e o `--self-test` fica atrás de `#if ! JUCE_ANDROID`. A prova no Android é o teste no aparelho e o `logcat`.
- **Activity:** a tela é a `com.whynot.lab.MainActivity`, vazia. A `JuceActivity` do JUCE chama callbacks nativos que ele só registra com notificações push ligadas.
- **Tela cheia:** pelo modo quiosque do JUCE (`setKioskModeComponent`). Sem ele, a barra de status ficava por cima do transporte e engolia o toque no play.
- **Correções para o clang**, iguais no Windows: `DeckPlayer.h` (valor padrão do `Loop`), `AudioPreview.cpp` (`std::min` no lugar de `jmin<int64>`), `ExportDialogs.cpp` (`juce::File()` no lugar de `{}`).
- **`#if` novos:** `PluginCatalog.cpp` (VST3), `ControlServer.cpp` (pasta da IA fora do Windows), `NoteTuneEditor.cpp` (espera só do autoteste), `MainWindow.cpp` (tela cheia e escala).
- **Windows depois disso** (build em `C:\dev\wnl-android\build`): compila sem avisos, e o autoteste deu 1724 ok, 0 falhas.

Problemas vistos no emulador, para o marco 2:
- **CPU de 74 a 91%** e o contador de falhas de buffer subindo. O emulador não tem GPU (swiftshader). Precisa medir num celular.
- **Avisos do JUCE em `juce_String.cpp:327`:** algum texto com acento sem `_t`. Só aparece no debug.
- **O `NativeMessageBox` síncrono de "Exportação em andamento"** (`Main.cpp`) não espera resposta no Android. Vira assíncrono no marco 2.

### Estado do marco 2, primeira parte (09/12/2026)

Feito e conferido no emulador (tela de 914 × 411 dp, como a maioria dos celulares deitados):
- **Uma tela por vez.** Com menos de 480 de altura útil, a tela de cima e o mixer não aparecem juntos. O trilho da esquerda vira as abas: o ícone do mixer troca para o mixer, o do rack volta. No desktop nada muda, porque a janela tem no mínimo 600 de altura.
- **Escala pela largura.** A interface fica com 960 de largura lógica, a largura mínima do desktop. No Pixel 7 isso dá 95%, e os botões ficam com o tamanho do desktop.
- **Transporte estreito.** Abaixo de 1180 de largura saem refazer, salvar, AUTO, CLIQUE, TECLADO e BATER, que continuam no menu Arquivo e nos atalhos. Isso também corrige a sobreposição que havia no desktop com a janela no mínimo.
- **Trilho baixo:** só os ícones, sem a legenda.
- **Botão "Menu" no pé (só Android).** O toque seguinte vale como o botão direito do mouse: abre o menu do canal e apaga passos no rack. A tela fica um pouco mais escura enquanto ele espera o toque.

Decisões:
- **Sem o "segurar = menu".** No Android o JUCE entrega todo toque como botão esquerdo e já aplica o clique no instante do toque: um passo liga antes de o toque longo ser reconhecido. O botão "Menu" entrega só o clique direito, sem o esquerdo antes.
- **A caixa "Exportação em andamento" ficou como está.** No Android o sistema fecha o app sem passar pelo `systemRequestedQuit`, e o autosave recupera o projeto, como o emulador mostrou.

### Estado do marco 2, segunda parte (09/12/2026)

- **Botão "Mover" no pé (só Android).** Com ele ligado, a área das telas para de editar:
  - um dedo arrastando rola;
  - dois dedos abrindo ou fechando dão zoom.

  O gesto vira rodinha do mouse (ou Ctrl+rodinha no zoom) entregue à tela embaixo, então serve no piano roll, na playlist, no rack e no mixer sem código novo em cada uma. O trilho e o transporte continuam tocáveis.
- **Playlist estreita.** A pílula "Clique coloca: Padrão 1" só aparece quando cabe. Antes ela ficava por baixo dos botões da direita.
- **Conferido no emulador:** o piano roll e a playlist abrem na tela baixa, e o Mover rola o piano roll na vertical e na horizontal, acompanhando o dedo.
- **Não conferido:** o zoom de dois dedos. O emulador sem janela ignora toques simulados por `sendevent`. Ele usa o mesmo caminho da rolagem, só com o Ctrl ligado.

### Estado do marco 2, terceira parte (09/12/2026)

- O pé tem 44 de altura no Android, alvo de dedo para o "Menu" e o "Mover".
- O passo 3 da ficha "Comece aqui" vira "Exportar em WAV" no Android, porque não há LAME.
- Os modos de ferramenta não precisaram de código novo: o piano roll e a playlist já têm a barra com desenhar, pincel, selecionar, cortar e apagar, e ela funciona pelo toque.
- O Paulo não tem celular Android: os testes seguem no emulador. O APK arm64 fica em `android/saida/` (fora do git) para mandar a quem for testar.

Para o marco 4 (arquivos):
- a janela de exportar abre separada, no canto, e não em tela cheia;
- ela ainda oferece MP3;
- o "Exportar…" depende do seletor de arquivos.

Falta no marco 2:
- as janelas de efeito na tela baixa;
- testar num celular de verdade, principalmente o zoom.

### Estado do marco 3: gravação de voz (09/12/2026)

- **Permissão do microfone.**
  - O manifesto declara `RECORD_AUDIO`.
  - O app pede a permissão só na hora de gravar, com a janela do próprio Android.
  - Sem a permissão, gravar não começa e o rodapé explica o caminho.
  - Com o "sim", a entrada abre na mesma hora. Se ela abrisse só no toque seguinte, a placa reiniciaria no meio do take e o cortaria.
- **O caminho de gravar é o mesmo do PC.**
  - "Gravar a sua voz" (ficha Comece aqui) ou "Gravar voz" (playlist) monta a trilha Voz, arma, conta e grava.
  - O take vira um WAV em `WHYNOT LAB/Gravacoes/` e um clipe na playlist.
- **CPU no limite não corta mais o take** (vale também no PC).
  - Com a CPU no limite, o Tracktion cala um bloco sem andar o relógio nem a música.
  - O gravador lia isso como reinício da placa e parava o take.
  - Agora ele descarta só o trecho repetido, de até um bloco mais 100 ms (`stitch`, com teste em `tests/record`).
- **O rodapé** termina antes do "Mover" e do "Menu", em vez de escrever por baixo deles.
- **Conferido no emulador, do zero:**
  - pede a permissão;
  - recusa gravar antes do "sim";
  - abre a entrada depois do "sim";
  - grava 20 s: `Voz_take01.wav`, mono, 48 kHz, com sinal;
  - o take aparece na playlist como "Voz take 1".
- **Não conferido:**
  - a voz de verdade num celular;
  - o acerto da latência (o app desconta o que o Android informa);
  - fone com fio e Bluetooth;
  - o que acontece quando a pessoa nega a permissão para sempre (o texto manda para as Configurações).

Falta no marco 3:
- testar num celular de verdade, com fone, e medir se o take cai no tempo;
- a janela "Está de fone?" fala em "caixas do computador": no celular seria o alto-falante.

### Estado do marco 4: arquivos (09/12/2026)

- **Pasta do app no Android:** `Documents/WHYNOT LAB` (`userDocumentsDirectory`).
  - A pasta Música é do sistema e recusa gravar (`Operation not permitted`).
  - O Android deixa o app criar arquivos em Documents sem pedir permissão. A pessoa vê a pasta no app Arquivos.
- **Salvar:** pergunta só o nome. O projeto vai para `Documents/WHYNOT LAB/<nome>/<nome>.wnl`.
  - O seletor do sistema não é usado aqui.
  - Se já existe um projeto com esse nome, o novo ganha um número e não apaga o antigo.
- **Exportar (WAV, MP3, MIDI, stems, para vender):** sem seletor. O arquivo nasce em `renders/` do projeto.
  - No fim, o botão "Abrir a pasta" vira "Compartilhar".
  - Ele abre a folha do Android (WhatsApp, Drive, Gmail, Bluetooth) com o arquivo. Os stems mandam todos os arquivos da pasta.
  - Para isso: `JUCE_CONTENT_SHARING=1`, o `JuceSharingContentProvider` no manifesto e as classes `javaopt` no Gradle.
  - Sem o `Receiver.java`, o app fecha ao abrir.
- **Abrir projeto e importar (sample, camada, fatiar, MIDI, tag):** usam o seletor do sistema.
  - `chosenFiles` (`src/common/ChosenFile.h`) recebe o resultado.
  - Arquivo que o app enxerga direto é usado no lugar. Os outros (`content://`: Downloads de outro app, Drive) são copiados para `Documents/WHYNOT LAB/Importados`.
- **Conferido no emulador, do zero:**
  - salvar "Meu beat";
  - exportar o WAV (1,9 MB em `renders/`);
  - a folha de Compartilhar abre com o arquivo;
  - abrir o `.wnl` pelo seletor;
  - importar um WAV de Downloads que o app não criou: ele é copiado inteiro para `Importados` e vira canal.
- **Não conferido:**
  - mandar de fato para o WhatsApp ou o Drive (o emulador não tem conta);
  - abrir um projeto que veio de outro celular (os samples dele não vêm junto);
  - o que acontece com os arquivos depois de desinstalar e instalar de novo. O Android pode tirar do app o acesso aos arquivos que ele criou antes.

Fechamento do marco 4 (09/12/2026, à noite):
- **Projeto de demonstração:** já vem no APK. É o "Pôr um beat de exemplo", montado em código com o Kit embutido.
- **Abrir um autosave:** no Android abre uma lista (os 20 mais novos), sem o seletor do sistema, que não mostra a pasta privada.
  - A lista junta o autosave do projeto aberto e o de todos os projetos em `Documents/WHYNOT LAB`. A recuperação manda para cá mesmo com outro projeto aberto.
- **Escolher pasta (Biblioteca e navegador de sons):** a árvore `content://` é copiada inteira, com as subpastas, para `Importados/<nome>`.
  - O JUCE 8.0.13 lista a árvore pelo caminho local, e o Android esconde esse caminho para pastas de outros apps: vinha vazia. `chosen::children` lista pelo `DocumentsContract` (JNI, com `JUCE_CORE_INCLUDE_JNI_HELPERS=1`).
  - Copia tudo, mesmo uma pasta enorme. Se pesar, ler a árvore direto em vez de copiar.
- **Arquivo de outro app:** o JUCE traduz `content://` em caminho sempre que pode, mas o Android não deixa ler esse caminho. Agora só os arquivos de `Documents/WHYNOT LAB` são usados no lugar. Os outros são copiados.
- **Sem explorador de arquivos:** o botão "Abrir pasta" dos Sons e os itens "Mostrar no Explorer" e "Mostrar na pasta" somem no Android. Antes, o toque fechava o app (VIEW sem destino).
- **Tag de voz da exportação:** o arquivo escolhido agora passa pelo `chosenFile`. Antes ficava vazio no Android.
- **Conferido no emulador:** a lista de autosave abre o arquivo ("Autosave aberto"). `Download/Pack teste` vira `Importados/Pack teste/loop.wav` e `Bateria/kick.wav`, e os Sons mostram 8 sons.

### Estado do marco 5 (09/12/2026)
- **MP3:** o LAME compila para Android (`whynot_lame` no `android/app/CMakeLists.txt`, com `android/app/lame/config.h`). O "Comece aqui" e a exportação voltam a oferecer MP3.
  - Conferido no emulador: 320 kbps, 44,1 kHz, estéreo, com som (pico -4,5 dB).
- **MIDI USB:** o JUCE já traz o MIDI do Android, sem mudar o Gradle. O controlador aparece em Áudio e MIDI > Controladores MIDI, depois de "Procurar de novo".
- **MIDI Bluetooth:** botão "Bluetooth" em Controladores MIDI.
  - Ele pede a permissão de aparelhos próximos (`BLUETOOTH_SCAN` e `BLUETOOTH_CONNECT`; até o Android 11, localização).
  - No "não", avisa onde ligar a permissão. No "sim", abre a janela de pareamento do JUCE, que fica em inglês.
- **Teclado-piano com teclado físico:** o JUCE no Android não avisa a tecla solta (`isKeyCurrentlyDown` sempre falso, `handleKeyUp` vazio). Cada tecla toca uma nota curta, de 300 ms, e segurar a tecla estica a nota.
  - Com isso, o Capture MIDI pega o que foi tocado. Conferido: "8 notas capturadas".
- **Metrônomo e Gravar automação:** com a barra estreita, CLIQUE e AUTO somem do transporte. Agora estão no menu Arquivo, que a barra já citava.
- **Latência do Oboe:** o JUCE abre com 40 a 100 ms de buffer. Na primeira vez, o app pede o menor buffer da lista com pelo menos 10 ms. Depois vale o que a pessoa escolher.
  - No emulador, 4800 amostras (100 ms) viraram 960 (20 ms), e a saída caiu de 148 para 71 ms. Num celular com burst de 192 a 240 amostras, deve ficar perto de 10 ms.
- **Textos de celular:** o assistente de gravação não fala mais de ASIO, WASAPI e 48V, a pergunta do fone fala do alto-falante do celular, e o microfone padrão é "O padrão do celular".
- **Voltar do Android:** fecha a janela ou o menu da frente. Antes, com Áudio e MIDI aberta, o app fechava e caía (a janela saía depois do motor). Agora as janelas soltas saem antes do motor ao fechar.
- **Não testado:** controlador MIDI de verdade (USB ou Bluetooth), latência e estalos num celular de verdade, gravação de automação mexendo um fader no celular (o código é o mesmo do PC, coberto pelo autoteste do Windows).

### APK final (10/12/2026)

- **Como gerar:** `set TAREFA=assembleRelease` e depois `android\compilar.cmd -Pabis=arm64-v8a`. O APK sai em `android\app\build\outputs\apk\release\app-release.apk`.
  - Cada ABI leva de 12 a 16 minutos, porque o release compila o JUCE e o Tracktion de novo.
- **Tamanho:** o arm64 tem 37 MB, contra 97 MB do debug. A diferença vem dos símbolos de depuração tirados da `libjuce_jni.so`.
- **Assinatura:**
  - A chave fica em `%USERPROFILE%\.whynot-android\whynot-lab.jks` e as senhas em `assinatura.properties`, na mesma pasta. Nada disso entra no repositório.
  - Sem esse arquivo, o build sai sem assinatura e o Android não instala.
  - Faça uma cópia de segurança da pasta. Sem a mesma chave, um APK novo não instala por cima do antigo, e a Play Store recusa a atualização.
- **Certificado:** CN=WHYNOT LAB, SHA-256 `d78a8a20…a014a252`.
- **Conferido:**
  - O APK x86_64 instala, abre e toca o beat de exemplo no emulador.
  - O `apksigner verify` confirma a assinatura.
- **Não testado:** o APK arm64 num celular de verdade.
- **Debug e final não se misturam:** as assinaturas são diferentes. Para trocar um pelo outro, é preciso desinstalar antes, e isso apaga os projetos guardados dentro do app. Os projetos em Documents/WHYNOT LAB ficam.

### Teste automático no emulador (10/12/2026)

- **Como rodar:** `powershell -ExecutionPolicy Bypass -File android\testar.ps1 [-Apk <arquivo.apk>] [-Aparelho <id>]`. O emulador precisa estar aberto. Sai com 0 se tudo passou; senão, com o número de falhas. Leva cerca de 1 minuto.
- **O que ele faz:**
  - apaga os dados do app (`pm clear`), abre o app e põe o beat de exemplo;
  - toca, confere que o playhead anda e para depois do Parar;
  - exporta o MP3 pelo menu Arquivo;
  - fecha a janela com o Voltar;
  - por fim, procura queda no logcat.
- **Como acha os botões:** pelo nome, na árvore de acessibilidade que o JUCE publica (`uiautomator dump`), não por coordenada. Por isso deve funcionar em outro tamanho de tela e num celular por USB (`-Aparelho`).
  - Se um botão mudar de nome, o passo falha com "tocar em …".
- **O que sobra:** as telas ficam em `android\build\teste`, mais o `queda.txt` se o app cair. O MP3 que o teste cria é apagado no fim.
- **O que ele não cobre:**
  - se o som está certo (só que o arquivo tem tamanho);
  - gravação de voz, porque o microfone do emulador não grava nada útil;
  - MIDI;
  - a Play Store.

## 7. O que instalar nesta máquina

Conferido em 09/12/2026: **nada de Android instalado.** Não há Android Studio, SDK, NDK, JDK, `adb` nem as variáveis `ANDROID_HOME` e `JAVA_HOME`. O disco tem 310 GB livres e a RAM é de 32 GB.

| O quê | Como | Tamanho |
|---|---|---|
| Android Studio (traz o JDK 21 e o SDK Manager) | `winget install Google.AndroidStudio` | cerca de 1,5 GB |
| SDK Platform 35, Build-Tools 35, Platform-Tools (`adb`) | SDK Manager | cerca de 1 GB |
| NDK 28.1.13356709 (o mesmo do JUCE 8.0.13) | SDK Manager | cerca de 2,5 GB |
| CMake do SDK (3.22 ou mais novo) | SDK Manager | cerca de 100 MB |
| Emulador e imagem x86_64 do Android 14 (opcional) | SDK Manager | cerca de 5 GB |

**Instalado em 09/12/2026, com o ok do Paulo** (ele também autorizou aceitar a licença do SDK do Android):

- Android Studio 2026.2.3 (winget). O Java dele é o 25, novo demais para o Gradle 8.13;
- Microsoft OpenJDK 21 (winget), usado pelo build;
- SDK em `C:\Android\Sdk` (caminho curto, fora do AppData): cmdline-tools, platform-tools, platforms;android-35, build-tools;35.0.1, ndk;28.1.13356709, cmake;3.31.6, emulador e a imagem x86_64 do Android 35.

O `sdkmanager.bat` quebra nomes no `;`: passe os pacotes por `--package_file`.

Para testar no celular de verdade: Android 7 ou mais novo, 64 bits, com o modo de desenvolvedor e a depuração USB ligados.

## 8. Regras desta frente

- Trabalho só no `wnl-android`. Não mexo no checkout principal nem no build que o atalho da área de trabalho abre.
- Arquivos novos desta frente: `android/` e `docs/android.md`. Mudanças em `src/` ficam atrás de `#if JUCE_ANDROID` ou valem igual para o Windows. O que for de outro dono é pedido antes.
- Depois de cada mudança em `src/`, o Windows precisa continuar compilando e passando no autoteste.
- Nada vai para o GitHub sem o Paulo pedir. Se for, segue a regra do commit-retrato.

## Celulares de 32 bits (armeabi-v7a): fora, por enquanto (11/12)

- O Tracktion não compila para ARM de 32 bits. O `crill` (`3rd_party/crill/progressive_backoff_wait.h`) dá `#error "Platform not supported!"`, e o `BufferedFileReader.cpp` tem um `static_assert (alignof (BufferedBlock*) >= 8)`, que só vale com ponteiro de 64 bits.
- Contornar o primeiro só pelo CMake do Android é possível. O segundo já exige mudar o código do Tracktion, e devem vir mais. Isso viraria manter um motor de áudio alterado, sem como testar o tempo real num celular de 32 bits.
- O APK fica só com `arm64-v8a`, a ABI que o Google exige desde 2019 e que quase todo celular dos últimos anos usa. O site avisa que celulares bem simples (Android Go) rodam em 32 bits e não instalam.
- O APK arm64 publicado (0.1.0) passou no `testar.ps1` no emulador, rodando o código ARM por tradução (`libndk_translation`).
