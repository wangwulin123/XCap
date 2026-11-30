$ErrorActionPreference = 'Stop'

$src = @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public class FocusProbe {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern IntPtr GetFocus();
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool AttachThreadInput(uint a, uint b, bool attach);
  [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);

  public static string Describe(IntPtr h) {
    if (h == IntPtr.Zero) return "(null)";
    var cls = new StringBuilder(128); GetClassNameW(h, cls, 128);
    var txt = new StringBuilder(256); GetWindowTextW(h, txt, 256);
    uint pid; GetWindowThreadProcessId(h, out pid);
    return cls.ToString() + " title='" + txt.ToString() + "' pid=" + pid;
  }

  public static string Run(uint xcapPid) {
    SetProcessDpiAwarenessContext(new IntPtr(-4));
    IntPtr fg = GetForegroundWindow();
    string result = "foreground=" + Describe(fg) + "\n";
    uint fgThread; uint fgPid; GetWindowThreadProcessId(fg, out fgPid); fgThread = GetWindowThreadProcessId(fg, out fgPid);
    uint myThread = GetCurrentThreadId();
    AttachThreadInput(myThread, fgThread, true);
    IntPtr focus = GetFocus();
    AttachThreadInput(myThread, fgThread, false);
    result += "focusInForegroundThread=" + Describe(focus) + "\n";
    result += "xcapWindows:\n";
    EnumWindows((h, l) => {
      uint pid; GetWindowThreadProcessId(h, out pid);
      if (pid == xcapPid) {
        var cls = new StringBuilder(128); GetClassNameW(h, cls, 128);
        result += "  " + cls.ToString() + "\n";
      }
      return true;
    }, IntPtr.Zero);
    return result;
  }
}
'@

Add-Type -TypeDefinition $src
$p = Get-Process XCap -ErrorAction SilentlyContinue
if ($null -eq $p) { Write-Output 'XCap not running'; exit 0 }
Write-Output ([FocusProbe]::Run([uint32]$p.Id))
