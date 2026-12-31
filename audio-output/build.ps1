param(
    [string]$MinGW = 'H:\sds_build\toolchain\msys64\mingw64\bin',
    [string]$AsciiWork = 'H:\sds_build\v2_work'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = $PSScriptRoot
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force -Path $dist | Out-Null

# Mirror to pure-ASCII path because MinGW GCC on Windows cannot handle non-ASCII source/TMP paths
$workSrc = Join-Path $AsciiWork 'src'
$workRes = Join-Path $AsciiWork 'resources'
$workTests = Join-Path $AsciiWork 'tests'
$workBuild = Join-Path $AsciiWork 'build'
$workTmp = Join-Path $AsciiWork 'tmp'
New-Item -ItemType Directory -Force -Path $workSrc, $workRes, $workTests, $workBuild, $workTmp | Out-Null

Copy-Item -Path (Join-Path $root 'src\*') -Destination $workSrc -Force
Copy-Item -Path (Join-Path $root 'resources\*') -Destination $workRes -Force
Copy-Item -Path (Join-Path $root 'tests\*') -Destination $workTests -Force

$env:PATH = "$MinGW;$env:PATH"
$env:TMP = $workTmp
$env:TEMP = $workTmp

$cxx = Join-Path $MinGW 'g++.exe'
$windres = Join-Path $MinGW 'windres.exe'

$flags = @(
    '-std=c++17', '-O2', '-Wall', '-Wextra',
    '-DUNICODE', '-D_UNICODE', '-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX', '-D_WIN32_WINNT=0x0A00',
    '-I', $workSrc
)
$staticLink = @('-static', '-static-libgcc', '-static-libstdc++')
$coreLibs = @('-lole32', '-luuid', '-lwinmm', '-lshell32', '-lgdi32', '-lgdiplus', '-lmfplat', '-lmfreadwrite', '-lmfuuid', '-ldwmapi', '-lcomdlg32', '-luser32', '-lruntimeobject')

Write-Host '[1/5] Compiling core objects...'
$objs = @()
foreach ($name in @('config', 'cycle', 'audio', 'monitor', 'osd', 'hotkey')) {
    $obj = Join-Path $workBuild "$name.o"
    & $cxx @flags '-c' (Join-Path $workSrc "$name.cpp") '-o' $obj
    if ($LASTEXITCODE -ne 0) { throw "Compile failed: $name.cpp" }
    $objs += $obj
}

Write-Host '[2/5] Compiling resources (app.ico + manifest + version)...'
$resObj = Join-Path $workBuild 'app-res.o'
& $windres '-I' $workRes (Join-Path $workRes 'app.rc') '-o' $resObj
if ($LASTEXITCODE -ne 0) { throw 'windres failed' }

Write-Host '[3/5] Linking Switcher.exe...'
$switcherOut = Join-Path $workBuild 'Switcher.exe'
& $cxx @flags (Join-Path $workSrc 'switcher.cpp') @objs $resObj @staticLink '-mwindows' '-municode' '-s' @coreLibs '-o' $switcherOut
if ($LASTEXITCODE -ne 0) { throw 'Switcher link failed' }

Write-Host '[4/5] Linking Config.exe...'
$configOut = Join-Path $workBuild 'Config.exe'
& $cxx @flags (Join-Path $workSrc 'config_ui.cpp') @objs $resObj @staticLink '-mwindows' '-municode' '-s' @coreLibs '-o' $configOut
if ($LASTEXITCODE -ne 0) { throw 'Config link failed' }

Write-Host '[5/5] Building & running CoreTests.exe...'
$testOut = Join-Path $workBuild 'CoreTests.exe'
& $cxx @flags (Join-Path $workTests 'core_tests.cpp') @objs @staticLink @coreLibs '-o' $testOut
if ($LASTEXITCODE -ne 0) { throw 'CoreTests link failed' }
& $testOut
if ($LASTEXITCODE -ne 0) { throw 'CoreTests failed' }

Remove-Item -LiteralPath (Join-Path $dist 'Switcher.exe') -ErrorAction SilentlyContinue
Remove-Item -LiteralPath (Join-Path $dist 'Config.exe') -ErrorAction SilentlyContinue

$cnSwitcher = Join-Path $dist '一键切换音频.exe'
$cnConfig = Join-Path $dist '音频切换配置.exe'
Copy-Item -LiteralPath $switcherOut -Destination $cnSwitcher -Force
Copy-Item -LiteralPath $configOut -Destination $cnConfig -Force

$swSize = (Get-Item $cnSwitcher).Length
$cfgSize = (Get-Item $cnConfig).Length
Write-Host ("SUCCESS! 一键切换音频.exe = {0:N0} bytes, 音频切换配置.exe = {1:N0} bytes" -f $swSize, $cfgSize)
