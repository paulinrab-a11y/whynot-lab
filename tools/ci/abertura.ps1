# O tempo de abrir o app de verdade (fluidez, 25/12): do CreateProcess até a primeira pintura da janela.
# (O JUCE escreve os ms com casas: String (x, 0) não arredonda.) Roda o exe no modo normal, lê a linha "Abertura: total N ms: ..." que a primeira pintura grava no registro
# da sessão (StartupTimes.h) e compara a hora dela com a hora em que o processo nasceu. O que sobra fora do
# total das marcas é o que vem antes delas: carregar o exe e as DLLs, os estáticos e o começo do initialise().
#
# SÓ NO CI: o modo normal usa a pasta de dados de sempre (%APPDATA%\WHYNOT LAB), sem opção de pasta separada.
# Num PC de gente, este script apagaria os dados da pessoa. Por isso ele se recusa a rodar fora do GitHub Actions.
#
# fria = pasta de dados apagada antes de cada volta (primeira vez no PC: o kit é gerado de novo). O cache de
# arquivos do Windows não é esvaziado (sem ferramenta para isso no runner): o exe e as DLLs já estão na memória.
# quente = a mesma pasta de dados, volta após volta.
param(
    [Parameter(Mandatory)] [string] $Exe,
    [Parameter(Mandatory)] [string] $Plugins,    # build/test_plugins
    [Parameter(Mandatory)] [string] $Demo,       # mcp/test/fixtures/demo-mixagem.wnl
    [int] $Voltas = 5,
    [string] $Saida = "abertura.md"
)
$ErrorActionPreference = 'Stop'

if ($env:GITHUB_ACTIONS -ne 'true') { throw 'Só roda no CI: o modo normal usa (e este script apaga) a pasta de dados de verdade.' }

$data = Join-Path $env:APPDATA 'WHYNOT LAB'
$work = Join-Path $env:RUNNER_TEMP 'abertura'
New-Item -ItemType Directory -Force $work | Out-Null

function Read-Shared([string] $path) {
    $fs = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite')
    try { (New-Object IO.StreamReader($fs, [Text.Encoding]::UTF8)).ReadToEnd() } finally { $fs.Dispose() }
}

# o catálogo de um produtor: os dois plugins de teste que abrem, copiados 60 vezes cada (120 plugins)
$cheia = Join-Path $work 'vst3-cheia'
function Write-FullCatalog {
    if (-not (Test-Path $cheia)) {
        New-Item -ItemType Directory -Force $cheia | Out-Null
        foreach ($p in 'WHYNOT Teste Ganho', 'WHYNOT Teste Synth') {
            foreach ($i in 1..60) { Copy-Item -Recurse (Join-Path $Plugins "$p.vst3") (Join-Path $cheia ("{0} {1:000}.vst3" -f $p, $i)) }
        }
    }
    $sb = New-Object Text.StringBuilder
    [void] $sb.AppendLine('<?xml version="1.0" encoding="UTF-8"?>')
    [void] $sb.AppendLine('<WHYNOT_PLUGINS version="1">')
    [void] $sb.AppendLine("  <FOLDERS><FOLDER path=`"$([Security.SecurityElement]::Escape($cheia))`"/></FOLDERS>")
    $n = 0
    foreach ($dir in Get-ChildItem $cheia -Directory) {
        $n++
        $synth = $dir.Name -like '*Synth*'
        $file = [Security.SecurityElement]::Escape($dir.FullName)
        $name = [Security.SecurityElement]::Escape($dir.BaseName)
        [void] $sb.AppendLine("  <FILE path=`"$file`" stamp=`"0`">")
        $category = if ($synth) { 'Instrument' } else { 'Fx' }
        $id = '{0:x8}' -f (0x3c000000 + $n)
        [void] $sb.AppendLine("    <PLUGIN name=`"$name`" format=`"VST3`" category=`"$category`" manufacturer=`"WHYNOT`" version=`"0.0.1`" file=`"$file`" " +
                              "uniqueId=`"$id`" isInstrument=`"$([int] $synth)`" fileTime=`"0`" infoUpdateTime=`"0`" numInputs=`"0`" numOutputs=`"0`" " +
                              "isShell=`"0`" hasARAExtension=`"0`" uid=`"$id`"/>")
        [void] $sb.AppendLine('  </FILE>')
    }
    [void] $sb.AppendLine('</WHYNOT_PLUGINS>')
    New-Item -ItemType Directory -Force $data | Out-Null
    [IO.File]::WriteAllText((Join-Path $data 'plugins.xml'), $sb.ToString())
}

$results = @()

