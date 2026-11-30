param(
  [string]$Ico = 'c:\github\xcap\res\xcap.ico',
  [string]$Exe = 'c:\github\xcap\build\bin\XCap.exe',
  [string]$OutDir = ''
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

if ($OutDir -ne '') {
  $sizes = @(16, 24, 32, 48, 64, 128, 256)
  foreach ($size in $sizes) {
    $icon = New-Object System.Drawing.Icon($Ico, (New-Object System.Drawing.Size($size, $size)))
    $bmp = $icon.ToBitmap()
    $bmp.Save((Join-Path $OutDir ("ico-" + $size + ".png")), [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    $icon.Dispose()
  }
  Write-Output ("extracted to " + $OutDir)
}

# exe 内嵌图标（资源管理器/托盘实际取的样子）
$exeIcon = [System.Drawing.Icon]::ExtractAssociatedIcon($Exe)
$exeBmp = $exeIcon.ToBitmap()
$exeBmp.Save((Join-Path $OutDir 'exe-32.png'), [System.Drawing.Imaging.ImageFormat]::Png)
Write-Output ("exe icon size=" + $exeBmp.Width + "x" + $exeBmp.Height)
$exeBmp.Dispose()
$exeIcon.Dispose()

# ico 文件里实际有哪些帧
$bytes = [IO.File]::ReadAllBytes($Ico)
$count = [BitConverter]::ToUInt16($bytes, 4)
Write-Output ("ico frames=" + $count)
for ($i = 0; $i -lt $count; $i++) {
  $off = 6 + $i * 16
  $w = $bytes[$off]
  $h = $bytes[$off + 1]
  $bpp = [BitConverter]::ToUInt16($bytes, $off + 6)
  $len = [BitConverter]::ToUInt32($bytes, $off + 8)
  $pos = [BitConverter]::ToUInt32($bytes, $off + 12)
  $png = $false
  if ($len -ge 8 -and $bytes[$pos] -eq 0x89 -and $bytes[$pos + 1] -eq 0x50) { $png = $true }
  Write-Output ("  frame " + $i + ": " + $w + "x" + $h + " bpp=" + $bpp + " bytes=" + $len + " png=" + $png)
}
