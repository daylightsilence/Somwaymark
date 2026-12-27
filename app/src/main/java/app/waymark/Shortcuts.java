package app.waymark;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.drawable.Icon;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.util.Collections;

/** Home screen shortcuts, one for each game, with a picture from the game. */
final class Shortcuts {
    static void pin(Activity a, Library.Game g) {
        ShortcutManager m = a.getSystemService(ShortcutManager.class);
        if (m == null || !m.isRequestPinShortcutSupported()) {
            Ui.alert(a, "No shortcut was made", "Your home screen app does not let other apps add shortcuts.");
            return;
        }
        String name = g.name.replaceAll("\\s*[(\\[][^)\\]]*[)\\]]", "").trim();
        if (name.isEmpty()) name = g.name;
        Intent i = new Intent(a, LaunchActivity.class).setAction(Intent.ACTION_VIEW).putExtra("id", g.id)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        ShortcutInfo s = new ShortcutInfo.Builder(a, "game-" + g.id).setShortLabel(name).setLongLabel(name)
            .setIcon(Icon.createWithAdaptiveBitmap(icon(a, g, name))).setIntent(i).build();
        try { m.enableShortcuts(Collections.singletonList(s.getId())); } catch (RuntimeException ignored) { }
        try { m.requestPinShortcut(s, null); }
        catch (RuntimeException e) { Ui.alert(a, "No shortcut was made", "Your home screen app refused it."); }
    }

    static void gone(Activity a, Library.Game g) {
        ShortcutManager m = a.getSystemService(ShortcutManager.class);
        try { if (m != null) m.disableShortcuts(Collections.singletonList("game-" + g.id), "This game was removed from Waymark"); } catch (RuntimeException ignored) { }
    }

    /** Keeps the last picture of a game for its shortcut, unless it is nearly blank. */
    static void keepPicture(Library.Game g, Emulator e) {
        e.withPicture((px, w, h) -> {
            if (w < 256 || h < 200) return;
            Bitmap b = Bitmap.createBitmap(w, h, Bitmap.Config.RGB_565);
            try {
                b.copyPixelsFromBuffer(px);
                java.util.HashSet<Integer> colours = new java.util.HashSet<>();
                for (int y = 4; y < h; y += 8) for (int x = 4; x < w; x += 8) colours.add(b.getPixel(x, y));
                if (colours.size() < 12) return;
                ByteArrayOutputStream o = new ByteArrayOutputStream();
                b.compress(Bitmap.CompressFormat.PNG, 100, o);
                Library.write(g.file("picture.png"), o.toByteArray());
            } catch (IOException | RuntimeException ignored) { }
        });
    }

    /** Adaptive icons show about the middle two thirds, so the picture fills the whole square. */
    private static Bitmap icon(Activity a, Library.Game g, String name) {
        int n = Ui.dp(a, 108);
        Bitmap out = Bitmap.createBitmap(n, n, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(out);
        c.drawColor(Ui.CARD);
        Bitmap p = g.file("picture.png").exists() ? BitmapFactory.decodeFile(g.file("picture.png").getPath()) : null;
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        if (p != null) {
            // Pictures in the high resolution modes are twice as wide or tall; the middle square of the screen is meant.
            int w = p.getWidth() * 224 / 256, x = (p.getWidth() - w) / 2;
            c.drawBitmap(p, new Rect(x, 0, x + w, p.getHeight()), new Rect(0, 0, n, n), paint);
        } else {
            StringBuilder t = new StringBuilder();
            for (String word : name.split("[^\\p{L}\\p{N}]+")) if (!word.isEmpty() && t.length() < 3) t.append(Character.toUpperCase(word.charAt(0)));
            paint.setColor(Ui.YELLOW); paint.setTextAlign(Paint.Align.CENTER); paint.setTextSize(n * 0.26f); paint.setFakeBoldText(true);
            c.drawText(t.toString(), n / 2f, n / 2f - (paint.ascent() + paint.descent()) / 2, paint);
        }
        return out;
    }
    private Shortcuts() {}
}
