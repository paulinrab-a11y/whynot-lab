<#
.SYNOPSIS
    Gera o manifesto.json da atualização automática da WHYNOT LAB (src/app/Updater.h) para a pasta app de um pacote.

.DESCRIPTION
    Lista cada arquivo da pasta do app (a do WHYNOT LAB.exe) com o caminho, o tamanho e o SHA-256, e grava
    <PastaApp>\manifesto.json. O app instalado lê esse arquivo para saber a versão que tem; o da release diz a nova.

    Na release, cada arquivo fica como um arquivo chamado pelo próprio sha256. Com -Anterior (o manifesto da
    release publicada antes), o arquivo que não mudou aponta para a release antiga (campo "tag") e não sobe de novo:
    a biblioteca do piano sobe uma vez só. Com -Arquivos, copia para essa pasta só os arquivos que esta release
    precisa publicar, já com o nome do sha256.

    Recusa caminho que o app recusaria (.., unidade, barra invertida, caracteres que o Windows não aceita).
    Grava o JSON em UTF-8 sem BOM.

.EXAMPLE
    .\manifesto.ps1 -PastaApp dist\WHYNOT-LAB-app-beta-2026-12-10\app -Versao beta-2026-12-10 -Anterior anterior\manifesto.json -Arquivos dist\arquivos
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)] [string] $PastaApp,
    [Parameter(Mandatory = $true)] [string] $Versao,
    [string] $Anterior = '',
    [string] $Arquivos = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2
function Parar([string] $texto) { Write-Host "Parei: $texto" -ForegroundColor Red; exit 1 }

$tagValida = '^[A-Za-z0-9][A-Za-z0-9._-]{0,60}$'
if ($Versao -cnotmatch $tagValida) { Parar "versão inválida: $Versao" }

$PastaApp = (Resolve-Path -LiteralPath $PastaApp).Path.TrimEnd('\')
if (-not (Test-Path -LiteralPath (Join-Path $PastaApp 'WHYNOT LAB.exe'))) { Parar "não achei o WHYNOT LAB.exe em $PastaApp" }

# sha256 -> tag da release que já guarda esse conteúdo
$jaPublicado = @{}
if ($Anterior) {
    $velho = [IO.File]::ReadAllText((Resolve-Path -LiteralPath $Anterior).Path) | ConvertFrom-Json
    if ($velho.formato -ne 1) { Parar "o manifesto anterior não é do formato 1: $Anterior" }
    foreach ($a in $velho.arquivos) {
        if ($a.sha256 -cmatch '^[0-9a-f]{64}$' -and $a.tag -cmatch $tagValida) { $jaPublicado[$a.sha256] = $a.tag }
    }
    Write-Host "Manifesto anterior: $($velho.versao), $($jaPublicado.Count) arquivo(s) já publicado(s)"
}

if ($Arquivos) { New-Item -ItemType Directory -Force -Path $Arquivos | Out-Null }

$reservados = '^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\..*)?$'
$lista = New-Object System.Collections.Generic.List[object]
$novos = 0; $bytesNovos = 0

foreach ($f in Get-ChildItem -LiteralPath $PastaApp -Recurse -File -Force | Sort-Object FullName) {
    $caminho = $f.FullName.Substring($PastaApp.Length + 1).Replace('\', '/')
    if ($caminho -eq 'manifesto.json' -or $caminho -like '.atualizacao/*') { continue }

    # as mesmas regras do isSafePath do app
    foreach ($parte in $caminho.Split('/')) {
        if ($parte -eq '' -or $parte -eq '.' -or $parte -eq '..' -or $parte.EndsWith('.') -or $parte.EndsWith(' ') -or
            $parte -match '[:<>"|?*\x00-\x1f]' -or $parte -imatch $reservados) { Parar "caminho que o app recusaria: $caminho" }
    }
    if ($caminho.Length -gt 200) { Parar "caminho longo demais (o app aceita até 200): $caminho" }

    $sha = (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $tag = if ($jaPublicado.ContainsKey($sha)) { $jaPublicado[$sha] } else { $Versao }

    if ($tag -eq $Versao) {
        $novos++; $bytesNovos += $f.Length
        if ($Arquivos) {
            $alvo = Join-Path $Arquivos $sha
            if (-not (Test-Path -LiteralPath $alvo)) { Copy-Item -LiteralPath $f.FullName -Destination $alvo }
        }
    }

    $lista.Add([ordered] @{ caminho = $caminho; tamanho = $f.Length; sha256 = $sha; tag = $tag })
}

# ordem: quando a release foi montada (segundos UTC). O app só troca por uma release de ordem maior: nunca volta para
# uma mais velha, mesmo que ela seja marcada como a última no GitHub (Updater.h, isNewer). Sempre maior que a da
# release anterior: um relógio adiantado numa montagem não prende as seguintes (a próxima é a anterior + 1).
$ordem = [DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
# (StrictMode: a release anterior pode não ter o campo, como a 24b)
if ($Anterior -and $velho.PSObject.Properties['ordem']) {
    $ordemAnterior = [int64] $velho.ordem
    if ($ordem -le $ordemAnterior) {
        Write-Host "Aviso: o relógio daqui ($ordem) não passa da ordem da release anterior ($ordemAnterior); uso a anterior + 1"
        $ordem = $ordemAnterior + 1
    }
}
$manifesto = [ordered] @{ formato = 1; versao = $Versao; ordem = $ordem; arquivos = $lista.ToArray() }
$json = $manifesto | ConvertTo-Json -Depth 4
[IO.File]::WriteAllText((Join-Path $PastaApp 'manifesto.json'), $json, (New-Object System.Text.UTF8Encoding $false))

Write-Host ("manifesto.json: {0} arquivo(s); {1} novo(s) nesta release ({2:N1} MB), o resto já está publicado" -f $lista.Count, $novos, ($bytesNovos / 1MB))
exit 0
