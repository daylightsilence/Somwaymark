package app.waymark;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.view.View;
import android.view.WindowInsets;
import android.widget.LinearLayout;
import android.widget.ScrollView;

/** The list of imported games. */
public final class HomeActivity extends Activity {
    private LinearLayout list;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        ScrollView s = new ScrollView(this);
        s.setBackgroundColor(Ui.BG);
        s.setClipToPadding(false);
        list = Ui.column(this);
        s.addView(list);
        int p = Ui.dp(this, 20);
        s.setPadding(p, p, p, p);
        s.setOnApplyWindowInsetsListener((v, in) -> {
            v.setPadding(p + in.getSystemWindowInsetLeft(), p + in.getSystemWindowInsetTop(), p + in.getSystemWindowInsetRight(), p + in.getSystemWindowInsetBottom());
            return in;
        });
        setContentView(s);
    }

    @Override protected void onResume() { super.onResume(); refresh(); }

    private void refresh() {
        list.removeAllViews();
        Ui.add(list, Ui.text(this, "Waymark", 28, Ui.TEXT, true), 0);
        java.util.List<Library.Game> games = Library.games(this);
        if (games.isEmpty())
            Ui.add(list, Ui.text(this, "Import a Super Nintendo ROM (.sfc, .smc or .zip). Markers and cheats work with the USA versions of Secret of Mana, Chrono Trigger, Lufia II, A Link to the Past and Super Metroid.", 16, Ui.DIM, false), 8);
        for (Library.Game g : games) {
            LinearLayout card = Ui.column(this);
            GradientDrawable bg = new GradientDrawable();
            bg.setColor(Ui.CARD); bg.setCornerRadius(Ui.dp(this, 14));
            card.setBackground(bg);
            int p = Ui.dp(this, 16);
            card.setPadding(p, p, p, p);
            Ui.add(card, Ui.text(this, g.name, 18, Ui.TEXT, true), 0);
            Ui.add(card, Ui.row(this, Ui.button(this, "Play", true, () -> play(g)), Ui.button(this, "Remove", false, () -> remove(g))), 12);
            Ui.add(card, Ui.button(this, "Add to home screen", false, () -> Shortcuts.pin(this, g)), 8);
            Ui.add(list, card, 16);
        }
        Ui.add(list, Ui.button(this, "Import ROM", games.isEmpty(), () -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
            startActivityForResult(i, 1);
        }), 20);
        if (!games.isEmpty()) Ui.add(list, Ui.button(this, "Use with a game launcher", false, () -> {
            String line = "-n app.waymark/.LaunchActivity -a android.intent.action.VIEW -d {file.uri}";
            new AlertDialog.Builder(this).setTitle("Use with a game launcher")
                .setMessage("In a launcher that takes start arguments, such as Daijish\u014d or LaunchBox, add a custom player or emulator for Super Nintendo with this line:\n\n" + line)
                .setNegativeButton("Close", null)
                .setPositiveButton("Copy", (d, w) -> ((android.content.ClipboardManager) getSystemService(CLIPBOARD_SERVICE)).setPrimaryClip(android.content.ClipData.newPlainText("launcher", line))).show();
        }), 10);
    }

    private void play(Library.Game g) { startActivity(new Intent(this, GameActivity.class).putExtra("id", g.id)); }

    private void remove(Library.Game g) {
        new AlertDialog.Builder(this).setTitle("Remove " + g.name + "?")
            .setMessage("This also deletes its saves on this phone. It cannot be undone.")
            .setNegativeButton("Cancel", null)
            .setPositiveButton("Remove", (d, w) -> { Library.delete(g.dir); Shortcuts.gone(this, g); refresh(); }).show();
    }

    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req != 1 || res != RESULT_OK || data == null || data.getData() == null) return;
        Uri u = data.getData();
        new Thread(() -> {
            String err = null;
            try { Library.importRom(this, u); } catch (Exception e) { err = e.getMessage() == null ? "The file could not be read." : e.getMessage(); }
            String m = err;
            runOnUiThread(() -> { if (isDestroyed()) return; refresh(); if (m != null) Ui.alert(this, "Import failed", m); });
        }).start();
    }
}
