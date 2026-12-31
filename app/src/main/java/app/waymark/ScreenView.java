package app.waymark;

import android.content.Context;
import android.opengl.GLES20;
import android.opengl.GLSurfaceView;
import android.util.Log;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.Buffer;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/** Draws the game picture, with or without the CRT filter. */
final class ScreenView extends GLSurfaceView implements GLSurfaceView.Renderer, Emulator.Screen {
    volatile Emulator emulator;
    volatile int crt = 0;
    volatile boolean wholeScreen;           // landscape: use the full height, centred
    volatile boolean deep, poly, blur = true, flair = true;      // the 3D mod, and its blurred distance
    volatile float yaw, pitch = 50, zoom = 1, turnX, turnY;   // the camera; turn: how far the stick is pushed
    private long lastTurn;
    private int program, texture, texW, texH, picW = 256, picH = 224, viewW, viewH;
    private final FloatBuffer quad = ByteBuffer.allocateDirect(32).order(ByteOrder.nativeOrder()).asFloatBuffer();

    ScreenView(Context c) {
        super(c);
        quad.put(new float[]{-1, -1, 1, -1, -1, 1, 1, 1});
        ((Buffer) quad).position(0);
        setEGLContextClientVersion(3);        // every phone this app runs on has it; the 2D shaders work there too
        setRenderer(this);
        setRenderMode(RENDERMODE_WHEN_DIRTY);
    }

    @Override public void frameReady() { requestRender(); }

    @Override public void onSurfaceCreated(GL10 gl, EGLConfig cfg) {
        texW = texH = 0;
        Native.stageLost();
        program = GLES20.glCreateProgram();
        GLES20.glAttachShader(program, shader(GLES20.GL_VERTEX_SHADER, "screen.vert"));
        GLES20.glAttachShader(program, shader(GLES20.GL_FRAGMENT_SHADER, "screen.frag"));
        GLES20.glBindAttribLocation(program, 0, "pos");
        GLES20.glLinkProgram(program);
        int[] t = new int[1];
        GLES20.glGenTextures(1, t, 0);
        texture = t[0];
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture);
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR);
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR);
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE);
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE);
        GLES20.glPixelStorei(GLES20.GL_UNPACK_ALIGNMENT, 2);
    }

    @Override public void onSurfaceChanged(GL10 gl, int w, int h) {
        viewW = w; viewH = h;
        // Screens that can change their refresh rate then pick one that suits 60 frames a second.
        if (android.os.Build.VERSION.SDK_INT >= 30) try {
            getHolder().getSurface().setFrameRate(60.0988f, android.view.Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);
        } catch (RuntimeException ignored) { }
    }

    @Override public void onDrawFrame(GL10 gl) {
        GLES20.glViewport(0, 0, viewW, viewH);
        GLES20.glClearColor(0, 0, 0, 1);
        GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT);
        Emulator e = emulator;
        if (e == null) return;
        long now = System.nanoTime();
        float dt = Math.min(0.05f, (now - lastTurn) / 1e9f);
        lastTurn = now;
        if (turnX != 0 || turnY != 0) turn(turnX * 80 * dt, turnY * 50 * dt);
        if (deep) {
            if (Native.stageDraw(viewW, viewH, yaw, pitch, zoom, blur, flair, poly)) return;
            GLES20.glViewport(0, 0, viewW, viewH);
        }
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0);
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture);
        e.withPicture((px, w, h) -> {
            if (w != texW || h != texH) {
                GLES20.glTexImage2D(GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGB, w, h, 0, GLES20.GL_RGB, GLES20.GL_UNSIGNED_SHORT_5_6_5, px);
                texW = w; texH = h;
            } else GLES20.glTexSubImage2D(GLES20.GL_TEXTURE_2D, 0, 0, 0, w, h, GLES20.GL_RGB, GLES20.GL_UNSIGNED_SHORT_5_6_5, px);
            picW = w; picH = h;
        });
        if (texW == 0) return;
        // A TV shows SNES pixels 8:7 wide.
        float aspect = 256f * 8 / 7 / 224;
        int w = viewW, h = Math.round(viewW / aspect);
        if (h > viewH) { h = viewH; w = Math.round(viewH * aspect); }
        int x = (viewW - w) / 2, y = wholeScreen ? (viewH - h) / 2 : viewH - h;
        GLES20.glViewport(x, y, w, h);
        GLES20.glUseProgram(program);
        GLES20.glUniform1i(GLES20.glGetUniformLocation(program, "tex"), 0);
        GLES20.glUniform2f(GLES20.glGetUniformLocation(program, "src"), picW, picH);
        GLES20.glUniform2f(GLES20.glGetUniformLocation(program, "dst"), w, h);
        GLES20.glUniform1f(GLES20.glGetUniformLocation(program, "crt"), crt);
        GLES20.glEnableVertexAttribArray(0);
        GLES20.glVertexAttribPointer(0, 2, GLES20.GL_FLOAT, false, 0, quad);
        GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4);
    }

    /** Turns the camera of the 3D mod, in degrees. */
    void turn(float x, float y) {
        yaw = Math.max(-40, Math.min(40, yaw + x));
        pitch = Math.max(32, Math.min(70, pitch + y));
    }

    private int shader(int type, String asset) {
        String src;
        try (InputStream in = getContext().getAssets().open(asset)) {
            ByteArrayOutputStream o = new ByteArrayOutputStream();
            byte[] b = new byte[4096];
            for (int n; (n = in.read(b)) > 0; ) o.write(b, 0, n);
            src = o.toString("UTF-8");
        } catch (IOException e) { throw new IllegalStateException(e); }
        int s = GLES20.glCreateShader(type);
        GLES20.glShaderSource(s, src);
        GLES20.glCompileShader(s);
        int[] ok = new int[1];
        GLES20.glGetShaderiv(s, GLES20.GL_COMPILE_STATUS, ok, 0);
        if (ok[0] == 0) Log.e("Waymark", asset + ": " + GLES20.glGetShaderInfoLog(s));
        return s;
    }
}
