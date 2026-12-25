<#
.SYNOPSIS
    CI: confere que toda área do autoteste está na tabela do src/app/SelfTest.cpp, e só lá.

.DESCRIPTION
    O autoteste em partes (--parte k/n) só roda o que está na tabela AREA/TIMED. Uma chamada solta
    "runXSelfTest (ctx);" rodaria em todas as partes (e o git junta uma lista antiga sem conflito); uma área
    declarada (void runXSelfTest (SelfTestContext&), no SelfTestAreas.h ou no SelfTest.cpp) que não está na tabela
    não rodaria em parte nenhuma. Os dois casos falham aqui, e também uma área repetida na tabela e uma área
    declarada no SelfTestKit.h (que todas as áreas incluem: cada linha nova lá recompilava o autoteste inteiro).
#>
[CmdletBinding()]
param(
    [string] $Raiz = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2
if (-not $Raiz) { $Raiz = Split-Path (Split-Path $PSScriptRoot) }

$selfTest = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $Raiz 'src/app/SelfTest.cpp')
$kit = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $Raiz 'src/app/selftest/SelfTestKit.h')
$areasH = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $Raiz 'src/app/selftest/SelfTestAreas.h')

$problemas = [Collections.Generic.List[string]]::new()

foreach ($m in [regex]::Matches($selfTest, 'run(\w+)SelfTest\s*\(\s*ctx\s*\)\s*;')) {
    $problemas.Add("chamada solta no SelfTest.cpp: run$($m.Groups[1].Value)SelfTest (ctx); (escreva AREA ($($m.Groups[1].Value)) na tabela)")
}

# o SelfTestKit.h é incluído por todas as áreas: uma declaração de área lá recompila as ~220 (vai no SelfTestAreas.h)
foreach ($m in [regex]::Matches($kit, 'void\s+run(\w+)SelfTest\s*\(\s*SelfTestContext\s*&')) {
    $problemas.Add("a área $($m.Groups[1].Value) está declarada no SelfTestKit.h: declare no SelfTestAreas.h (o Kit é incluído por todas as áreas)")
}

$declaradas = @([regex]::Matches($areasH + "`n" + $selfTest, 'void\s+run(\w+)SelfTest\s*\(\s*SelfTestContext\s*&\s*\)') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
$tabela = @([regex]::Matches($selfTest, '(?m)^\s*(?:AREA|TIMED)\s*\((\w+)\)\s*,') | ForEach-Object { $_.Groups[1].Value })

foreach ($n in $declaradas) { if ($tabela -notcontains $n) { $problemas.Add("a área $n está declarada e não está na tabela do SelfTest.cpp: não rodaria em parte nenhuma") } }
foreach ($n in $tabela) { if ($declaradas -notcontains $n) { $problemas.Add("a tabela tem $n, que não está declarada (void run${n}SelfTest (SelfTestContext&))") } }
$tabela | Group-Object | Where-Object Count -gt 1 | ForEach-Object { $problemas.Add("a área $($_.Name) está $($_.Count) vezes na tabela") }

if ($problemas.Count -gt 0) {
    $problemas | ForEach-Object { Write-Host $_ -ForegroundColor Red }
    exit 1
}
Write-Host "Áreas do autoteste: $($tabela.Count) na tabela, todas declaradas, nenhuma chamada solta."
exit 0
