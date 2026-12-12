package local.hb416.settings;
import android.os.*;
import android.view.*;
import java.io.*;
import java.lang.reflect.Method;
import java.util.*;

// Runs as the bridge's child, never inside the settings Activity.
public final class Router {
    static final String PKG = "com.carriez.flutter_hbb";
    final int[] logical = new int[768];
    final long[] started = new long[768];
    int uid = -1;
    Object manager;
    Method inject;
    volatile boolean focused;
    static BufferedReader lines(java.lang.Process p) {
        return new BufferedReader(new InputStreamReader(p.getInputStream()));
    }
    static java.lang.Process run(String... args) throws IOException {
        return new ProcessBuilder(args).redirectError(ProcessBuilder.Redirect.INHERIT).start();
    }
    void init() throws Exception {
        Looper.prepareMainLooper();
        Class<?> im = Class.forName("android.hardware.input.InputManager");
        manager = im.getMethod("getInstance").invoke(null);
        inject = im.getMethod("injectInputEvent", InputEvent.class, int.class, int.class);
        try (BufferedReader r = lines(
                 run("/system/bin/cmd", "package", "list", "packages", "-U", "--user", "0", PKG))) {
            for (String l; (l = r.readLine()) != null;)
                if (l.startsWith("package:" + PKG + " uid:"))
                    uid = Integer.parseInt(l.split("uid:")[1].trim());
        }

        try (BufferedReader r =
                 new BufferedReader(new FileReader("/system/usr/keylayout/Generic.kl"))) {
            for (String l; (l = r.readLine()) != null;) {
                String[] cols = l.trim().split("\\s+");
                if (cols.length < 3 || !"key".equals(cols[0]) || !cols[1].matches("[0-9]+"))
                    continue;
                int scan = Integer.parseInt(cols[1]);
                if (scan < logical.length)
                    logical[scan] = KeyEvent.keyCodeFromString("KEYCODE_" + cols[2]);
            }
        }
        // Android sees non-modifier keys. Flutter's physical key comes from scanCode.
        int[] shield = {29, 97, 42, 54, 56, 100, 125, 126, 1};
        for (int i = 0; i < shield.length; i++)
            logical[shield[i]] = KeyEvent.KEYCODE_F1 + i;
        if (logical[30] != KeyEvent.KEYCODE_A)
            throw new IOException("Invalid keyboard layout");
    }
    static String packageOf(String window) {
        String pkg = "";
        int slash = window.indexOf('/');
        if (slash > 0)
            pkg = window.substring(window.lastIndexOf(' ', slash) + 1, slash);
        return pkg;
    }
    void focus(String window) {
        String pkg = packageOf(window);
        focused = uid >= 10000 && PKG.equals(pkg);
        System.out.print((focused ? "1" : "0") + pkg + "\n");
        System.out.flush();
    }
    volatile java.lang.Process monitor;
    void watch() {
        try {
            String start =
                new java.text.SimpleDateFormat("MM-dd HH:mm:ss.SSS", Locale.US).format(new Date());
            java.lang.Process log = run("/system/bin/logcat", "-b", "events", "-v", "raw", "-T",
                                        start, "-s", "input_focus:I");
            monitor = log;
            Runtime.getRuntime().addShutdownHook(new Thread(log::destroy));
            String current = "";
            boolean windows = false;
            try (BufferedReader r = lines(run("/system/bin/dumpsys", "input"))) {
                for (String l; (l = r.readLine()) != null;) {
                    if (l.trim().equals("FocusedWindows:"))
                        windows = true;
                    if (l.trim().equals("FocusRequests:"))
                        windows = false;
                    if (windows && l.contains("displayId=0, name='"))
                        current = l;
                }
            }
            focus(current);
            try (BufferedReader r = lines(log)) {
                for (String l; (l = r.readLine()) != null;) {
                    if (l.contains("Focus leaving "))
                        focus("");
                    if (l.contains("Focus entering "))
                        focus(l);
                }
            }
        } catch (Exception e) {
            System.err.println("Focus monitor failed");
        }
        System.exit(1);
    }
    void send(int scan, int value) throws Exception {
        if (scan >= logical.length || (!focused && value != 0))
            return;
        long now = SystemClock.uptimeMillis();
        if (value == 1)
            started[scan] = now;
        if (started[scan] == 0)
            return;
        int key = logical[scan] == 0 ? KeyEvent.KEYCODE_F12 : logical[scan];
        KeyEvent e =
            new KeyEvent(started[scan], now, value == 0 ? KeyEvent.ACTION_UP : KeyEvent.ACTION_DOWN,
                         key, value == 2 ? 1 : 0, 0, KeyCharacterMap.VIRTUAL_KEYBOARD, scan, 0,
                         InputDevice.SOURCE_KEYBOARD);
        if (value == 0)
            started[scan] = 0;
        if (!(Boolean)inject.invoke(manager, e, 1, uid) && focused)
            throw new IOException("Target rejected key");
    }
    public static void main(String[] args) throws Exception {
        Router r = new Router();
        r.init();
        if (args.length > 0) {
            if (!PKG.equals(packageOf("[Focus entering 123 " + PKG +
                                      "/.MainActivity (server),reason=x]")) ||
                !PKG.equals(packageOf("displayId=0, name='123 " + PKG + "/.MainActivity'")) ||
                !packageOf("[Focus entering 123 NotificationShade (server),reason=x]").isEmpty())
                throw new AssertionError();
            System.err.println("Focus parsing, targeted input API and key layout ready");
            return;
        }
        Thread watcher = new Thread(r::watch);
        watcher.setDaemon(true);
        watcher.start();
        DataInputStream in = new DataInputStream(System.in);
        try {
            for (int hi; (hi = in.read()) >= 0;)
                r.send(hi * 256 + in.readUnsignedByte(), in.readUnsignedByte());
        } finally {
            if (r.monitor != null)
                r.monitor.destroy();
            for (int i = 0; i < r.started.length; i++)
                if (r.started[i] != 0)
                    try {
                        r.send(i, 0);
                    } catch (Exception ignored) {
                    }
        }
    }
}
