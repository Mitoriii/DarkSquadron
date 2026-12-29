@echo off
rem Dark Squadron (30 June 2004 prototype) - builds the PC version from your own copy of the prototype.
rem   Install.bat "D:\path\to\the folder with darksquadron_prototype.xbe and data"
rem Needs an Internet connection the first time: it downloads uv (which fetches Python and the
rem capstone package for the installer), the xboxrecomp recompiler and the GCC compiler.
setlocal
cd /d "%~dp0"
set UV=
uv --version >nul 2>nul
if not errorlevel 1 set UV=uv
if not defined UV if exist build\uv\uv.exe set UV=build\uv\uv.exe
if not defined UV (
  echo Downloading uv, 15 MB...
  if not exist build\uv mkdir build\uv
  curl -L --fail -o build\uv\uv.zip https://github.com/astral-sh/uv/releases/download/0.13.6/uv-x86_64-pc-windows-msvc.zip || goto :fail
  tar -xf build\uv\uv.zip -C build\uv || goto :fail
  set UV=build\uv\uv.exe
)
"%UV%" run --no-project --python 3.12 --with capstone install\install.py %*
if errorlevel 1 goto :fail
echo.
pause
exit /b 0
:fail
echo.
echo The installation did not finish. The lines above say why.
pause
exit /b 1
