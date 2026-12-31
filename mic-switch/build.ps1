param(
    [string]$MinGW = 'H:\sds_build\toolchain\msys64\mingw64\bin',
    [string]$AsciiWork = 'H:\sds_build\mic_v1_work'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = $PSScriptRoot
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force -Path $dist | Out-Null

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

Write-Host '[1/6] Compiling core objects...'
$objs = @()
foreach ($name in @('config', 'cycle', 'audio', 'monitor', 'osd', 'hotkey')) {
    $obj = Join-Path $workBuild "$name.o"
    & $cxx @flags '-c' (Join-Path $workSrc "$name.cpp") '-o' $obj
    if ($LASTEXITCODE -ne 0) { throw "Compile failed: $name.cpp" }
    $objs += $obj
}

Write-Host '[2/6] Compiling resources (app.ico + manifest + version)...'
$resObj = Join-Path $workBuild 'app-res.o'
& $windres '-I' $workRes (Join-Path $workRes 'app.rc') '-o' $resObj
if ($LASTEXITCODE -ne 0) { throw 'windres failed' }

Write-Host '[3/6] Linking MicSwitcher...'
$swOut = Join-Path $workBuild 'MicSwitcher.exe'
& $cxx @flags (Join-Path $workSrc 'switcher.cpp') @objs $resObj @staticLink '-mwindows' '-municode' '-s' @coreLibs '-o' $swOut
if ($LASTEXITCODE -ne 0) { throw 'MicSwitcher link failed' }

Write-Host '[4/6] Linking MicMuter...'
$mtOut = Join-Path $workBuild 'MicMuter.exe'
& $cxx @flags (Join-Path $workSrc 'muter.cpp') @objs $resObj @staticLink '-mwindows' '-municode' '-s' @coreLibs '-o' $mtOut
if ($LASTEXITCODE -ne 0) { throw 'MicMuter link failed' }

Write-Host '[5/6] Linking MicConfig...'
$cfgOut = Join-Path $workBuild 'MicConfig.exe'
& $cxx @flags (Join-Path $workSrc 'config_ui.cpp') @objs $resObj @staticLink '-mwindows' '-municode' '-s' @coreLibs '-o' $cfgOut
if ($LASTEXITCODE -ne 0) { throw 'MicConfig link failed' }

Write-Host '[6/6] Building & running CoreTests.exe...'
$testOut = Join-Path $workBuild 'CoreTests.exe'
& $cxx @flags (Join-Path $workTests 'core_tests.cpp') @objs @staticLink @coreLibs '-o' $testOut
if ($LASTEXITCODE -ne 0) { throw 'CoreTests link failed' }
& $testOut
if ($LASTEXITCODE -ne 0) { throw 'CoreTests failed' }

$cnSw = Join-Path $dist '一键切换麦克风.exe'
$cnMt = Join-Path $dist '一键静音麦克风.exe'
$cnCfg = Join-Path $dist '麦克风切换配置.exe'
Copy-Item -LiteralPath $swOut -Destination $cnSw -Force
Copy-Item -LiteralPath $mtOut -Destination $cnMt -Force
Copy-Item -LiteralPath $cfgOut -Destination $cnCfg -Force

Write-Host ("SUCCESS! 一键切换麦克风.exe={0:N0}B, 一键静音麦克风.exe={1:N0}B, 麦克风切换配置.exe={2:N0}B" -f `
    (Get-Item $cnSw).Length, (Get-Item $cnMt).Length, (Get-Item $cnCfg).Length)
