<#
.SYNOPSIS
    CI: junta os relatórios das partes do autoteste (autoteste.ps1 -Parte k/n) e falha se faltar alguma coisa.

.DESCRIPTION
    Cada parte escreve, por área que rodou, uma linha "## area i/N Nome: X checagens em Y ms". Este script exige:
    um relatório por parte, cada um terminado (TODOS OS TESTES PASSARAM ou N TESTE(S) FALHARAM); toda área de 1 a N
    exatamente uma vez entre as partes; nenhuma área com zero checagens; nenhuma linha FALHOU. Grava o relatório
    inteiro (as partes em ordem) em -Saida e sai com 0 só se tudo isso valer.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Pasta,      # os relatorio-<k>.txt das partes
    [Parameter(Mandatory)] [int] $Partes,
    [string] $Saida = '',
    [string[]] $PodemTerZero = @(),   # áreas que só rodam com uma variável de ambiente (Robustness: WHYNOT_SELFTEST_FUZZ)
    # Mac: o runner não tem placa de som nem tela de verdade, então FALHOU vira aviso (o check fica verde, como no
    # job inteiro de antes); parte ou área faltando, repetida ou com zero checagens continua derrubando
    [switch] $FalhasSoAvisam
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2

$problemas = [Collections.Generic.List[string]]::new()
$areas = @{}       # índice -> "Nome (parte k)"
$total = 0
$oks = 0
$falhas = [Collections.Generic.List[string]]::new()
$juntas = [Collections.Generic.List[string]]::new()

foreach ($k in 1..$Partes) {
    $arquivo = Join-Path $Pasta "relatorio-$k.txt"
    if (-not (Test-Path -LiteralPath $arquivo)) { $problemas.Add("a parte $k não deixou relatório ($arquivo)"); continue }
    $linhas = @(Get-Content -LiteralPath $arquivo -Encoding UTF8)
    $juntas.Add("######## parte $k de $Partes")
    $juntas.AddRange([string[]] $linhas)

    if (-not ($linhas | Where-Object { $_ -match '^(TODOS OS TESTES PASSARAM|\d+ TESTE\(S\) FALHARAM)' })) {
        $problemas.Add("a parte $k não terminou (o relatório para no meio)")
    }
    $daParte = 0
    $msParte = 0
    foreach ($l in $linhas) {
        if ($l.StartsWith('  ok: ')) { $oks++ }
        elseif ($l.StartsWith('  FALHOU: ')) { $falhas.Add("parte ${k}: $l") }
        elseif ($l -match '^## area (\d+)/(\d+) (\S+): (\d+) checagens em (\d+) ms$') {
            $i = [int] $Matches[1]; $n = [int] $Matches[2]
            if ($total -eq 0) { $total = $n }
            elseif ($n -ne $total) { $problemas.Add("a parte $k fala em $n áreas, outra em $total (apps de builds diferentes?)") }
            if ($areas.ContainsKey($i)) { $problemas.Add("a área $i ($($Matches[3])) rodou duas vezes: $($areas[$i]) e parte $k") }
            else { $areas[$i] = "$($Matches[3]) (parte $k)" }
            if ([int] $Matches[4] -eq 0 -and $PodemTerZero -notcontains $Matches[3]) { $problemas.Add("a área $i ($($Matches[3]), parte $k) rodou zero checagens") }
            $daParte++
            $msParte += [int] $Matches[5]
        }
    }
    if ($daParte -eq 0) { $problemas.Add("a parte $k não rodou nenhuma área") }
    Write-Host ("parte {0}: {1} áreas em {2:N1} min" -f $k, $daParte, ($msParte / 60000))
}

if ($total -eq 0) { $problemas.Add('nenhuma linha "## area" nos relatórios') }
foreach ($i in 1..([Math]::Max($total, 1))) {
    if ($total -gt 0 -and -not $areas.ContainsKey($i)) { $problemas.Add("a área $i de $total não rodou em nenhuma parte") }
}

if ($Saida) {
    $juntas.Add('')
    $juntas.Add($(if ($falhas.Count -eq 0 -and $problemas.Count -eq 0) { 'TODOS OS TESTES PASSARAM' } else { "$($falhas.Count + $problemas.Count) TESTE(S) FALHARAM" }))
    [IO.File]::WriteAllLines([IO.Path]::GetFullPath($Saida), $juntas, [Text.UTF8Encoding]::new($false))
}

Write-Host "Autoteste em $Partes partes: $oks ok, $($falhas.Count) falha(s), $($areas.Count) de $total áreas."
$falhas | ForEach-Object { Write-Host $_ -ForegroundColor Red }
$problemas | ForEach-Object { Write-Host "Problema: $_" -ForegroundColor Red }
if ($problemas.Count -gt 0) { exit 1 }
if ($falhas.Count -gt 0) {
    if ($FalhasSoAvisam) { Write-Host "::warning title=Autoteste: $($falhas.Count) falha(s)::o check fica verde; as falhas estão no log deste passo"; exit 0 }
    exit 1
}
exit 0
