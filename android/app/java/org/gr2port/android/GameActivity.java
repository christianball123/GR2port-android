// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.os.Process;
import java.io.File;
import org.libsdl.app.SDLActivity;

public final class GameActivity extends SDLActivity {
    private boolean restarting;

    public void requestRestart() {
        runOnUiThread(() -> {
            if (restarting || isFinishing()) {
                return;
            }
            Intent restart = new Intent(this, RestartActivity.class);
            restart.putExtra(RestartActivity.GAME_PID, Process.myPid());
            startActivity(restart);
            restarting = true;
            nativeSendQuit();
        });
    }

    @Override
    public void setOrientationBis(int width, int height, boolean resizable, String hint) {
        // Keep SDL's resizable window from overriding the manifest's landscape policy.
        if (getRequestedOrientation() != ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE) {
            setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        }
    }

    @Override
    protected String[] getLibraries() {
        // SDL's Java native methods live in the statically linked game library.
        return new String[] { "gr2port" };
    }

    @Override
    protected String[] getArguments() {
        final File game = getExternalFilesDir("game");
        if (new File(getFilesDir(), "renderer-smoke").delete()) {
            return new String[] { "--android-renderer-smoke" };
        }
        if (new File(getFilesDir(), "audio-smoke").delete()) {
            return new String[] { "--android-audio-smoke" };
        }
        return game == null ? new String[0] : new String[] { "--game", game.getAbsolutePath() };
    }
}
