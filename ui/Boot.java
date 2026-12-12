package local.hb416.settings;
import android.content.*;
public class Boot extends BroadcastReceiver {
    public void onReceive(Context context, Intent intent) {
        boolean update = Intent.ACTION_MY_PACKAGE_REPLACED.equals(intent.getAction());
        if (Engine.wanted(context) && (update || new Config(context).boot))
            Engine.command(context, "start");
    }
}
