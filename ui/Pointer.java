package local.hb416.settings;
import android.os.*;
import android.view.*;

// Only keep the current HB416 mouse position, in logical display pixels.
// A scroll event needs a hit-test position, including for nested scroll views.
final class Pointer extends InputEventReceiver {
    final Object monitor;
    final Display display;
    private volatile float x, y;
    int orientation = -1;
    static Pointer open(Object manager) throws Exception {
        Class<?> global = Class.forName("android.hardware.display.DisplayManagerGlobal");
        Object dm = global.getMethod("getInstance").invoke(null);
        Display display = (Display)global.getMethod("getRealDisplay", int.class).invoke(dm, 0);
        Object monitor = manager.getClass()
                             .getMethod("monitorGestureInput", String.class, int.class)
                             .invoke(manager, "HB416 pointer", 0);
        InputChannel channel =
            (InputChannel)monitor.getClass().getMethod("getInputChannel").invoke(monitor);
        HandlerThread thread = new HandlerThread("HB416 cursor");
        thread.start();
        return new Pointer(channel, thread.getLooper(), monitor, display);
    }
    Pointer(InputChannel channel, Looper loop, Object monitor, Display display) {
        super(channel, loop);
        this.monitor = monitor;
        this.display = display;
        geometry();
    }
    synchronized void geometry() {
        int rotation = display.getRotation();
        if (rotation == orientation)
            return;
        android.graphics.Point size = new android.graphics.Point();
        display.getRealSize(size);
        orientation = rotation;
        x = size.x / 2f;
        y = size.y / 2f;
        System.out.println("D " + rotation + " " + size.x + " " + size.y);
    }
    @Override
    public void onInputEvent(InputEvent event) {
        try {
            if (!(event instanceof MotionEvent) || !event.isFromSource(InputDevice.SOURCE_MOUSE))
                return;
            MotionEvent m = (MotionEvent)event;
            int action = m.getActionMasked();
            if (action != MotionEvent.ACTION_HOVER_MOVE &&
                action != MotionEvent.ACTION_HOVER_ENTER && action != MotionEvent.ACTION_MOVE &&
                action != MotionEvent.ACTION_DOWN)
                return;
            InputDevice d = m.getDevice();
            if (d == null || !"HB416 Mouse".equals(d.getName()))
                return;
            geometry();
            x = m.getRawX();
            y = m.getRawY();
        } finally {
            finishInputEvent(event, false);
        }
    }
    MotionEvent scroll(float horizontal, float vertical, long now) {
        MotionEvent.PointerProperties prop = new MotionEvent.PointerProperties();
        prop.id = 0;
        prop.toolType = MotionEvent.TOOL_TYPE_MOUSE;
        MotionEvent.PointerCoords coords = new MotionEvent.PointerCoords();
        coords.x = x;
        coords.y = y;
        coords.setAxisValue(MotionEvent.AXIS_HSCROLL, horizontal);
        coords.setAxisValue(MotionEvent.AXIS_VSCROLL, vertical);
        return MotionEvent.obtain(now, now, MotionEvent.ACTION_SCROLL, 1,
                                  new MotionEvent.PointerProperties[] {prop},
                                  new MotionEvent.PointerCoords[] {coords}, 0, 0, 1, 1, 0, 0,
                                  InputDevice.SOURCE_MOUSE, 0);
    }
}
