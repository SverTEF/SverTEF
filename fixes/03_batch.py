# SverTEF fix 03: battery blank fix + USB screenshot + flash-without-BOOT + New Year greeting
import io, os, sys
miss = []
def patch(path, pairs):
    s = io.open(path, encoding='utf-8').read()
    for old, new, marker in pairs:
        if (marker or new) in s: print('skip:', old[:50])
        elif old in s: s = s.replace(old, new, 1); print('ok  :', old[:50])
        else: miss.append(path + ': ' + old[:70])
    io.open(path, 'w', encoding='utf-8').write(s)

# 1) battery: force redraw every 5 s so a rebuilt screen never stays blank
patch('source/TEF6686_ESP32.ino', [
(
'''  if (millis() - batupdatetimer >= TIMER_BAT_TIMER) {  // overflow safe
    batupdatetimer = millis();
  } else {
    return;
  }
''',
'''  if (millis() - batupdatetimer >= TIMER_BAT_TIMER) {  // overflow safe
    batupdatetimer = millis();
  } else {
    return;
  }
  // SverTEF fix 03: after a screen rebuild the cached values keep the field blank
  // until the voltage changes; refresh it every 5 s in any case.
  static unsigned long svBatForce = 0;
  if (millis() - svBatForce >= 5000) {
    svBatForce = millis();
    batteryold = 255; batteryVold = -100; vPerold = -100;
  }
''', 'svBatForce'),
# 2) poll USB tools at the end of every loop() pass
(
'  if (screensaverset > 0 && !screensavertriggered && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && millis() >= screensavertimer + 1000 * screensaverOptions[screensaverset]) WakeToSleep(true);',
'  { extern void svSerialPoll(); svSerialPoll(); }   // SverTEF fix 03: USB screenshot / flash mode\n'
'  if (screensaverset > 0 && !screensavertriggered && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && millis() >= screensavertimer + 1000 * screensaverOptions[screensaverset]) WakeToSleep(true);',
'extern void svSerialPoll(); svSerialPoll();'),
])

# 3) the USB tools themselves (extras.cpp)
patch('source/src/extras.cpp', [
(
'void extrasDrawMascot(int x, int y) {',
'''// ---- SverTEF fix 03: USB tools (screenshot + flash mode) --------------------
#include <soc/soc.h>
extern bool XDRGTKUSB, XDRGTKTCP, RDSSPYUSB, USBmode;
static void svSendScreen() {
  if (screenmute) { Serial.println("SVERR SCREEN-OFF"); return; }
  static uint16_t row[320];
  tft.readRect(0, 0, 320, 1, row);
  bool blank = true;
  for (int i = 0; i < 320; i++) if (row[i]) { blank = false; break; }
  if (blank) { Serial.println("SVERR NOREAD"); return; }   // display MISO not wired
  Serial.println("SVSHOT 320 240");
  for (int y = 0; y < 240; y++) {
    tft.readRect(0, y, 320, 1, row);
    Serial.write((uint8_t *)row, 640);
    yield();
  }
  Serial.println();
  Serial.println("SVEND");
}
static void svBootMode() {
  Serial.println("SVBOOT OK");
  Serial.flush();
  delay(200);
  REG_SET_BIT(0x3FF4811C, 0x00000001);   // RTC_CNTL_OPTION1_REG: FORCE_DOWNLOAD_BOOT
  esp_restart();
}
void svSerialPoll() {
  if (XDRGTKUSB || XDRGTKTCP || RDSSPYUSB || USBmode) return;
  static const char *c1 = "SVSHOT";
  static const char *c2 = "SVBOOT";
  static byte m1 = 0, m2 = 0;
  while (Serial.available()) {
    char c = (char)Serial.read();
    m1 = (c == c1[m1]) ? m1 + 1 : (c == c1[0] ? 1 : 0);
    m2 = (c == c2[m2]) ? m2 + 1 : (c == c2[0] ? 1 : 0);
    if (m1 >= 6) { m1 = 0; svSendScreen(); }
    if (m2 >= 6) { m2 = 0; svBootMode(); }
  }
}
void extrasDrawMascot(int x, int y) {''',
'svSerialPoll'),
# 4) New Year / Christmas greeting on the big clock
(
'''  bool newYearMinute = valid && tmv.tm_mon == 0 && tmv.tm_mday == 1 && tmv.tm_hour == 0 && tmv.tm_min == 0;
  String tl = !valid ? String(TR("Часы не установлены", "Clock is not set")) :
              newYearMinute ? String(TR("С Новым годом!", "Happy New Year!")) : bcDateText(tmv);
''',
'''  bool newYearMinute = valid && tmv.tm_mon == 0 && tmv.tm_mday == 1 && tmv.tm_hour == 0 && tmv.tm_min == 0;
  bool svNY = valid && ((tmv.tm_mon == 11 && tmv.tm_mday >= 31) || (tmv.tm_mon == 0 && tmv.tm_mday == 1));
  bool svXmas = valid && tmv.tm_mon == 0 && tmv.tm_mday == 7;
  String tl = !valid ? String(TR("Часы не установлены", "Clock is not set")) :
              (newYearMinute || svNY) ? String(TR("С Новым годом!", "Happy New Year!")) :
              svXmas ? String(TR("С Рождеством!", "Merry Christmas!")) : bcDateText(tmv);
''', 'svXmas'),
])

# 5) PC tool: screenshot / flash-without-BOOT / backup
os.makedirs('source/tools', exist_ok=True)
io.open('source/tools/SverTEF_PC.ps1', 'w', encoding='utf-8').write(r'''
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
''')
print('PC tool written')

# 6) next builds: put the PC tool into installer/ automatically
p = '.github/workflows/final.yml'
if os.path.exists(p):
    s = io.open(p, encoding='utf-8').read()
    anchor = '(cd "$INST" && tar cf - --exclude=\'./source\' --exclude=\'*.zip\' .) | (cd out/installer && tar xf -)'
    add = '\n          cp -f source/tools/SverTEF_PC.ps1 out/installer/ 2>/dev/null || true'
    if 'SverTEF_PC.ps1 out/installer' not in s and anchor in s:
        s = s.replace(anchor, anchor + add, 1)
        io.open(p, 'w', encoding='utf-8').write(s)
        print('final.yml: PC tool will be copied to installer/ next build')

if miss:
    print('FIX MISS:')
    for m in miss: print(' ', m)
    sys.exit(1)
print('fix 03 applied')
