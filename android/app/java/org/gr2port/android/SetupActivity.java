// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.OpenableColumns;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;

public final class SetupActivity extends Activity {
    private static final int PICK_BASE = 1;
    private static final int PICK_UPDATE = 2;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static GameImport activeImport;

    private Uri base;
    private Uri update;
    private String baseName;
    private String updateName;
    private Button baseButton;
    private Button updateButton;
    private Button installButton;
    private Button cancelButton;
    private ProgressBar progress;
    private TextView baseFile;
    private TextView updateFile;
    private TextView status;

    static String checkImport(File folder) {
        System.loadLibrary("gr2port");
        return validateImport(folder.getAbsolutePath());
    }

    private static native String validateImport(String path);

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (saved != null) {
            base = saved.getParcelable("base", Uri.class);
            update = saved.getParcelable("update", Uri.class);
            baseName = saved.getString("baseName");
            updateName = saved.getString("updateName");
        }
        File files = getFilesDir();
        if (new File(files, "renderer-smoke").isFile() || new File(files, "audio-smoke").isFile()) {
            play();
        } else if (activeImport == null && GameImport.canLaunch(this)) {
            showReady();
        } else {
            showSetup();
        }
    }

    @Override
    protected void onSaveInstanceState(Bundle out) {
        out.putParcelable("base", base);
        out.putParcelable("update", update);
        out.putString("baseName", baseName);
        out.putString("updateName", updateName);
        super.onSaveInstanceState(out);
    }

    @Override
    protected void onStart() {
        super.onStart();
        if (status != null) refresh();
    }

    @Override
    protected void onStop() {
        MAIN.removeCallbacksAndMessages(this);
        super.onStop();
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private LinearLayout showPage() {
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        LinearLayout frame = new LinearLayout(this);
        frame.setOrientation(LinearLayout.VERTICAL);
        frame.setGravity(Gravity.CENTER_HORIZONTAL);
        frame.setPadding(dp(24), dp(24), dp(24), dp(24));
        scroll.addView(frame);
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        int available = Math.max(1, getResources().getConfiguration().screenWidthDp - 48);
        frame.addView(content, new LinearLayout.LayoutParams(dp(Math.min(available, 520)), -2));

        TextView title = text(content, "Gravity Rush 2", 32, 0);
        title.setAccessibilityHeading(true);
        setContentView(scroll);
        return content;
    }

    private void showReady() {
        status = null;
        LinearLayout content = showPage();
        Button playButton = button(content, "Play", 24, this::play);
        button(content, "Graphics Settings", 8, this::showGraphics);
        playButton.requestFocus();
    }

    private void showSetup() {
        LinearLayout content = showPage();
        text(content, "Choose your base game and matching 1.11 update FPKGs. GR2port will extract both into app storage.", 16, 8);

        baseButton = button(content, "Choose base game PKG", 20, () -> pick(PICK_BASE));
        baseFile = text(content, "", 14, 2);
        updateButton = button(content, "Choose 1.11 update PKG", 12, () -> pick(PICK_UPDATE));
        updateFile = text(content, "", 14, 2);
        installButton = button(content, "Install game", 20, this::install);
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setContentDescription("Import progress");
        progress.setMax(1000);
        content.addView(progress, new LinearLayout.LayoutParams(-1, -2));
        cancelButton = button(content, "Cancel import", 8, this::cancel);
        status = text(content, "", 16, 12);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        button(content, "Graphics Settings", 16, this::showGraphics);
        baseButton.requestFocus();
    }

    private void showGraphics() {
        if (getFragmentManager().findFragmentByTag("graphics") == null) {
            new LauncherGraphics().show(getFragmentManager(), "graphics");
        }
    }

    private TextView text(LinearLayout parent, String label, int size, int top) {
        TextView view = new TextView(this);
        view.setTextSize(size);
        view.setText(label);
        add(parent, view, top);
        return view;
    }

    private Button button(LinearLayout parent, String label, int top, Runnable action) {
        Button view = new Button(this);
        view.setAllCaps(false);
        view.setText(label);
        view.setMinHeight(dp(48));
        view.setOnClickListener(v -> action.run());
        add(parent, view, top);
        return view;
    }

    private void add(LinearLayout parent, View view, int top) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = dp(top);
        parent.addView(view, params);
    }

    private void pick(int request) {
        Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        try {
            startActivityForResult(picker, request);
        } catch (ActivityNotFoundException error) {
            status.setText("Android’s file picker is unavailable.");
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        Uri chosen = data.getData();
        if (request == PICK_BASE) {
            base = chosen;
            baseName = fileName(chosen);
        } else if (request == PICK_UPDATE) {
            update = chosen;
            updateName = fileName(chosen);
        }
        status.setText("");
        refresh();
    }

    private String fileName(Uri file) {
        try (Cursor cursor = getContentResolver().query(file,
                new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) {
                return cursor.getString(0);
            }
        } catch (RuntimeException ignored) {
        }
        return "Package selected";
    }

    private void install() {
        if (activeImport != null || base == null || update == null) return;
        if (base.equals(update)) {
            status.setText("Choose two different files for the base game and its update.");
            return;
        }
        activeImport = new GameImport(getApplicationContext(), base, update);
        activeImport.start();
        refresh();
        cancelButton.requestFocus();
    }

    private void cancel() {
        if (activeImport != null) activeImport.cancel();
    }

    private void refresh() {
        MAIN.removeCallbacksAndMessages(this);
        GameImport job = activeImport;
        boolean running = job != null && !job.finished;
        baseFile.setText(baseName);
        baseFile.setVisibility(base == null ? View.GONE : View.VISIBLE);
        updateFile.setText(updateName);
        updateFile.setVisibility(update == null ? View.GONE : View.VISIBLE);
        baseButton.setEnabled(!running);
        updateButton.setEnabled(!running);
        installButton.setEnabled(!running && base != null && update != null);
        cancelButton.setVisibility(running ? View.VISIBLE : View.GONE);
        progress.setVisibility(running ? View.VISIBLE : View.GONE);
        if (running) {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        } else {
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }
        if (job == null) return;
        if (!TextUtils.equals(status.getText(), job.message)) status.setText(job.message);
        if (running) {
            int value = job.progress;
            progress.setIndeterminate(value < 0);
            if (value >= 0) progress.setProgress(value);
            MAIN.postAtTime(this::refresh, this, SystemClock.uptimeMillis() + 200);
        } else {
            activeImport = null;
            if (job.success) showReady();
        }
    }

    private void play() {
        startActivity(new Intent(this, GameActivity.class));
        finish();
    }
}
