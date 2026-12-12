# Manual da WHYNOT LAB (beta)

Para quem acabou de baixar a beta. Aqui está o caminho até a primeira música e um resumo curto de cada parte do app.
Os detalhes de cada área ficam nos guias citados no fim de cada seção.

Os nomes entre **negrito** são os que aparecem na tela. As teclas são as de fábrica: dá para trocar qualquer uma em
**Arquivo > Atalhos de teclado...**.

## 1. Primeiros passos

### Abrir o app

1. Baixe o zip da beta em [Releases](https://github.com/paulinrab-a11y/whynot-lab/releases).
2. Extraia o zip inteiro antes de abrir: botão direito no arquivo, **Extrair tudo...**. Não abra de dentro do zip:
   o Windows tira só o exe, e o piano e os outros arquivos ficam para trás.
3. Abra `app\WHYNOT LAB.exe`. Não precisa instalar: roda no Windows 10 ou 11 de 64 bits.
4. Na primeira vez, o Windows pode mostrar "O Windows protegeu o computador", porque o app ainda não é assinado.
   Clique em **Mais informações** e depois em **Executar assim mesmo**.

Deixe a pasta do app num lugar em que você pode gravar (a Área de Trabalho, por exemplo). A atualização automática
troca os arquivos ali (seção 2.15).

### Escolher a placa de áudio

Aperte **F10** (ou **Arquivo > Áudio e MIDI...**).

- **Driver:** o padrão é o Windows Audio. Se a sua placa de som tem driver ASIO, escolha **ASIO**: o atraso cai.
- **Aparelho:** a saída onde você ouve (a placa, o fone, as caixas).
- **Buffer:** menor dá menos atraso e gasta mais CPU. Para gravar voz, de 128 a 256 em 48 kHz é um bom começo.
- Na seção **Gravação**, escolha o microfone e o tipo dele. O app mostra os passos para a sua placa e um medidor com a
  faixa verde: cante e acerte o ganho da placa até o pico ficar no verde.

![Áudio e MIDI](screenshots/3.4-audio-e-midi.png)

### A primeira música em 10 minutos

1. **A batida.** O app abre no **Channel rack** (F6) com o kit WHYNOT pronto: kick, clap, hat, open hat, 808 e Bell.
   Clique nos quadradinhos para ligar os passos (arrastar pinta, botão direito apaga). A **barra de espaço** toca e
   para. Arraste o BPM para cima ou para baixo para mudar o andamento.
2. **A melodia.** Clique no nome do canal **Bell** e aperte **F7**: abre o **Piano roll**. Clique na grade para pôr
   notas. Sem ideia? Aperte **Ideias** na barra do piano roll e peça, por exemplo, "melodia de trap triste em Fá menor".
3. **O 808.** Escolha o canal **808** na lista do piano roll, desenhe as notas e ligue **Slide** (tecla **S**) na nota
   que deve deslizar.
4. **A música.** Aperte **F5** (**Playlist**), clique nas raias para pôr o padrão, várias vezes, e troque o transporte
   de **PAT** para **SONG** (tecla **L**): agora o play toca a playlist inteira.
5. **A voz.** Ligue o fone, clique em **Gravar voz** na barra da playlist e cante depois da contagem. Clique de novo
   para parar. O take vira um bloco na playlist e um canal "Voz take 1". Na primeira vez o app pergunta se você está de
   fone: sem fone, ele não devolve a voz nas caixas, para não dar microfonia.
6. **O mixer.** Aperte **F9**. Clique em **Estilo de mixagem** e escolha o gênero: o app monta os efeitos de cada
   trilha pelo nome dela (kick, 808, voz...), os envios de reverb e delay e o master. Um **Ctrl+Z** desfaz tudo.
7. **Salvar.** **Ctrl+S**. O projeto vira uma pasta com o arquivo `.wnl` e as cópias dos samples.
8. **Exportar.** **Ctrl+R** abre o Exportar em WAV, **Ctrl+Shift+R** em MP3. Em "O que sai", escolha
   **Música inteira**. O arquivo vai para a pasta `renders` do projeto.

![Channel rack](screenshots/3.2-channel-rack.png)

## 2. Cada área

### 2.1 Channel rack (os passos)

- **F6** abre. Cada linha é um canal (um som), e cada quadradinho é um passo.
- **Ctrl + roda** num passo muda a força; **Alt + roda** faz roll (2 a 8 batidas no passo); **Ctrl+Shift + roda** muda
  o tom do passo. **Shift + botão direito** no passo abre a chance de tocar, o tom e o pan.
- **Adicionar canal**: sample, **WHYNOT Synth**, **WHYNOT Piano**, um plugin VST3, ou **Fatiar um beat ou loop**.
  Também dá para arrastar samples do Explorer para o rack.
- **Botão direito no nome do canal**: renomear, cor, trocar sample, **Mono** (o 808), abrir no piano roll, **Pôr na
  playlist (só este canal)**, **Congelar canal**, **Renderizar no lugar** e **Exportar o MIDI só deste canal...**.
- **F4** cria um padrão novo; **Ctrl+Shift+C** clona o padrão atual.

### 2.2 Piano roll

- **F7** abre o canal escolhido no rack. Ferramentas: **P** desenhar, **B** pintar, **E** selecionar, **C** cortar.
- Com notas selecionadas: setas transpõem e movem, **Delete** apaga, **Alt+Q** quantiza, **Ctrl+L** legato.
- **Slide** (S) faz a nota deslizar da anterior, como o glide do 808. O canal precisa estar em mono (o app liga sozinho).
- **Tom**: escolha a tônica e a escala do projeto; a grade marca as notas do tom.
- O menu **Editar** tem humanizar, strum, arpejar os acordes, picotar (o rolo de hi-hat), flam, levar as notas para a
  escala, carimbo de acorde e **Capturar o que eu toquei agora**.
- Embaixo, as abas **Força**, **Pitch**, **Mod** e **Pan** desenham a força, as curvas e o pan de cada nota (o pan toca no sampler).
- Arraste um `.mid` para o piano roll para importar.

![Piano roll com o 808 e o glide](screenshots/3.2-piano-roll-808.png)

### 2.3 Playlist

- **F5** abre. Clique numa raia para pôr o bloco; arraste para mover; puxe a borda direita para alongar;
  **Shift+arraste** copia; botão direito apaga.
- **PAT / SONG** (tecla **L**): PAT toca só o padrão, SONG toca a playlist.
- Arraste um WAV ou MP3 do Explorer para a playlist: vira um bloco de áudio. Num projeto vazio, o BPM vai para o do beat.
- A **setinha** no cabeçalho de um bloco de áudio tem: esticar para o BPM do projeto, virar MIDI, normalizar,
  inverter, fades, tom do bloco, tirar silêncio e respiração e **Separar stems**.
- **Marcadores** (verso, refrão): **Alt+T** na agulha; **Alt+→** e **Alt+←** pulam entre eles.
- **Ctrl+E** corta tudo na agulha. **Ctrl+arrastar** na régua seleciona um trecho de tempo.

![Playlist em modo SONG](screenshots/3.2-playlist.png)

### 2.4 Gravação

- **Gravar voz** (na barra da playlist): acha ou cria a trilha "Voz", arma, conta 1 compasso e grava. Clique de novo
  para parar.
- **Gravar à mão:** arme a trilha do mixer (a bolinha **●**) e aperte **R** para ligar o REC; o play grava e o stop
  guarda o take. Botão direito no cabeçalho de uma raia escolhe a entrada da placa e já arma.
- **Contagem:** **Ctrl+P** liga e desliga; botão direito no REC escolhe 1 ou 2 compassos.
- **Takes em loop:** selecione um trecho na régua (Ctrl+arrastar), ligue o loop e grave. Cada volta vira um take do
  mesmo grupo. O mais novo toca. A pílula "3 takes" no bloco abre o grupo: clique no pedaço de um take para ele tocar
  ali, e use **Cortar (C)** para cortar todos no mesmo ponto.
- **Cancelar o take:** botão direito no REC, gravando, **Cancelar o take**.
- O take é sempre seco (sem os efeitos da trilha) e fica em `gravacoes` dentro da pasta do projeto.
- **Take atrasado em relação ao beat?** Em F10, seção Gravação, aumente o ajuste de latência (diminua se ficar adiantado).

Guias: [`gravacao.md`](gravacao.md) e [`voz-playlist.md`](voz-playlist.md).

### 2.5 Mixer e efeitos

- **F9** mostra ou esconde o mixer. Clique numa trilha: a cadeia de efeitos dela aparece no painel da direita.
- **Slot vazio:** clique e escolha um dos 31 efeitos nativos (EQ, compressor, afinação de voz, de-esser, saturador,
  reverb, delay, limitador e outros), já com um preset.
- **Estilo de mixagem** (no topo do mixer): trap, funk, rap, pop, drill, phonk, R&B, lo-fi, afrobeats ou reggaeton,
  em todas as trilhas de uma vez. **Cadeia pronta** (no painel) faz o mesmo só para a trilha escolhida; no master, o
  botão vira **Cadeia de master**.
- **+ Envio** cria um bus de reverb ou delay e liga o envio.
- **Comparar** ouve com e sem efeitos, no mesmo volume.
- **Picote** é o efeito de stutter, tape stop, meia velocidade e gate rítmico, preso à grade da música. Ele só mexe com
  a música tocando. Para usar só na virada, automatize a **Mistura** de 0 a 100%.

![Mixer com o estilo trap](screenshots/3.3-mixer-trap.png)

Guia: [`mixagem.md`](mixagem.md).

### 2.6 WHYNOT Synth e presets

- **Adicionar canal > WHYNOT Synth (melodias, baixos e 808)**. A janela abre com o navegador de presets à esquerda:
  busca, categoria (808, baixo, lead, pad, pluck, keys, bell...), gênero e favoritos (a estrela).
- Clicar num preset já toca uma prévia; as setas andam pela lista. **Variar** muda o timbre um pouco.
- Duplo clique no nome do canal reabre a janela.
- Também há o **WHYNOT Synth 3 OSC** (o jeito simples) e o **WHYNOT Piano** (piano de cauda gravado, com os
  timbres Cauda, Suave e Lo-fi no botão direito do canal).

![WHYNOT Synth](screenshots/synth-camadas.png)

Guia: [`synth.md`](synth.md).

### 2.7 Ideias

- No piano roll, botão **Ideias**. Gera acordes, melodia, arpejo, baixo, 808 ou bateria para trap, drill, funk, rap,
  pop, R&B, phonk e lo-fi/boom bap, com cinco climas.
- Escreva o que quer ("808 de drill sombrio em F#m 142 bpm") e aperte Enter, ou escolha à mão.
- **Nova ideia** sorteia outra; **Variar** gera outra versão da mesma parte; **Seguir acordes de** usa os acordes de
  outro canal. Cada geração é um Ctrl+Z.
- Funciona sem internet: são regras de teoria musical, não um modelo treinado.

![Painel do Ideias](screenshots/ideias-painel.png)

Guia: [`ideias.md`](ideias.md).

### 2.8 Separar stems por IA (experimental)

- Na setinha de um bloco de áudio da playlist, ou no botão direito de um som no navegador de sons:
  **Separar stems (voz, bateria, baixo e o resto)**.
- Na primeira vez, o app pergunta se pode baixar o modelo (84 MB, uma vez só). Depois, tudo roda no seu computador,
  sem internet, em segundo plano.
- Os quatro stems entram na playlist e o original fica mudo. Ctrl+Z desfaz.
- **Experimental:** confira o resultado de ouvido. Precisa de um processador com AVX2 (sem ele, o app recusa com uma
  mensagem). Os autores do modelo avisam que a licença dos pesos não está clara; o app mostra esse aviso antes de baixar.

### 2.9 Automação e curva de andamento

- Na playlist, **Nova curva** cria a curva de um parâmetro: volume, pan, um knob de efeito ou de um plugin.
- Clique na raia para pôr pontos. A bolinha no meio de um trecho curva o trecho.
- Botão direito no nome da curva: **Desenhar uma forma (LFO) na música toda** (seno, rampa, quadrada...).
- O botão **AUTO**, ao lado do REC, grava o que você mexe no mixer com a música tocando.
- **Curva de andamento:** **Nova curva > Master > Andamento**. Dois pontos colados trocam o BPM na hora (o beat switch);
  dois pontos longe fazem uma rampa (a desaceleração do phonk). O áudio dos blocos não estica com a curva.
- A automação só toca no modo **SONG**.

![Curva de andamento](screenshots/andamento-curva.png)

### 2.10 Escala ao tocar

- Abra a paleta (**Ctrl+Shift+P**), digite "escala ao tocar" e aperte Enter. O teclado-piano (**Ctrl+T**) passa a
  tocar só notas da escala do projeto: a nota fora do tom vai para a mais perto.
- Vale até fechar o app. Para desligar, rode de novo.
- O teclado MIDI de verdade não encaixa (encaixar ali atrasaria o som). Depois de gravar, use **Editar > Levar para a
  escala** no piano roll.

![Escala ao tocar](screenshots/escala-ao-tocar.png)

### 2.11 Atalhos principais

| Tecla | Ação |
|---|---|
| Espaço | Tocar ou parar |
| Ctrl+Espaço | Tocar ou pausar |
| L | PAT ou SONG |
| R | REC (gravar) |
| Ctrl+P | Contagem antes de gravar |
| Ctrl+M | Metrônomo |
| Ctrl+T | Teclado do computador como piano (Z a M e Q a P tocam) |
| F5 / F6 / F7 | Playlist / Channel rack / Piano roll |
| F8 / Alt+F8 | Plugins / Navegador de sons |
| F9 | Mixer |
| F10 | Áudio e MIDI |
| F11 | Projetos (ouvir sem abrir) |
| Ctrl+S / Ctrl+Shift+S | Salvar / Salvar como |
| Ctrl+N | Salvar nova versão (`Beat_2`, `Beat_3`) |
| Ctrl+Z / Ctrl+Y | Desfazer / Refazer |
| Ctrl+R / Ctrl+Shift+R / Ctrl+Shift+M | Exportar WAV / MP3 / MIDI |
| Ctrl+Shift+P | Paleta de comandos |

**Arquivo > Atalhos de teclado...** troca qualquer tecla e tem dois presets. No preset **WHYNOT**, Ctrl+N é
**Novo projeto** e Salvar nova versão passa para Ctrl+Alt+N.

### 2.12 Paleta de comandos (Ctrl+Shift+P)

- Acha qualquer ação pelo nome, sem decorar atalho: digite um pedaço ("exportar", "bpm", "mixer"). Acento e maiúscula
  não importam.
- Setas escolhem, **Enter** roda, **Esc** fecha. Com a busca vazia, as ações que você usou por último vêm primeiro.
- O atalho de cada ação aparece à direita da linha.

### 2.13 Exportar

**Arquivo > Exportar WAV... / MP3... / MIDI... / stems...**

- **WAV:** 48 kHz, 24 bits, com o mixer e o master.
- **MP3:** até 320 kbps. A linha **Tag** põe a sua tag de produtor a cada 2, 4, 8 ou 16 compassos.
- **MIDI:** uma faixa por canal.
- **Stems:** um WAV por trilha do mixer.
- **Para vender:** monta de uma vez a pasta do beat com o WAV limpo, o MP3 com a tag, os stems e o zip.

![Exportar MP3](screenshots/3.4-exportar-mp3.png)

### 2.14 Projetos e navegador de sons

- **F11** lista os seus projetos e toca a prévia de cada um sem abrir (dois decks para comparar).
- **Alt+F8** abre o navegador de sons: clique ouve, duplo clique cria um canal, arrastar leva para o rack ou a
  playlist. Ponha os seus kits em `Músicas\WHYNOT LAB\Biblioteca`.

### 2.15 Atualização automática

- Uns segundos depois de abrir, o app confere se há versão nova (ou em **Arquivo > Ajuda > Procurar atualização...**).
- Se houver, aparece um aviso no pé da tela com o botão **Atualizar**. Ele baixa só o que mudou e confere cada arquivo.
  No fim, clique em **Reabrir e atualizar**: o app pergunta se quer salvar o projeto, fecha e abre a versão nova.
- Os seus projetos e configurações não são tocados.

## 3. Problemas comuns

**O som picota ou estala.**
- Aperte **F10** e aumente o **Buffer** (256, 512). Buffer maior dá mais atraso, mas folga a CPU.
- O medidor **CPU** no transporte acende com a carga alta ou com falhas de buffer.
- Congele os canais pesados: botão direito no nome do canal, **Congelar canal**. O som vira WAV e a CPU folga.

**Atraso grande entre tocar e ouvir (latência).**
- Use o driver **ASIO** da sua placa em F10 e um buffer menor (128 ou 256).
- **ASIO aparece mas sem aparelho:** não há driver ASIO instalado. Instale o da sua placa, ou fique no Windows Audio.

**Sem som.**
- Em F10, confira a saída escolhida. Confira o volume do master.
- Apertou play e a playlist não tocou? O transporte está em PAT. Aperte **L** para SONG.

**Plugin VST3 que não abre ou não aparece.**
- Instale o plugin, aperte **F8** e clique em **Escanear**. Em **Pastas**, confira se a pasta dele está na lista
  (o padrão é `C:\Program Files\Common Files\VST3`).
- Plugin que trava no scan vai para **Bloqueados**, com o motivo. Para tentar de novo: **Bloqueados > Desbloquear e
  escanear de novo**.
- Plugin que derruba o app: botão direito nele no navegador de plugins, **Rodar isolado (se cair, o app continua)**.
  Ele roda em outro processo, com um pouco mais de atraso (compensado).
- **Canal em vermelho:** o plugin falta neste PC ou foi bloqueado. Passe o mouse no nome do canal para ver qual.

**As letras pararam de funcionar como atalho.** O teclado-piano está ligado (aceso no pé da janela). **Ctrl+T** desliga.

**O slide do 808 não desliza.** O canal precisa estar em **Mono** (botão direito no nome do canal).

**Exportar não grava.** O arquivo pode estar aberto num player, ou a pasta não deixa gravar. Feche o player ou
exporte para outra pasta. O "Acesso controlado a pastas" do Windows Defender bloqueia apps novos nas pastas Música,
Documentos e Área de Trabalho: libere a WHYNOT LAB lá.

**Onde ficam as coisas.**

| O quê | Onde |
|---|---|
| Projetos | `Músicas\WHYNOT LAB\` (cada projeto é uma pasta com o `.wnl`, `samples`, `renders` e `gravacoes`) |
| Autosaves | a cada 2 minutos, na pasta `autosave` do projeto (ficam os 10 mais novos); projeto nunca salvo vai para `%APPDATA%\WHYNOT LAB\Autosave` |
| Configurações e atalhos | `%APPDATA%\WHYNOT LAB\` |
| Registro de queda e log | `%APPDATA%\WHYNOT LAB\quedas\` e `%APPDATA%\WHYNOT LAB\logs\` (ficam no seu PC; nada é enviado) |

- **O app caiu?** Na próxima abertura ele oferece abrir o último autosave. Dá também para escolher um em
  **Arquivo > Abrir um autosave...**.
- **Levar um projeto para outro PC:** mande a pasta inteira do projeto, não só o `.wnl`.

Mais detalhes técnicos em [`como-rodar.md`](como-rodar.md).
