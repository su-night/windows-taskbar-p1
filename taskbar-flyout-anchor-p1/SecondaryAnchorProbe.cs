using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Automation;

public static class SecondaryAnchorProbe {
    [StructLayout(LayoutKind.Sequential)]
    struct RECT { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)]
    struct MONITORINFO { public int cbSize; public RECT rcMonitor; public RECT rcWork; public uint dwFlags; }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr FindWindow(string className, string windowName);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint processId);
    [DllImport("user32.dll")]
    static extern IntPtr MonitorFromWindow(IntPtr hwnd, uint flags);
    [DllImport("user32.dll")]
    static extern bool GetMonitorInfo(IntPtr monitor, ref MONITORINFO info);
    [DllImport("user32.dll")]
    static extern uint GetDpiForWindow(IntPtr hwnd);
    [DllImport("shcore.dll")]
    static extern int SetProcessDpiAwareness(int value);

    static string temp = Path.GetTempPath();
    static string anchorPath = Path.Combine(temp, "p1-secondary-clock-anchor.txt");
    static string debugPath = Path.Combine(temp, "p1-secondary-anchor-helper.log");

    static void Main() {
        bool createdNew = false;
        using (var mutex = new Mutex(true, @"Local\TaskbarP1SecondaryAnchorProbe_v1", out createdNew)) {
            if (!createdNew) return;
            try { SetProcessDpiAwareness(2); } catch { }
            try { File.Delete(debugPath); } catch { }
            string last = "";
            AutomationElement clock = null;
            IntPtr cachedHwnd = IntPtr.Zero;
            int refreshCounter = 0;
            while (true) {
                try {
                    IntPtr hwnd = FindWindow("Shell_SecondaryTrayWnd", null);
                    if (hwnd == IntPtr.Zero) {
                        clock = null;
                        cachedHwnd = IntPtr.Zero;
                    } else {
                        if (hwnd != cachedHwnd) {
                            cachedHwnd = hwnd;
                            clock = null;
                        }
                        if (clock == null) {
                            var root = AutomationElement.FromHandle(hwnd);
                            var all = root.FindAll(TreeScope.Descendants, Condition.TrueCondition);
                            foreach (AutomationElement e in all) {
                                try {
                                    if (e.Current.ClassName == "SystemTray.OmniButton" && e.Current.BoundingRectangle.Width > 50) { clock = e; break; }
                                } catch { }
                            }
                        }
                        if (clock != null) {
                            var r = clock.Current.BoundingRectangle;
                            if (r.Width <= 0) { clock = null; }
                            IntPtr mon = MonitorFromWindow(hwnd, 2);
                            MONITORINFO mi = new MONITORINFO();
                            mi.cbSize = Marshal.SizeOf(typeof(MONITORINFO));
                            GetMonitorInfo(mon, ref mi);
                            double scale = GetDpiForWindow(hwnd) / 96.0;
                            double rawCenter = r.Left + r.Width / 2.0;
                            double physCenter = rawCenter;
                            double monLeft = mi.rcMonitor.Left;
                            double monWidth = mi.rcMonitor.Right - mi.rcMonitor.Left;
                            if (rawCenter < monLeft || rawCenter > monLeft + monWidth) {
                                physCenter = monLeft + (rawCenter - monLeft) * scale;
                            }
                            uint pid;
                            GetWindowThreadProcessId(hwnd, out pid);
                            string line = string.Format(CultureInfo.InvariantCulture, "{0} {1:F2} {2:F2}", pid, physCenter, scale);
                            if (line != last) {
                                string tmp = anchorPath + ".tmp";
                                File.WriteAllText(tmp, line + "\r\n", Encoding.Unicode);
                                try { File.Replace(tmp, anchorPath, null); } catch { try { File.Copy(tmp, anchorPath, true); File.Delete(tmp); } catch { } }
                                File.AppendAllText(debugPath, string.Format(CultureInfo.InvariantCulture, "{0:HH:mm:ss.fff} pid={1} raw={2:F2},{3:F2} {4:F2}x{5:F2} monL={6} monW={7} scale={8:F2} center={9:F2}\r\n", DateTime.Now, pid, r.Left, r.Top, r.Width, r.Height, monLeft, monWidth, scale, physCenter), Encoding.UTF8);
                                last = line;
                            }
                            refreshCounter++;
                            if (refreshCounter >= 20) { refreshCounter = 0; clock = null; }
                        }
                    }
                } catch { clock = null; }
                Thread.Sleep(500);
            }
        }
    }
}
