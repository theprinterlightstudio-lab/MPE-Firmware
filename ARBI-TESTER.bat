@echo off
rem ARBI MPE 1 local tester: the web suite (Install, Editor, Sound Designer, Sequencer) and the Virtual FM-1
rem at http://localhost:8791/ . Double-click to start, close this window (or Ctrl+C) to stop.
title ARBI MPE 1 tester
cd /d "%~dp0"
echo Starting the ARBI MPE 1 tester. Close FM Buddy before you connect a real FM-1.
start "" cmd /c "timeout /t 5 /nobreak >nul & start http://localhost:8791/"
wsl -d Ubuntu-22.04 --cd "%~dp0." -- sh ./arbi-tester.sh 8791
if errorlevel 1 (
  echo.
  echo WSL did not start the tester. Trying Windows Python with the prebuilt site folder...
  py -3 -m http.server 8791 --directory site || python -m http.server 8791 --directory site
)
pause
