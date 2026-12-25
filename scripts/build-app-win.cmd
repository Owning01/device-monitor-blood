@echo off
rem Builds the native Windows widget (devmon.app.main) -> build\devmon-app.exe.
rem Adjust the toolchain paths below to where Blood's Windows source, clang and
rem the MSVC build tools live on this machine.
setlocal
call "G:\Dev\toolchains\msvc\Install\VC\Auxiliary\Build\vcvars64.bat" >nul
set "PATH=G:\Dev\blood-win\src;G:\Dev\toolchains\llvm\bin;%PATH%"
set "BLOOD_CC=G:\Dev\toolchains\llvm\bin\clang.exe"
set "BLOOD_STD_STORE=G:\Dev\blood-win\src\std-store"
cd /d "%~dp0.."
call blood pkg lock >nul
if errorlevel 1 exit /b 1
call blood pkg fetch >nul
if errorlevel 1 exit /b 1
if not exist build mkdir build
call blood build devmon.app.main -o build\devmon-app.exe --release --opt s --lto thin
set "RC=%ERRORLEVEL%"
if "%RC%"=="0" powershell -NoProfile -ExecutionPolicy Bypass -File "scripts\gui-subsystem.ps1" -Exe "build\devmon-app.exe"
rem The WSL tool wrote package.lock; keep the locked hashes from git.
git checkout -- package.lock >nul 2>&1
exit /b %RC%
