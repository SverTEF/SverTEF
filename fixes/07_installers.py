# SverTEF fix 07: strict main installer + Old Windows setup (XP/7/8) + no-BOOT cascade for old firmware
import io, os, re, sys
os.makedirs('source/tools', exist_ok=True)
def w(path, text, crlf=False):
    io.open(path, 'w', encoding='utf-8', newline='').write(text.replace('\n', '\r\n') if crlf else text)

w('source/tools/SverTEF_PC.ps1', r'''# SverTEF PC core. -Action shot|flash|backup -Model DP-666|TEF6686 -Port COMx -Mode auto|boot|old
param([string]$Port="", [string]$Action="", [string]$Model="DP-666", [string]$Mode="auto")
$ErrorActionPreference = "Continue"
Add-Type -AssemblyName System.Drawing
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $Port) {
  $ports = [System.IO.Ports.SerialPort]::GetPortNames()
  if ($ports.Count -eq 0) { Write-Host "COM-порты не найдены. Подключите приёмник по USB."; exit 1 }
  Write-Host ("Порты: " + ($ports -join ', ')); $Port = Read-Host "COM-порт (например COM5)"
}
$Esp = Get-ChildItem -Path $here -Recurse -Filter "esptool*.exe" | Select-Object -First 1
function FwDir { Join-Path $here ("firmware\" + $Model) }
function Open-Port([int]$tmo=20000) {
  $p = New-Object System.IO.Ports.SerialPort $Port,115200,None,8,One
  $p.ReadTimeout=$tmo; $p.WriteTimeout=5000; $p.DtrEnable=$false; $p.RtsEnable=$false
  $p.Open(); Start-Sleep -Milliseconds 300; $p.DiscardInBuffer(); return $p
}
function Try-Esp([string]$before, [string[]]$op) {
  if (-not $Esp) { Write-Host "esptool.exe не найден в папке установщика."; return 99 }
  & $Esp.FullName --chip esp32 --port $Port --baud 921600 --before $before --after hard_reset @op
  return $LASTEXITCODE
}
function FlashOp { $d=FwDir; @('write_flash','-z','--flash_mode','dio','--flash_freq','80m','--flash_size','4MB','0x1000',(Join-Path $d 'bootloader.bin'),'0x8000',(Join-Path $d 'partitions.bin'),'0x10000',(Join-Path $d 'firmware.bin')) }
function Pulse([int]$v) {
  $p = New-Object System.IO.Ports.SerialPort $Port,115200,None,8,One
  $p.DtrEnable=$false; $p.RtsEnable=$false; $p.Open(); Start-Sleep -Milliseconds 100
  if ($v -eq 1) { $p.RtsEnable=$true; Start-Sleep -Milliseconds 100; $p.DtrEnable=$true; $p.RtsEnable=$false; Start-Sleep -Milliseconds 50; $p.DtrEnable=$false }
  else { $p.DtrEnable=$true; Start-Sleep -Milliseconds 100; $p.RtsEnable=$true; $p.DtrEnable=$false; Start-Sleep -Milliseconds 50; $p.RtsEnable=$false }
  Start-Sleep -Milliseconds 150; $p.Close()
}
function Do-Flash {
  $d = FwDir
  foreach ($n in @('firmware.bin','bootloader.bin','partitions.bin')) { if (-not (Test-Path (Join-Path $d $n))) { Write-Host ("Нет файла: " + (Join-Path $d $n)); return } }
  if ($Mode -eq "boot") { Write-Host "Зажмите BOOT, нажмите Enter, отпустите после начала записи."; Read-Host "Enter с зажатым BOOT"; Try-Esp "no_reset" (FlashOp); return }
  if ($Mode -ne "old") {
    try { $p = Open-Port 3000; $p.WriteLine("SVBOOT"); $r=$p.ReadLine(); $p.Close()
          if ($r -like "*SVBOOT*") { Write-Host "Способ 1: команда прошивки - OK"; Start-Sleep -Milliseconds 1200; if ((Try-Esp "no_reset" (FlashOp)) -eq 0) { Write-Host "Готово."; return } } } catch { try{$p.Close()}catch{} }
    Write-Host "Способ 2: стандартный автосброс esptool..."
    if ((Try-Esp "default_reset" (FlashOp)) -eq 0) { Write-Host "Готово."; return }
    Write-Host "Способ 3: DTR/RTS вариант A..."
    Pulse 1; if ((Try-Esp "no_reset" (FlashOp)) -eq 0) { Write-Host "Готово."; return }
    Write-Host "Способ 4: DTR/RTS вариант B..."
    Pulse 2; if ((Try-Esp "no_reset" (FlashOp)) -eq 0) { Write-Host "Готово."; return }
    Write-Host "Плата без цепи автосброса. ОДИН раз: зажмите BOOT."
  } else {
    if ((Try-Esp "default_reset" (FlashOp)) -eq 0) { Write-Host "Готово."; return }
  }
  Read-Host "Enter с зажатым BOOT"
  Try-Esp "no_reset" (FlashOp)
}
function Do-Backup {
  $out = Join-Path $here ("SverTEF_backup_" + (Get-Date -Format "yyyyMMdd_HHmmss") + ".bin")
  $op = @('read_flash','0','0x400000',$out)
  if ((Try-Esp "default_reset" $op) -eq 0) { Write-Host ("Бэкап: " + $out); return }
  Pulse 1; if ((Try-Esp "no_reset" $op) -eq 0) { Write-Host ("Бэкап: " + $out); return }
  Write-Host "Не удалось. Зажмите BOOT."; Read-Host "Enter с зажатым BOOT"; Try-Esp "no_reset" $op
}
function Do-Shot {
  $p = Open-Port; $p.WriteLine("SVSHOT")
  try { $hdr = $p.ReadLine() } catch { Write-Host "Приёмник не ответил (нужна прошивка build 30+)."; $p.Close(); return }
  if ($hdr -like "SVERR*") { Write-Host ("Приёмник: " + $hdr); $p.Close(); return }
  Write-Host ($hdr + " - принимаю кадр (~15 с)...")
  $n = 320*240*2; $buf = New-Object byte[] $n; $got = 0
  while ($got -lt $n) { $r = $p.Read($buf,$got,$n-$got); if ($r -le 0) { break }; $got += $r }
  $p.Close(); if ($got -lt $n) { Write-Host "Кадр принят не полностью."; return }
  $bmp = New-Object System.Drawing.Bitmap 320,240
  for ($y=0;$y -lt 240;$y++){ for ($x=0;$x -lt 320;$x++){ $i=($y*320+$x)*2; $v=($buf[$i] -shl 8) -bor $buf[$i+1]
    $bmp.SetPixel($x,$y,[System.Drawing.Color]::FromArgb((($v -shr 11 -band 31)*255/31),(($v -shr 5 -band 63)*255/63),(($v -band 31)*255/31))) } }
  $out = Join-Path $here ("SverTEF_" + (Get-Date -Format "yyyyMMdd_HHmmss") + ".png")
  $bmp.Save($out,[System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose(); Write-Host ("Сохранено: " + $out)
}
switch ($Action) { "shot" { Do-Shot } "backup" { Do-Backup } "flash" { Do-Flash } default {
  Write-Host "1) Скриншот  2) Прошить без BOOT  3) Бэкап  4) Прошить (BOOT)"
  switch (Read-Host "Выбор") { "1" { Do-Shot } "2" { Do-Flash } "3" { Do-Backup } "4" { $Mode="boot"; Do-Flash } }
} }
''')

