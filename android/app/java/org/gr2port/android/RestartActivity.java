// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.ComponentName;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.widget.Toast;
import java.util.List;

public final class RestartActivity extends Activity {
    static final String GAME_PID = "org.gr2port.android.GAME_PID";
    private final Handler handler = new Handler(Looper.getMainLooper());

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        int pid = getIntent().getIntExtra(GAME_PID, 0);
        waitForExit(pid, SystemClock.uptimeMillis() + 10000);
    }

    private void waitForExit(int pid, long deadline) {
        ActivityManager manager = getSystemService(ActivityManager.class);
        List<ActivityManager.RunningAppProcessInfo> processes = manager.getRunningAppProcesses();
        if (processes == null || processes.stream().noneMatch(process -> process.pid == pid)) {
            startActivity(Intent.makeRestartActivityTask(new ComponentName(this, GameActivity.class)));
            finish();
        } else if (SystemClock.uptimeMillis() < deadline) {
            handler.postDelayed(() -> waitForExit(pid, deadline), 50);
        } else {
            Toast.makeText(this, "GR2port could not restart. Open the app again to apply settings.",
                    Toast.LENGTH_LONG).show();
            finish();
        }
    }

    @Override
    protected void onDestroy() {
        handler.removeCallbacksAndMessages(null);
        super.onDestroy();
    }
}
