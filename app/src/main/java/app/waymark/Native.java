package app.waymark;

import java.nio.ByteBuffer;

final class Native {
    static { System.loadLibrary("waymark"); }
    static native String load(String core, byte[] rom);
    static native int run(int pad, ByteBuffer out);
    static native int sound(short[] out);
    static native double sampleRate();
    static native byte[] saveState();
    static native boolean loadState(byte[] d);
    static native void remember();
    static native boolean back();
    static native void forget();
    static native double fps();
    static native byte[] sram();
    static native void setSram(byte[] d);
    static native void reset();
    static native void unload();
    static native boolean supported();
    static native void settings(boolean gauge, boolean second, int exp, boolean story, boolean side);
    static native boolean addGold(int n);
    static native boolean addExp(int n);
    static native String status();
    static native String debug();
    static native String gameName();
    static native String gaugeName();
    static native String expNote();
    static native String secondName();
    static native String moneyName();
    static native String moneyAmounts();
    static native boolean hasExp();
    static native int step();
    static native int stepCount();
    static native String stepTitle(int i);
    static native void setStep(int i);
    static native boolean pin();
    static native void clearPin();
    static native String pins();
    static native void loadPins(String s);
    static native boolean stageKnown();
    static native void stage(boolean on);
    static native String stageWhy();
    static native long spot();
    static native byte[] scene();
    static native String stageTrouble();
    static native void stageLost();
    static native boolean stageDraw(int w, int h, float yaw, float pitch, float zoom, boolean blur, boolean flair, boolean poly);
    private Native() {}
}
