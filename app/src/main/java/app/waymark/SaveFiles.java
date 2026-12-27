package app.waymark;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.zip.DataFormatException;
import java.util.zip.Inflater;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/** Reads saves from other emulators, and packs and unpacks this app's own backups. */
final class SaveFiles {
    static final String SAVE = "save.srm";
    /** Everything a backup may hold. Nothing else is taken out of a zip. */
    static final String[] PARTS = {SAVE, "slot1.state", "slot2.state", "slot3.state", "slot4.state", "quick.state", "pins.txt"};
    private static final int LIMIT = 8 << 20;

    static boolean isZip(byte[] b) { return b.length > 4 && b[0] == 'P' && b[1] == 'K' && b[2] == 3 && b[3] == 4; }

    /** The in-game save as the game keeps it, `size` bytes long. */
    static byte[] readSave(byte[] b, int size) throws IOException {
        if (size <= 0) throw new IOException("This game does not keep saves.");
        if (starts(b, "#RZIPv")) b = unRzip(b);                        // RetroArch with save compression on
        if (starts(b, "#!s9xsnp") || starts(b, "#!snes9x") || starts(b, "RASTATE") || starts(b, "ZST") || starts(b, "BST1")
                || (b.length > 2 && b[0] == 0x1F && (b[1] & 255) == 0x8B))
            throw new IOException("That is a save state, which only works in the emulator that made it. Save inside the game there, then import the .srm file.");
        if (b.length == size + 512) b = Arrays.copyOfRange(b, 512, b.length);   // from a cartridge copier
        if (b.length < size || b.length > 512 * 1024)
            throw new IOException("That file is not a save for this game. Look for a file ending in .srm or .sav.");
        // Some emulators pad the file; the game only uses the first part.
        b = Arrays.copyOf(b, size);
        boolean blank = true;
        for (byte x : b) if (x != b[0]) { blank = false; break; }
        if (blank) throw new IOException("That save file is empty.");
        return b;
    }

    static byte[] pack(Map<String, byte[]> parts) throws IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        try (ZipOutputStream z = new ZipOutputStream(o)) {
            for (Map.Entry<String, byte[]> e : parts.entrySet()) {
                z.putNextEntry(new ZipEntry(e.getKey()));
                z.write(e.getValue());
                z.closeEntry();
            }
        }
        return o.toByteArray();
    }

    /** The parts of a backup. A zip that only holds another emulator's save gives that as SAVE. */
    static Map<String, byte[]> unpack(byte[] zip) throws IOException {
        Map<String, byte[]> out = new LinkedHashMap<>();
        byte[] other = null;
        try (ZipInputStream z = new ZipInputStream(new ByteArrayInputStream(zip))) {
            for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                if (e.isDirectory()) continue;
                String n = e.getName().substring(e.getName().lastIndexOf('/') + 1), low = n.toLowerCase(java.util.Locale.ROOT);
                if (Arrays.asList(PARTS).contains(n)) out.put(n, read(z));
                else if (other == null && (low.endsWith(".srm") || low.endsWith(".sav"))) other = read(z);
            }
        }
        if (!out.containsKey(SAVE) && other != null) out.put(SAVE, other);
        if (out.isEmpty()) throw new IOException("There is no save in that zip.");
        return out;
    }

    private static byte[] read(ZipInputStream z) throws IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] buf = new byte[16384];
        for (int n; (n = z.read(buf)) > 0; ) {
            o.write(buf, 0, n);
            if (o.size() > LIMIT) throw new IOException("That backup is too large.");
        }
        return o.toByteArray();
    }

    /** "#RZIPv", version, "#", chunk size (4), full size (8), then chunks: packed size (4) and zlib data. */
    private static byte[] unRzip(byte[] b) throws IOException {
        try {
            long total = u32(b, 12) | u32(b, 16) << 32;
            if (total <= 0 || total > LIMIT) throw new IOException("That save file is damaged.");
            byte[] out = new byte[(int) total];
            int p = 20, o = 0;
            while (o < out.length) {
                int n = (int) u32(b, p);
                p += 4;
                if (n <= 0 || n > b.length - p) throw new IOException("That save file is damaged.");
                Inflater f = new Inflater();
                f.setInput(b, p, n);
                int start = o;
                for (int k; o < out.length && (k = f.inflate(out, o, out.length - o)) > 0; ) o += k;
                f.end();
                if (o == start) throw new IOException("That save file is damaged.");
                p += n;
            }
            return out;
        } catch (IndexOutOfBoundsException | DataFormatException e) { throw new IOException("That save file is damaged."); }
    }

    private static long u32(byte[] b, int i) { return (b[i] & 255) | (b[i + 1] & 255) << 8 | (b[i + 2] & 255) << 16 | (b[i + 3] & 255L) << 24; }
    private static boolean starts(byte[] b, String s) {
        if (b.length < s.length()) return false;
        for (int i = 0; i < s.length(); i++) if (b[i] != s.charAt(i)) return false;
        return true;
    }
    private SaveFiles() {}
}
