package app.waymark;

import android.app.Activity;
import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.content.res.ColorStateList;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.Switch;
import android.widget.TextView;

/** Small helpers for building the screens in code. */
final class Ui {
    static final int BG = 0xFF14181F, CARD = 0xFF222936, TEXT = 0xFFF2F4F8, DIM = 0xFFB3BCCB, YELLOW = 0xFFFFDC28;
    static int dp(Context c, float v) { return Math.round(v * c.getResources().getDisplayMetrics().density); }

    static TextView text(Context c, String s, float sp, int color, boolean bold) {
        TextView t = new TextView(c);
        t.setText(s); t.setTextSize(sp); t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    static Button button(Context c, String s, boolean main, Runnable r) {
        Button b = new Button(c);
        b.setText(s); b.setAllCaps(false); b.setTextSize(16);
        b.setTextColor(main ? 0xFF14181F : TEXT);
        b.setMinHeight(dp(c, 48)); b.setMinimumHeight(dp(c, 48));
        b.setPadding(dp(c, 14), dp(c, 8), dp(c, 14), dp(c, 8));
        GradientDrawable g = new GradientDrawable();
        g.setColor(main ? YELLOW : 0xFF323C4E); g.setCornerRadius(dp(c, 10));
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x40FFFFFF), g, null));
        b.setStateListAnimator(null);
        b.setOnClickListener(v -> r.run());
        return b;
    }

    static LinearLayout row(Context c, View... v) {
        LinearLayout l = new LinearLayout(c);
        l.setGravity(Gravity.CENTER_VERTICAL);
        for (int i = 0; i < v.length; i++) {
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            if (i > 0) p.leftMargin = dp(c, 8);
            l.addView(v[i], p);
        }
        return l;
    }

    interface OnSwitch { void set(boolean on); }
    static Switch toggle(Context c, String s, boolean on, OnSwitch f) {
        Switch w = new Switch(c);
        w.setText(s); w.setTextSize(16); w.setTextColor(TEXT); w.setMinHeight(dp(c, 48)); w.setChecked(on);
        w.setOnCheckedChangeListener((b, v) -> f.set(v));
        return w;
    }

    /** Lays views out in a column with even gaps. */
    static LinearLayout column(Context c) {
        LinearLayout l = new LinearLayout(c);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }
    static void add(LinearLayout l, View v, int topDp) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        p.topMargin = dp(l.getContext(), topDp);
        l.addView(v, p);
    }

    static void alert(Activity a, String title, String msg) {
        if (a.isFinishing()) return;
        new android.app.AlertDialog.Builder(a).setTitle(title).setMessage(msg).setPositiveButton("OK", null).show();
    }
    private Ui() {}
}
