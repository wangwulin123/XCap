param(
  [Parameter(Mandatory = $true)][string]$Src,
  [int]$Tolerance = 40
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$bmp = [System.Drawing.Bitmap]::FromFile($Src)
$minX = $bmp.Width; $minY = $bmp.Height; $maxX = -1; $maxY = -1; $count = 0
$tr = 47; $tg = 107; $tb = 246

for ($y = 0; $y -lt $bmp.Height; $y++) {
  for ($x = 0; $x -lt $bmp.Width; $x++) {
    $c = $bmp.GetPixel($x, $y)
    if ([Math]::Abs($c.R - $tr) -le $Tolerance -and [Math]::Abs($c.G - $tg) -le $Tolerance -and [Math]::Abs($c.B - $tb) -le $Tolerance) {
      $count++
      if ($x -lt $minX) { $minX = $x }
      if ($x -gt $maxX) { $maxX = $x }
      if ($y -lt $minY) { $minY = $y }
      if ($y -gt $maxY) { $maxY = $y }
    }
  }
}
$bmp.Dispose()

if ($count -eq 0) {
  Write-Output 'brand-blue=none'
} else {
  Write-Output ("brand-blue count=" + $count + " bbox=" + $minX + "," + $minY + " " + ($maxX - $minX + 1) + "x" + ($maxY - $minY + 1))
}
