@echo off
rem Builds the CLI + agent (devmon.main) -> build\devmon-cli.exe.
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
call blood build devmon.main -o build\devmon-cli.exe
set "RC=%ERRORLEVEL%"
rem The WSL tool wrote package.lock; keep the locked hashes from git.
git checkout -- package.lock >nul 2>&1
exit /b %RC%
