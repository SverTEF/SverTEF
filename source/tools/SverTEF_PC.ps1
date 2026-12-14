
# SverTEF PC tool: screenshot, flash without BOOT, backup.  Run: powershell -ExecutionPolicy Bypass -File SverTEF_PC.ps1
param([string]$Port = "")
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $Port) {
  $ports = [System.IO.Ports.SerialPort]::GetPortNames()
  if ($ports.Count -eq 0) { Write-Host "COM-порты не найдены. Подключите приёмник."; exit 1 }
  Write-Host "Доступные порты: $($ports -join ', ')"; $Port = Read-Host "Введите COM-порт (например COM5)"
}
function Open-Port { $p = New-Object System.IO.Ports.SerialPort $Port,115200,None,8,One; $p.ReadTimeout=20000; $p.WriteTimeout=5000; $p.Open(); Start-Sleep -Milliseconds 300; $p.DiscardInBuffer(); return $p }
function Do-Shot {
  $p = Open-Port; $p.WriteLine("SVSHOT"); $hdr = $p.ReadLine()
  if ($hdr -like "SVERR*") { Write-Host "Приёмник: $hdr (экран погашен или дисплей не отдаёт кадр)"; $p.Close(); return }
  Write-Host "Приёмник: $hdr — принимаю кадр (~15 с)..."
  $n = 320*240*2; $buf = New-Object byte[] $n; $got = 0
  while ($got -lt $n) { $r = $p.Read($buf, $got, $n-$got); if ($r -le 0) { break }; $got += $r }
  $p.Close()
  $bmp = New-Object System.Drawing.Bitmap 320,240
  for ($y=0; $y -lt 240; $y++) { for ($x=0; $x -lt 320; $x++) {
    $i = ($y*320+$x)*2; $v = ($buf[$i] -shl 8) -bor $buf[$i+1]
    $r5 = ($v -shr 11) -band 31; $g6 = ($v -shr 5) -band 63; $b5 = $v -band 31
    $bmp.SetPixel($x,$y,[System.Drawing.Color]::FromArgb(($r5*255/31),($g6*255/63),($b5*255/31)))
  } }
  $out = Join-Path $here ("SverTEF_" + (Get-Date -Format "yyyyMMdd_HHmmss") + ".png")
  $bmp.Save($out, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
  Write-Host "Сохранено: $out"
}
function Do-Flash([string]$model) {
  $fw = Join-Path $here ("firmware\" + $model + "\firmware.bin")
  $bl = Join-Path $here ("firmware\" + $model + "\bootloader.bin")
  $pt = Join-Path $here ("firmware\" + $model + "\partitions.bin")
  $esptool = Get-ChildItem -Path $here -Recurse -Filter "esptool*.exe" | Select-Object -First 1
  if (-not $esptool) { Write-Host "esptool.exe не найден рядом."; return }
  Write-Host "Перевожу приёмник в режим прошивки (без BOOT)..."
  $p = Open-Port; $p.WriteLine("SVBOOT"); Start-Sleep -Milliseconds 500; $p.Close(); Start-Sleep -Milliseconds 1500
  & $esptool.FullName --chip esp32 --port $Port --baud 921600 --before no_reset --after hard_reset write_flash -z --flash_mode dio --flash_freq 80m --flash_size 4MB 0x1000 $bl 0x8000 $pt 0x10000 $fw
}
Write-Host "=== SverTEF PC ==="; Write-Host "1) Скриншот экрана  2) Прошить DP-666 без BOOT  3) Прошить TEF6686 без BOOT"
$c = Read-Host "Выбор"
switch ($c) { "1" { Do-Shot } "2" { Do-Flash "DP-666" } "3" { Do-Flash "TEF6686" } default { Write-Host "Неизвестный выбор" } }
