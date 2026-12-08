@echo off
rem Build ScreenAutoOff (C++ / Win32 + GDI+)
rem Requires w64devkit. Set W64DEVKIT env var to its bin folder,
rem default: C:\w64devkit\bin (junction to the real install, avoids spaces in path)
setlocal
set ROOT=%~dp0..
set SRC=%ROOT%\cpp\src
set RES=%ROOT%\cpp\res
set OUT=%ROOT%\..\_build\ScreenAutoOff-cpp
if "%W64DEVKIT%"=="" set W64DEVKIT=C:\w64devkit\bin
set GPP=%W64DEVKIT%\g++.exe
set WINDRES=%W64DEVKIT%\windres.exe
rem windres shells out to cpp, so the toolchain must be on PATH
set PATH=%W64DEVKIT%;%PATH%

if not exist "%OUT%" mkdir "%OUT%"

rem Icon resource: windres needs -O coff and --target=pe-x86-64 or ld rejects it.
"%WINDRES%" -O coff --target=pe-x86-64 -i "%RES%\app.rc" -o "%RES%\app.res"
if errorlevel 1 (
  echo WINDRES FAILED
  exit /b 1
)

"%GPP%" -std=c++17 -O2 -municode -mwindows ^
  -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-write-strings ^
  -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX ^
  "%SRC%\main.cpp" ^
  "%SRC%\config.cpp" "%SRC%\scheduler.cpp" "%SRC%\power.cpp" "%SRC%\engine.cpp" ^
  "%SRC%\ui_main.cpp" "%SRC%\ui_picker.cpp" ^
  "%SRC%\daemon.cpp" "%SRC%\autostart.cpp" "%SRC%\brightness.cpp" ^
  "%RES%\app.res" ^
  -o "%OUT%\ScreenAutoOff.exe" ^
  -lgdiplus -lpowrprof -lshell32 -luser32 -ladvapi32 -lgdi32 -lole32 -loleaut32 -lwbemuuid -luuid ^
  -static -static-libgcc -static-libstdc++ -s ^
  -Wl,--subsystem,windows

if errorlevel 1 (
  echo BUILD FAILED
  exit /b 1
)
for %%F in ("%OUT%\ScreenAutoOff.exe") do echo ScreenAutoOff.exe  %%~zF bytes
endlocal
