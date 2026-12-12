package local.hb416.settings;
import android.os.*;
import android.view.*;
import java.io.*;
import java.lang.reflect.Method;
import java.util.*;

// Runs as the bridge's child, never inside the settings Activity.
public final class Router {
    static final String PKG = Config.RUST;
    final int[] logical = new int[768];
    final long[] started = new long[logical.length];
    final int[] pressedKey = new int[logical.length];
    int heldSides;
    final int[] repeats = new int[logical.length];
    final int[] textKey = new int[logical.length];
    private Object packages;
    private Method packageUid;
    private int uid = -1;
    private Pointer pointer;
    private int generation;
    Object manager;
    Method inject, scrollInject;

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
        packages =
            Class.forName("android.app.AppGlobals").getMethod("getPackageManager").invoke(null);
        packageUid =
            Class.forName("android.content.pm.IPackageManager")
                .getMethod("getPackageUid", String.class,
                           Build.VERSION.SDK_INT >= 33 ? long.class : int.class, int.class);
        KeyCharacterMap map = KeyCharacterMap.load(KeyCharacterMap.VIRTUAL_KEYBOARD);
        try (BufferedReader r =
                 new BufferedReader(new FileReader("/system/usr/keylayout/Generic.kl"))) {
            for (String l; (l = r.readLine()) != null;) {
                String[] cols = l.trim().split("\\s+");
                if (cols.length < 3 || !"key".equals(cols[0]) || !cols[1].matches("[0-9]+"))
                    continue;
                int scan = Integer.parseInt(cols[1]);
                if (scan < logical.length) {
                    logical[scan] = KeyEvent.keyCodeFromString("KEYCODE_" + cols[2]);
                    textKey[scan] = map.get(logical[scan], 0);
                }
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
    int resolve(String pkg) throws Exception {
        if (pkg.isEmpty())
            return -1;
        int id = (Integer)packageUid.invoke(packages, pkg, 0, 0);
        return id >= 1000 ? id : -1;
    }
    synchronized void focus(String window) throws Exception {
        String pkg = packageOf(window);
        generation = (generation + 1) & 255;
        uid = resolve(pkg);
        Arrays.fill(started, 0);
        heldSides = 0;
        int kind = uid < 10000 ? 0 : PKG.equals(pkg) ? 1 : 2;
        if (pointer != null)
            pointer.geometry();
        System.out.println(pointer != null && uid >= 0 ? "S 1" : "S 0");
        System.out.print(generation + " " + kind + ":" + pkg + "\n");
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
    // Keep the physical scan for the client. Give Android logical text only for plain
    // typing and Shift + printable characters. An unknown key has no local shortcut.
    int androidKey(int scan, int bit) {
        if ((bit & (KeyEvent.META_META_LEFT_ON | KeyEvent.META_META_RIGHT_ON)) != 0)
            return KeyEvent.KEYCODE_UNKNOWN;
        if (bit != 0)
            return logical[scan];
        int shift = KeyEvent.META_SHIFT_LEFT_ON | KeyEvent.META_SHIFT_RIGHT_ON;
        boolean typing = (heldSides & ~shift) == 0 && textKey[scan] != 0 &&
                         (heldSides == 0 || !Character.isWhitespace(textKey[scan]));
        return typing ? logical[scan] : KeyEvent.KEYCODE_UNKNOWN;
    }
    KeyEvent event(int scan, int value, long now) {
        int bit = side(logical[scan]);
        if (value == 1) {
            if (started[scan] != 0)
                return null;
            started[scan] = now;
            heldSides |= bit;
            pressedKey[scan] = androidKey(scan, bit);
            repeats[scan] = 0;
        } else {
            if (started[scan] == 0)
                return null;
            if (value == 0)
                heldSides &= ~bit;
            else
                repeats[scan]++;
        }
        int sides = heldSides & ~(KeyEvent.META_META_LEFT_ON | KeyEvent.META_META_RIGHT_ON);
        KeyEvent e = new KeyEvent(
            started[scan], now, value == 0 ? KeyEvent.ACTION_UP : KeyEvent.ACTION_DOWN,
            pressedKey[scan], value == 2 ? repeats[scan] : 0, KeyEvent.normalizeMetaState(sides),
            KeyCharacterMap.VIRTUAL_KEYBOARD, scan, 0, InputDevice.SOURCE_KEYBOARD);
        if (value == 0)
            started[scan] = 0;
        return e;
    }
    // Never redirect a queued key or a cleanup release into a different window.
    synchronized void send(int window, int scan, int value) throws Exception {
        if (uid < 0 || generation != window)
            return;
        if ((scan >> 8) == 0xff) {
            if (pointer == null)
                return;
            MotionEvent e =
                pointer.scroll((byte)scan / 64f, (byte)value / 64f, SystemClock.uptimeMillis());
            try {
                // Like REL_WHEEL, scrolling is hit-tested under the pointer. A UID-bound
                // injection rejects the system gesture observers on hovered windows.
                if (!(Boolean)scrollInject.invoke(manager, e, 1))
                    System.out.println("S 0");
            } catch (ReflectiveOperationException reject) {
                System.out.println("S 0");
            } finally {
                e.recycle();
            }
            return;
        }
        if (scan >= logical.length || uid < 10000)
            return;
        KeyEvent e = event(scan, value, SystemClock.uptimeMillis());
        if (e != null && !(Boolean)inject.invoke(manager, e, 1, uid))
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
        try {
            r.scrollInject =
                r.manager.getClass().getMethod("injectInputEvent", InputEvent.class, int.class);
            r.pointer = Pointer.open(r.manager);
        } catch (Exception | LinkageError unavailable) {
            System.err.println("Fractional scroll unavailable: " + unavailable);
        }
        Thread watcher = new Thread(r::watch);
        watcher.setDaemon(true);
        watcher.start();
        DataInputStream in = new DataInputStream(System.in);
        try {
            for (int window; (window = in.read()) >= 0;)
                r.send(window, in.readUnsignedShort(), in.readUnsignedByte());
        } finally {
            if (r.monitor != null)
                r.monitor.destroy();
            for (int i = 0; i < r.started.length; i++)
                if (r.started[i] != 0)
                    try {
                        r.send(r.generation, i, 0);
                    } catch (Exception ignored) {
                    }
        }
    }
}
