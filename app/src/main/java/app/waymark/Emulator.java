package app.waymark;

import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import java.io.File;
import java.io.IOException;
import java.nio.Buffer;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/** Owns the emulation thread. Every call into the core happens on that thread. */
final class Emulator extends Thread {
    interface Screen { void frameReady(); }

    final Library.Game game;
    private final Screen screen;
    private final ConcurrentLinkedQueue<Runnable> jobs = new ConcurrentLinkedQueue<>();
    private volatile boolean quit, paused = true;
    volatile int touchPad, keyPad, speed = 1;
    volatile boolean rewinding;
    volatile String status = "";
    private final ByteBuffer work = ByteBuffer.allocateDirect(1024 * 512 * 2).order(ByteOrder.nativeOrder());
    private final ByteBuffer shown = ByteBuffer.allocateDirect(1024 * 512 * 2).order(ByteOrder.nativeOrder());
    private int size;
    private byte[] lastSram;

    Emulator(Library.Game g, Screen s) { super("emulation"); game = g; screen = s; }

    void post(Runnable r) { jobs.add(r); synchronized (jobs) { jobs.notifyAll(); } }

    /** Runs a job on the emulation thread and waits for it. */
    void postAndWait(Runnable r) {
        CountDownLatch done = new CountDownLatch(1);
        post(() -> { try { r.run(); } finally { done.countDown(); } });
        try { done.await(3, TimeUnit.SECONDS); } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
    }

    void setPaused(boolean p) { paused = p; synchronized (jobs) { jobs.notifyAll(); } }

    void shutdown() {
        quit = true;
        synchronized (jobs) { jobs.notifyAll(); }
        try { join(3000); } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
    }

    interface Uploader { void upload(ByteBuffer px, int w, int h); }
    void withPicture(Uploader u) {
        synchronized (shown) { if (size != 0) { ((Buffer) shown).position(0); u.upload(shown, size >>> 16, size & 0xFFFF); } }
    }

    void saveSram() {
        byte[] s = Native.sram();
        if (s.length == 0 || Arrays.equals(s, lastSram)) return;
        try { Library.write(game.file("save.srm"), s); lastSram = s; } catch (IOException ignored) { }
    }

    /** Puts a save into the game and starts it from the title, where Continue finds it. */
    boolean replaceSram(byte[] s) {
        try { Library.write(game.file("save.srm"), s); } catch (IOException e) { return false; }
        lastSram = s;
        Native.setSram(s);
        Native.reset();
        return true;
    }

    boolean saveState(String name) {
        byte[] s = Native.saveState();
        if (s.length == 0) return false;
        try { Library.write(game.file(name), s); return true; } catch (IOException e) { return false; }
    }

    boolean loadState(String name) {
        try { return Native.loadState(Library.read(game.file(name))); } catch (IOException e) { return false; }
    }

    @Override public void run() {
        int rate = (int) Math.round(Native.sampleRate());
        int min = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT);
        AudioTrack track = new AudioTrack.Builder()
            .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(new AudioFormat.Builder().setSampleRate(rate).setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
            .setBufferSizeInBytes(Math.max(min, rate * 4 / 60 * 4))
            .setTransferMode(AudioTrack.MODE_STREAM).build();
        short[] pcm = new short[8192];
        boolean playing = false;
        long count = 0, tick = 0;
        int usual = 1066;
        while (!quit) {
            for (Runnable r; (r = jobs.poll()) != null; ) r.run();
            if (paused) {
                if (playing) { track.pause(); track.flush(); playing = false; }
                synchronized (jobs) {
                    if (paused && !quit && jobs.isEmpty()) try { jobs.wait(500); } catch (InterruptedException e) { return; }
                }
                continue;
            }
            if (!playing) { track.play(); playing = true; }
            int n = 0, s = 0;
            if (rewinding) {
                // Moments are four frames apart; one in every two frames plays back at double speed, without sound.
                if (tick++ % 2 == 0 && Native.back()) s = Native.run(0, work);
                n = usual;
                Arrays.fill(pcm, 0, n, (short) 0);
            } else {
                int now = Math.max(1, speed);
                for (int i = 0; i < now; i++) {
                    s = Native.run(touchPad | keyPad, work);
                    n = Native.sound(pcm);
                    count++;
                }
                if (n > 0) usual = n;
                if (count % 4 < now) Native.remember();
            }
            if (s != 0) {
                synchronized (shown) {
                    int bytes = (s >>> 16) * (s & 0xFFFF) * 2;
                    ((Buffer) work).position(0);
                    ((Buffer) work).limit(bytes);
                    ((Buffer) shown).clear();
                    shown.put(work);
                    ((Buffer) work).clear();
                    size = s;
                }
                screen.frameReady();
            }
            // Writing sound blocks until there is room: that is what keeps the game at the right speed.
            if (n > 0 && track.write(pcm, 0, n) < 0) sleepQuietly(16);
            else if (n == 0) sleepQuietly(16);
            if (count % 30 < speed) status = Native.status();
            if (!rewinding && count % 600 < speed) saveSram();
        }
        for (Runnable r; (r = jobs.poll()) != null; ) r.run();
        saveSram();
        Native.unload();
        track.release();
    }

    private static void sleepQuietly(int ms) { try { Thread.sleep(ms); } catch (InterruptedException ignored) { } }

    boolean start(File coreDir) throws IOException {
        String err = Native.load(new File(coreDir, "libsnes9x.so").getPath(), Library.patchedRom(game));
        if (err != null) throw new IOException(err);
        File f = game.file("save.srm");
        if (f.exists()) { lastSram = Library.read(f); Native.setSram(lastSram); }
        File p = game.file("pins.txt");
        Native.loadPins(p.exists() ? new String(Library.read(p)) : "");
        Native.setStep(-1);
        start();
        return true;
    }
}
