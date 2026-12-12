# Teste de fumaça da WHYNOT LAB no emulador (ou num celular ligado por USB).
# Uso: powershell -ExecutionPolicy Bypass -File android\testar.ps1 [-Apk <arquivo.apk>] [-Aparelho emulator-5554] [-Manter]
#
# Instala o APK, abre o app do zero, põe o beat de exemplo, toca, exporta o MP3 e confere o Voltar.
# Acha os botões pelo nome, na árvore de acessibilidade que o JUCE publica (uiautomator), não por coordenada.
# Sai com 0 se tudo passou; senão, com o número de falhas. As telas ficam em android\build\teste.
param(
    [string]$Apk = "",
    [string]$Aparelho = "emulator-5554",
    [switch]$Manter   # não apaga os dados do app antes (o cartão "Comece aqui" pode não aparecer)
)

$ErrorActionPreference = "Continue"   # com Stop, o PowerShell 5.1 trata o stderr do adb como erro
$pacote = "com.whynot.lab"
$adbExe = Join-Path ($(if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { "C:\Android\Sdk" })) "platform-tools\adb.exe"
$saida = Join-Path $PSScriptRoot "build\teste"
New-Item -ItemType Directory -Force $saida | Out-Null
$script:falhas = 0
$script:passo = 0

function Invoke-Adb { & $adbExe -s $Aparelho @args }

function Write-Resultado([bool]$ok, [string]$texto)
{
    if ($ok) { Write-Host "ok     $texto" } else { Write-Host "FALHOU $texto" -ForegroundColor Red; $script:falhas++ }
}

function Save-Tela([string]$nome)
{
    $script:passo++
    $arquivo = Join-Path $saida ("{0:D2}-{1}.png" -f $script:passo, $nome)
    Invoke-Adb shell screencap -p /sdcard/wnl-teste.png | Out-Null
    Invoke-Adb pull /sdcard/wnl-teste.png $arquivo 2>$null | Out-Null   # exec-out > arquivo corrompe o PNG no PowerShell
    return $arquivo
}

# Duas fotos seguidas da tela: diferentes se algo anda (o playhead), iguais se está parada.
function Test-TelaAnda
{
    $a = Save-Tela "anda-a"; Start-Sleep -Milliseconds 600; $b = Save-Tela "anda-b"
    $anda = (Get-FileHash $a).Hash -ne (Get-FileHash $b).Hash
    Remove-Item $a, $b
    return $anda
}

# Os nomes ficam no aparelho: o console do PowerShell estraga os acentos ("Sem título.mp3").
$pastaMp3 = "/sdcard/Documents/WHYNOT LAB"
function Get-ContaMp3 { [int]((Invoke-Adb shell "ls '$pastaMp3'/*.mp3 2>/dev/null | wc -l" | Out-String).Trim()) }

# Os nós com content-desc da tela atual: @{ nome; x; y } (o centro do nó).
function Get-Nos
{
    # pull em vez de "shell cat": o console do PowerShell estraga os acentos
    $local = Join-Path $saida "ui.xml"
    Remove-Item $local -ErrorAction SilentlyContinue
    Invoke-Adb shell uiautomator dump /sdcard/wnl-ui.xml 2>$null | Out-Null   # falha enquanto o app ainda abre
    Invoke-Adb pull /sdcard/wnl-ui.xml $local 2>$null | Out-Null
    if (-not (Test-Path $local)) { return }
    $xml = New-Object xml
    try { $xml.Load($local) } catch { return }
    foreach ($n in $xml.SelectNodes("//node[@content-desc!='']"))
    {
        if ($n.bounds -match '\[(\d+),(\d+)\]\[(\d+),(\d+)\]')
        {
            [pscustomobject]@{ nome = $n.'content-desc'
                               x = ([int]$Matches[1] + [int]$Matches[3]) / 2
                               y = ([int]$Matches[2] + [int]$Matches[4]) / 2 }
        }
    }
}

# Espera um nó cujo nome comece com $prefixo; devolve o nó ou $null.
function Wait-No([string]$prefixo, [int]$segundos = 15)
{
    $fim = (Get-Date).AddSeconds($segundos)
    do
    {
        $no = Get-Nos | Where-Object { $_.nome.StartsWith($prefixo) } | Select-Object -First 1
        if ($no) { return $no }
        Start-Sleep -Milliseconds 700
    } while ((Get-Date) -lt $fim)
    return $null
}

