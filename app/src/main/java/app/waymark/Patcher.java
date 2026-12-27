package app.waymark;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.util.Arrays;
import java.util.zip.CRC32;

/** Applies IPS and BPS patches to a ROM in memory. */
final class Patcher {
    static final class BadPatch extends IOException { BadPatch(String m) { super(m); } }

    static byte[] apply(byte[] rom, byte[] patch) throws BadPatch {
        try {
            if (starts(patch, "PATCH")) return ips(rom, patch);
            if (starts(patch, "BPS1")) return bps(rom, patch);
        } catch (IndexOutOfBoundsException e) {
            throw new BadPatch("The patch file is damaged.");
        }
        throw new BadPatch("Only IPS and BPS patches are supported.");
    }

    private static boolean starts(byte[] b, String s) {
        if (b.length < s.length()) return false;
        for (int i = 0; i < s.length(); i++) if (b[i] != s.charAt(i)) return false;
        return true;
    }

    private static byte[] ips(byte[] rom, byte[] p) throws BadPatch {
        byte[] out = rom.clone();
        int i = 5;
        while (true) {
            int at = u8(p, i) << 16 | u8(p, i + 1) << 8 | u8(p, i + 2);
            i += 3;
            if (at == 0x454F46) {                                   // "EOF"
                if (i + 3 <= p.length) {
                    int cut = u8(p, i) << 16 | u8(p, i + 1) << 8 | u8(p, i + 2);
                    if (cut < out.length) out = Arrays.copyOf(out, cut);
                }
                return out;
            }
            int n = u8(p, i) << 8 | u8(p, i + 1);
            i += 2;
            int run = -1;
            if (n == 0) { n = u8(p, i) << 8 | u8(p, i + 1); run = u8(p, i + 2); i += 3; }
            if (at + n > out.length) out = Arrays.copyOf(out, at + n);
            if (run >= 0) Arrays.fill(out, at, at + n, (byte) run);
            else { System.arraycopy(p, i, out, at, n); i += n; }
        }
    }

    private static int pos;

    private static synchronized byte[] bps(byte[] rom, byte[] p) throws BadPatch {
        if (p.length < 19) throw new BadPatch("The patch file is damaged.");
        if (crc(p, p.length - 4) != u32(p, p.length - 4)) throw new BadPatch("The patch file is damaged.");
        pos = 4;
        long srcSize = num(p), dstSize = num(p), meta = num(p);
        if (srcSize != rom.length || crc(rom, rom.length) != u32(p, p.length - 12))
            throw new BadPatch("This patch was made for a different version of the ROM.");
        if (dstSize > 16 << 20) throw new BadPatch("The patched game would be too large.");
        pos += (int) meta;
        byte[] out = new byte[(int) dstSize];
        int o = 0, srcRel = 0, dstRel = 0, end = p.length - 12;
        while (pos < end) {
            long v = num(p);
            int n = (int) (v >> 2) + 1;
            switch ((int) (v & 3)) {
                case 0: System.arraycopy(rom, o, out, o, n); o += n; break;
                case 1: System.arraycopy(p, pos, out, o, n); pos += n; o += n; break;
                case 2: {
                    long d = num(p);
                    srcRel += (int) ((d & 1) != 0 ? -(d >> 1) : d >> 1);
                    System.arraycopy(rom, srcRel, out, o, n); srcRel += n; o += n; break;
                }
                default: {
                    long d = num(p);
                    dstRel += (int) ((d & 1) != 0 ? -(d >> 1) : d >> 1);
                    while (n-- > 0) out[o++] = out[dstRel++];        // may overlap on purpose
                }
            }
        }
        if (crc(out, out.length) != u32(p, p.length - 8)) throw new BadPatch("The patch did not apply cleanly.");
        return out;
    }

    private static long num(byte[] p) {
        long v = 0, shift = 1;
        while (true) {
            int x = u8(p, pos++);
            v += (x & 0x7F) * shift;
            if ((x & 0x80) != 0) return v;
            shift <<= 7;
            v += shift;
        }
    }

    private static int u8(byte[] b, int i) { return b[i] & 255; }
    private static long u32(byte[] b, int i) { return u8(b, i) | u8(b, i + 1) << 8 | u8(b, i + 2) << 16 | (long) u8(b, i + 3) << 24; }
    private static long crc(byte[] b, int n) { CRC32 c = new CRC32(); c.update(b, 0, n); return c.getValue(); }
    private Patcher() {}
}
