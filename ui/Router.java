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
    final long[] started = new long[logical.length];
    final int[] pressedKey = new int[logical.length];
    int heldSides;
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
        Class<?> im =
            Class.forName(Build.VERSION.SDK_INT >= 34 ? "android.hardware.input.InputManagerGlobal"
                                                      : "android.hardware.input.InputManager");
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
    // Accumulate sided bits only. normalizeMetaState derives the aggregate Ctrl/Shift/etc.
    // on each edge, including a release while the opposite side is still pressed.
    static int side(int key) {
        switch (key) {
        case KeyEvent.KEYCODE_CTRL_LEFT:
            return KeyEvent.META_CTRL_LEFT_ON;
        case KeyEvent.KEYCODE_CTRL_RIGHT:
            return KeyEvent.META_CTRL_RIGHT_ON;
        case KeyEvent.KEYCODE_SHIFT_LEFT:
            return KeyEvent.META_SHIFT_LEFT_ON;
        case KeyEvent.KEYCODE_SHIFT_RIGHT:
            return KeyEvent.META_SHIFT_RIGHT_ON;
        case KeyEvent.KEYCODE_ALT_LEFT:
            return KeyEvent.META_ALT_LEFT_ON;
        case KeyEvent.KEYCODE_ALT_RIGHT:
            return KeyEvent.META_ALT_RIGHT_ON;
        case KeyEvent.KEYCODE_META_LEFT:
            return KeyEvent.META_META_LEFT_ON;
        case KeyEvent.KEYCODE_META_RIGHT:
            return KeyEvent.META_META_RIGHT_ON;
        default:
            return 0;
        }
    }
    // Flutter reads physical keys from scanCode and resynchronizes modifiers from metaState.
    // Shield the shortcut trigger from the Android framework, never clear Ctrl/Shift/Alt.
    KeyEvent event(int scan, int wire, long now) {
        boolean pass = (wire & 0x80) != 0;
        boolean down = (wire & 0x7f) != 0;
        int logicalKey = logical[scan], bit = side(logicalKey);
        if (down) {
            if (started[scan] != 0)
                return null;
            started[scan] = now;
            heldSides |= bit;
            int key = logicalKey;
            if (key == KeyEvent.KEYCODE_META_LEFT)
                key = KeyEvent.KEYCODE_F7;
            else if (key == KeyEvent.KEYCODE_META_RIGHT)
                key = KeyEvent.KEYCODE_F8;
            else if (!pass && bit == 0 &&
                     (key == KeyEvent.KEYCODE_ESCAPE ||
                      (heldSides & ~(KeyEvent.META_META_LEFT_ON | KeyEvent.META_META_RIGHT_ON)) !=
                          0))
                key = KeyEvent.KEYCODE_F12;
            pressedKey[scan] = key;
        } else {
            if (started[scan] == 0)
                return null;
            heldSides &= ~bit;
        }
        // The system handles Command globally. Only expose it to unprotected chords.
        int sides = pass ? heldSides
                         : heldSides & ~(KeyEvent.META_META_LEFT_ON | KeyEvent.META_META_RIGHT_ON);
        KeyEvent e =
            new KeyEvent(started[scan], now, down ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP,
                         pressedKey[scan], 0, KeyEvent.normalizeMetaState(sides),
                         KeyCharacterMap.VIRTUAL_KEYBOARD, scan, 0, InputDevice.SOURCE_KEYBOARD);
        if (!down)
            started[scan] = 0;
        return e;
    }
    void send(int scan, int wire) throws Exception {
        if (scan >= logical.length || (!focused && (wire & 0x7f) != 0))
            return;
        KeyEvent e = event(scan, wire, SystemClock.uptimeMillis());
        if (e != null && !(Boolean)inject.invoke(manager, e, 1, uid) && focused)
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
