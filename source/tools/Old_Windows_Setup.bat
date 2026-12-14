@echo off
color 1F
title OLD WINDOWS SETUP - SverTEF (XP / 7 / 8 / 8.1)
cd /d "%~dp0"
set ESP=
for /r %%f in (esptool*.exe) do if not defined ESP set "ESP=%%f"
if not defined ESP (echo esptool.exe not found in this folder. & pause & exit /b 1)
:menu
cls
echo  ==============================================
echo     OLD WINDOWS SETUP  -  SverTEF MOD
echo     Windows XP / 7 / 8 / 8.1  (classic style)
echo  ==============================================
echo     1. Flash DP-666
echo     2. Flash TEF6686 (blue)
echo     3. Backup flash to file
echo     4. Exit
echo  ==============================================
set /p C=  Select 1-4:
if "%C%"=="1" set M=DP-666& goto askport
if "%C%"=="2" set M=TEF6686& goto askport
if "%C%"=="3" goto backup
if "%C%"=="4" exit /b 0
goto menu
:askport
set /p PORT=  COM port (e.g. COM5):
set D=%~dp0firmware\%M%
echo  Trying auto-reset (no BOOT button)...
"%ESP%" --chip esp32 --port %PORT% --baud 460800 --before default_reset --after hard_reset write_flash -z --flash_mode dio --flash_freq 80m --flash_size 4MB 0x1000 "%D%\bootloader.bin" 0x8000 "%D%\partitions.bin" 0x10000 "%D%\firmware.bin"
if errorlevel 1 (
  echo  Auto-reset failed. Hold BOOT, press Enter, release after start.
  set /p W=  Press Enter with BOOT held:
  "%ESP%" --chip esp32 --port %PORT% --baud 460800 --before no_reset --after hard_reset write_flash -z --flash_mode dio --flash_freq 80m --flash_size 4MB 0x1000 "%D%\bootloader.bin" 0x8000 "%D%\partitions.bin" 0x10000 "%D%\firmware.bin"
)
pause
goto menu
:backup
set /p PORT=  COM port (e.g. COM5):
"%ESP%" --chip esp32 --port %PORT% --baud 460800 --before default_reset --after hard_reset read_flash 0 0x400000 "%~dp0SverTEF_backup.bin"
if errorlevel 1 (
  echo  Hold BOOT, press Enter.
  set /p W=  Press Enter with BOOT held:
  "%ESP%" --chip esp32 --port %PORT% --baud 460800 --before no_reset --after hard_reset read_flash 0 0x400000 "%~dp0SverTEF_backup.bin"
)
pause
goto menu
