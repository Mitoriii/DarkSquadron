@echo off
rem Star Wars Dark Squadron (30 June 2004 prototype) - recompiled PC build
rem with the Operation Sandstorm campaign
cd /d "%~dp0"
if not exist darksquadron_prototype.xbe (
  if not exist game\default.xbe (
    echo Put DarkSquadron.exe, Launch.bat and the campaign folder in the folder that
    echo holds darksquadron_prototype.xbe and the data folder.
    pause
    exit /b 1
  )
)
if not exist game\default.xbe (
  echo Preparing the game folder, once only...
  mkdir game
  copy /y darksquadron_prototype.xbe game\default.xbe >nul
  xcopy /e /i /q /y data game\data >nul
  if exist last-user-jamie.txt copy /y last-user-jamie.txt game\ >nul
)
rem The campaign's levels, built from the prototype's own data: they replace
rem three files in the game folder's copy. The original data folder is not touched.
if exist campaign\lvlPack00.dat (
  fc /b campaign\data.dat.patch game\data\data.dat.patch >nul 2>nul || (
    echo Installing the campaign levels...
    copy /y campaign\lvlPack00.dat game\data\ >nul
    copy /y campaign\lvlPack00.dir game\data\ >nul
    copy /y campaign\data.dat.patch game\data\ >nul
  )
)
echo.
echo OPERATION SANDSTORM
echo   [Enter] play the campaign, from the first mission not completed yet
echo   1 to 8  start at that mission
echo   F       free flight, no missions
echo In game, F1 lists the missions and the free flight levels.
set CHOICE=
set /p CHOICE=Your choice: 
set DS_CAMPAIGN=1
set DS_MISSION=
for %%m in (1 2 3 4 5 6 7 8) do if "%CHOICE%"=="%%m" set /a DS_MISSION=%%m-1
if /i "%CHOICE%"=="F" (
  set DS_CAMPAIGN=0
  if exist game\startlvl.txt del game\startlvl.txt
)
echo.
echo Renderer:
echo   [Enter] graphics card (OpenGL, fast)
echo   S = software (slow, a reference if the picture looks wrong)
set RENDERER=
set /p RENDERER=Your choice: 
set RECOMP_GL=1
if /i "%RENDERER%"=="S" set RECOMP_GL=
set RECOMP_PB_EXEC=1
set RECOMP_FB_WINDOW=1
set RECOMP_WINDOW_SCALE=2
set RECOMP_GUEST_CPUS=1
set RECOMP_ASYNC_IO=1
set RECOMP_TITLE_KEVENTS=1
set RECOMP_AC97_READY=1
set RECOMP_USB=1
set RECOMP_KEYBOARD=1
set RECOMP_VBLANK=paced
set RECOMP_PB_WALK=dma
set RECOMP_PGRAPH_TRAP=1
set RECOMP_HEAP_RECLAIM=1
set DS_ASSERT_CONTINUE=1
set DS_GROUND_TEXTURE=1
set RECOMP_GL_STATS=1
set RECOMP_KSTATS=1
set RECOMP_AUDIO_LEVELS=1
set RECOMP_FLIP_PACING=1
set DS_TIMELOG=1
set DS_FAR_GROUND=1
set DS_BUILDINGS_ON_GROUND=1
set DS_BUILDING_COLLISION=1
set DS_RESTART_ON_NEXT_LEVEL=1
set DS_CAMPAIGN_LOG=1
echo Starting... the log is written to log.txt
DarkSquadron.exe 2> log.txt
