package local.hb416.settings;
import android.content.*;
import android.util.AtomicFile;
import java.io.*;
import java.util.*;
import java.util.regex.Pattern;
final class Config {
    static final String RUST = "com.carriez.flutter_hbb";
    private static final Pattern NUMBER = Pattern.compile("-?[0-9]{1,9}");
    final Set<String> apps = new TreeSet<>();
    final String[] gestures = Catalog.defaults.clone();
    final int[] values = Options.defaults.clone();
    boolean drag = true, enabled = true, boot = true, recover = true, auto = true;
    final File file;
    Config(Context c) { this(c, false); }
    Config(Context c, boolean reset) {
        file = new File(c.getFilesDir(), "hb416.cfg");
        apps.add(RUST);
        if (reset)
            return;
        File legacy = null;
        if (!file.exists()) {
            File[] dirs = c.getExternalMediaDirs();
            if (dirs.length > 0 && dirs[0] != null)
                legacy = new File(dirs[0], "hb416.cfg");
            if (legacy == null || !legacy.isFile()) {
                save();
                return;
            }
        }
        boolean migrate;
        try (BufferedReader r = new BufferedReader(new InputStreamReader(
                 new AtomicFile(legacy == null ? file : legacy).openRead()))) {
            String header = r.readLine();
            String[] h = header == null ? new String[0] : header.trim().split("\\s+");
            if ((h.length != 6 && h.length != 9 && h.length != 10) ||
                (h.length == 10 && !"v2".equals(h[9])))
                throw new IOException("Invalid settings version");
            enabled = h[0].equals("1");
            drag = h[1].equals("1");
            for (int i = 0; i < gestures.length; i++)
                if (Arrays.asList(Catalog.actions).contains(h[i + 2]))
                    gestures[i] = h[i + 2];
            if (h.length >= 9) {
                boot = h[6].equals("1");
                recover = h[7].equals("1");
                auto = h[8].equals("1");
            }
            // v1.0.x stored a shortcut selection on line two. Keep an empty
            // selection disabled during migration. The new format has no such row.
            migrate = h.length < 10;
            if (migrate) {
                String selection = r.readLine();
                enabled &= selection != null && !selection.trim().isEmpty();
            }
            apps.clear();
            for (String l; (l = r.readLine()) != null;) {
                if (l.contains("=")) {
                    String[] pair = l.split("=", 2);
                    int i = Arrays.asList(Options.id).indexOf(pair[0]);
                    if (i >= 0 && NUMBER.matcher(pair[1]).matches())
                        values[i] = Math.max(Options.low[i], Math.min(Options.high[i], Integer.parseInt(pair[1])));
                } else if (l.matches("[a-zA-Z0-9_.]+"))
                    apps.add(l);
            }
        } catch (IOException e) {
            enabled = false;
            return;
        }
        if ((migrate || legacy != null) && save() && legacy != null)
            legacy.delete();
    }
    static int bit(boolean b) { return b ? 1 : 0; }
    boolean save() {
        AtomicFile dest = new AtomicFile(file);
        FileOutputStream out = null;
        try {
            out = dest.startWrite();
            StringBuilder b = new StringBuilder(bit(enabled) + " " + bit(drag) + " " +
                                                String.join(" ", gestures) + " " + bit(boot) + " " +
                                                bit(recover) + " " + bit(auto) + " v2\n");
            for (int i = 0; i < values.length; i++)
                b.append(Options.id[i] + "=" + values[i] + "\n");
            for (String a : apps)
                b.append(a + "\n");
            out.write(b.toString().getBytes("UTF-8"));
            dest.finishWrite(out);
            return true;
        } catch (IOException e) {
            dest.failWrite(out);
            return false;
        }
    }
}
