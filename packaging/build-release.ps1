# Construit Encre puis les fichiers de release dans dist\ :
#   Encre-<version>-Setup.exe (installateur) et Encre-<version>-x64.zip (version portable).
param([string]$IsccPath)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$version = (Select-String -Path (Join-Path $root 'CMakeLists.txt') -Pattern 'project\(Encre VERSION ([0-9.]+)').Matches[0].Groups[1].Value
if (-not $version) { throw 'Version introuvable dans CMakeLists.txt' }

if (-not $IsccPath) {
    $IsccPath = @(
        (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'),
        (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe')
    ) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
}
if (-not $IsccPath) { throw 'Inno Setup 6 manquant : installez-le (winget install JRSoftware.InnoSetup) ou passez -IsccPath.' }

# build.ps1 copie aussi l'exe dans dist\ : si Encre y est ouvert, la copie échoue mais la compilation est faite.
try { & (Join-Path $root 'build.ps1') } catch { Write-Warning $_ }
$exe = Join-Path $root 'build\Release\Encre.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw 'La compilation a échoué.' }

$dist = Join-Path $root 'dist'
$stage = Join-Path $root 'build\zip'
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item -LiteralPath $exe, (Join-Path $root 'LICENSE') -Destination $stage
$zip = Join-Path $dist "Encre-$version-x64.zip"
Compress-Archive -Force -Path (Join-Path $stage '*') -DestinationPath $zip

& $IsccPath /Q "/DSourceRoot=$root" "/DExePath=$exe" "/DAppVersion=$version" "/DOutputDir=$dist" (Join-Path $PSScriptRoot 'Encre.iss')
if ($LASTEXITCODE) { throw "Inno Setup a échoué ($LASTEXITCODE)." }

Get-ChildItem $dist -Filter "Encre-$version*" | ForEach-Object {
    '{0,-28} {1,8:N0} Ko  SHA-256 {2}' -f $_.Name, ($_.Length / 1KB), (Get-FileHash $_.FullName).Hash
}
