package android.view;
import android.os.Looper;
// Compile only. Never packaged into the application's dex.
public abstract class InputEventReceiver {
    public InputEventReceiver(InputChannel channel, Looper looper) {}
    public void onInputEvent(InputEvent event) {}
    public final native void finishInputEvent(InputEvent event, boolean handled);
}
