@echo off
chcp 65001 >nul
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0SverTEF_PC.ps1" -Action flash -Model DP-666
pause