function Measure-Opening([string] $scenario, [string] $kind, [string[]] $exeArgs, [scriptblock] $prepare) {
    foreach ($round in 1..$Voltas) {
        if ($kind -eq 'fria') { if (Test-Path $data) { Remove-Item -Recurse -Force $data } }
        & $prepare

        $p = if ($exeArgs) { Start-Process -FilePath $Exe -ArgumentList $exeArgs -PassThru } else { Start-Process -FilePath $Exe -PassThru }
        $born = $p.StartTime
        $line = $null
        $until = (Get-Date).AddSeconds(120)

        while (-not $line -and (Get-Date) -lt $until -and -not $p.HasExited) {
            Start-Sleep -Milliseconds 250
            $log = Get-ChildItem (Join-Path $data 'logs') -Filter "*-$($p.Id).log" -ErrorAction SilentlyContinue | Select-Object -First 1
            # só linha inteira: a última parte sem "\n" ainda pode estar sendo gravada
            if ($log) {
                $text = Read-Shared $log.FullName
                $full = $text.Substring(0, $text.LastIndexOf("`n") + 1)
                $line = $full -split "`n" | Where-Object { $_ -match '^\d\d:\d\d:\d\d\.\d\d\d .*Abertura: total [\d.]+ ms: .+' } | Select-Object -First 1
            }
        }

        Start-Sleep -Seconds 2   # a logo some; fechar pelo X, como a pessoa (sem marca de queda)
        if (-not $p.HasExited) { [void] $p.CloseMainWindow() }
        if (-not $p.WaitForExit(30000)) { Stop-Process -Id $p.Id -Force; Write-Host "volta $round ($scenario, $kind): não fechou em 30 s, encerrado (PID $($p.Id))" }

        if (-not $line) { Write-Host "volta $round ($scenario, $kind): sem a linha Abertura em 120 s"; continue }

        $m = [regex]::Match($line, '^(\d\d):(\d\d):(\d\d)\.(\d\d\d) .*Abertura: total ([\d.]+) ms: (.*?)\r?$')
        if (-not $m.Success) { Write-Host "volta $round ($scenario, $kind): linha fora do formato: $line"; continue }
        $painted = $born.Date.AddHours([int] $m.Groups[1].Value).AddMinutes([int] $m.Groups[2].Value).AddSeconds([int] $m.Groups[3].Value).AddMilliseconds([int] $m.Groups[4].Value)
        if ($painted -lt $born.AddHours(-1)) { $painted = $painted.AddDays(1) }
        $whole = ($painted - $born).TotalMilliseconds
        $marks = [double] $m.Groups[5].Value
        $stages = @{}
        foreach ($s in [regex]::Matches($m.Groups[6].Value.Trim(), '(.+?) ([\d.]+) ms(?:, |$)')) { $stages[$s.Groups[1].Value] = [double] $s.Groups[2].Value }
        Write-Host ("{0} {1} volta {2}: CreateProcess até a primeira pintura {3:0} ms (marcas {4:0}, antes delas {5:0})" -f $scenario, $kind, $round, $whole, $marks, ($whole - $marks))
        $script:results += [pscustomobject] @{ Scenario = $scenario; Kind = $kind; Whole = $whole; Marks = $marks; Before = $whole - $marks; Stages = $stages }
    }
}

# 1. o app como vem: sem plugins, projeto novo
Measure-Opening 'app novo' 'fria' @() {}
Measure-Opening 'app novo' 'quente' @() {}

# 2. o produtor: 120 plugins no catálogo e um projeto grande pela linha de comando (duplo clique num .wnl)
$proj = Join-Path $work 'Projeto grande'
New-Item -ItemType Directory -Force (Join-Path $proj 'samples') | Out-Null
Copy-Item (Join-Path $data 'Kit\*.wav') (Join-Path $proj 'samples')
$wnl = Join-Path $proj 'Projeto grande.wnl'
python (Join-Path $PSScriptRoot 'abertura-projeto.py') $Demo $wnl 10
Measure-Opening 'produtor (120 plugins, projeto grande)' 'fria' @("`"$wnl`"") { Write-FullCatalog }
Measure-Opening 'produtor (120 plugins, projeto grande)' 'quente' @("`"$wnl`"") { if (-not (Test-Path (Join-Path $data 'plugins.xml'))) { Write-FullCatalog } }

# tabela: mediana e pior caso
function Get-Median([double[]] $v) { $s = $v | Sort-Object; if ($s.Count -eq 0) { return 0 }; if ($s.Count % 2) { $s[[int][math]::Floor($s.Count / 2)] } else { ($s[$s.Count / 2 - 1] + $s[$s.Count / 2]) / 2 } }
$out = @('| Cenário | Volta | Voltas | CreateProcess → 1ª pintura (mediana / pior) | Antes das marcas (exe, DLLs, começo do initialise) | Marcas (total) | Etapa mais cara (mediana) |', '|---|---|---|---|---|---|---|')

foreach ($g in $results | Group-Object Scenario, Kind) {
    $r = $g.Group
    $names = $r | ForEach-Object { $_.Stages.Keys } | Sort-Object -Unique
    $top = foreach ($n in $names) { [pscustomobject] @{ Name = $n; Ms = (Get-Median @($r | ForEach-Object { $_.Stages[$n] } | Where-Object { $null -ne $_ })) } }
    $top = $top | Sort-Object Ms -Descending | Select-Object -First 3
    $topText = ($top | ForEach-Object { "{0} {1:0}" -f $_.Name, $_.Ms }) -join '; '
    $out += "| {0} | {1} | {2} | {3:0} / {4:0} ms | {5:0} / {6:0} ms | {7:0} / {8:0} ms | {9} |" -f $r[0].Scenario, $r[0].Kind, $r.Count,
            (Get-Median $r.Whole), ($r.Whole | Measure-Object -Maximum).Maximum, (Get-Median $r.Before), ($r.Before | Measure-Object -Maximum).Maximum,
            (Get-Median $r.Marks), ($r.Marks | Measure-Object -Maximum).Maximum, $topText
}

$out | Set-Content -Encoding utf8 $Saida
$out | ForEach-Object { Write-Host $_ }
if ($env:GITHUB_STEP_SUMMARY) { $out | Add-Content -Encoding utf8 $env:GITHUB_STEP_SUMMARY }
