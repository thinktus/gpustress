@echo off
rem ---------------------------------------------------------------------------
rem gpustress build (Windows)  ->  gpustress.exe
rem
rem How it works: the kernels are compiled once per GPU architecture into small
rem cubins, those are packed into a C++ array, and the host loads whichever
rem cubin matches the card it finds -- through the driver API, with no CUDA
rem runtime linked at all. So one binary runs on a Maxwell card behind a 2016
rem driver and on a Blackwell card behind a 2026 driver.
rem
rem Needs on the BUILD machine: CUDA Toolkit (nvcc), MSVC (cl), Python 3.
rem None of them are needed on the machine that runs the stress test.
rem
rem The architecture list is READ FROM NVCC (--list-gpu-arch) and filtered by
rem WANT below, instead of being hardcoded per CUDA version, so a newer toolkit
rem picks up new GPUs on its own. build.sh uses the same whitelist and the same
rem algorithm, so the two stay in step by construction.
rem ---------------------------------------------------------------------------
setlocal enabledelayedexpansion
cd /d "%~dp0"

rem ---- 1. nvcc -------------------------------------------------------------
set "NVCC="
for /f "delims=" %%p in ('where nvcc 2^>nul') do if not defined NVCC set "NVCC=%%p"
if not defined NVCC if defined CUDA_PATH if exist "%CUDA_PATH%\bin\nvcc.exe" set "NVCC=%CUDA_PATH%\bin\nvcc.exe"
if not defined NVCC (
  for /f "delims=" %%d in ('dir /b /ad /o-n "%ProgramFiles%\NVIDIA GPU Computing Toolkit\CUDA\v*" 2^>nul') do (
    if not defined NVCC if exist "%ProgramFiles%\NVIDIA GPU Computing Toolkit\CUDA\%%d\bin\nvcc.exe" (
      set "NVCC=%ProgramFiles%\NVIDIA GPU Computing Toolkit\CUDA\%%d\bin\nvcc.exe"
    )
  )
)
if not defined NVCC (
  echo [x] nvcc not found.
  echo     Install the CUDA Toolkit, then run this again. Searched:
  echo       PATH, CUDA_PATH, "%ProgramFiles%\NVIDIA GPU Computing Toolkit\CUDA\v*"
  exit /b 2
)
echo [*] nvcc: %NVCC%

