Add-Type -TypeDefinition @"
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;

public class WinFind {
    public delegate bool EnumProc(IntPtr h, IntPtr lp);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr p, EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr GetParent(IntPtr h);

    public struct RECT { public int left, top, right, bottom; }

    public static List<string> Find(string cls) {
        var list = new List<string>();
        EnumWindows((h, lp) => {
            EnumChildWindows(h, (ch, lp2) => {
                var sb = new StringBuilder(256);
                GetClassName(ch, sb, 256);
                if (sb.ToString() == cls) {
                    RECT r;
                    GetWindowRect(ch, out r);
                    list.Add(string.Format("{0}|{1}|{2}|{3}|{4}|{5}|{6}",
                        ch.ToInt64(), r.left, r.top, r.right, r.bottom,
                        r.right - r.left, IsWindowVisible(ch) ? 1 : 0));
                }
                return true;
            }, IntPtr.Zero);
            return true;
        }, IntPtr.Zero);
        return list;
    }
}
"@

$rows = [WinFind]::Find("QTTabBarLiteTabStrip")
if ($rows.Count -eq 0) { "NO STRIP FOUND"; exit }
foreach ($r in $rows) {
    $p = $r.Split('|')
    "hwnd=$($p[0]) rect=($($p[1]),$($p[2]))-($($p[3]),$($p[4])) w=$($p[5]) visible=$($p[6])"
}
