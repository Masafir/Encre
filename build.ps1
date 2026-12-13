param([switch]$Debug)
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Installer Visual Studio Build Tools : C++ Desktop, CMake et Windows SDK.' }
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC C++ x64 introuvable.' }
$cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path -LiteralPath $cmake)) { throw 'Composant CMake de Visual Studio manquant.' }
$config = if ($Debug) { 'Debug' } else { 'Release' }
$build = Join-Path $PSScriptRoot 'build'
& $cmake -S $PSScriptRoot -B $build -A x64
if ($LASTEXITCODE) { throw 'Configuration CMake échouée.' }
& $cmake --build $build --config $config --target Encre
if ($LASTEXITCODE) { throw 'Compilation échouée.' }
New-Item -ItemType Directory -Force (Join-Path $PSScriptRoot 'dist') | Out-Null
Copy-Item -LiteralPath (Join-Path $build "$config\Encre.exe") -Destination (Join-Path $PSScriptRoot 'dist\Encre.exe')
Write-Host "OK : dist\Encre.exe"
