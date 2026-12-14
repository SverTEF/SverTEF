# SverTEF PC core. -Action shot|flash|backup -Model DP-666|TEF6686 -Port COMx -Mode auto|boot|old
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
