package local.hb416.settings;
import android.app.*;
import android.content.*;
import android.content.pm.*;
import android.graphics.*;
import android.graphics.drawable.*;
import android.os.*;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.util.*;

public class Main extends Activity {
    static final int INK = 0xff101728, SUB = 0xff556579, BLUE = 0xff00796e, BG = 0xfff2f5f9;
    Config c;
    int page;
    LinearLayout root, body, tabs;
    TextView status, details, attach;
    ScrollView scroll;
    int dp(int x) { return Math.round(x * getResources().getDisplayMetrics().density); }
    TextView text(String s, int size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        if (bold)
            t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }
    LinearLayout box(int orientation) {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(orientation);
        return l;
    }
    LinearLayout group(String title) {
        TextView heading = text(title, 14, BLUE, true);
        heading.setPadding(dp(6), dp(16), 0, dp(8));
        body.addView(heading);
        LinearLayout l = box(1);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(dp(18));
        g.setColor(Color.WHITE);
        l.setBackground(g);
        body.addView(l);
        return l;
    }
    void row(LinearLayout parent, String name, String detail, Runnable click) {
        LinearLayout r = box(0);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setPadding(dp(17), dp(15), dp(16), dp(15));
        r.addView(text(name, 16, INK, false), new LinearLayout.LayoutParams(0, -2, 1));
        r.addView(text(detail + "  ›", 14, BLUE, false));
        r.setOnClickListener(v -> click.run());
        parent.addView(r);
    }
    void toggle(LinearLayout parent, String name, boolean value, Runnable fn) {
        Switch s = new Switch(this);
        s.setText(name);
        s.setTextSize(16);
        s.setTextColor(INK);
        s.setChecked(value);
        s.setThumbTintList(android.content.res.ColorStateList.valueOf(value ? BLUE : 0xff9badbb));
        s.setPadding(dp(17), dp(15), dp(16), dp(15));
        s.setOnCheckedChangeListener((v, b) -> {
            s.setThumbTintList(android.content.res.ColorStateList.valueOf(b ? BLUE : 0xff9badbb));
            fn.run();
            save();
        });
        parent.addView(s);
    }
    void chooseApps() {
        PackageManager pm = getPackageManager();
        Map<String, String> list = new TreeMap<>();
        for (ResolveInfo r : pm.queryIntentActivities(
                 new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER), 0)) {
            String id = r.activityInfo.packageName;
            if (!id.equals(getPackageName()) && r.activityInfo.applicationInfo.uid >= 10000)
                list.put(id, r.loadLabel(pm).toString());
        }
        for (String id : c.apps)
            list.putIfAbsent(id, id);
        List<String> ids = new ArrayList<>(list.keySet());
        ids.sort(Comparator.comparing((String s) -> !c.apps.contains(s)).thenComparing(list::get));
        String[] labels = new String[ids.size()];
        for (int i = 0; i < labels.length; i++)
            labels[i] = list.get(ids.get(i));
        boolean[] selected = new boolean[ids.size()];
        for (int i = 0; i < selected.length; i++)
            selected[i] = c.apps.contains(ids.get(i));
        new AlertDialog.Builder(this)
            .setTitle("选择生效应用")
            .setMultiChoiceItems(labels, selected, (d, i, b) -> selected[i] = b)
            .setNegativeButton("取消", null)
            .setPositiveButton("保存",
                               (d, w) -> {
                                   c.apps.clear();
                                   for (int i = 0; i < selected.length; i++)
                                       if (selected[i])
                                           c.apps.add(ids.get(i));
                                   save();
                                   render();
                               })
            .show();
    }
    final Handler settingsHandler = new Handler(Looper.getMainLooper());
    final Runnable commitSettings = this::save;
    void save() {
        settingsHandler.removeCallbacks(commitSettings);
        if (c.save())
            Engine.refresh();
        else
            Toast.makeText(this, "无法保存设置", Toast.LENGTH_SHORT).show();
    }
    void shortcuts() {
        LinearLayout k = group("系统快捷键");
        toggle(k, "跳过系统快捷键", c.enabled, () -> c.enabled = !c.enabled);
        row(k, "生效应用",
            c.apps.size() == 1 && c.apps.contains(Config.RUST) ? "RustDesk"
                                                               : c.apps.size() + " 个应用",
            this::chooseApps);
        note("仅在选中的应用处于前台时，按物理键位转发 HB416 输入。适合 RustDesk "
             + "等远控应用。普通应用可能无法识别部分快捷键。");
        int cmd = Arrays.asList(Options.id).indexOf("cmd");
        toggle(group("按键映射"), Options.label[cmd], c.values[cmd] == 1, () -> c.values[cmd] ^= 1);
        note("使用 HB416 的 HID 0x07 / 0xB1 键作为左 "
             + "Command，按住可配合其他键。此映射对所有应用生效。");
    }
    void gestures() {
        LinearLayout g = group("三指手势");
        String[] names = {"↑  上滑", "↓  下滑", "←  左滑", "→  右滑"};
        for (int i = 0; i < 4; i++) {
            final int j = i;
            int pos = Math.max(0, Arrays.asList(Catalog.actions).indexOf(c.gestures[i]));
            row(g, names[i], Catalog.actionsText[pos],
                ()
                    -> new AlertDialog.Builder(this)
                           .setTitle("三指" + names[j])
                           .setSingleChoiceItems(Catalog.actionsText, pos,
                                                 (d, n) -> {
                                                     c.gestures[j] = Catalog.actions[n];
                                                     d.dismiss();
                                                     save();
                                                     render();
                                                 })
                           .show());
        }
        toggle(g, "停留后拖移", c.drag, () -> c.drag = !c.drag);
        note("三指停留 270 毫秒再移动可拖拽。手机动作全局生效，Mac 动作仅在 RustDesk 前台生效。");
    }
    void note(String s) {
        TextView t = text(s, 13, SUB, false);
        t.setPadding(dp(6), dp(10), dp(5), 0);
        t.setLineSpacing(dp(3), 1);
        body.addView(t);
    }
    GradientDrawable rounded(int color, int r) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(r));
        return d;
    }
    TextView button(String title, int color, int fg, Runnable click) {
        TextView v = text(title, 15, fg, true);
        v.setGravity(Gravity.CENTER);
        v.setBackground(rounded(color, 14));
        v.setOnClickListener(t -> click.run());
        v.setMinimumHeight(dp(46));
        return v;
    }
    void services() {
        LinearLayout card = box(1);
        card.setBackground(rounded(INK, 22));
        card.setPadding(dp(20), dp(19), dp(20), dp(19));
        body.addView(card);
        status = text("", 23, 0xff65edd6, true);
        details = text("", 14, 0xffdfebfc, false);
        details.setLineSpacing(dp(5), 1);
        details.setPadding(0, dp(10), 0, dp(14));
        card.addView(status);
        card.addView(details);
        LinearLayout actions = box(0);
        card.addView(actions);
        for (String[] action :
             new String[][] {{"启动", "start"}, {"重启", "restart"}, {"停止", "stop"}}) {
            boolean main = action[1].equals("start");
            TextView b = button(action[0], main ? 0xff6defd9 : 0xff29364c, main ? INK : Color.WHITE,
                                () -> Engine.command(this, action[1]));
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -2, 1);
            if (!main)
                lp.leftMargin = dp(8);
            actions.addView(b, lp);
        }
        attach =
            button("接管已连接的 HB416", INK, 0xff6defd9, () -> Engine.command(this, "attach"));
        card.addView(attach);
        LinearLayout g = group("自动化");
        toggle(g, "开机自动启动", c.boot, () -> c.boot = !c.boot);
        toggle(g, "服务异常时自动恢复", c.recover, () -> c.recover = !c.recover);
        toggle(g, "连接 HB416 后自动启用", c.auto, () -> c.auto = !c.auto);
        note("断开蓝牙时自动释放设备并待机。手动停止后，直到下次启动前都不会自动运行。");
        LinearLayout more = group("常规");
        row(more, "恢复默认设置", "重置",
            ()
                -> new AlertDialog.Builder(this)
                       .setTitle("恢复全部设置？")
                       .setMessage("将恢复默认手感、快捷键和应用清单。")
                       .setNegativeButton("取消", null)
                       .setPositiveButton("恢复",
                                          (d, w) -> {
                                              c = new Config(this, true);
                                              save();
                                              render();
                                          })
                       .show());
        try {
            String version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
            note("HB416   /   " + version + "     ·     ARM64   /   SU");
        } catch (PackageManager.NameNotFoundException ignored) {
        }
        update();
    }
    void update() {
        if (page != 0 || status == null)
            return;
        status.setTextColor(Engine.granted && Engine.instance != null ? 0xff65edd6 : 0xffd9e5ff);
        status.setText("●  " + Engine.state);
        String shortcuts = !c.enabled         ? "已关闭"
                           : c.apps.isEmpty() ? "未选应用"
                           : Engine.filter    ? "接管中"
                                              : "已开启";
        String last = "";
        if (!Engine.lastTarget.isEmpty()) {
            String name = Engine.lastTarget.equals(Config.RUST) ? "RustDesk" : Engine.lastTarget;
            String time = new java.text.SimpleDateFormat("HH:mm:ss", Locale.getDefault())
                              .format(new Date(Engine.lastActive));
            last = "\n最近接管   " + name + "  ·  " + time;
        }
        String device = Engine.instance == null ? "未检测"
                        : Engine.connected      ? "已连接"
                                                : "等待蓝牙连接";
        details.setText(
            "Root   " +
            (Engine.granted           ? "已授权"
             : Engine.error.isEmpty() ? "待验证"
                                      : "未确认") +
            "      HB416   " + device + "\n鼠标   " + (Engine.active ? "已启用" : "未启用") +
            "      快捷键   " + shortcuts + last +
            (Engine.active && !Engine.mapping.isEmpty() ? "\nB1   " + Engine.mapping : "") +
            (Engine.error.isEmpty() ? "" : "\n" + Engine.error));
        attach.setVisibility(Engine.connected && !Engine.active ? View.VISIBLE : View.GONE);
    }
    void touch() {
        LinearLayout g = null;
        for (int i = 0; i < Options.id.length; i++) {
            if (Options.id[i].equals("cmd"))
                continue;
            if (i == 0 || i == 2 || i == 6 || i == 8)
                g = group(i == 0   ? "光标"
                          : i == 2 ? "滚动与缩放"
                          : i == 6 ? "点击与拖拽"
                                   : "防误触");
            final int j = i;
            if (Options.unit[i].equals("switch")) {
                toggle(g, Options.label[i], c.values[i] == 1, () -> c.values[j] ^= 1);
                continue;
            }
            LinearLayout line = box(0);
            line.setPadding(dp(17), dp(12), dp(17), 0);
            TextView val = text(c.values[i] + Options.unit[i], 14, BLUE, true);
            line.addView(text(Options.label[i], 16, INK, false),
                         new LinearLayout.LayoutParams(0, -2, 1));
            line.addView(val);
            g.addView(line);
            SeekBar slider = new SeekBar(this);
            slider.setMin(Options.low[i]);
            slider.setMax(Options.high[i]);
            slider.setProgress(c.values[i]);
            slider.setContentDescription(Options.label[i]);
            slider.setMinimumHeight(dp(44));
            g.addView(slider);
            slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                public void onProgressChanged(SeekBar v, int x, boolean user) {
                    if (user) {
                        c.values[j] = x;
                        // Keyboard and accessibility adjustments do not call onStopTrackingTouch.
                        settingsHandler.removeCallbacks(commitSettings);
                        settingsHandler.postDelayed(commitSettings, 200);
                        val.setText(x + Options.unit[j]);
                    }
                }
                public void onStartTrackingTouch(SeekBar v) {}
                public void onStopTrackingTouch(SeekBar v) { save(); }
            });
        }
        note("本地应用使用细分滚动，快速甩动才有惯性。RustDesk " +
             "保留原滚轮。捏合后保持双指接触可平移，抬手后恢复滚动。");
    }
    void render() {
        body.removeAllViews();
        tabs.removeAllViews();
        scroll.scrollTo(0, 0);
        String[] labels = {"服务", "触控板", "快捷键", "三指"};
        for (int i = 0; i < 4; i++) {
            final int j = i;
            boolean on = i == page;
            tabs.addView(
                button(labels[i], on ? INK : Color.TRANSPARENT, on ? Color.WHITE : SUB, () -> {
                    page = j;
                    render();
                }), new LinearLayout.LayoutParams(0, -2, 1));
        }
        switch (page) {
        case 0:
            services();
            break;
        case 1:
            touch();
            break;
        case 2:
            shortcuts();
            break;
        case 3:
            gestures();
            break;
        }
    }
    public void onCreate(Bundle b) {
        super.onCreate(b);
        c = new Config(this);
        getWindow().setStatusBarColor(BG);
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR);
        root = box(1);
        root.setBackgroundColor(BG);
        setContentView(root);
        LinearLayout brand = box(0);
        brand.setGravity(Gravity.CENTER_VERTICAL);
        brand.setPadding(dp(20), dp(14), dp(20), dp(14));
        ImageView icon = new ImageView(this);
        icon.setImageDrawable(getApplicationInfo().loadIcon(getPackageManager()));
        brand.addView(icon, dp(46), dp(46));
        TextView title = text("  HB416", 26, INK, true);
        brand.addView(title, new LinearLayout.LayoutParams(0, -2, 1));
        root.addView(brand);
        tabs = box(0);
        tabs.setBackground(rounded(0xffe2e9f1, 17));
        tabs.setPadding(dp(4), dp(4), dp(4), dp(4));
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.setMargins(dp(18), 0, dp(18), 0);
        root.addView(tabs, params);
        scroll = new ScrollView(this);
        scroll.setFocusableInTouchMode(true);
        scroll.requestFocus();
        body = box(1);
        body.setPadding(dp(18), dp(14), dp(18), dp(30));
        scroll.addView(body);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        if (b != null)
            page = b.getInt("page");
        render();
    }
    protected void onSaveInstanceState(Bundle b) {
        super.onSaveInstanceState(b);
        b.putInt("page", page);
    }
    protected void onResume() {
        super.onResume();
        Engine.observe(this::update);
    }
    protected void onPause() {
        if (settingsHandler.hasCallbacks(commitSettings))
            save();
        Engine.observe(null);
        super.onPause();
    }
}
