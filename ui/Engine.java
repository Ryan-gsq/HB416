package local.hb416.settings;
import android.app.*;
import android.content.*;
import android.os.*;
import java.io.*;
import java.lang.Process;

// Only the main looper owns the process lifecycle and publishes UI state.
// Each launch has one reader. A replacement waits for the old reader to finish.
public class Engine extends Service {
    static Engine instance;
    static String state = "已停止", lastTarget = "", mapping = "", error = "";
    static boolean granted, connected, active, filter;
    static long lastActive;
    static final String CHANNEL = "hb416";
    private static Runnable observer;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private Process process;
    private boolean running, closing;
    private int failures;
    private long lastReady;

    static void observe(Runnable listener) {
        observer = listener;
        publish();
    }
    private static void publish() {
        if (observer != null)
            observer.run();
    }
    static boolean wanted(Context c) {
        return c.getSharedPreferences("engine", 0).getBoolean("run", false);
    }
    static void command(Context c, String action) {
        c.startForegroundService(new Intent(c, Engine.class).setAction(action));
    }
    static void refresh() {
        if (instance != null)
            instance.write('r');
    }
    private void write(int command) {
        if (process == null)
            return;
        try {
            OutputStream out = process.getOutputStream();
            out.write(command);
            out.flush();
        } catch (IOException closed) {
            process.destroy();
        }
    }
    public IBinder onBind(Intent i) { return null; }
    public void onCreate() {
        super.onCreate();
        instance = this;
        getSystemService(NotificationManager.class).createNotificationChannel(
            new NotificationChannel(CHANNEL, "输入服务", NotificationManager.IMPORTANCE_LOW));
        startForeground(416, new Notification.Builder(this, CHANNEL)
            .setSmallIcon(getApplicationInfo().icon)
            .setContentTitle("HB416")
            .setContentText("键盘与触控板服务 · 点按管理")
            .setOngoing(true)
            .setContentIntent(PendingIntent.getActivity(
                this, 0, new Intent(this, Main.class), PendingIntent.FLAG_IMMUTABLE))
            .build());
    }
    private void want(boolean run) {
        getSharedPreferences("engine", 0).edit().putBoolean("run", run).apply();
    }
    public int onStartCommand(Intent intent, int flags, int id) {
        String action = intent == null ? (wanted(this) ? "start" : "stop") : intent.getAction();
        if ("attach".equals(action)) {
            if (running && !closing)
                write('a');
            else if (!wanted(this))
                stopSelf(id);
            return START_STICKY;
        }
        handler.removeCallbacks(retry);
        boolean stop = "stop".equals(action);
        want(!stop);
        if (!running) {
            if (stop)
                stopSelf(id);
            else
                launch();
        } else if (stop || "restart".equals(action)) {
            closing = true;
            state = "正在停止";
            publish();
            write('q');
        }
        return stop ? START_NOT_STICKY : START_STICKY;
    }
    private final Runnable retry = this::launch;
    private static String quote(String s) { return "'" + s.replace("'", "'\\''") + "'"; }
    private void launch() {
        running = true;
        granted = closing = false;
        error = lastTarget = "";
        state = "正在申请 Root";
        publish();
        String cmd = "exec " + quote(getApplicationInfo().nativeLibraryDir + "/libhb416.so") +
                     " --run " + quote(getPackageCodePath()) + " " +
                     quote(new Config(this).file.getAbsolutePath());
        new Thread(() -> readBridge(cmd), "HB416 bridge").start();
    }
    private void readBridge(String cmd) {
        int code = -1;
        try {
            Process child = new ProcessBuilder("su", "-c", cmd).redirectErrorStream(true).start();
            handler.post(() -> {
                process = child;
                if (instance != this || closing)
                    write('q');
            });
            try (BufferedReader reader = new BufferedReader(new InputStreamReader(child.getInputStream()))) {
                for (String line; (line = reader.readLine()) != null;) {
                    if (!line.startsWith("HB:"))
                        continue;
                    String msg = line.substring(3);
                    handler.post(() -> {
                        if (instance == this && !closing)
                            message(msg);
                    });
                }
            } finally {
                child.getOutputStream().close();
            }
            code = child.waitFor();
        } catch (IOException | InterruptedException e) {
            android.util.Log.w("HB416", "Bridge exited", e);
        }
        int exit = code;
        handler.post(() -> {
            if (instance == this)
                finished(exit);
        });
    }
    private void disconnected() {
        active = connected = filter = false;
        mapping = "";
    }
    private void message(String msg) {
        switch (msg) {
        case "ready":
            granted = true;
            lastReady = SystemClock.elapsedRealtime();
            state = "运行中";
            break;
        case "online": connected = active = true; error = ""; break;
        case "waiting": disconnected(); connected = true; break;
        case "offline": disconnected(); break;
        case "native": mapping = "原生 Command"; break;
        case "emulated": mapping = "虚拟 Command"; break;
        case "disabled": mapping = ""; break;
        case "restore-error": mapping = "恢复失败，请重连键盘"; break;
        case "map-error": mapping = "映射不可用"; break;
        case "input-error": error = "输入设备接管失败，正在重试"; break;
        case "router-error": error = "快捷键服务不可用"; break;
        case "focus 0": filter = false; break;
        default:
            if (!msg.startsWith("focus 1 "))
                return;
            filter = true;
            lastTarget = msg.substring(8);
            lastActive = System.currentTimeMillis();
        }
        publish();
    }
    private void finished(int code) {
        process = null;
        running = false;
        disconnected();
        if (!wanted(this)) {
            stopSelf();
        } else if (closing) {
            failures = 0;
            launch();
        } else {
            if (granted && SystemClock.elapsedRealtime() - lastReady > 30000)
                failures = 0;
            if (granted && new Config(this).recover && ++failures <= 3) {
                state = "正在恢复";
                publish();
                handler.postDelayed(retry, 1000L * failures);
                return;
            }
            error = (granted ? "服务已退出" : "未能启动，请检查 Magisk 授权") + " (" + code + ")";
            want(false);
            stopSelf();
        }
    }
    public void onDestroy() {
        instance = null;
        handler.removeCallbacks(retry);
        write('q');
        state = "已停止";
        disconnected();
        publish();
        super.onDestroy();
    }
}
