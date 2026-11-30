param(
  [Parameter(Mandatory = $true)][string]$Src,
  [int]$X = 0,
  [int]$Y = 0,
  [int]$W = 400,
  [int]$H = 100,
  [int]$R = 47,
  [int]$G = 107,
  [int]$B = 246,
  [int]$Tolerance = 30
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$bmp = [System.Drawing.Bitmap]::FromFile($Src)
$count = 0
$rows = @{}
for ($y = $Y; $y -lt ($Y + $H) -and $y -lt $bmp.Height; $y++) {
  $rowCount = 0
  for ($x = $X; $x -lt ($X + $W) -and $x -lt $bmp.Width; $x++) {
    $c = $bmp.GetPixel($x, $y)
    if ([Math]::Abs($c.R - $R) -le $Tolerance -and [Math]::Abs($c.G - $G) -le $Tolerance -and [Math]::Abs($c.B - $B) -le $Tolerance) {
      $count++
      $rowCount++
    }
  }
  if ($rowCount -gt 0) { $rows[$y] = $rowCount }
}
$bmp.Dispose()

Write-Output ("match=" + $count)
foreach ($k in ($rows.Keys | Sort-Object)) { Write-Output ("  y=" + $k + " count=" + $rows[$k]) }
