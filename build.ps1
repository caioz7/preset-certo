# Gera dist\PresetCerto.exe
#   powershell -ExecutionPolicy Bypass -File build.ps1 -Preparar   (so na primeira vez: baixa Zig e WebView2 SDK)
#   powershell -ExecutionPolicy Bypass -File build.ps1
param([switch]$Preparar, [switch]$Teste)   # -Teste: copia separada (dist\PresetCerto-teste.exe), nao mexe nos dados do app normal
$ErrorActionPreference = 'Stop'
$raiz = $PSScriptRoot
$ferr = Join-Path $raiz 'ferramentas'
$zig = Join-Path $ferr 'ziglang\zig.exe'
$sdk = Join-Path $ferr 'webview2\sdk'
$wvVer = '1.0.4443.33'
$wvHash = 'A570CB0767DB31C525040C4F889AA32CEDBD71FF92D5FC2E0E98B85F9530D44B'

if ($Preparar) {
  New-Item -ItemType Directory -Force $ferr | Out-Null
  if (-not (Test-Path $zig)) {
    py -m pip install --target $ferr ziglang==0.17.1
    if ($LASTEXITCODE) { throw 'Falha ao baixar o Zig (precisa do Python).' }
  }
  if (-not (Test-Path "$sdk\LICENSE.txt")) {
    New-Item -ItemType Directory -Force "$ferr\webview2" | Out-Null
    $zip = "$ferr\webview2\webview2.zip"
    [Net.ServicePointManager]::SecurityProtocol = 'Tls12'
    Invoke-WebRequest -UseBasicParsing "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$wvVer/microsoft.web.webview2.$wvVer.nupkg" -OutFile $zip
    if ((Get-FileHash $zip).Hash -ne $wvHash) { throw 'O WebView2 SDK baixado nao confere com o esperado.' }
    Expand-Archive $zip $sdk -Force
  }
}
if (-not (Test-Path $zig) -or -not (Test-Path "$sdk\LICENSE.txt")) { throw 'Faltam ferramentas. Rode uma vez: build.ps1 -Preparar' }

$dist = Join-Path $raiz 'dist'
New-Item -ItemType Directory -Force $dist, "$ferr\cache" | Out-Null
$nome = if ($Teste) { 'PresetCerto-teste.exe' } else { 'PresetCerto.exe' }
$extra = if ($Teste) { @('-DAPP_ID=L\"PresetCertoTeste\"') } else { @() }
$env:ZIG_LOCAL_CACHE_DIR = Join-Path $ferr 'cache'
$env:ZIG_GLOBAL_CACHE_DIR = Join-Path $ferr 'cache'
$inc = Join-Path $sdk 'build\native\include'
$ldr = Join-Path $sdk 'build\native\x64'

Push-Location (Join-Path $raiz 'src')
try {
  if ([IO.File]::ReadAllText("$raiz\app\index.html") -notmatch "const VERSAO='(\d+)\.(\d+)(?:\.(\d+))?'") { throw 'Nao achei a versao (VERSAO) em app\index.html.' }
  $num = '{0},{1},{2},0' -f $matches[1], $matches[2], [int]$matches[3]
  $txt = $matches[0] -replace "^.*'(.+)'$", '$1'
  Set-Content "$ferr\cache\version.h" -Encoding ascii -Value "#define VER_NUM $num", "#define VER_STR `"$txt`""
  & $zig rc /:auto-includes gnu /i $ldr /i "$ferr\cache" /fo "$ferr\cache\app.res" app.rc
  if ($LASTEXITCODE) { throw 'Falha nos recursos (app.rc).' }
  & $zig cc -target x86_64-windows-gnu -municode "-Wl,--subsystem,windows" -Os -s -Wall -Wextra -isystem $inc -isystem compat `
    -o "$dist\$nome" $extra main.c scan.c "$ferr\cache\app.res" `
    -ladvapi32 -luser32 -lgdi32 -lshell32 -lshlwapi -lole32 -luuid -ldwmapi -lwindowscodecs
  if ($LASTEXITCODE) { throw 'Falha na compilacao.' }
} finally { Pop-Location }
Remove-Item "$dist\*.pdb", "$dist\*.lib" -ErrorAction SilentlyContinue
$e = Get-Item "$dist\$nome"
"Pronto: $($e.FullName) ($([math]::Round($e.Length/1KB)) KB)"
