$ErrorActionPreference = 'Stop'

$src = @'
using System;
using System.Runtime.InteropServices;
public class CursorProbe {
  [StructLayout(LayoutKind.Sequential)] public struct CURSORINFO { public int cbSize; public int flags; public IntPtr hCursor; public int x; public int y; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int x; public int y; }
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
  [DllImport("user32.dll")] public static extern bool GetCursorInfo(ref CURSORINFO info);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
  [DllImport("user32.dll")] public static extern IntPtr LoadCursorW(IntPtr instance, int name);
  public static string Run() {
    SetProcessDpiAwarenessContext(new IntPtr(-4));
    var info = new CURSORINFO();
    info.cbSize = Marshal.SizeOf(typeof(CURSORINFO));
    GetCursorInfo(ref info);
    POINT p; GetCursorPos(out p);
    string[] names = { "ARROW", "IBEAM", "CROSS", "WAIT", "SIZEWE", "SIZENS", "SIZENWSE", "SIZENESW", "HAND" };
    int[] ids = { 32512, 32513, 32515, 32514, 32644, 32645, 32642, 32643, 32649 };
    string match = "UNKNOWN";
    for (int i = 0; i < ids.Length; i++) {
      if (LoadCursorW(IntPtr.Zero, ids[i]) == info.hCursor) { match = names[i]; break; }
    }
    return "cursor=" + match + " at=" + p.x + "," + p.y;
  }
}
'@

Add-Type -TypeDefinition $src
Write-Output ([CursorProbe]::Run())
