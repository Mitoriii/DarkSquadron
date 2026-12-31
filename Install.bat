@echo off
rem Dark Squadron (30 June 2004 prototype) - builds the PC version from your own copy of the prototype.
rem   Install.bat "D:\path\to\the folder with darksquadron_prototype.xbe and data"
rem Double-clicked, it opens the launcher (DarkSquadronLauncher.exe) if it is there: a window that
rem asks for the folders and runs this file. Without it, the folders are asked for here.
rem Needs an Internet connection the first time: it downloads uv (which fetches Python and the
rem capstone package for the installer), the xboxrecomp recompiler and the GCC compiler.
setlocal
cd /d "%~dp0"
if "%~1"=="" if not defined DS_INSTALL_PROGRESS if exist DarkSquadronLauncher.exe (
  start "" DarkSquadronLauncher.exe
  exit /b 0
)
set BUILD=build
if defined DS_INSTALL_WORK set "BUILD=%DS_INSTALL_WORK%"
set UV=
uv --version >nul 2>nul
if not errorlevel 1 set UV=uv
if not defined UV if exist "%BUILD%\uv\uv.exe" set "UV=%BUILD%\uv\uv.exe"
if not defined UV (
  echo Downloading uv, 15 MB...
  if not exist "%BUILD%\uv" mkdir "%BUILD%\uv"
  curl -sSL --fail -o "%BUILD%\uv\uv.zip" https://github.com/astral-sh/uv/releases/download/0.13.6/uv-x86_64-pc-windows-msvc.zip || goto :fail
  tar -xf "%BUILD%\uv\uv.zip" -C "%BUILD%\uv" || goto :fail
  set "UV=%BUILD%\uv\uv.exe"
)
"%UV%" run --no-project --python 3.12 --with capstone install\install.py %*
if errorlevel 1 goto :fail
echo.
if not defined DS_INSTALL_PROGRESS pause
exit /b 0
:fail
echo.
echo The installation did not finish. The lines above say why.
if not defined DS_INSTALL_PROGRESS pause
exit /b 1
