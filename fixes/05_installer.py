# SverTEF fix 05: unique ZIP names + PC tools and No-BOOT buttons directly in installer/
import io, os, sys
miss = []
os.makedirs('source/tools', exist_ok=True)

def w(path, text, crlf=False):
    io.open(path, 'w', encoding='utf-8', newline='').write(text.replace('\n', '\r\n') if crlf else text)

w('source/tools/SverTEF_PC.ps1', r'''# SverTEF PC: screenshot / flash without BOOT. Usage: -Action shot|flash -Model DP-666|TEF6686 -Port COM5
param([string]$Port="", [string]$Action="", [string]$Model="DP-666")
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $Port) {
  $ports = [System.IO.Ports.SerialPort]::GetPortNames()
  if ($ports.Count -eq 0) { Write-Host "COM-порты не найдены. Подключите приёмник по USB."; exit 1 }
  Write-Host ("Порты: " + ($ports -join ', '))
  $Port = Read-Host "Введите COM-порт (например COM5)"
}
function Open-Port([int]$tmo=20000) {
  $p = New-Object System.IO.Ports.SerialPort $Port,115200,None,8,One
  $p.ReadTimeout = $tmo; $p.WriteTimeout = 5000; $p.DtrEnable = $false; $p.RtsEnable = $false
  $p.Open(); Start-Sleep -Milliseconds 300; $p.DiscardInBuffer(); return $p
}
function Do-Shot {
  $p = Open-Port
  $p.WriteLine("SVSHOT")
  try { $hdr = $p.ReadLine() } catch { Write-Host "Приёмник не ответил. Прошейте версию 1.5.6.12 build 30+."; $p.Close(); return }
  if ($hdr -like "SVERR*") { Write-Host ("Приёмник: " + $hdr); $p.Close(); return }
  Write-Host ("Приёмник: " + $hdr + " - принимаю кадр (~15 с)...")
  $n = 320*240*2; $buf = New-Object byte[] $n; $got = 0
  while ($got -lt $n) { $r = $p.Read($buf, $got, $n-$got); if ($r -le 0) { break }; $got += $r }
  $p.Close()
  if ($got -lt $n) { Write-Host "Кадр принят не полностью."; return }
  $bmp = New-Object System.Drawing.Bitmap 320,240
  for ($y=0; $y -lt 240; $y++) { for ($x=0; $x -lt 320; $x++) {
    $i = ($y*320+$x)*2; $v = ($buf[$i] -shl 8) -bor $buf[$i+1]
    $bmp.SetPixel($x,$y,[System.Drawing.Color]::FromArgb((($v -shr 11 -band 31)*255/31),(($v -shr 5 -band 63)*255/63),(($v -band 31)*255/31)))
  } }
  $out = Join-Path $here ("SverTEF_" + (Get-Date -Format "yyyyMMdd_HHmmss") + ".png")
  $bmp.Save($out, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
  Write-Host ("Сохранено: " + $out)
}
function Do-Flash([string]$m) {
  $dir = Join-Path $here ("firmware\" + $m)
  $fw = Join-Path $dir "firmware.bin"; $bl = Join-Path $dir "bootloader.bin"; $pt = Join-Path $dir "partitions.bin"
  foreach ($f in @($fw,$bl,$pt)) { if (-not (Test-Path $f)) { Write-Host ("Нет файла: " + $f); return } }
  $esp = Get-ChildItem -Path $here -Recurse -Filter "esptool*.exe" | Select-Object -First 1
  if (-not $esp) { Write-Host "esptool.exe не найден в папке установщика."; return }
  Write-Host "Прошу приёмник войти в режим прошивки (без BOOT)..."
  $p = Open-Port 3000
  $p.WriteLine("SVBOOT")
  $ok = $false
  try { if ($p.ReadLine() -like "*SVBOOT*") { $ok = $true } } catch {}
  $p.Close()
  if (-not $ok) {
    Write-Host "Приёмник не ответил: на нём ещё старая прошивка."
    Write-Host "ОДИН раз прошейте через Setup_SverTEF_MOD.bat с зажатым BOOT."
    Write-Host "После этого кнопка без BOOT будет работать."
    return
  }
  Start-Sleep -Milliseconds 1500
  & $esp.FullName --chip esp32 --port $Port --baud 921600 --before no_reset --after hard_reset write_flash -z --flash_mode dio --flash_freq 80m --flash_size 4MB 0x1000 $bl 0x8000 $pt 0x10000 $fw
}
if (-not $Action) {
  Write-Host "=== SverTEF PC ==="
  Write-Host "1) Скриншот экрана"
  Write-Host "2) Прошить DP-666 без BOOT"
  Write-Host "3) Прошить TEF6686 (синий) без BOOT"
  switch (Read-Host "Выбор") { "1" { Do-Shot } "2" { Do-Flash "DP-666" } "3" { Do-Flash "TEF6686" } default { Write-Host "Неизвестный выбор" } }
} elseif ($Action -eq "shot") { Do-Shot } else { Do-Flash $Model }
''')