rem ---- 2. MSVC -------------------------------------------------------------
where cl >nul 2>nul
if errorlevel 1 (
  set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
  if exist "!VSWHERE!" (
    for /f "usebackq delims=" %%i in (`"!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
    if defined VSPATH if exist "!VSPATH!\VC\Auxiliary\Build\vcvars64.bat" (
      echo [*] loading MSVC environment from !VSPATH!
      call "!VSPATH!\VC\Auxiliary\Build\vcvars64.bat" >nul
    )
  )
)
where cl >nul 2>nul
if errorlevel 1 (
  echo [x] cl.exe not found. Install "Visual Studio Build Tools" with the C++ workload,
  echo     then run this from an "x64 Native Tools Command Prompt".
  exit /b 2
)

rem ---- 3. python -----------------------------------------------------------
set "PY="
for /f "delims=" %%p in ('where python 2^>nul') do if not defined PY set "PY=%%p"
if not defined PY for /f "delims=" %%p in ('where py 2^>nul') do if not defined PY set "PY=%%p"
if not defined PY (
  echo [x] Python 3 not found. It turns the cubins into a C++ array.
  exit /b 2
)
echo [*] python: !PY!

rem ---- 4. toolkit version --------------------------------------------------
set "CUDAVER="
set "TMPVER=%TEMP%\gpustress_nvccver.txt"
"%NVCC%" --version > "%TMPVER%" 2>&1
for /f "tokens=5" %%v in ('findstr /i "release" "%TMPVER%"') do set "CUDAVER=%%v"
del /q "%TMPVER%" 2>nul
if not defined CUDAVER (
  echo [x] could not parse the nvcc version
  exit /b 2
)
echo [*] CUDA version: !CUDAVER!

rem ---- 5. arch list: ask nvcc, keep the whitelist ---------------------------
rem WANT = architectures this code is meant to run on. Whatever nvcc does not
rem list is skipped silently, so one list covers every toolkit version.
set "WANT=50 52 60 61 70 75 80 86 89 90 100 101 103 120 121"
set "ARCHOUT=%TEMP%\gpustress_arch.txt"
set "ARCHKEEP=%TEMP%\gpustress_arch_keep.txt"
"%NVCC%" --list-gpu-arch > "%ARCHOUT%" 2>nul
if errorlevel 1 (
  echo [x] nvcc --list-gpu-arch failed - needs CUDA 11.5 or newer
  exit /b 2
)
rem filter with findstr outside any loop, then read the survivors back
del /q "%ARCHKEEP%" 2>nul
for %%a in (%WANT%) do findstr /x /c:"compute_%%a" "%ARCHOUT%" >> "%ARCHKEEP%" 2>nul
if not exist "%ARCHKEEP%" (
  echo [x] nvcc listed no arch this whitelist knows. Compare:
  echo      "%NVCC%" --list-gpu-arch
  echo     with WANT near the top of %~nx0
  exit /b 2
)
set "HIT="
set "TOP="
for /f "usebackq tokens=1" %%a in ("%ARCHKEEP%") do (
  set "ONE=%%a"
  set "ONE=!ONE:compute_=!"
  set "HIT=!HIT! !ONE!"
  set "TOP=!ONE!"
)
del /q "%ARCHOUT%" "%ARCHKEEP%" 2>nul
if not defined TOP (
  echo [x] nvcc listed no arch this whitelist knows
  exit /b 2
)
echo [*] architectures:!HIT!   +PTX !TOP!

rem ---- 6. one cubin per architecture ---------------------------------------
if not exist cubins mkdir cubins
del /q cubins\*.cubin cubins\*.ptx 2>nul
for %%a in (!HIT!) do (
  echo     sm_%%a
  "%NVCC%" -cubin -arch=sm_%%a -Wno-deprecated-gpu-targets -allow-unsupported-compiler -o cubins\sm_%%a.cubin kernels.cu
  if errorlevel 1 (
    echo [x] cubin build failed for sm_%%a
    exit /b 1
  )
)

rem ---- 7. PTX fallback, for cards newer than this toolkit -------------------
echo [*] PTX compute_!TOP!
"%NVCC%" -ptx -arch=compute_!TOP! -Wno-deprecated-gpu-targets -allow-unsupported-compiler -o cubins\compute_!TOP!.ptx kernels.cu
if errorlevel 1 (
  echo [x] PTX build failed
  exit /b 1
)

rem ---- 8. embed, then build the host ---------------------------------------
"!PY!" gen_header.py
if errorlevel 1 (
  echo [x] gen_header.py failed
  exit /b 1
)

rem ---- 9. icon + version resource ------------------------------------------
set "RC="
for /f "delims=" %%p in ('where rc 2^>nul') do if not defined RC set "RC=%%p"
if not defined RC if defined WindowsSdkDir if exist "!WindowsSdkDir!bin\!WindowsSdkVersion!x64\rc.exe" (
  set "RC=!WindowsSdkDir!bin\!WindowsSdkVersion!x64\rc.exe"
)
if not defined RC (
  for /f "delims=" %%d in ('dir /b /ad /o-n "%ProgramFiles(x86)%\Windows Kits\10\bin\10.*" 2^>nul') do (
    if not defined RC if exist "%ProgramFiles(x86)%\Windows Kits\10\bin\%%d\x64\rc.exe" (
      set "RC=%ProgramFiles(x86)%\Windows Kits\10\bin\%%d\x64\rc.exe"
    )
  )
)
if not defined RC (
  echo [x] rc.exe not found. Install the Windows 10 SDK.
  exit /b 2
)
echo [*] compiling icon resource...
"!RC!" /nologo /fo gpustress.res gpustress.rc
if errorlevel 1 (
  echo [x] resource compile failed - check gpustress.rc / gpustress.ico
  exit /b 1
)

echo [*] compiling host + GUI...
rem One binary, two faces: gui.cpp owns wWinMain, gpustress.cpp owns the console
rem side and is reached through "--cli". Both objects are linked into a single
rem WINDOWS-subsystem exe, so there is no second file to ship or to find.
rem gpustress.res carries the icon (7 sizes) and the Explorer version block.
cl /nologo /O2 /std:c++17 /EHsc /utf-8 /DUNICODE /D_UNICODE gui.cpp gpustress.cpp gfx3d.cpp kernels_data.cpp gpustress.res ^
   /link /SUBSYSTEM:WINDOWS /OUT:gpustress.exe
if errorlevel 1 (
  echo [x] build failed, paste the errors above
  exit /b 1
)

del /q *.obj gpustress.res 2>nul
echo.
echo [ok] gpustress.exe built  (icon embedded; double-click = GUI, --cli = console)
echo     run the self test first:  gpustress.exe --cli --selftest
echo     the cubins it carries are in cubins\  (one per architecture)
exit /b 0
