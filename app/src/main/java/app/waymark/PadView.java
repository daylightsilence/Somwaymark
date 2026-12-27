package app.waymark;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/** On-screen controller. Bits are the libretro joypad ids. */
final class PadView extends View {
    static final int B = 1, Y = 1 << 1, SELECT = 1 << 2, START = 1 << 3, UP = 1 << 4, DOWN = 1 << 5, LEFT = 1 << 6, RIGHT = 1 << 7,
        A = 1 << 8, X = 1 << 9, L = 1 << 10, R = 1 << 11;
    interface Listener { void pad(int bits); void menu(); }

    private final Listener listener;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float dp;
    private float padX, padY, padR, btnX, btnY, btnR, small;
    private final RectF rl = new RectF(), rr = new RectF(), rs = new RectF(), rt = new RectF(), rm = new RectF();
    private int bits;
    boolean faded;                 // a real controller is in use
    private int insetL, insetT, insetR, insetB;

    PadView(Context c, Listener l) {
        super(c);
        listener = l;
        dp = c.getResources().getDisplayMetrics().density;
        setContentDescription("Game controls");
    }

    void setInsets(int l, int t, int r, int b) { insetL = l; insetT = t; insetR = r; insetB = b; layoutButtons(); invalidate(); }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { layoutButtons(); }

    private void layoutButtons() {
        int w = getWidth(), h = getHeight();
        if (w == 0) return;
        float l = insetL + 16 * dp, r = w - insetR - 16 * dp, b = h - insetB - 16 * dp;
        boolean portrait = h > w;
        padR = Math.min(portrait ? (r - l) * 0.21f : h * 0.21f, 92 * dp);
        btnR = padR * 0.40f;
        small = 22 * dp;
        float cy = portrait ? Math.min(b - padR - 74 * dp, h * 0.74f) : b - padR - 26 * dp;
        padX = l + padR; padY = cy;
        btnX = r - padR; btnY = cy;
        float sw = Math.max(76 * dp, padR * 1.1f), sh = 48 * dp;
        float sy = portrait ? cy - padR - sh - 22 * dp : insetT + 14 * dp;
        rl.set(l, sy, l + sw, sy + sh);
        rr.set(r - sw, sy, r, sy + sh);
        float bw = 72 * dp, mid = w / 2f, by = portrait ? Math.min(b - 48 * dp, cy + padR + 18 * dp) : b - 44 * dp;
        if (portrait) { rs.set(mid - bw - 8 * dp, by, mid - 8 * dp, by + 48 * dp); rt.set(mid + 8 * dp, by, mid + bw + 8 * dp, by + 48 * dp); }
        else { rs.set(padX + padR + 8 * dp, b - 48 * dp, padX + padR + 8 * dp + bw, b); rt.set(btnX - padR - 8 * dp - bw, b - 48 * dp, btnX - padR - 8 * dp, b); }
        if (portrait) rm.set(mid - 40 * dp, sy, mid + 40 * dp, sy + sh);
        else rm.set(rr.left - 12 * dp - 80 * dp, sy, rr.left - 12 * dp, sy + sh);
    }

    @Override protected void onDraw(Canvas c) {
        int a = faded ? 0 : 150;
        if (!faded) {
            fill(c, padX, padY, padR, 0, 40);
            for (int i = 0; i < 4; i++) {
                int bit = new int[]{UP, RIGHT, DOWN, LEFT}[i];
                c.save(); c.rotate(90 * i, padX, padY);
                Path p = new Path();
                float t = padR * 0.80f, s = padR * 0.20f;
                p.moveTo(padX, padY - t); p.lineTo(padX + s, padY - t + s * 1.3f); p.lineTo(padX - s, padY - t + s * 1.3f); p.close();
                paint.setStyle(Paint.Style.FILL);
                paint.setColor((bits & bit) != 0 ? 0xFFFFDC28 : 0xB0FFFFFF);
                c.drawPath(p, paint); c.restore();
            }
            float d = padR * 0.62f;
            button(c, btnX, btnY + d, B, "B"); button(c, btnX + d, btnY, A, "A");
            button(c, btnX - d, btnY, Y, "Y"); button(c, btnX, btnY - d, X, "X");
            pill(c, rl, L, "L", a); pill(c, rr, R, "R", a); pill(c, rs, SELECT, "SELECT", a); pill(c, rt, START, "START", a);
        }
        pill(c, rm, 0, "MENU", 150);
    }

    private void fill(Canvas c, float x, float y, float r, int bit, int alpha) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor((bits & bit) != 0 ? 0x90FFFFFF : alpha << 24 | 0xFFFFFF);
        c.drawCircle(x, y, r, paint);
    }
    private void button(Canvas c, float x, float y, int bit, String s) { fill(c, x, y, btnR, bit, 56); text(c, x, y, s, btnR * 0.8f); }
    private void pill(Canvas c, RectF r, int bit, String s, int a) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor((bits & bit) != 0 ? 0x90FFFFFF : 0x38FFFFFF);
        c.drawRoundRect(r, r.height() / 2, r.height() / 2, paint);
        text(c, r.centerX(), r.centerY(), s, 13 * dp);
    }
    private void text(Canvas c, float x, float y, String s, float size) {
        paint.setColor(0xE6FFFFFF); paint.setTextAlign(Paint.Align.CENTER); paint.setTextSize(size); paint.setFakeBoldText(true);
        c.drawText(s, x, y - (paint.ascent() + paint.descent()) / 2, paint);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int act = e.getActionMasked(), up = act == MotionEvent.ACTION_POINTER_UP ? e.getActionIndex() : -1;
        if (act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_POINTER_DOWN) {
            int i = e.getActionIndex();
            if (rm.contains(e.getX(i), e.getY(i))) { set(0); listener.menu(); return true; }
            if (faded) { faded = false; invalidate(); return true; }
        }
        int now = 0;
        if (act != MotionEvent.ACTION_UP && act != MotionEvent.ACTION_CANCEL)
            for (int i = 0; i < e.getPointerCount(); i++) if (i != up) now |= at(e.getX(i), e.getY(i));
        set(now);
        return true;
    }

    private void set(int now) {
        if (now == bits) return;
        if ((now & ~bits) != 0) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
        bits = now;
        listener.pad(faded ? 0 : now);
        invalidate();
    }

    private int at(float x, float y) {
        float dx = x - padX, dy = y - padY, d = (float) Math.hypot(dx, dy);
        if (d < padR * 1.45f) {
            if (d < padR * 0.18f) return 0;
            int o = (int) Math.round(Math.atan2(dy, dx) / (Math.PI / 4)) & 7;
            return new int[]{RIGHT, RIGHT | DOWN, DOWN, DOWN | LEFT, LEFT, LEFT | UP, UP, UP | RIGHT}[o];
        }
        dx = x - btnX; dy = y - btnY; d = (float) Math.hypot(dx, dy);
        if (d < padR * 1.45f) {
            if (d < btnR * 0.45f) return 0;
            // Halfway between two buttons presses both, for dash-and-attack.
            int o = (int) Math.round(Math.atan2(dy, dx) / (Math.PI / 4)) & 7;
            return new int[]{A, A | B, B, B | Y, Y, Y | X, X, X | A}[o];
        }
        if (rl.contains(x, y)) return L;
        if (rr.contains(x, y)) return R;
        if (rs.contains(x, y)) return SELECT;
        if (rt.contains(x, y)) return START;
        return 0;
    }
}
