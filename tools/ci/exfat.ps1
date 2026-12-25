<#
.SYNOPSIS
    CI: a troca da atualização num disco exFAT de verdade (sem hard link, como num pendrive). Só no CI: cria um VHD
    com o diskpart do Windows, formata em exFAT, troca o exe por --atualizar-de e confere a cópia do antigo.
#>
param([Parameter(Mandatory = $true)] [string] $ExeNovo)

$ErrorActionPreference = 'Stop'
$falhas = 0
function Conferir([bool] $ok, [string] $texto) {
    if ($ok) { Write-Host "  ok: $texto" } else { Write-Host "  FALHOU: $texto" -ForegroundColor Red; $script:falhas++ }
}
function Sha([string] $f) { (Get-FileHash -Algorithm SHA256 -LiteralPath $f).Hash.ToLower() }
function Invoke-Roteiro([string] $roteiro) {
    $f = Join-Path $env:RUNNER_TEMP 'diskpart.txt'
    Set-Content -Path $f -Value $roteiro -Encoding ascii
    diskpart.exe /s $f | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "diskpart falhou ($LASTEXITCODE)" }
}

$vhd = Join-Path $env:RUNNER_TEMP 'exfat.vhdx'
$letra = 'X'
Invoke-Roteiro "create vdisk file=`"$vhd`" maximum=1024 type=expandable`nselect vdisk file=`"$vhd`"`nattach vdisk`ncreate partition primary`nformat fs=exfat quick label=PENDRIVE`nassign letter=$letra"

try {
    $fs = (Get-Volume -DriveLetter $letra).FileSystem
    Conferir ($fs -eq 'exFAT') "o disco de teste é exFAT ($fs)"

    $app = "${letra}:\WHYNOT LAB"
    $rel = "${letra}:\release"
    New-Item -ItemType Directory -Force $app, "$rel\v2" | Out-Null
    Copy-Item -LiteralPath $ExeNovo "$app\WHYNOT LAB.exe"
    $sha1 = Sha "$app\WHYNOT LAB.exe"
    $tam1 = (Get-Item "$app\WHYNOT LAB.exe").Length

    $v2 = Join-Path $env:RUNNER_TEMP 'exe-v2.exe'
    Copy-Item -LiteralPath $ExeNovo $v2
    [IO.File]::AppendAllText($v2, 'x')   # outro sha: um byte no fim, que o Windows ignora
    $sha2 = Sha $v2
    Copy-Item -LiteralPath $v2 "$rel\v2\$sha2"

    $utf8 = New-Object Text.UTF8Encoding $false
    $m1 = [ordered] @{ formato = 1; versao = 'v1'; ordem = 100; arquivos = @([ordered] @{ caminho = 'WHYNOT LAB.exe'; tamanho = $tam1; sha256 = $sha1; tag = 'v1' }) }
    $m2 = [ordered] @{ formato = 1; versao = 'v2'; ordem = 200; arquivos = @([ordered] @{ caminho = 'WHYNOT LAB.exe'; tamanho = (Get-Item $v2).Length; sha256 = $sha2; tag = 'v2' }) }
    [IO.File]::WriteAllText("$app\manifesto.json", ($m1 | ConvertTo-Json -Depth 4), $utf8)
    [IO.File]::WriteAllText("$rel\manifesto.json", ($m2 | ConvertTo-Json -Depth 4), $utf8)

    $p = Start-Process -FilePath "$app\WHYNOT LAB.exe" -ArgumentList @('--atualizar-de', "`"$rel`"") -PassThru -Wait
    Conferir ($p.ExitCode -eq 0) "a troca no exFAT deu certo (saída $($p.ExitCode))"
    Conferir ((Sha "$app\WHYNOT LAB.exe") -eq $sha2) 'o exe da pasta é o novo'

    $copias = @(Get-ChildItem "$app\.atualizacao" -Recurse -File -Filter 'WHYNOT LAB.exe' | Where-Object { $_.Directory.Name -like 'antigo-*' })
    Conferir ($copias.Count -eq 1 -and (Sha $copias[0].FullName) -eq $sha1) 'o antigo ficou guardado por cópia, inteiro (sha certo)'
    Conferir (-not (Get-ChildItem "$app\.atualizacao" -Recurse -File -Filter '*.parcial')) 'não sobrou cópia pela metade (.parcial)'
    Conferir (-not (Test-Path "$app\.atualizacao\troca.txt")) 'não sobrou diário'
}
finally {
    Invoke-Roteiro "select vdisk file=`"$vhd`"`ndetach vdisk"
    Remove-Item -LiteralPath $vhd -Force -ErrorAction SilentlyContinue
}

if ($falhas -eq 0) { Write-Host 'EXFAT OK' } else { Write-Host "$falhas FALHA(S)" -ForegroundColor Red }
exit $falhas
