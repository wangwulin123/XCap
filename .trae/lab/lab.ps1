param(
  [Parameter(Mandatory = $true)][string]$Action,
  [string]$Path = '',
  [int]$X = 0,
  [int]$Y = 0,
  [int]$X2 = 0,
  [int]$Y2 = 0,
  [int]$Sleep = 200,
  [string]$Key = '',
  [int]$Delta = 0
)

$ErrorActionPreference = 'Stop'

Add-Type -Namespace Lab -Name Native -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
[DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
[DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
[DllImport("user32.dll")] public static extern void mouse_event(uint flags, int dx, int dy, int data, IntPtr extra);
[DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, IntPtr extra);
[DllImport("user32.dll")] public static extern int GetSystemMetrics(int index);
[StructLayout(LayoutKind.Sequential)] public struct POINT { public int X; public int Y; }
'@

# Per-Monitor V2 必须在加载任何 GDI+/WinForms 之前设置：否则进程先被判定为 DPI-unaware，
# 之后拿到的屏幕尺寸与截图都会被按 150% 虚拟化成 2293x960
$aware = [Lab.Native]::SetProcessDpiAwarenessContext([IntPtr](-4))
$screenW = [Lab.Native]::GetSystemMetrics(0)
$screenH = [Lab.Native]::GetSystemMetrics(1)

Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms

$LEFTDOWN = 0x0002
$LEFTUP = 0x0004
$RIGHTDOWN = 0x0008
$RIGHTUP = 0x0010
$WHEEL = 0x0800
$KEYUP = 0x0002

function Move-To([int]$px, [int]$py) {
  # 注入偶尔被系统/前台窗口吞掉：设置后回读校验，最多重试 5 次，失败就明确报错
  for ($i = 0; $i -lt 5; $i++) {
    [Lab.Native]::SetCursorPos($px, $py) | Out-Null
    Start-Sleep -Milliseconds 25
    $p = New-Object Lab.Native+POINT
    [Lab.Native]::GetCursorPos([ref]$p) | Out-Null
    if ($p.X -eq $px -and $p.Y -eq $py) {
      return
    }
  }
  throw "cursor move failed: want $px,$py"
}

function Left-Down() { [Lab.Native]::mouse_event($LEFTDOWN, 0, 0, 0, [IntPtr]::Zero) }
function Left-Up() { [Lab.Native]::mouse_event($LEFTUP, 0, 0, 0, [IntPtr]::Zero) }
function Right-Down() { [Lab.Native]::mouse_event($RIGHTDOWN, 0, 0, 0, [IntPtr]::Zero) }
function Right-Up() { [Lab.Native]::mouse_event($RIGHTUP, 0, 0, 0, [IntPtr]::Zero) }

function Key-Down([int]$vk) { [Lab.Native]::keybd_event([byte]$vk, 0, 0, [IntPtr]::Zero) }
function Key-Up([int]$vk) { [Lab.Native]::keybd_event([byte]$vk, 0, $KEYUP, [IntPtr]::Zero) }

function Send-Hotkey() {
  Key-Down 0x11; Key-Down 0x10; Key-Down 0x41
  Start-Sleep -Milliseconds 40
  Key-Up 0x41; Key-Up 0x10; Key-Up 0x11
}

function Save-Screen([string]$target) {
  $bmp = New-Object System.Drawing.Bitmap($screenW, $screenH)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen(0, 0, 0, 0, $bmp.Size)
  $g.Dispose()
  $bmp.Save($target, [System.Drawing.Imaging.ImageFormat]::Png)
  $bmp.Dispose()
}

switch ($Action) {
  'shot' {
    Save-Screen $Path
    Write-Output ("shot=" + $Path + " size=" + $screenW + "x" + $screenH + " aware=" + $aware)
  }
  'move' {
    Move-To $X $Y
    Start-Sleep -Milliseconds $Sleep
    $p = New-Object Lab.Native+POINT
    [Lab.Native]::GetCursorPos([ref]$p) | Out-Null
    Write-Output ("cursor=" + $p.X + "," + $p.Y)
  }
  'click' {
    Move-To $X $Y
    Start-Sleep -Milliseconds 120
    Left-Down
    Start-Sleep -Milliseconds 50
    Left-Up
    Start-Sleep -Milliseconds $Sleep
    Write-Output 'clicked'
  }
  'rclick' {
    Move-To $X $Y
    Start-Sleep -Milliseconds 120
    Right-Down
    Start-Sleep -Milliseconds 50
    Right-Up
    Start-Sleep -Milliseconds $Sleep
    Write-Output 'right-clicked'
  }
  'dblclick' {
    Move-To $X $Y
    Start-Sleep -Milliseconds 120
    Left-Down; Left-Up
    Start-Sleep -Milliseconds 60
    Left-Down; Left-Up
    Start-Sleep -Milliseconds $Sleep
    Write-Output 'double-clicked'
  }
  'drag' {
    Move-To $X $Y
    Start-Sleep -Milliseconds 150
    Left-Down
    Start-Sleep -Milliseconds 80
    $steps = 12
    for ($i = 1; $i -le $steps; $i++) {
      $px = $X + [int](($X2 - $X) * $i / $steps)
      $py = $Y + [int](($Y2 - $Y) * $i / $steps)
      Move-To $px $py
      Start-Sleep -Milliseconds 25
    }
    Start-Sleep -Milliseconds 80
    Left-Up
    Start-Sleep -Milliseconds $Sleep
    Write-Output ("dragged " + $X + "," + $Y + " -> " + $X2 + "," + $Y2)
  }
  'wdrag' {
    # 按下→移动→截图（不松手）→松手：用来拍"框选过程中"的画面
    Move-To $X $Y
    Start-Sleep -Milliseconds 150
    Left-Down
    Start-Sleep -Milliseconds 80
    $steps = 12
    for ($i = 1; $i -le $steps; $i++) {
      $px = $X + [int](($X2 - $X) * $i / $steps)
      $py = $Y + [int](($Y2 - $Y) * $i / $steps)
      Move-To $px $py
      Start-Sleep -Milliseconds 25
    }
    Start-Sleep -Milliseconds $Sleep
    Save-Screen $Path
    Start-Sleep -Milliseconds 100
    Left-Up
    Start-Sleep -Milliseconds 250
    Write-Output ("wdrag-shot=" + $Path)
  }
  'dragrclick' {
    # 框选过程中按右键：按下→移动→右键→松开左键
    Move-To $X $Y
    Start-Sleep -Milliseconds 150
    Left-Down
    Start-Sleep -Milliseconds 80
    $steps = 8
    for ($i = 1; $i -le $steps; $i++) {
      $px = $X + [int](($X2 - $X) * $i / $steps)
      $py = $Y + [int](($Y2 - $Y) * $i / $steps)
      Move-To $px $py
      Start-Sleep -Milliseconds 25
    }
    Start-Sleep -Milliseconds 100
    Right-Down
    Start-Sleep -Milliseconds 50
    Right-Up
    Start-Sleep -Milliseconds 250
    Left-Up
    Start-Sleep -Milliseconds $Sleep
    Write-Output 'drag+rclick done'
  }
  'wheel' {
    Move-To $X $Y
    Start-Sleep -Milliseconds 100
    [Lab.Native]::mouse_event($WHEEL, 0, 0, $Delta, [IntPtr]::Zero)
    Start-Sleep -Milliseconds $Sleep
    Write-Output ("wheel delta=" + $Delta)
  }
  'key' {
    switch ($Key) {
      'esc' { Key-Down 0x1B; Start-Sleep -Milliseconds 40; Key-Up 0x1B }
      'enter' { Key-Down 0x0D; Start-Sleep -Milliseconds 40; Key-Up 0x0D }
      'ctrls' {
        Key-Down 0x11; Key-Down 0x53; Start-Sleep -Milliseconds 40
        Key-Up 0x53; Key-Up 0x11
      }
      'hotkey' { Send-Hotkey }
      'wind' {
        Key-Down 0x5B; Key-Down 0x44; Start-Sleep -Milliseconds 50
        Key-Up 0x44; Key-Up 0x5B
      }
      default { throw "unknown key $Key" }
    }
    Start-Sleep -Milliseconds $Sleep
    Write-Output ("key=" + $Key)
  }
  'clipboard' {
    $hasImage = [System.Windows.Forms.Clipboard]::ContainsImage()
    if ($hasImage) {
      $img = [System.Windows.Forms.Clipboard]::GetImage()
      $formats = [System.Windows.Forms.Clipboard]::GetDataObject().GetFormats() -join ','
      Write-Output ("clipboard=image " + $img.Width + "x" + $img.Height + " formats=" + $formats)
      $img.Dispose()
    } else {
      Write-Output 'clipboard=empty'
    }
  }
  default { throw "unknown action $Action" }
}
