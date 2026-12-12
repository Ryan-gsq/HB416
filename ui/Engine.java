package local.hb416.settings;
import android.app.*;
import android.content.*;
import android.os.*;
import java.io.*;
import java.util.concurrent.*;
public class Engine extends Service {
    static volatile Engine instance;
    static volatile String state = "已停止", lastTarget = "", error = "";
    static volatile boolean granted, connected, active, filter;
    static String mapping = "";
    static long lastActive;
    // The service and the visible Activity publish and consume status on the main thread.
    private static Runnable observer;
    static void observe(Runnable listener) {
        observer = listener;
        publish();
    }
    private static void publish() {
        if (observer != null)
            observer.run();
    }
    private static void disconnected() {
        active = connected = filter = false;
        mapping = "";
    }
    static final String CHANNEL = "hb416";
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private volatile java.lang.Process process;
    private volatile boolean stopping, restarting;
    private int failures;
    private long lastReady;
    static boolean wanted(Context c) {
        return c.getSharedPreferences("engine", 0).getBoolean("run", false);
    }
    static void command(Context c, String action) {
        c.startForegroundService(new Intent(c, Engine.class).setAction(action));
    }
    static void refresh() {
        Engine s = instance;
        if (s != null)
            s.write('r');
    }
    void write(int value) {
        java.lang.Process p = process;
        if (p != null)
            try {
                p.getOutputStream().write(value);
                p.getOutputStream().flush();
            } catch (IOException ignored) {
            }
    }
    @Override
    public IBinder onBind(Intent i) {
        return null;
    }
    public void onCreate() {
        super.onCreate();
        instance = this;
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(
            new NotificationChannel(CHANNEL, "输入服务", NotificationManager.IMPORTANCE_LOW));
        startForeground(
            416, new Notification.Builder(this, CHANNEL)
                     .setSmallIcon(getApplicationInfo().icon)
                     .setContentTitle("HB416")
                     .setContentText("键盘与触控板服务 · 点按管理")
                     .setOngoing(true)
                     .setContentIntent(PendingIntent.getActivity(
                         this, 0, new Intent(this, Main.class), PendingIntent.FLAG_IMMUTABLE))
                     .build());
    }
    public int onStartCommand(Intent intent, int flags, int id) {
        String action = intent == null ? (wanted(this) ? "start" : "stop") : intent.getAction();
        stopping = "stop".equals(action);
        if (!"attach".equals(action))
            getSharedPreferences("engine", 0).edit().putBoolean("run", !stopping).commit();
        if ("attach".equals(action)) {
            write('a');
            return START_STICKY;
        }
        handler.removeCallbacks(retry);
        if (stopping || "restart".equals(action)) {
            restarting = !stopping;
            if (process != null) {
                state = "正在停止";
                publish();
                write('q');
            } else if (stopping)
                stopSelf();
            else if (!running)
                launch();
        } else if (!running)
            launch();
        return stopping ? START_NOT_STICKY : START_STICKY;
    }
    boolean running;
    final Runnable retry = () -> {
        if (!stopping && !running)
            launch();
    };
    static String quote(String text) { return "'" + text.replace("'", "'\\''") + "'"; }
    void launch() {
        running = true;
        restarting = false;
        granted = false;
        error = "";
        state = "正在申请 Root";
        lastTarget = "";
        new Config(this);
        publish();
        String cmd = "exec " + quote(getApplicationInfo().nativeLibraryDir + "/libhb416.so") +
                     " --run " + quote(getPackageCodePath()) + " " +
                     quote(Config.path(this).getAbsolutePath());
        worker.execute(() -> {
            int exit = -1;
            try {
                java.lang.Process child =
                    new ProcessBuilder("su", "-c", cmd).redirectErrorStream(true).start();
                process = child;
                if (instance != this || stopping || restarting)
                    child.getOutputStream().close();
                try (BufferedReader r =
                         new BufferedReader(new InputStreamReader(child.getInputStream()))) {
                    for (String line; (line = r.readLine()) != null;) {
                        final String msg = line;
                        if (msg.startsWith("HB:"))
                            handler.post(() -> {
                                if (instance == this)
                                    message(msg.substring(3));
                            });
                    }
                }
                exit = child.waitFor();
            } catch (Exception ignored) {
            } finally {
                process = null;
                final int code = exit;
                handler.post(() -> {
                    if (instance == this)
                        finished(code);
                });
            }
        });
    }
    void message(String msg) {
        switch (msg) {
        case "ready":
            granted = true;
            lastReady = SystemClock.elapsedRealtime();
            state = "运行中";
            break;
        case "online":
            connected = active = true;
            error = "";
            break;
        case "waiting":
            connected = true;
            active = false;
            break;
        case "offline":
            disconnected();
            break;
        case "native":
            mapping = "原生 Command";
            break;
        case "emulated":
            mapping = "虚拟 Command";
            break;
        case "disabled":
            mapping = "";
            break;
        case "input-error":
            error = "输入设备接管失败，正在重试";
            break;
        case "router-error":
            error = "快捷键服务不可用";
            break;
        default:
            if (msg.startsWith("focus ")) {
                String[] p = msg.split(" ", 3);
                filter = p[1].equals("1");
                if (filter && p.length == 3) {
                    lastTarget = p[2];
                    lastActive = System.currentTimeMillis();
                }
            }
        }
        publish();
    }
    void finished(int code) {
        running = false;
        disconnected();
        if (stopping) {
            stopSelf();
            return;
        }
        if (restarting) {
            failures = 0;
            launch();
            return;
        }
        if (granted && SystemClock.elapsedRealtime() - lastReady > 30000)
            failures = 0;
        if (granted && new Config(this).recover &&failures++ < 3) {
            state = "正在恢复";
            publish();
            handler.postDelayed(retry, 1000L * failures);
            return;
        }
        error =
            granted ? "服务已退出 (" + code + ")" : "未能启动，请检查 Magisk 授权 (" + code + ")";
        getSharedPreferences("engine", 0).edit().putBoolean("run", false).apply();
        stopSelf();
    }
    public void onDestroy() {
        instance = null;
        handler.removeCallbacksAndMessages(null);
        stopping = true;
        write('q');
        worker.shutdown();
        state = "已停止";
        disconnected();
        publish();
        super.onDestroy();
    }
}
