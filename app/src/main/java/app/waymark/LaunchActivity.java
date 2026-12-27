package app.waymark;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.TextView;
import java.io.File;

/** Starts one game: from a home screen shortcut, or with the file that a game launcher sends. */
public final class LaunchActivity extends Activity {
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        TextView t = Ui.text(this, "Opening\u2026", 18, Ui.DIM, false);
        t.setGravity(Gravity.CENTER);
        t.setBackgroundColor(Ui.BG);
        setContentView(t);

        Intent in = getIntent();
        String id = in.getStringExtra("id");
        if (id != null) {
            Library.Game g = id.matches("[0-9a-f]{40}") ? Library.open(this, id) : null;
            if (g == null) fail("This game is no longer in Waymark. Import it again, then make a new shortcut."); else play(g);
            return;
        }
        Uri u = in.getData();
        for (String k : new String[]{"ROM", "rom", "path"}) if (u == null && in.getStringExtra(k) != null) {
            String s = in.getStringExtra(k);
            u = s.startsWith("/") ? Uri.fromFile(new File(s)) : Uri.parse(s);
        }
        if (u == null) { startActivity(new Intent(this, HomeActivity.class)); finish(); return; }
        Uri file = u;
        new Thread(() -> {
            Library.Game g = null;
            String err = null;
            try { g = Library.importRom(this, file); }
            catch (Exception e) {
                g = known(file);                               // some launchers send a path that Android keeps us from reading
                err = e instanceof SecurityException || "file".equals(file.getScheme())
                    ? "Android did not let Waymark read this file. Import the game in Waymark once, or have the launcher send {file.uri} instead of a path."
                    : e.getMessage() == null ? "The file could not be read." : e.getMessage();
            }
            Library.Game found = g;
            String m = err;
            runOnUiThread(() -> { if (isDestroyed()) return; if (found != null) play(found); else fail(m); });
        }).start();
    }

    /** A game that was imported before under the same file name. */
    private Library.Game known(Uri u) {
        String n = u.getLastPathSegment();
        if (n == null) return null;
        n = n.substring(Math.max(n.lastIndexOf('/'), n.lastIndexOf(':')) + 1);
        if (n.lastIndexOf('.') > 0) n = n.substring(0, n.lastIndexOf('.'));
        for (Library.Game g : Library.games(this)) if (g.name.equalsIgnoreCase(n)) return g;
        return null;
    }

    private void play(Library.Game g) {
        startActivity(new Intent(this, GameActivity.class).putExtra("id", g.id));
        finish();
    }

    private void fail(String m) {
        new AlertDialog.Builder(this).setTitle("The game could not be opened").setMessage(m).setPositiveButton("OK", null)
            .setOnDismissListener(d -> finish()).show();
    }
}