w('source/tools/Setup_SverTEF_Strict.ps1', r'''# SverTEF strict installer GUI (main). Flat, neutral, no decorations.
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$f = New-Object System.Windows.Forms.Form
$f.Text = "SverTEF - установка прошивки"; $f.Size = New-Object System.Drawing.Size(620,560)
$f.StartPosition = "CenterScreen"; $f.BackColor = [System.Drawing.Color]::White
$f.FormBorderStyle = "FixedDialog"; $f.MaximizeBox = $false; $f.Font = New-Object System.Drawing.Font("Segoe UI",9)
function Lbl($t,$x,$y){ $l=New-Object System.Windows.Forms.Label; $l.Text=$t; $l.Location=New-Object System.Drawing.Point($x,$y); $l.AutoSize=$true; $f.Controls.Add($l); return $l }
function Btn($t,$x,$y,$w){ $b=New-Object System.Windows.Forms.Button; $b.Text=$t; $b.Location=New-Object System.Drawing.Point($x,$y); $b.Size=New-Object System.Drawing.Size($w,30); $b.FlatStyle="Flat"; $b.BackColor=[System.Drawing.Color]::FromArgb(245,245,245); $b.FlatAppearance.BorderColor=[System.Drawing.Color]::Gray; $f.Controls.Add($b); return $b }
Lbl "Приёмник:" 12 14 | Out-Null
$rb1 = New-Object System.Windows.Forms.RadioButton; $rb1.Text="DP-666"; $rb1.Location=New-Object System.Drawing.Point(90,12); $rb1.Checked=$true; $rb1.AutoSize=$true; $f.Controls.Add($rb1)
$rb2 = New-Object System.Windows.Forms.RadioButton; $rb2.Text="TEF6686 (синий)"; $rb2.Location=New-Object System.Drawing.Point(170,12); $rb2.AutoSize=$true; $f.Controls.Add($rb2)
Lbl "Порт:" 12 46 | Out-Null
$cb = New-Object System.Windows.Forms.ComboBox; $cb.Location=New-Object System.Drawing.Point(90,42); $cb.Size=New-Object System.Drawing.Size(120,24); $cb.DropDownStyle="DropDownList"; $f.Controls.Add($cb)
$br = Btn "Обновить" 220 41 90
$bB = Btn "Бэкап" 12 80 120
$bN = Btn "Прошить без BOOT" 140 80 160
$bK = Btn "Прошить (BOOT)" 308 80 140
$bS = Btn "Скриншот" 456 80 120
$log = New-Object System.Windows.Forms.TextBox; $log.Multiline=$true; $log.ReadOnly=$true; $log.ScrollBars="Vertical"
$log.Location=New-Object System.Drawing.Point(12,122); $log.Size=New-Object System.Drawing.Size(580,360)
$log.Font=New-Object System.Drawing.Font("Consolas",8.5); $log.BackColor=[System.Drawing.Color]::White; $log.BorderStyle="FixedSingle"; $f.Controls.Add($log)
$st = Lbl "Готово." 12 492
function Refresh-Ports { $cb.Items.Clear(); foreach($p in [System.IO.Ports.SerialPort]::GetPortNames()){ [void]$cb.Items.Add($p) }; if($cb.Items.Count -gt 0){ $cb.SelectedIndex=0 } }
Refresh-Ports
$br.Add_Click({ Refresh-Ports })
$script:busy = $false
function Run($action,$mode) {
  if ($script:busy) { return }
  if (-not $cb.Text) { [System.Windows.Forms.MessageBox]::Show("Выберите COM-порт."); return }
  $m = "DP-666"; if ($rb2.Checked) { $m = "TEF6686" }
  $script:busy = $true; $st.Text = "Выполняется..."; $log.Clear()
  $psi = New-Object System.Diagnostics.ProcessStartInfo
  $psi.FileName = "powershell.exe"
  $psi.Arguments = "-NoProfile -ExecutionPolicy Bypass -File `"$here\SverTEF_PC.ps1`" -Action $action -Model $m -Port $($cb.Text) -Mode $mode"
  $psi.UseShellExecute=$false; $psi.CreateNoWindow=$true; $psi.RedirectStandardOutput=$true; $psi.RedirectStandardError=$true
  $pr = New-Object System.Diagnostics.Process; $pr.StartInfo=$psi; $pr.EnableRaisingEvents=$true
  $app = { param($s,$e) if ($e.Data) { $f.Invoke([action]{ $log.AppendText($e.Data + "`r`n") }) } }
  $pr.add_OutputDataReceived($app); $pr.add_ErrorDataReceived($app)
  $pr.add_Exited({ $f.Invoke([action]{ $script:busy=$false; $st.Text="Готово." }) })
  [void]$pr.Start(); $pr.BeginOutputReadLine(); $pr.BeginErrorReadLine()
}
$bB.Add_Click({ Run "backup" "auto" })
$bN.Add_Click({ Run "flash" "auto" })
$bK.Add_Click({ Run "flash" "boot" })
$bS.Add_Click({ Run "shot" "auto" })
[void]$f.ShowDialog()
''')

w('source/tools/Setup_SverTEF_Strict.bat', '@echo off\ncd /d "%~dp0"\nstart "" powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Setup_SverTEF_Strict.ps1"\n', True)

w('source/tools/Old_Windows_Setup.bat', r'''@echo off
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
''', True)
print('installers written')

wf = '.github/workflows/rel.yml' if os.path.exists('.github/workflows/rel.yml') else '.github/workflows/final.yml'
s = io.open(wf, encoding='utf-8').read()
s2 = re.sub(r'cp -f source/tools/SverTEF_PC\.ps1 out/installer/[^\n]*', 'cp -f source/tools/*.ps1 out/installer/ || true', s)
if s2 != s: print('ok  : copy all ps1'); s = s2
old = 'echo "УСТАНОВКА: backup_firmware.bat, Setup_SverTEF_MOD.bat (1 раз с BOOT),"'
new = 'echo "УСТАНОВКА: Setup_SverTEF_Strict.bat (основной, строгий) или Old_Windows_Setup.bat (XP/7/8)."'
if old in s: s = s.replace(old, new, 1); print('ok  : README')
io.open(wf, 'w', encoding='utf-8').write(s)
print('fix 07 applied to ' + wf)
