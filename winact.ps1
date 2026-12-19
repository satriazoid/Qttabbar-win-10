Add-Type -TypeDefinition @"
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;

public class WinAct {
    public delegate bool EnumProc(IntPtr h, IntPtr lp);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr p, EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint d, IntPtr e);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr h, uint f);

    public struct RECT { public int left, top, right, bottom; }

    public static List<IntPtr> Strips() {
        var list = new List<IntPtr>();
        EnumWindows((h, lp) => {
            EnumChildWindows(h, (ch, lp2) => {
                var sb = new StringBuilder(256);
                GetClassName(ch, sb, 256);
                if (sb.ToString() == "QTTabBarLiteTabStrip" && IsWindowVisible(ch))
                    list.Add(ch);
                return true;
            }, IntPtr.Zero);
            return true;
        }, IntPtr.Zero);
        return list;
    }

    public static void Click(int x, int y) {
        SetCursorPos(x, y);
        System.Threading.Thread.Sleep(60);
        mouse_event(0x0002, 0, 0, 0, IntPtr.Zero); // LEFTDOWN
        System.Threading.Thread.Sleep(40);
        mouse_event(0x0004, 0, 0, 0, IntPtr.Zero); // LEFTUP
    }

    public static void Wheel(int x, int y, int delta) {
        SetCursorPos(x, y);
        System.Threading.Thread.Sleep(60);
        mouse_event(0x0800, 0, 0, (uint)delta, IntPtr.Zero); // WHEEL
    }
}
"@

function Get-Strip {
    $s = [WinAct]::Strips()
    if ($s.Count -eq 0) { return $null }
    return $s[0]
}

$strip = Get-Strip
if (-not $strip) { "NO STRIP"; exit 1 }
$r = New-Object WinAct+RECT
[void][WinAct]::GetWindowRect($strip, [ref]$r)
"strip hwnd=$($strip.ToInt64()) rect=($($r.left),$($r.top))-($($r.right),$($r.bottom))"
