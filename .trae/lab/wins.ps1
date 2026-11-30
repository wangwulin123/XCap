$ErrorActionPreference = 'Stop'

$src = @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public class XCapWin {
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
  public static void MakeAware() { SetProcessDpiAwarenessContext(new IntPtr(-4)); }
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern int GetWindowLongW(IntPtr h, int index);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  public static string List(uint target) {
    var sb = new StringBuilder();
    int z = 0;
    EnumWindows((h, l) => {
      uint pid; GetWindowThreadProcessId(h, out pid);
      if (pid == target && IsWindowVisible(h)) {
        var cls = new StringBuilder(128); GetClassNameW(h, cls, 128);
        RECT r; GetWindowRect(h, out r);
        int ex = GetWindowLongW(h, -20);
        sb.AppendLine("z=" + z + " " + cls.ToString() + " rect=" + r.L + "," + r.T + " " + (r.R - r.L) + "x" + (r.B - r.T) + " ex=0x" + ex.ToString("X8"));
      }
      z++;
      return true;
    }, IntPtr.Zero);
    return sb.ToString();
  }
}
'@

Add-Type -TypeDefinition $src
[XCapWin]::MakeAware() | Out-Null
$proc = Get-Process XCap -ErrorAction SilentlyContinue
if ($null -eq $proc) { Write-Output 'XCap not running'; exit 0 }
Write-Output ("pid=" + $proc.Id)
Write-Output ([XCapWin]::List([uint32]$proc.Id))
