package app.waymark;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;

/** Plays one game and shows the in-game menu. */
public final class GameActivity extends Activity implements PadView.Listener {
    private static final int[] MULT = {1, 2, 4, 8, 16};
    private static final int PATCH = 2, BACKUP = 3, EXPORT = 4, IMPORT = 5, PLACES = 6;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private SharedPreferences prefs;
    private Library.Game game;
    private Emulator emu;
    private ScreenView screen;
    private PadView pad;
    private Buttons buttons;
    private TextView goal;
    private FrameLayout root;
    private ScrollView menu;
    private boolean supported, restartNeeded, choosing;
    private static GameActivity running;              // the emulator can hold one game at a time
    private int stick;
    private boolean canDeep;                         // the 3D mod knows this game

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        game = Library.open(this, getIntent().getStringExtra("id"));
        if (game == null) { finish(); return; }
        if (running != null && running != this) running.stopGame();
        running = this;
        prefs = getSharedPreferences("settings", MODE_PRIVATE);
        buttons = new Buttons(prefs);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= 28)
            getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;

        root = new FrameLayout(this);
        root.setBackgroundColor(0xFF000000);
        screen = new ScreenView(this);
        root.addView(screen);
        goal = Ui.text(this, "", 15, Ui.TEXT, true);
        goal.setShadowLayer(4, 0, 1, 0xFF000000);
        goal.setGravity(Gravity.CENTER);
        root.addView(goal);
        pad = new PadView(this, this);
        root.addView(pad);
        setContentView(root);
        root.setOnApplyWindowInsetsListener((v, in) -> {
            int l, t, r, bt;
            if (Build.VERSION.SDK_INT >= 28 && in.getDisplayCutout() != null) {
                l = in.getDisplayCutout().getSafeInsetLeft(); t = in.getDisplayCutout().getSafeInsetTop();
                r = in.getDisplayCutout().getSafeInsetRight(); bt = in.getDisplayCutout().getSafeInsetBottom();
            } else { l = t = r = bt = 0; }
            insetTop = t; insetLeft = l; insetRight = r; insetBottom = bt;
            pad.setInsets(l, t, r, bt); arrange();
            return in;
        });
        arrange();
        boot();
    }
    private int insetTop, insetLeft, insetRight, insetBottom;

    private void boot() {
        emu = new Emulator(game, screen);
        try {
            emu.start(new File(getApplicationInfo().nativeLibraryDir));
        } catch (IOException | UnsatisfiedLinkError e) {
            emu = null;
            new AlertDialog.Builder(this).setTitle("The game could not start").setMessage(e.getMessage())
                .setOnDismissListener(d -> finish()).setPositiveButton("OK", null).show();
            return;
        }
        supported = Native.supported();
        screen.emulator = emu;
        screen.crt = prefs.getInt("picture", 0);
        canDeep = Native.stageKnown();
        screen.yaw = prefs.getFloat("stageYaw", 0); screen.pitch = prefs.getFloat("stagePitch", 50); screen.zoom = prefs.getFloat("stageZoom", 1);
        screen.turn(0, 0);                            // keeps an angle from an older version within the limits
        applySettings();
        restartNeeded = false;
        if (game.file("auto.state").exists()) {
            choosing = true;
            new AlertDialog.Builder(this).setTitle("Continue where you left off?")
                .setPositiveButton("Continue", (d, w) -> emu.post(() -> emu.loadState("auto.state")))
                .setNegativeButton("Start from title", null)
                .setOnDismissListener(d -> { choosing = false; resumeGame(); }).show();
        } else resumeGame();
        if (!prefs.getBoolean("backHint", false)) {
            prefs.edit().putBoolean("backHint", true).apply();
            Toast.makeText(this, "Press Back to open the menu", Toast.LENGTH_LONG).show();
        }
        String n = game.name.toLowerCase(java.util.Locale.ROOT);
        if (!supported && (n.contains("mana") || n.contains("lufia") || n.contains("chrono") || n.contains("zelda") || n.contains("link to the past") || n.contains("metroid"))) toast("Markers and cheats need the USA version of this game");
    }

    private void resumeGame() { if (emu != null && menu == null && !choosing && hasWindowFocus()) emu.setPaused(false); }

    /** The second cheat differs from game to game, so Lufia II keeps its own switch. */
    private static String secondKey() { return "Lufia II".equals(Native.gameName()) ? "noRandomFights" : "second"; }

    private void applySettings() {
        boolean gauge = prefs.getBoolean("gauge", false), second = prefs.getBoolean(secondKey(), false), story = prefs.getBoolean("story", true), side = prefs.getBoolean("side", true);
        int exp = prefs.getInt("exp", 1);
        emu.post(() -> Native.settings(gauge, second, exp, story, side));
        boolean deep = canDeep && prefs.getBoolean("stage", false);
        screen.deep = deep; screen.poly = prefs.getBoolean("stagePoly", false); screen.blur = prefs.getBoolean("stageBlur", true); screen.flair = prefs.getBoolean("stageFlair", true);
        emu.post(() -> Native.stage(deep));
        emu.places.on = deep && prefs.getBoolean("places", false);
        boolean keep = prefs.getBoolean("rewind", false);
        emu.rewind = keep;
        if (!keep) emu.post(Native::forget);
    }

    // ---- layout --------------------------------------------------------------------------

    private void arrange() {
        int w = getResources().getDisplayMetrics().widthPixels;
        boolean land = getResources().getConfiguration().orientation == Configuration.ORIENTATION_LANDSCAPE;
        screen.wholeScreen = land;
        FrameLayout.LayoutParams p;
        if (land) p = new FrameLayout.LayoutParams(-1, -1);
        else {
            p = new FrameLayout.LayoutParams(-1, Math.round(w * 224f * 7 / (256 * 8)));
            p.topMargin = insetTop;
        }
        screen.setLayoutParams(p);
        FrameLayout.LayoutParams g = new FrameLayout.LayoutParams(-1, -2);
        int m = Ui.dp(this, 12);
        if (land) { g.leftMargin = insetLeft + w / 5; g.rightMargin = insetRight + w / 5 + Ui.dp(this, 90); g.topMargin = insetTop + Ui.dp(this, 6); }
        else { g.leftMargin = g.rightMargin = m; g.topMargin = p.topMargin + p.height + m; }
        goal.setLayoutParams(g);
        goal.setMaxLines(land ? 2 : 4);
    }

    @Override public void onConfigurationChanged(Configuration c) { super.onConfigurationChanged(c); arrange(); }

    @Override public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (has) {
            root.setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
            resumeGame();
        } else if (emu != null) { emu.rewinding = false; emu.setPaused(true); }
    }

    private final Runnable tick = new Runnable() {
        @Override public void run() {
            if (emu != null) {
                boolean show = prefs.getBoolean("goalAlways", false) || SystemClock.uptimeMillis() < goalUntil;
                String s = emu.rewinding ? "Rewinding" : show ? emu.status : "";
                if (show && s.isEmpty() && goalUntil > 0) s = supported ? "No goal to show yet" : "Goals work with the USA versions of Secret of Mana, Chrono Trigger, Lufia II, A Link to the Past and Super Metroid";
                if (prefs.getBoolean("pace", false)) s = emu.pace + (screen.deep ? "  3D: " + Native.stageWhy() : "") + (s.isEmpty() ? "" : "\n" + s);
                if (!s.contentEquals(goal.getText())) goal.setText(s);
            }
            ui.postDelayed(this, 300);
        }
    };

    @Override protected void onResume() { super.onResume(); screen.onResume(); ui.post(tick); }

    @Override protected void onPause() {
        super.onPause();
        ui.removeCallbacks(tick);
        screen.onPause();
        if (emu != null) {
            emu.setPaused(true);
            Emulator e = emu;
            e.postAndWait(() -> { e.saveSram(); if (!choosing) e.saveState("auto.state"); });
            Shortcuts.keepPicture(game, e);
        }
    }

    @Override protected void onDestroy() {
        super.onDestroy();
        if (emu != null) { screen.emulator = null; emu.shutdown(); emu = null; }
        if (running == this) running = null;
    }

    /** Another game starts from a shortcut or launcher: save this one and make room. */
    private void stopGame() {
        if (emu != null) {
            Emulator e = emu;
            e.setPaused(true);
            e.postAndWait(() -> { e.saveSram(); if (!choosing) e.saveState("auto.state"); });
            screen.emulator = null;
            e.shutdown();
            emu = null;
        }
        finish();
    }

    private void quit() { if (isTaskRoot()) finishAndRemoveTask(); else finish(); }

    // ---- input ---------------------------------------------------------------------------

    @Override public void pad(int bits) { if (emu != null) emu.touchPad = bits; }

    /** Shows the goal for a few seconds; pressing again hides it. */
    @Override public void goal() {
        long now = SystemClock.uptimeMillis();
        goalUntil = now < goalUntil ? 0 : now + 6000;
        ui.removeCallbacks(tick);
        tick.run();
    }
    private long goalUntil, quitAsked;

    // Select is held back until it is clear whether it starts a shortcut. Let go of it alone and
    // the game gets a normal Select press.
    private boolean selectHeld, shortcutUsed, r2Key, r2Axis, l2Key, l2Axis;
    private int swallowed;

    private void select(boolean down) {
        if (down == selectHeld) return;
        selectHeld = down;
        if (down) {
            shortcutUsed = false;
            if ((l2Key || l2Axis) && buttons.bit(KeyEvent.KEYCODE_BUTTON_L2) == 0) rewind();       // L2 went down first
            return;
        }
        if (shortcutUsed) return;
        keys |= PadView.SELECT;
        emu.keyPad = keys | stick;
        ui.postDelayed(() -> { keys &= ~PadView.SELECT; if (emu != null) emu.keyPad = keys | stick; }, 80);
    }

    private void quickSave() {
        shortcutUsed = true;
        boolean[] ok = new boolean[1];
        emu.postAndWait(() -> ok[0] = emu.saveState("quick.state"));
        toast(ok[0] ? "State saved" : "The state could not be saved");
    }

    private void quickLoad() {
        shortcutUsed = true;
        if (!game.file("quick.state").exists()) { toast("No saved state yet. Press Select + R to make one."); return; }
        boolean[] ok = new boolean[1];
        emu.postAndWait(() -> ok[0] = emu.loadState("quick.state"));
        toast(ok[0] ? "State loaded" : "The state could not be loaded");
    }

    /** Goes on until L2 is let go, whatever happens to Select. */
    private void rewind() {
        shortcutUsed = true;
        goalUntil = 0;
        if (emu.rewind) emu.rewinding = true;
        else toast("Rewind is off. Turn it on under Picture and speed in the menu.");
    }

    private void fastForward() {
        int fast = prefs.getInt("fast", 4);
        emu.speed = emu.speed > 1 ? 1 : fast;
        toast(emu.speed > 1 ? "Fast forward " + fast + "x" : "Normal speed");
    }

    /** Triggers arrive as buttons on some controllers, as an axis on others, and as both on a few. */
    private void triggers(boolean lk, boolean la, boolean rk, boolean ra) {
        boolean l = l2Key || l2Axis, r = r2Key || r2Axis;
        l2Key = lk; l2Axis = la; r2Key = rk; r2Axis = ra;
        // A trigger that was set as a game button is that button and no shortcut.
        int lb = buttons.bit(KeyEvent.KEYCODE_BUTTON_L2), rb = buttons.bit(KeyEvent.KEYCODE_BUTTON_R2);
        if (lb != 0 && l != (lk || la)) press(lb, lk || la);
        if (rb != 0 && r != (rk || ra)) press(rb, rk || ra);
        if (!lk && !la) emu.rewinding = false;
        if (lb == 0 && !l && (lk || la)) { if (selectHeld) rewind(); else goal(); }
        if (rb == 0 && !r && (rk || ra) && selectHeld) { shortcutUsed = true; fastForward(); }
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (menu == null && emu != null) {
            int code = e.getKeyCode();
            boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
            if (code == KeyEvent.KEYCODE_BUTTON_L2) { fade(); triggers(down, l2Axis, r2Key, r2Axis); return true; }
            if (code == KeyEvent.KEYCODE_BUTTON_R2) { fade(); triggers(l2Key, l2Axis, down, r2Axis); return true; }
            int bit = buttons.bit(code);
            if (bit != 0) {
                if (e.getRepeatCount() == 0) press(bit, down);
                fade();
                return true;
            }
            if (e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_MODE || e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_THUMBR) {
                if (e.getAction() == KeyEvent.ACTION_UP) menu();
                return true;
            }
        }
        return super.dispatchKeyEvent(e);
    }
    private int keys;

    private void press(int bit, boolean down) {
        if (bit == PadView.SELECT) { select(down); return; }
        if (selectHeld && down && (bit == PadView.L || bit == PadView.R)) {
            swallowed |= bit;
            if (bit == PadView.R) quickSave(); else quickLoad();
            return;
        }
        if (selectHeld && down && bit == PadView.START) {
            swallowed |= bit;
            shortcutUsed = true;
            long now = SystemClock.uptimeMillis();
            if (now - quitAsked < 3000) quit();
            else { quitAsked = now; toast("Press Select + Start again to quit"); }
            return;
        }
        if ((swallowed & bit) != 0) { if (!down) swallowed &= ~bit; return; }
        if (down) keys |= bit; else keys &= ~bit;
        emu.keyPad = keys | stick;
    }

    private void fade() { if (!pad.faded) { pad.faded = true; pad.invalidate(); } }

    @Override public boolean onGenericMotionEvent(MotionEvent e) {
        if (emu == null || menu != null || (e.getSource() & InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK) return super.onGenericMotionEvent(e);
        float x = e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        if (Math.abs(x) < 0.5f) x = e.getAxisValue(MotionEvent.AXIS_X);
        if (Math.abs(y) < 0.5f) y = e.getAxisValue(MotionEvent.AXIS_Y);
        stick = (x < -0.45f ? PadView.LEFT : x > 0.45f ? PadView.RIGHT : 0) | (y < -0.45f ? PadView.UP : y > 0.45f ? PadView.DOWN : 0);
        emu.keyPad = keys | stick;
        if (stick != 0) fade();
        if (screen.deep && !prefs.getBoolean("stageLock", true)) {
            // The right stick arrives as Z and RZ on most controllers and as RX and RY on others.
            float rx = far(e.getAxisValue(MotionEvent.AXIS_Z), e.getAxisValue(MotionEvent.AXIS_RX)), ry = far(e.getAxisValue(MotionEvent.AXIS_RZ), e.getAxisValue(MotionEvent.AXIS_RY));
            screen.turnX = Math.abs(rx) < 0.2f ? 0 : rx; screen.turnY = Math.abs(ry) < 0.2f ? 0 : ry;
        }
        float lt = Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE));
        float rt = Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS));
        triggers(l2Key, lt > 0.5f, r2Key, rt > 0.5f);
        return true;
    }

    private static float far(float a, float b) { return Math.abs(a) >= Math.abs(b) ? a : b; }

    @Override public void onBackPressed() { if (menu != null) closeMenu(); else menu(); }

    // ---- menu ----------------------------------------------------------------------------

    private void menu() {
        if (emu == null || menu != null) return;
        emu.setPaused(true);
        emu.rewinding = false;
        emu.touchPad = 0; emu.keyPad = 0; keys = 0; stick = 0; swallowed = 0;
        selectHeld = l2Key = l2Axis = r2Key = r2Axis = false;
        screen.turnX = screen.turnY = 0;
        prefs.edit().putFloat("stageYaw", screen.yaw).putFloat("stagePitch", screen.pitch).apply();
        showMenu(0);
    }

    private void closeMenu() {
        if (menu == null) return;
        root.removeView(menu);
        menu = null;
        if (restartNeeded) { restartWithPatches(); return; }
        resumeGame();
    }

    private void refreshMenu() { if (menu != null) { int y = menu.getScrollY(); root.removeView(menu); showMenu(y); } }

    private void head(LinearLayout l, String s) { Ui.add(l, Ui.text(this, s, 20, Ui.YELLOW, true), 26); }
    private void note(LinearLayout l, String s) { Ui.add(l, Ui.text(this, s, 14, Ui.DIM, false), 6); }

    private void showMenu(int scroll) {
        menu = new ScrollView(this);
        menu.setBackgroundColor(0xF014181F);
        menu.setClickable(true);
        LinearLayout l = Ui.column(this);
        int p = Ui.dp(this, 20);
        l.setPadding(p + insetLeft, p + insetTop, p + insetRight, p * 2 + insetBottom);
        menu.addView(l);

        Ui.add(l, Ui.button(this, "Resume", true, this::closeMenu), 0);
        Ui.add(l, Ui.row(this, stateButton("Save state", true), stateButton("Load state", false)), 10);

        head(l, "Cheats");
        if (!supported) note(l, "Cheats and markers work with the USA versions of Secret of Mana, Chrono Trigger, Lufia II, A Link to the Past and Super Metroid so far. This game plays without them.");
        else {
            Ui.add(l, Ui.toggle(this, Native.gaugeName(), prefs.getBoolean("gauge", false), v -> put("gauge", v)), 8);
            if (!Native.secondName().isEmpty()) Ui.add(l, Ui.toggle(this, Native.secondName(), prefs.getBoolean(secondKey(), false), v -> put(secondKey(), v)), 4);
            String money = Native.moneyName();
            if (!money.isEmpty()) {
                String[] n = Native.moneyAmounts().split(",");
                Ui.add(l, Ui.text(this, "Add " + money, 16, Ui.TEXT, false), 12);
                Ui.add(l, Ui.row(this, gold(money, n[0]), gold(money, n[1]), gold(money, n[2])), 6);
            }
            if (Native.hasExp()) {
                Ui.add(l, Ui.text(this, "Add experience to the party", 16, Ui.TEXT, false), 14);
                Ui.add(l, Ui.row(this, exp("+500", 500), exp("+5,000", 5000), exp("+50,000", 50000)), 6);
                note(l, Native.expNote());
                int cur = prefs.getInt("exp", 1);
                Ui.add(l, Ui.button(this, "Experience multiplier: " + cur + "x", false, () -> {
                    int i = 0;
                    while (i < MULT.length && MULT[i] != cur) i++;
                    prefs.edit().putInt("exp", MULT[(i + 1) % MULT.length]).apply();
                    applySettings(); refreshMenu();
                }), 12);
            }

            head(l, "Markers");
            Ui.add(l, Ui.toggle(this, "Story (yellow circle)", prefs.getBoolean("story", true), v -> put("story", v)), 8);
            Ui.add(l, Ui.toggle(this, "Side quests, chests and items (blue circle)", prefs.getBoolean("side", true), v -> put("side", v)), 4);
            Ui.add(l, Ui.toggle(this, "Always show the goal text", prefs.getBoolean("goalAlways", false), v -> prefs.edit().putBoolean("goalAlways", v).apply()), 4);
            int[] st = new int[2];
            String[] title = new String[1];
            emu.postAndWait(() -> { st[0] = Native.step(); st[1] = Native.stepCount(); title[0] = Native.stepTitle(st[0]); });
            Ui.add(l, Ui.text(this, "Story step " + Math.min(st[0] + 1, st[1]) + " of " + st[1] + ": " + title[0], 16, Ui.TEXT, false), 14);
            Ui.add(l, Ui.row(this, Ui.button(this, "Previous", false, () -> step(Math.max(0, st[0] - 1))),
                Ui.button(this, "Automatic", false, () -> step(-1)), Ui.button(this, "Next", false, () -> step(st[0] + 1))), 8);
            note(l, "Change the step only if the marker shows the wrong part of the story.");
            Ui.add(l, Ui.row(this, Ui.button(this, "Set marker where I stand", false, () -> pin(true)), Ui.button(this, "Undo my marker", false, () -> pin(false))), 10);
            Ui.add(l, Ui.button(this, "Copy marker details", false, () -> {
                String[] d = new String[1];
                emu.postAndWait(() -> d[0] = Native.debug());
                ((android.content.ClipboardManager) getSystemService(CLIPBOARD_SERVICE)).setPrimaryClip(android.content.ClipData.newPlainText("marker", d[0]));
                toast("Copied. Paste it to Claude if a marker is wrong.");
            }), 10);
        }

        head(l, "Picture and speed");
        String[] crt = {"Sharp pixels", "CRT, soft", "CRT, strong"};
        Ui.add(l, Ui.button(this, "Picture: " + crt[screen.crt], false, () -> {
            screen.crt = (screen.crt + 1) % 3;
            prefs.edit().putInt("picture", screen.crt).apply();
            screen.requestRender(); refreshMenu();
        }), 8);
        int fast = prefs.getInt("fast", 4);
        Ui.add(l, Ui.toggle(this, "Fast forward", emu.speed > 1, v -> emu.speed = v ? prefs.getInt("fast", 4) : 1), 6);
        Ui.add(l, Ui.button(this, "Fast forward speed: " + fast + "x", false, () -> {
            int n = fast >= 8 ? 2 : fast * 2;
            prefs.edit().putInt("fast", n).apply();
            if (emu.speed > 1) emu.speed = n;
            refreshMenu();
        }), 6);

        Ui.add(l, Ui.toggle(this, "Rewind (needs a faster phone)", prefs.getBoolean("rewind", false), v -> put("rewind", v)), 10);
        Ui.add(l, Ui.toggle(this, "Show frames a second", prefs.getBoolean("pace", false), v -> prefs.edit().putBoolean("pace", v).apply()), 4);

        head(l, "Controller buttons");
        note(l, "Tap a game button, then press the one you want for it on your controller.");
        for (int i = 0; i < Buttons.BITS.length; i += 2) Ui.add(l, Ui.row(this, mapButton(i), mapButton(i + 1)), i == 0 ? 8 : 6);
        Ui.add(l, Ui.row(this, Ui.button(this, "Swap A and B", false, () -> { buttons.swap(0, 1); refreshMenu(); }),
            Ui.button(this, "Swap X and Y", false, () -> { buttons.swap(2, 3); refreshMenu(); })), 12);
        Ui.add(l, Ui.button(this, "Back to the usual buttons", false, () -> { buttons.reset(); refreshMenu(); }), 6);

        head(l, "Controller shortcuts");
        note(l, "Select + R: save state\nSelect + L: load state\nSelect + R2: fast forward on or off\nHold Select + L2: rewind, if it is on\nSelect + Start, twice: save your place and quit\nL2: show the goal\nBack: open this menu");

        head(l, "Saves");
        Ui.add(l, Ui.button(this, "Back up everything", false, () -> create("application/zip", " backup.zip", BACKUP)), 8);
        note(l, "One file with your in-game save, save states and markers. Keep it outside the app, such as in Downloads or Drive.");
        Ui.add(l, Ui.button(this, "Import a save or backup", false, () -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), IMPORT)), 12);
        note(l, "Takes a backup from here, or the .srm or .sav file of another emulator. Save states from other emulators do not work.");
        Ui.add(l, Ui.button(this, "Export .srm for another emulator", false, () -> create("application/octet-stream", ".srm", EXPORT)), 12);
        if (game.file("before-import.zip").exists())
            Ui.add(l, Ui.button(this, "Undo the last import", false, () -> confirm("Undo the last import?", "This brings back the saves from before it.", () -> {
                try { restore(Library.read(game.file("before-import.zip")), false); } catch (IOException e) { Ui.alert(this, "Undo failed", e.getMessage()); }
            })), 10);

        head(l, "Mods");
        if (canDeep) {
            boolean on = prefs.getBoolean("stage", false), poly = prefs.getBoolean("stagePoly", false);
            Ui.add(l, Ui.toggle(this, "3D world, HD-2D style (test version)", on && !poly, v -> { prefs.edit().putBoolean("stagePoly", false).apply(); put("stage", v); refreshMenu(); }), 8);
            Ui.add(l, Ui.toggle(this, "3D world, cartoon style (test version)", on && poly, v -> { prefs.edit().putBoolean("stagePoly", v).apply(); put("stage", v); refreshMenu(); }), 4);
            note(l, "Rebuilds the places you walk through in 3D from the game's own graphics. HD-2D keeps the pixels. Cartoon repaints everything with smooth colours, two-tone light and ink outlines. The world map, menus and places with a moving background stay in 2D" + ("Lufia II".equals(Native.gameName()) ? ", and so do battles." : "."));
            if (prefs.getBoolean("stage", false)) {
                Ui.add(l, Ui.toggle(this, "Soft distance, glow and warm light", prefs.getBoolean("stageBlur", true), v -> put("stageBlur", v)), 4);
                Ui.add(l, Ui.toggle(this, "Sunlight, lens flare, bloom and particles", prefs.getBoolean("stageFlair", true), v -> put("stageFlair", v)), 4);
                boolean lock = prefs.getBoolean("stageLock", true);
                Ui.add(l, Ui.toggle(this, "Lock the camera angle", lock, v -> { screen.turnX = screen.turnY = 0; prefs.edit().putBoolean("stageLock", v).apply(); refreshMenu(); }), 4);
                note(l, lock ? "The right stick does nothing, so the angle stays as you set it here." : "The right stick turns the camera. Lock it once you like the angle.");
                Ui.add(l, Ui.row(this, Ui.button(this, "Straight", false, () -> angle(0, 50)), Ui.button(this, "From left", false, () -> angle(-18, 46)), Ui.button(this, "From right", false, () -> angle(18, 46)), Ui.button(this, "Low", false, () -> angle(0, 38))), 6);
                Ui.add(l, Ui.row(this, Ui.button(this, "Turn left", false, () -> camera(-5, 0, 1)), Ui.button(this, "Turn right", false, () -> camera(5, 0, 1))), 6);
                Ui.add(l, Ui.row(this, Ui.button(this, "Look lower", false, () -> camera(0, -4, 1)), Ui.button(this, "Look higher", false, () -> camera(0, 4, 1))), 6);
                Ui.add(l, Ui.row(this, Ui.button(this, "Closer", false, () -> camera(0, 0, 1.15f)), Ui.button(this, "Farther", false, () -> camera(0, 0, 1 / 1.15f))), 6);
                Ui.add(l, Ui.button(this, "Camera back to the middle", false, () -> { screen.yaw = 0; screen.pitch = 50; screen.zoom = 1; camera(0, 0, 1); }), 6);
                String trouble = Native.stageTrouble();
                note(l, "3D now: " + Native.stageWhy() + (trouble.isEmpty() ? "" : "\nProblem on this device: " + trouble));
                head(l, "Record places");
                boolean rec = prefs.getBoolean("places", false);
                int have = emu.places.count();
                Ui.add(l, Ui.toggle(this, "Record the places I walk through", rec, v -> { put("places", v); refreshMenu(); }), 4);
                note(l, "Keeps a snapshot of each new part of a place, so that its 3D can be checked and corrected. Stand still for a second where something looks wrong. The snapshots hold graphics and memory of your game and stay on this device until you save them to a file."
                    + (have > 0 ? " Recorded so far: " + have + (emu.places.full() ? ". The recording is full: save it, then delete it." : ".") : ""));
                if (have > 0) Ui.add(l, Ui.row(this, Ui.button(this, "Save to a file", false, () -> create("application/zip", " places.zip", PLACES)),
                    Ui.button(this, "Delete recording", false, () -> confirm("Delete the recording?", have + " snapshots will be gone.", () -> { emu.postAndWait(emu.places::clear); refreshMenu(); }))), 6);
            }
            head(l, "Patch files");
        }
        note(l, "Add IPS or BPS patch files. Changing mods restarts the game from its last in-game save.");
        for (File f : Library.patches(game)) {
            String n = f.getName();
            boolean on = n.endsWith(".on");
            String base = n.replaceAll("\\.(on|off)$", "");
            Ui.add(l, Ui.toggle(this, base, on, v -> {
                File now = new File(f.getParentFile(), base + (v ? ".off" : ".on"));
                now.renameTo(new File(f.getParentFile(), base + (v ? ".on" : ".off")));
                restartNeeded = true;
            }), 6);
            Ui.add(l, Ui.button(this, "Delete " + base, false, () -> { Library.delete(new File(f.getParentFile(), base + ".on")); Library.delete(new File(f.getParentFile(), base + ".off")); restartNeeded = true; refreshMenu(); }), 4);
        }
        Ui.add(l, Ui.button(this, "Add a mod", false, () -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), PATCH)), 10);

        head(l, "Game");
        Ui.add(l, Ui.row(this, Ui.button(this, "Reset", false, () -> confirm("Reset the game?", "Anything since your last save is lost.", () -> { emu.post(Native::reset); closeMenu(); })),
            Ui.button(this, "Quit", false, this::quit)), 8);
        root.addView(menu, new FrameLayout.LayoutParams(-1, -1));
        menu.post(() -> { if (menu != null) menu.scrollTo(0, scroll); });
    }

    private void angle(float yaw, float pitch) { screen.yaw = yaw; screen.pitch = pitch; camera(0, 0, 1); }

    private void camera(float yaw, float pitch, float zoom) {
        screen.turn(yaw, pitch);
        screen.zoom = Math.max(0.7f, Math.min(2.5f, screen.zoom * zoom));
        prefs.edit().putFloat("stageYaw", screen.yaw).putFloat("stagePitch", screen.pitch).putFloat("stageZoom", screen.zoom).apply();
        toast(String.format(java.util.Locale.US, "Turned %d, height %d, zoom %.1f", Math.round(screen.yaw), Math.round(screen.pitch), screen.zoom));
    }

    private void put(String k, boolean v) { prefs.edit().putBoolean(k, v).apply(); applySettings(); }

    private View gold(String money, String amount) {
        int n = Integer.parseInt(amount);
        String s = "+" + String.format(java.util.Locale.US, "%,d", n);
        return Ui.button(this, s, false, () -> give(() -> Native.addGold(n), s + " " + money));
    }
    private View exp(String s, int n) { return Ui.button(this, s, false, () -> give(() -> Native.addExp(n), s + " experience")); }
    private interface Give { boolean go(); }
    private void give(Give g, String what) {
        boolean[] ok = new boolean[1];
        emu.postAndWait(() -> ok[0] = g.go());
        toast(ok[0] ? what : "Load or start your game first");
    }

    private View mapButton(int i) {
        return Ui.button(this, Buttons.NAMES[i] + ":  " + buttons.keyName(i), false, () -> {
            TextView t = Ui.text(this, "Press the button on your controller for " + Buttons.NAMES[i] + ".", 17, 0xFF808890, false);
            int p = Ui.dp(this, 24);
            t.setPadding(p, p, p, p);
            t.setFocusable(true); t.setFocusableInTouchMode(true);
            AlertDialog d = new AlertDialog.Builder(this).setTitle("Set " + Buttons.NAMES[i]).setView(t).setNegativeButton("Cancel", null).create();
            d.setOnKeyListener((x, code, e) -> {
                if (!Buttons.allowed(code)) return false;
                if (e.getAction() == KeyEvent.ACTION_UP) return true;
                if (e.getRepeatCount() == 0) assign(d, i, code);
                return true;
            });
            t.setOnGenericMotionListener((v, e) -> {                // triggers that are an axis only
                float l = Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE));
                float r = Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS));
                if (l > 0.5f) assign(d, i, KeyEvent.KEYCODE_BUTTON_L2); else if (r > 0.5f) assign(d, i, KeyEvent.KEYCODE_BUTTON_R2);
                return true;
            });
            d.show();
            t.requestFocus();
        });
    }

    private void assign(AlertDialog d, int i, int key) {
        if (!d.isShowing()) return;
        buttons.set(i, key);
        d.dismiss();
        refreshMenu();
    }

    private void step(int i) { emu.postAndWait(() -> Native.setStep(i)); if (i >= 0) toast("Story step set. Choose Automatic to go back."); refreshMenu(); }

    private void pin(boolean set) {
        boolean[] ok = {true};
        String[] all = new String[1];
        emu.postAndWait(() -> { if (set) ok[0] = Native.pin(); else Native.clearPin(); all[0] = Native.pins(); });
        try { if (all[0] != null) Library.write(game.file("pins.txt"), all[0].getBytes(StandardCharsets.UTF_8)); } catch (IOException e) { ok[0] = false; }
        toast(!ok[0] ? "Load or start your game first" : set ? "This step's marker is now where you stand" : "Back to the built-in marker");
    }

    private View stateButton(String s, boolean save) {
        return Ui.button(this, s, false, () -> {
            String[] names = new String[4];
            for (int i = 0; i < 4; i++) {
                File f = game.file("slot" + (i + 1) + ".state");
                names[i] = "Slot " + (i + 1) + (f.exists() ? "  " + android.text.format.DateFormat.format("MMM d, h:mm a", f.lastModified()) : "  empty");
            }
            new AlertDialog.Builder(this).setTitle(s).setItems(names, (d, i) -> {
                String n = "slot" + (i + 1) + ".state";
                if (!save && !game.file(n).exists()) { toast("That slot is empty"); return; }
                boolean[] ok = new boolean[1];
                emu.postAndWait(() -> ok[0] = save ? emu.saveState(n) : emu.loadState(n));
                toast(ok[0] ? (save ? "Saved" : "Loaded") : "That did not work");
                if (ok[0]) closeMenu();
            }).show();
        });
    }

    private void confirm(String t, String m, Runnable r) {
        new AlertDialog.Builder(this).setTitle(t).setMessage(m).setNegativeButton("Cancel", null).setPositiveButton("OK", (d, w) -> r.run()).show();
    }

    private void restartWithPatches() {
        screen.emulator = null;
        emu.shutdown();
        game.file("auto.state").delete();              // states belong to the unpatched code
        boot();
    }

    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (res != RESULT_OK || data == null || data.getData() == null || emu == null) return;
        if (req == BACKUP || req == EXPORT) { writeOut(data.getData(), req == BACKUP); return; }
        if (req == IMPORT) { readIn(data.getData()); return; }
        if (req == PLACES) {
            try (java.io.OutputStream o = getContentResolver().openOutputStream(data.getData(), "wt")) {
                if (o == null) throw new IOException("The file could not be written.");
                emu.places.save(o);
                toast("Recording saved");
            } catch (IOException | RuntimeException e) { Ui.alert(this, "The recording was not saved", e.getMessage() == null ? "The file could not be written." : e.getMessage()); }
            return;
        }
        if (req != PATCH) return;
        try {
            Library.importPatch(this, game, data.getData());
            restartNeeded = true;
            toast("Mod added. It starts when you resume.");
            refreshMenu();
        } catch (IOException e) { Ui.alert(this, "The mod was not added", e.getMessage()); }
    }

    // ---- saves ---------------------------------------------------------------------------

    private void create(String type, String ending, int req) {
        String name = game.name.replaceAll("[^\\p{L}\\p{N} ._()-]", "_");
        startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType(type)
            .putExtra(Intent.EXTRA_TITLE, name + ending), req);
    }

    /** Everything worth keeping, with the in-game save as it is this moment. */
    private byte[] backup() throws IOException {
        emu.postAndWait(() -> emu.saveSram());
        java.util.Map<String, byte[]> parts = new java.util.LinkedHashMap<>();
        for (String n : SaveFiles.PARTS) if (game.file(n).exists()) parts.put(n, Library.read(game.file(n)));
        return parts.isEmpty() ? null : SaveFiles.pack(parts);
    }

    private void writeOut(android.net.Uri to, boolean all) {
        try {
            byte[] b = all ? backup() : null;
            if (!all) {
                emu.postAndWait(() -> emu.saveSram());
                if (game.file(SaveFiles.SAVE).exists()) b = Library.read(game.file(SaveFiles.SAVE));
            }
            if (b == null) throw new IOException("There is nothing saved yet.");
            try (java.io.OutputStream o = getContentResolver().openOutputStream(to, "wt")) {
                if (o == null) throw new IOException("The file could not be written.");
                o.write(b);
            }
            toast(all ? "Backup saved" : "Save exported");
        } catch (IOException | RuntimeException e) {
            Ui.alert(this, all ? "The backup failed" : "The export failed", e.getMessage() == null ? "The file could not be written." : e.getMessage());
        }
    }

    private void readIn(android.net.Uri from) {
        try {
            byte[] b = Library.read(this, from);
            confirm("Import this save?", "It replaces your current save for this game and starts from the title screen. You can undo it from the menu.", () -> {
                try { restore(b, true); } catch (IOException e) { Ui.alert(this, "The import failed", e.getMessage()); }
            });
        } catch (IOException | RuntimeException e) {
            Ui.alert(this, "The import failed", e.getMessage() == null ? "The file could not be read." : e.getMessage());
        }
    }

    private void restore(byte[] file, boolean keepOld) throws IOException {
        java.util.Map<String, byte[]> parts;
        if (SaveFiles.isZip(file)) parts = SaveFiles.unpack(file);
        else { parts = new java.util.LinkedHashMap<>(); parts.put(SaveFiles.SAVE, file); }
        byte[][] now = new byte[1][];
        emu.postAndWait(() -> now[0] = Native.sram());
        if (now[0] == null) throw new IOException("The game is not ready. Try again.");
        // Check everything before anything is changed.
        byte[] save = parts.containsKey(SaveFiles.SAVE) ? SaveFiles.readSave(parts.get(SaveFiles.SAVE), now[0].length) : null;
        if (keepOld) { byte[] old = backup(); if (old != null) Library.write(game.file("before-import.zip"), old); }
        for (java.util.Map.Entry<String, byte[]> e : parts.entrySet())
            if (!e.getKey().equals(SaveFiles.SAVE)) Library.write(game.file(e.getKey()), e.getValue());
        String pins = parts.containsKey("pins.txt") ? new String(parts.get("pins.txt"), StandardCharsets.UTF_8) : null;
        boolean[] ok = {true};
        emu.postAndWait(() -> { if (pins != null) Native.loadPins(pins); if (save != null) ok[0] = emu.replaceSram(save); });
        if (!ok[0]) throw new IOException("The save could not be stored.");
        game.file("auto.state").delete();
        if (!keepOld) game.file("before-import.zip").delete();
        toast(save != null ? "Save restored. Choose it from the game's title screen." : "Restored");
        closeMenu();
    }

    private void toast(String s) { Toast.makeText(this, s, Toast.LENGTH_SHORT).show(); }
}
