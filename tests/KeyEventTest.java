package local.hb416.settings;
import android.view.*;
import java.util.*;

// Run with app_process. Construct the production KeyEvents without injecting them.
public class KeyEventTest {
    static void check(boolean ok) {
        if (!ok)
            throw new AssertionError("Unexpected modifier sequence");
    }
    // Replace both injection methods with a recorder. No event escapes the test process.
    private final List<Integer> edges = new ArrayList<>();
    public boolean injectInputEvent(InputEvent input, int mode) {
        KeyEvent e = (KeyEvent)input;
        if (e.getKeyCode() == KeyEvent.KEYCODE_TAB)
            check(e.isAltPressed());
        edges.add(e.getAction() == KeyEvent.ACTION_DOWN ? e.getKeyCode() : -e.getKeyCode());
        return true;
    }
    public boolean injectInputEvent(InputEvent input, int mode, int uid) {
        KeyEvent e = (KeyEvent)input;
        check(uid >= 10000 && mode == 1);
        edges.add(e.getAction() == KeyEvent.ACTION_DOWN ? e.getScanCode() : -e.getScanCode());
        return true;
    }
    void gestures(Router r) throws Exception {
        r.manager = this;
        r.injectLocal = getClass().getMethod("injectInputEvent", InputEvent.class, int.class);
        r.inject = getClass().getMethod("injectInputEvent", InputEvent.class, int.class, int.class);
        int prev = Arrays.asList(Catalog.actions).indexOf("prev");
        int mission = Arrays.asList(Catalog.actions).indexOf("mission");
        r.send(0, 0xfe00 | prev, 0); // stale
        r.send(1, 0xfe00 | mission, 0); // not RustDesk
        check(edges.isEmpty());
        r.send(1, 0xfe00 | prev, 0);
        check(edges.equals(Arrays.asList(57, 59, 61, -61, -59, -57)));
        edges.clear();
        r.focus("Focus entering 123 " + Router.PKG + "/.MainActivity");
        if (r.resolve(Router.PKG) < 10000)
            return; // client is optional
        r.send(2, 29, 1);
        r.send(2, 0xfe00 | mission, 0);
        r.send(2, 29, 0);
        check(edges.equals(Arrays.asList(29, 103, -103, -29)));
        edges.clear();
        r.send(2, 29, 1);
        r.send(2, 57, 1);
        r.send(2, 0, 0);
        check(edges.equals(Arrays.asList(29, 57, -57, -29)));
        for (int i = 0; i < Catalog.chords.length; i++) {
            r.send(2, 0xfe00 | i, 0);
            check(r.heldSides == 0);
            for (long down : r.started) check(down == 0);
        }
    }
    public static void main(String[] args) throws Exception {
        Router r = new Router();
        r.init();
        String pkg = Router.PKG;
        check(pkg.equals(Router.packageOf("[Focus entering 123 " + pkg + "/.MainActivity (server),reason=x]")));
        check(pkg.equals(Router.packageOf("displayId=0, name='123 " + pkg + "/.MainActivity'")));
        check(Router.packageOf("[Focus entering 123 NotificationShade (server),reason=x]").isEmpty());
        check(android.os.Build.VERSION.SDK_INT < 33 || r.inject != null);
        int[] scans = {29, 97, 42, 54, 56, 100, 125, 126};
        int[] states = {KeyEvent.META_CTRL_ON, KeyEvent.META_SHIFT_ON, KeyEvent.META_ALT_ON, 0};
        for (int i = 0; i < scans.length; i++) {
            int m = scans[i], expected = states[i / 2];
            KeyEvent press = r.event(m, 1, 100);
            check(press.getScanCode() == m && press.getAction() == KeyEvent.ACTION_DOWN);
            if (expected != 0)
                check(press.getKeyCode() == r.logical[m]);
            check(press.hasModifiers(expected));
            check(r.event(m, 1, 120) == null && r.event(m, 2, 120) == null);
            // Every valid trigger, including keys that have no Android shortcut.
            for (int k = 1; k < r.logical.length; k++) {
                if (k == m) continue;
                check(r.event(k, 1, 130).getScanCode() == k);
                check(r.event(k, 0, 140).getAction() == KeyEvent.ACTION_UP);
            }
            for (int v = 1; v >= 0; v--) {
                KeyEvent space = r.event(57, v, 200 - v);
                check(space.getScanCode() == 57 && space.hasModifiers(expected));
                check(space.getAction() == (v == 1 ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP));
            }
            KeyEvent release = r.event(m, 0, 300);
            check(release.hasNoModifiers() && release.getAction() == KeyEvent.ACTION_UP);
            check(release.getDownTime() == 100 && release.getKeyCode() == press.getKeyCode());
            check(r.event(m, 0, 301) == null);
        }
        r.event(29, 1, 400);
        r.event(97, 1, 401);
        r.event(42, 1, 402);
        check(
            r.event(29, 0, 403).hasModifiers(KeyEvent.META_CTRL_RIGHT_ON | KeyEvent.META_SHIFT_ON));
        KeyEvent a = r.event(30, 1, 404);
        check(a.getScanCode() == 30 && a.getKeyCode() == KeyEvent.KEYCODE_UNKNOWN &&
              a.isCtrlPressed() && a.isShiftPressed());
        r.event(42, 0, 405);
        r.event(97, 0, 406);
        check(r.event(30, 0, 407).hasNoModifiers());
        r.event(29, 1, 500);
        KeyEvent space = r.event(57, 1, 501);
        check(space.isCtrlPressed() && space.getKeyCode() != KeyEvent.KEYCODE_SPACE);
        r.event(29, 0, 502);
        check(r.event(57, 0, 503).getKeyCode() == space.getKeyCode());
        int[] ordinary = {30, 31, 57, 28, 15};
        for (int scan : ordinary) {
            check(r.event(scan, 1, 600).getKeyCode() == r.logical[scan]);
            check(r.event(scan, 2, 610).getRepeatCount() == 1);
            r.event(scan, 0, 620);
        }
        for (int m : scans) {
            r.event(m, 1, 700);
            for (int scan : new int[] {1, 15, 57, 59, 88, 102, 105}) {
                KeyEvent trigger = r.event(scan, 1, 710);
                check(trigger.getScanCode() == scan &&
                      trigger.getKeyCode() == KeyEvent.KEYCODE_UNKNOWN);
                r.event(scan, 0, 720);
            }
            r.event(m, 0, 730);
        }
        r.event(29, 1, 800);
        r.focus("Focus leaving");
        check(r.event(29, 0, 810) == null && r.heldSides == 0);
        check(r.event(0, 1, 900) == null && r.event(768, 1, 900) == null);
        new KeyEventTest().gestures(r);
        System.out.println("Android KeyEvent timing, modifiers and catalog chords passed");
    }
}
