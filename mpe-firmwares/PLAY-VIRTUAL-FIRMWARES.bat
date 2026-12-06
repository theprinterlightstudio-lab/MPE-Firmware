@echo off
rem ARBI MPE 1: the other firmwares' Virtual devices, each played by the Stream Deck plugin.
rem Serves the "virtual" folder beside this file on http://127.0.0.1:8793 (WSL Ubuntu-22.04) and opens it.
rem Close this window to stop.
cd /d "%~dp0virtual"
start "" http://127.0.0.1:8793/
wsl -d Ubuntu-22.04 --cd "%~dp0virtual" -- python3 -m http.server 8793 --bind 127.0.0.1
