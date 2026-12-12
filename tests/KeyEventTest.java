package local.hb416.settings;
import android.view.KeyEvent;

// Run with app_process. Construct the production KeyEvents without injecting them.
public class KeyEventTest {
    static void check(boolean ok) {
        if (!ok)
            throw new AssertionError("Unexpected modifier sequence");
    }
    public static void main(String[] args) throws Exception {
        Router r = new Router();
        r.init();
        int[] scans = {29, 97, 42, 54, 56, 100, 125, 126};
        int[] states = {KeyEvent.META_CTRL_ON, KeyEvent.META_SHIFT_ON, KeyEvent.META_ALT_ON, 0};
        for (int i = 0; i < scans.length; i++) {
            int m = scans[i], expected = states[i / 2];
            KeyEvent press = r.event(m, 1, 100);
            check(press.getScanCode() == m && press.getAction() == KeyEvent.ACTION_DOWN);
            if (expected != 0)
                check(press.getKeyCode() == r.logical[m]);
            check(press.hasModifiers(expected));
            check(r.event(m, 1, 120) == null);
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
        System.out.println("Android KeyEvent timing and modifier state passed");
    }
}
