param(
  [string]$Exe = 'c:\github\xcap\build\bin\XCap.exe',
  [string]$Shot = '',
  [string]$Command = 'tray'
)
$ErrorActionPreference = 'Stop'

Add-Type -Namespace Lab -Name Native -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
[DllImport("user32.dll")] public static extern int GetSystemMetrics(int index);
'@
[Lab.Native]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null

Get-Process XCap -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 400

$cmd = '"' + $Exe + '" --test-mode'
$result = Invoke-CimMethod -ClassName Win32_Process -MethodName Create -Arguments @{ CommandLine = $cmd }
Write-Output ("launched pid=" + $result.ProcessId)

$pipeName = '\\.\pipe\XCap.TestChannel'
$deadline = (Get-Date).AddSeconds(10)
$ok = $false
while ((Get-Date) -lt $deadline) {
  try {
    $client = New-Object System.IO.Pipes.NamedPipeClientStream('.', 'XCap.TestChannel', [System.IO.Pipes.PipeDirection]::InOut)
    $client.Connect(300)
    $ok = $true
    break
  } catch {
    Start-Sleep -Milliseconds 200
  }
}
if (-not $ok) { throw 'pipe not ready' }

$writer = New-Object System.IO.StreamWriter($client)
$writer.AutoFlush = $true
$reader = New-Object System.IO.StreamReader($client)
$writer.WriteLine($Command)
$lines = @()
while ($true) {
  $line = $reader.ReadLine()
  if ($null -eq $line) { break }
  $lines += $line
  if ($lines.Count -ge 8) { break }
}
$client.Dispose()
Write-Output ($lines -join ' | ')

if ($Shot -ne '') {
  Start-Sleep -Milliseconds 600
  Add-Type -AssemblyName System.Drawing
  Add-Type -AssemblyName System.Windows.Forms
  $w = [Lab.Native]::GetSystemMetrics(0)
  $h = [Lab.Native]::GetSystemMetrics(1)
  $bmp = New-Object System.Drawing.Bitmap($w, $h)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen(0, 0, 0, 0, (New-Object System.Drawing.Size($w, $h)))
  $g.Dispose()
  $bmp.Save($Shot, [System.Drawing.Imaging.ImageFormat]::Png)
  $bmp.Dispose()
  Write-Output ("shot=" + $Shot + " " + $w + "x" + $h)
}
