package app.waymark;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.OutputStream;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.zip.CRC32;
import java.util.zip.GZIPOutputStream;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * Keeps a snapshot of every part of every place one walks through, for improving the 3D mod. It stays on this
 * device until the player saves it to a file.
 */
final class Places {
    private static final long MOST = 24L << 20;      // small enough to attach somewhere
    private final File dir;
    private final Set<Long> seen = new HashSet<>();
    private final ExecutorService writer = Executors.newSingleThreadExecutor();
    private long last = -1, size;
    volatile boolean on;

    Places(File dir) {
        this.dir = dir;
        for (File f : files()) {
            size += f.length();
            try { seen.add(Long.parseLong(f.getName().replaceAll("\\..*$", ""), 16)); } catch (NumberFormatException ignored) { }
        }
    }

    private File[] files() {
        File[] f = dir.listFiles((d, n) -> n.endsWith(".gz"));
        if (f == null) return new File[0];
        Arrays.sort(f);
        return f;
    }

    int count() { return files().length; }
    synchronized boolean full() { return size >= MOST; }

    /** Now and then, on the emulation thread. The second look at the same spot counts, when all has settled. */
    void look() {
        if (!on) return;
        long spot = Native.spot();
        boolean still = spot >= 0 && spot == last;
        last = spot;
        if (!still || full() || !seen.add(spot)) return;
        byte[] d = Native.scene();
        if (d.length == 0) { seen.remove(spot); return; }
        writer.execute(() -> {
            try {
                ByteArrayOutputStream b = new ByteArrayOutputStream();
                try (GZIPOutputStream z = new GZIPOutputStream(b)) { z.write(d); }
                dir.mkdirs();
                Library.write(new File(dir, Long.toHexString(spot) + ".gz"), b.toByteArray());
                synchronized (this) { size += b.size(); }
            } catch (IOException ignored) { }
        });
    }

    void save(OutputStream to) throws IOException {
        File[] all = files();
        if (all.length == 0) throw new IOException("No places are recorded yet.");
        ZipOutputStream z = new ZipOutputStream(to);
        for (File f : all) {
            byte[] b = Library.read(f);
            ZipEntry e = new ZipEntry(f.getName());
            CRC32 c = new CRC32();
            c.update(b);
            e.setMethod(ZipEntry.STORED); e.setSize(b.length); e.setCompressedSize(b.length); e.setCrc(c.getValue());
            z.putNextEntry(e);
            z.write(b);
            z.closeEntry();
        }
        z.finish();
    }

    /** On the emulation thread, like look(). */
    void clear() {
        Library.delete(dir);
        seen.clear();
        last = -1;
        synchronized (this) { size = 0; }
    }

    void close() { writer.shutdown(); }
}
