package app.waymark;

import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** Games live in the app's private folder: games/&lt;id&gt;/rom.sfc plus saves, states and patches. */
final class Library {
    static final class Game { String id, name; File dir; File file(String n) { return new File(dir, n); } }

    static List<Game> games(Context c) {
        List<Game> out = new ArrayList<>();
        File[] dirs = new File(c.getFilesDir(), "games").listFiles();
        if (dirs != null) {
            Arrays.sort(dirs);
            for (File d : dirs) { Game g = open(c, d.getName()); if (g != null) out.add(g); }
        }
        return out;
    }

    static Game open(Context c, String id) {
        File d = new File(new File(c.getFilesDir(), "games"), id);
        if (!new File(d, "rom.sfc").exists()) return null;
        Game g = new Game();
        g.id = id; g.dir = d;
        try { g.name = new String(read(new File(d, "name.txt")), StandardCharsets.UTF_8); } catch (IOException e) { g.name = id; }
        return g;
    }

    static Game importRom(Context c, Uri uri) throws IOException {
        String name = displayName(c, uri);
        byte[] b;
        try (InputStream in = c.getContentResolver().openInputStream(uri)) {
            if (in == null) throw new IOException("The file could not be opened.");
            b = readAll(in);
        }
        if (b.length > 4 && b[0] == 'P' && b[1] == 'K') {
            byte[] found = null;
            try (ZipInputStream z = new ZipInputStream(new ByteArrayInputStream(b))) {
                for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                    String n = e.getName().toLowerCase(Locale.ROOT);
                    if (n.endsWith(".sfc") || n.endsWith(".smc") || n.endsWith(".swc") || n.endsWith(".fig")) {
                        name = new File(e.getName()).getName(); found = readAll(z); break;
                    }
                }
            }
            if (found == null) throw new IOException("There is no .sfc or .smc file in that zip.");
            b = found;
        }
        if (b.length % 0x8000 == 512) b = Arrays.copyOfRange(b, 512, b.length);
        if (b.length < 0x8000 || b.length > 8 << 20) throw new IOException("That does not look like a Super Nintendo ROM.");
        int dot = name.lastIndexOf('.');
        if (dot > 0) name = name.substring(0, dot);
        String id = sha1(b);
        File d = new File(new File(c.getFilesDir(), "games"), id);
        if (!d.isDirectory() && !d.mkdirs()) throw new IOException("There is no room to store the game.");
        if (!new File(d, "rom.sfc").exists()) {            // a launcher sends the same game every time
            write(new File(d, "name.txt"), name.getBytes(StandardCharsets.UTF_8));
            write(new File(d, "rom.sfc"), b);
        }
        return open(c, id);
    }

    /** Patches are kept as patches/&lt;name&gt;.on or .off so each can be switched. */
    static List<File> patches(Game g) {
        File[] f = g.file("patches").listFiles();
        List<File> out = new ArrayList<>(f == null ? new ArrayList<File>() : Arrays.asList(f));
        out.sort((a, b) -> a.getName().compareTo(b.getName()));
        return out;
    }

    static void importPatch(Context c, Game g, Uri uri) throws IOException {
        byte[] b;
        try (InputStream in = c.getContentResolver().openInputStream(uri)) {
            if (in == null) throw new IOException("The file could not be opened.");
            b = readAll(in);
        }
        Patcher.apply(patchedRom(g), b);           // throws if it does not fit
        File d = g.file("patches");
        d.mkdirs();
        String n = displayName(c, uri).replaceAll("[^\\p{L}\\p{N} ._-]", "_");
        write(new File(d, n + ".on"), b);
    }

    static byte[] patchedRom(Game g) throws IOException {
        byte[] rom = read(g.file("rom.sfc"));
        for (File p : patches(g)) if (p.getName().endsWith(".on")) rom = Patcher.apply(rom, read(p));
        return rom;
    }

    static String displayName(Context c, Uri uri) {
        try (Cursor q = c.getContentResolver().query(uri, null, null, null, null)) {
            if (q != null && q.moveToFirst()) {
                int i = q.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (i >= 0 && q.getString(i) != null) return q.getString(i);
            }
        } catch (RuntimeException ignored) { }
        String s = uri.getLastPathSegment();
        return s == null ? "game" : s;
    }

    static byte[] read(File f) throws IOException { try (InputStream in = new FileInputStream(f)) { return readAll(in); } }

    /** Writes beside the old file and swaps, so a crash cannot leave half a save. */
    static void write(File f, byte[] b) throws IOException {
        File t = new File(f.getPath() + ".tmp");
        try (FileOutputStream o = new FileOutputStream(t)) { o.write(b); o.getFD().sync(); }
        if (!t.renameTo(f)) throw new IOException("The file could not be saved.");
    }

    static void delete(File f) {
        File[] kids = f.listFiles();
        if (kids != null) for (File k : kids) delete(k);
        f.delete();
    }

    static byte[] read(Context c, Uri u) throws IOException {
        try (InputStream in = c.getContentResolver().openInputStream(u)) {
            if (in == null) throw new IOException("The file could not be opened.");
            return readAll(in);
        }
    }

    private static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] buf = new byte[65536];
        for (int n; (n = in.read(buf)) > 0; ) {
            o.write(buf, 0, n);
            if (o.size() > 32 << 20) throw new IOException("That file is too large.");
        }
        return o.toByteArray();
    }

    private static String sha1(byte[] b) throws IOException {
        try {
            StringBuilder s = new StringBuilder();
            for (byte x : MessageDigest.getInstance("SHA-1").digest(b)) s.append(String.format("%02x", x & 255));
            return s.toString();
        } catch (java.security.NoSuchAlgorithmException e) { throw new IOException(e); }
    }
    private Library() {}
}
