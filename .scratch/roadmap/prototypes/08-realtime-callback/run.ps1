# PROTOTYPE — throwaway. One command to run the ticket-08 realtime callback probe.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File .scratch/roadmap/prototypes/08-realtime-callback/run.ps1
#
# Plays a quiet chord (about -32 dBFS) on the default output device in WASAPI
# shared mode, eight times for about 6 seconds each: two builds (the shipped
# kernel, and the patched control) times four runs (the device's own blocks, a
# resampled 22050 Hz stream, each callback split at random, and a swap delayed
# by three callbacks). No device setting changes.
#
# Compiles with MSVC from Visual Studio 2022 Build Tools into a temporary
# directory, Release-equivalent (/O2 /DNDEBUG) with symbols, so the allocation
# report can name the code that allocated. Outside the CMake build on purpose:
# nothing here is a target. Captured audio is left beside the executables.
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$root = (Resolve-Path (Join-Path $here '..\..\..\..')).Path

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * `
  -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

$out = Join-Path ([IO.Path]::GetTempPath()) ('modular-probe-08-' + [Guid]::NewGuid())
New-Item -ItemType Directory $out | Out-Null

function Build-Probe($name, $defines, $includes, $kernelSources) {
  $dir = Join-Path $out $name
  New-Item -ItemType Directory $dir | Out-Null
  $sources = @(Join-Path $here 'PROTOTYPE_probe.cpp') + $kernelSources
  $quoted = ($sources | ForEach-Object { "`"$_`"" }) -join ' '
  $inc = ($includes | ForEach-Object { "/I`"$_`"" }) -join ' '
  $cl = "cl /nologo /std:c++20 /EHsc /O2 /DNDEBUG /Zi /utf-8 $defines $inc " +
    "/Fo`"$dir\\`" /Fd`"$dir\probe.pdb`" /Fe`"$dir\probe.exe`" $quoted " +
    "/link /DEBUG ole32.lib avrt.lib dbghelp.lib"
  cmd /c "`"$vcvars`" >nul 2>&1 && $cl >`"$dir\build.log`" 2>&1"
  if ($LASTEXITCODE -ne 0) {
    Get-Content (Join-Path $dir 'build.log')
    throw "probe build failed: $name"
  }
  return $dir
}

$kernel = (Get-ChildItem (Join-Path $root 'kernel\src\*.cpp')).FullName
$common = @("$root\kernel\include", "$root\kernel\src", "$root\nodes\include")
$shipped = Build-Probe 'shipped' '' $common $kernel
$control = Build-Probe 'control' '/DPROBE_PATCHED' (@("$here\patched\include") + $common) `
  (@($kernel | Where-Object { (Split-Path $_ -Leaf) -ne 'Engine.cpp' }) +
   (Join-Path $here 'patched\src\Engine.cpp'))

foreach ($dir in @($shipped, $control)) {
  & (Join-Path $dir 'probe.exe') $dir
  if ($LASTEXITCODE -ne 0) { throw "probe exited with $LASTEXITCODE" }
}
