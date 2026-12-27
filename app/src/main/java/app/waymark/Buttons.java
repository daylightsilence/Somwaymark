package app.waymark;

import android.content.SharedPreferences;
import android.view.KeyEvent;

/** Which button of a real controller presses which Super Nintendo button. */
final class Buttons {
    static final int[] BITS = {PadView.A, PadView.B, PadView.X, PadView.Y, PadView.L, PadView.R, PadView.SELECT, PadView.START};
    static final String[] NAMES = {"A", "B", "X", "Y", "L", "R", "Select", "Start"};
    // By position: the bottom button is SNES B.
    private static final int[] USUAL = {KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_Y, KeyEvent.KEYCODE_BUTTON_X,
        KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1, KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_START};

    private final SharedPreferences prefs;
    private final int[] keys = new int[BITS.length];

    Buttons(SharedPreferences p) {
        prefs = p;
        for (int i = 0; i < keys.length; i++) keys[i] = p.getInt("button" + i, USUAL[i]);
    }

    /** The SNES button for a key, or 0. */
    int bit(int key) {
        for (int i = 0; i < keys.length; i++) if (keys[i] == key) return BITS[i];
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_UP: return PadView.UP;
            case KeyEvent.KEYCODE_DPAD_DOWN: return PadView.DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return PadView.LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return PadView.RIGHT;
            default: return 0;
        }
    }

    /** Sets a button. If the key was in use, the two buttons trade places. */
    void set(int i, int key) {
        for (int k = 0; k < keys.length; k++) if (k != i && keys[k] == key) keys[k] = keys[i];
        keys[i] = key;
        save();
    }

    void swap(int a, int b) { int k = keys[a]; keys[a] = keys[b]; keys[b] = k; save(); }

    void reset() { System.arraycopy(USUAL, 0, keys, 0, keys.length); save(); }

    private void save() {
        SharedPreferences.Editor e = prefs.edit();
        for (int i = 0; i < keys.length; i++) e.putInt("button" + i, keys[i]);
        e.apply();
    }

    /** Keys that must keep their own meaning. */
    static boolean allowed(int k) {
        return k != KeyEvent.KEYCODE_UNKNOWN && k != KeyEvent.KEYCODE_BACK && k != KeyEvent.KEYCODE_HOME && k != KeyEvent.KEYCODE_VOLUME_UP && k != KeyEvent.KEYCODE_VOLUME_DOWN
            && k != KeyEvent.KEYCODE_VOLUME_MUTE && k != KeyEvent.KEYCODE_POWER && k != KeyEvent.KEYCODE_APP_SWITCH
            && k != KeyEvent.KEYCODE_DPAD_UP && k != KeyEvent.KEYCODE_DPAD_DOWN && k != KeyEvent.KEYCODE_DPAD_LEFT && k != KeyEvent.KEYCODE_DPAD_RIGHT;
    }

    String keyName(int i) {
        switch (keys[i]) {
            case KeyEvent.KEYCODE_BUTTON_A: return "A";
            case KeyEvent.KEYCODE_BUTTON_B: return "B";
            case KeyEvent.KEYCODE_BUTTON_X: return "X";
            case KeyEvent.KEYCODE_BUTTON_Y: return "Y";
            case KeyEvent.KEYCODE_BUTTON_L1: return "L1";
            case KeyEvent.KEYCODE_BUTTON_R1: return "R1";
            case KeyEvent.KEYCODE_BUTTON_L2: return "L2";
            case KeyEvent.KEYCODE_BUTTON_R2: return "R2";
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return "left stick press";
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return "right stick press";
            case KeyEvent.KEYCODE_BUTTON_SELECT: return "Select";
            case KeyEvent.KEYCODE_BUTTON_START: return "Start";
            default: return KeyEvent.keyCodeToString(keys[i]).replace("KEYCODE_", "").replace('_', ' ').toLowerCase(java.util.Locale.ROOT);
        }
    }
}