w('source/tools/Flash_NoBOOT_DP666.bat', '@echo off\nchcp 65001 >nul\ncd /d "%~dp0"\npowershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0SverTEF_PC.ps1" -Action flash -Model DP-666\npause\n', True)
w('source/tools/Flash_NoBOOT_TEF6686.bat', '@echo off\nchcp 65001 >nul\ncd /d "%~dp0"\npowershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0SverTEF_PC.ps1" -Action flash -Model TEF6686\npause\n', True)
w('source/tools/Screenshot.bat', '@echo off\nchcp 65001 >nul\ncd /d "%~dp0"\npowershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0SverTEF_PC.ps1" -Action shot\npause\n', True)
print('PC tools written')

p = '.github/workflows/final.yml'
s = io.open(p, encoding='utf-8').read()

# tools + standard firmware folders inside installer/
s = s.replace("\n          cp -f source/tools/SverTEF_PC.ps1 out/installer/ 2>/dev/null || true", "")
anchor = "(cd \"$INST\" && tar cf - --exclude='./source' --exclude='*.zip' .) | (cd out/installer && tar xf -)"
add = """
          cp -f source/tools/SverTEF_PC.ps1 out/installer/
          cp -f source/tools/*.bat out/installer/
          mkdir -p out/installer/firmware/DP-666 out/installer/firmware/TEF6686
          cp -f out/dp666/firmware.bin out/dp666/bootloader.bin out/dp666/partitions.bin out/installer/firmware/DP-666/
          cp -f out/generic/firmware.bin out/generic/bootloader.bin out/generic/partitions.bin out/installer/firmware/TEF6686/"""
if 'Flash_NoBOOT' in s or 'source/tools/*.bat out/installer' in s:
    print('skip: installer tools already wired')
elif anchor in s:
    s = s.replace(anchor, anchor + add, 1); print('ok  : installer tools')
else:
    miss.append('installer anchor')

# unique artifact name: version + build + UTC stamp
old_up = """      - uses: actions/upload-artifact@v4
        with:
          name: SverTEF-release-final
          path: out/"""
new_up = """      - name: Release name
        id: meta
        run: |
          VER=$(grep -oP 'MOD_VERSION "\\K[^"]+' source/src/constants.h | head -n 1)
          BLD=$(grep -oP 'MOD_BUILD \\K[0-9]+' source/src/constants.h | head -n 1)
          STAMP=$(date -u '+%Y%m%d-%H%M')
          echo "name=SverTEF-${VER}-b${BLD}-${STAMP}" >> "$GITHUB_OUTPUT"

      - uses: actions/upload-artifact@v4
        with:
          name: ${{ steps.meta.outputs.name }}
          path: out/"""
if 'steps.meta.outputs.name' in s:
    print('skip: unique name already set')
elif old_up in s:
    s = s.replace(old_up, new_up, 1); print('ok  : unique ZIP name')
else:
    miss.append('upload-artifact anchor')

io.open(p, 'w', encoding='utf-8').write(s)
if miss:
    print('FIX MISS:')
    for m in miss: print(' ', m)
    sys.exit(1)
print('fix 05 applied')