function Invoke-Toque([string]$prefixo, [int]$segundos = 15)
{
    $no = Wait-No $prefixo $segundos
    if ($no) { Invoke-Adb shell input tap ([int]$no.x) ([int]$no.y) | Out-Null }
    Write-Resultado ($null -ne $no) "tocar em `"$prefixo`""
    return $no
}

function Test-Vivo { [bool](Invoke-Adb shell pidof $pacote) }

#==============================================================================
Write-Host "Aparelho: $Aparelho"
if (-not ((Invoke-Adb get-state 2>$null) -eq "device")) { Write-Host "Aparelho $Aparelho não está ligado."; exit 1 }

if ($Apk)
{
    $instalado = Invoke-Adb install -r $Apk 2>&1 | Out-String
    if ($instalado -match "INSTALL_FAILED_UPDATE_INCOMPATIBLE")
    {
        # debug e final têm assinaturas diferentes (docs/android.md, "APK final")
        Invoke-Adb uninstall $pacote | Out-Null
        $instalado = Invoke-Adb install $Apk 2>&1 | Out-String
    }
    Write-Resultado ($instalado -match "Success") "instalar $(Split-Path $Apk -Leaf)"
}

Invoke-Adb shell am force-stop $pacote | Out-Null
if (-not $Manter) { Invoke-Adb shell pm clear $pacote | Out-Null }
Invoke-Adb logcat -c | Out-Null
Invoke-Adb shell am start -n "$pacote/.MainActivity" | Out-Null

Write-Resultado ($null -ne (Wait-No "Tocar" 40)) "o app abre e mostra o transporte"
Save-Tela "aberto" | Out-Null

if (-not $Manter)
{
    Invoke-Toque "Pôr um beat de exemplo" | Out-Null
    Start-Sleep 2
}

# tocar e parar: o playhead anda tocando e para depois do Parar
Invoke-Toque "Tocar" | Out-Null
Start-Sleep 2
Write-Resultado (Test-TelaAnda) "o playhead anda enquanto toca"
Save-Tela "tocando" | Out-Null
Invoke-Toque "Parar" | Out-Null
Start-Sleep 1
Write-Resultado (-not (Test-TelaAnda)) "a tela fica parada depois do Parar"

# exportar MP3 pelo menu Arquivo: o arquivo novo aparece em Documents/WHYNOT LAB
$antes = Get-ContaMp3
Invoke-Toque "Arquivo" | Out-Null
Invoke-Toque "Exportar MP3" | Out-Null
Invoke-Toque "Exportar," | Out-Null   # o botão; o nó "Exportar" sozinho é o título da janela
# ao terminar, o botão vira Compartilhar ("Manda o arquivo para o WhatsApp...")
Write-Resultado ($null -ne (Wait-No "Exportar,Manda" 90)) "a exportação termina"
Save-Tela "exportado" | Out-Null
$novos = (Get-ContaMp3) - $antes
$tamanho = 0
if ($novos -eq 1)
{
    # o mais novo da pasta (o \" é porque o PowerShell 5.1 tira as aspas de dentro do argumento); o teste apaga o que criou, para não deixar lixo na pasta do usuário
    $tamanho = [long]((Invoke-Adb shell "cd '$pastaMp3' && f=`$(ls -t *.mp3 | head -1) && stat -c %s \`"`$f\`" && rm \`"`$f\`"" | Out-String).Trim())
}
Write-Resultado ($novos -eq 1 -and $tamanho -gt 50000) "um MP3 novo com som ($tamanho bytes)"

# o Voltar do Android fecha a janela de exportar, sem fechar o app
Invoke-Adb shell input keyevent KEYCODE_BACK | Out-Null
Start-Sleep 2
$titulo = Get-Nos | Where-Object { $_.nome -eq "Exportar" }
Write-Resultado (-not $titulo -and (Test-Vivo)) "o Voltar fecha a janela e o app fica aberto"

Write-Resultado (Test-Vivo) "o app continua aberto no fim"

# o motivo de uma queda fica no logcat
$queda = Invoke-Adb logcat -d -b crash | Out-String
if ($queda.Trim()) { $queda | Set-Content -Encoding utf8 (Join-Path $saida "queda.txt") }
Write-Resultado (-not $queda.Trim()) "nenhuma queda no logcat"

Write-Host ""
if ($script:falhas -eq 0) { Write-Host "TODOS OS PASSOS PASSARAM. Telas em $saida" } else { Write-Host "$($script:falhas) PASSO(S) FALHARAM. Telas em $saida" -ForegroundColor Red }
exit $script:falhas
