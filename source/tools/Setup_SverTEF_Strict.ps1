# SverTEF strict installer GUI (main). Flat, neutral, no decorations.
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
