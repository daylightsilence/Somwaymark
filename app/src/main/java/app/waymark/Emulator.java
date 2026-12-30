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
    volatile boolean rewinding, rewind;      // going back now; whether moments are kept at all
    volatile String status = "", pace = "";
    private final ByteBuffer work = ByteBuffer.allocateDirect(1024 * 512 * 2).order(ByteOrder.nativeOrder());
    private final ByteBuffer shown = ByteBuffer.allocateDirect(1024 * 512 * 2).order(ByteOrder.nativeOrder());
    private int size;
    final Places places;
    private byte[] lastSram;

    Emulator(Library.Game g, Screen s) { super("emulation"); game = g; screen = s; places = new Places(g.file("places")); }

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

    /**
     * The clock sets the pace and the sound only corrects it: a sound system takes data in lumps, and frames that
     * follow it come bunched up, two for one refresh of the screen and none for the next.
     */
    @Override public void run() {
        android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_URGENT_DISPLAY);
        int rate = (int) Math.round(Native.sampleRate());
        int least = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT) / 4;
        int target = Math.max(least, rate / 30) + rate / 60, room = target + rate / 20;       // in samples: what should wait to be played, and what fits
        AudioTrack track = new AudioTrack.Builder()
            .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(new AudioFormat.Builder().setSampleRate(rate).setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
            .setBufferSizeInBytes(room * 4)
            .setTransferMode(AudioTrack.MODE_STREAM).build();
        boolean early = android.os.Build.VERSION.SDK_INT >= 31;
        if (early) track.setStartThresholdInFrames(target);
        short[] pcm = new short[8192];
        boolean playing = false;
        long count = 0, tick = 0, written = 0, next = 0, since = 0, busy = 0;
        int usual = 1066, base = 0, frames = 0;
        double fill = target, frame = 1e9 / Native.fps();
        while (!quit) {
            for (Runnable r; (r = jobs.poll()) != null; ) r.run();
            if (paused) {
                if (playing) { track.pause(); track.flush(); playing = false; }
                synchronized (jobs) {
                    if (paused && !quit && jobs.isEmpty()) try { jobs.wait(500); } catch (InterruptedException e) { return; }
                }
                continue;
            }
            if (!playing) {
                playing = true;
                track.play();
                base = track.getPlaybackHeadPosition();
                short[] quiet = new short[(early ? target : room) * 2];
                track.write(quiet, 0, quiet.length, AudioTrack.WRITE_NON_BLOCKING);
                written = quiet.length / 2;
                fill = target;
                next = since = System.nanoTime();
                frames = 0; busy = 0;
            }
            long start = System.nanoTime();
            int n = 0, s = 0;
            if (rewinding) {
                // Moments are ten frames apart; one in every three frames goes back about three times as fast as the game ran.
                if (tick++ % 3 == 0 && Native.back()) s = Native.run(0, work);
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
                if (rewind && count % 10 < now) Native.remember();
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
            if (count % 30 < speed) { status = Native.status(); if (!rewinding) places.look(); }
            if (!rewinding && count % 600 < speed) saveSram();
            busy += System.nanoTime() - start;

            if (n > 0) { int w = track.write(pcm, 0, n); if (w > 0) written += w / 2; }
            long waiting = written - ((track.getPlaybackHeadPosition() - base) & 0xFFFFFFFFL);
            fill += (waiting - fill) * 0.03;
            next += (long) (frame * (1 + Math.max(-0.01, Math.min(0.01, (fill - target) / target * 0.05))));
            long left = next - System.nanoTime();
            if (left > 0) java.util.concurrent.locks.LockSupport.parkNanos(left);
            else if (left < -60_000_000L) next = System.nanoTime();          // too far behind to catch up

            if (++frames == 60) {
                long now = System.nanoTime();
                pace = String.format(java.util.Locale.US, "%.1f frames a second, %.1f of 16.6 ms used", frames * 1e9 / (now - since), busy / 1e6 / frames);
                since = now; busy = 0; frames = 0;
            }
        }
        for (Runnable r; (r = jobs.poll()) != null; ) r.run();
        saveSram();
        places.close();
        Native.unload();
        track.release();
    }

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
