// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.app.DialogFragment;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

public final class LauncherGraphics extends DialogFragment {
    private static final String EDITS = "edits";
    private static final int PICK_DRIVER = 1;
    private static DriverImport activeDriverImport;
    private final ArrayList<Button> buttons = new ArrayList<>();
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable driverPoll = this::refreshDriver;
    private JSONArray edits = new JSONArray();
    private JSONArray rows;
    private TextView error;
    private Button driverButton;
    private TextView driverStatus;
    private AlertDialog choiceDialog;

    private static native String readSettings(String path, String edits, boolean save);

    @Override
    public Dialog onCreateDialog(Bundle saved) {
        Activity activity = getActivity();
        if (saved != null) {
            try {
                edits = new JSONArray(saved.getString(EDITS, "[]"));
            } catch (JSONException ignored) {
            }
        }
        LinearLayout content = new LinearLayout(activity);
        content.setOrientation(LinearLayout.VERTICAL);
        int padding = dp(16);
        content.setPadding(padding, 0, padding, 0);

        error = new TextView(activity);
        error.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        error.setVisibility(View.GONE);
        content.addView(error);

        ScrollView scroll = new ScrollView(activity);
        scroll.setId(android.R.id.list);
        LinearLayout list = new LinearLayout(activity);
        list.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(list);
        content.addView(scroll, new LinearLayout.LayoutParams(-1, -2));
        if (GpuDrivers.supportsCustomDrivers(activity)) {
            driverButton = addSetting(list, this::showDriverChoices);
            driverStatus = new TextView(activity);
            driverStatus.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
            driverStatus.setVisibility(View.GONE);
            list.addView(driverStatus, new LinearLayout.LayoutParams(-1, -2));
        }
        buttons.clear();
        rows = query(edits, false);
        if (rows == null) {
            showError("Graphics settings could not be read.");
        } else {
            for (int index = 0; index < rows.length(); ++index) {
                final int position = index;
                buttons.add(addSetting(list, () -> showChoices(position)));
            }
            updateLabels();
        }
        return new AlertDialog.Builder(activity)
                .setTitle("Graphics Settings")
                .setView(content)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton("Save", null)
                .create();
    }

    @Override
    public void onStart() {
        super.onStart();
        refreshDriver();
        Button save = ((AlertDialog) getDialog()).getButton(DialogInterface.BUTTON_POSITIVE);
        save.setEnabled(rows != null);
        save.setOnClickListener(view -> {
            if (edits.length() == 0 || query(edits, true) != null) {
                dismiss();
            } else {
                showError("Graphics settings could not be saved.");
            }
        });
    }

    @Override
    public void onStop() {
        handler.removeCallbacks(driverPoll);
        if (choiceDialog != null) {
            choiceDialog.dismiss();
        }
        super.onStop();
    }

    @Override
    public void onSaveInstanceState(Bundle out) {
        out.putString(EDITS, edits.toString());
        super.onSaveInstanceState(out);
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private Button addSetting(LinearLayout list, Runnable action) {
        Button button = new Button(getActivity());
        button.setAllCaps(false);
        button.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        button.setMinHeight(dp(56));
        button.setOnClickListener(view -> action.run());
        list.addView(button, new LinearLayout.LayoutParams(-1, -2));
        return button;
    }

    private void showDriverChoices() {
        Activity activity = getActivity();
        List<GpuDrivers.Choice> choices = GpuDrivers.choices(activity);
        GpuDrivers.Choice current = GpuDrivers.selected(activity);
        CharSequence[] labels = new CharSequence[choices.size() + 1];
        int selected = -1;
        for (int i = 0; i < choices.size(); ++i) {
            GpuDrivers.Choice choice = choices.get(i);
            labels[i] = choice.label;
            if (choice.id.equals(current.id)) selected = i;
        }
        labels[choices.size()] = choices.stream().anyMatch(choice -> choice.id.equals("imported"))
                ? "Replace imported driver…" : "Import and use driver ZIP…";
        choiceDialog = new AlertDialog.Builder(activity)
                .setTitle("GPU driver for next launch")
                .setSingleChoiceItems(labels, selected, (dialog, index) -> {
                    dialog.dismiss();
                    if (index == choices.size()) {
                        Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT)
                                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
                        try {
                            startActivityForResult(picker, PICK_DRIVER);
                        } catch (ActivityNotFoundException error) {
                            showDriverStatus("Android’s file picker is unavailable.");
                        }
                        return;
                    }
                    try {
                        GpuDrivers.select(activity, choices.get(index));
                        showDriverStatus("Driver saved for the next launch.");
                        refreshDriver();
                    } catch (IOException error) {
                        showDriverStatus("The driver choice could not be saved.");
                    }
                })
                .setNegativeButton("Close", null)
                .show();
        choiceDialog.setOnDismissListener(dialog -> choiceDialog = null);
    }

    @Override
    public void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_DRIVER || result != Activity.RESULT_OK || data == null ||
                data.getData() == null || activeDriverImport != null) return;
        Context context = getActivity().getApplicationContext();
        Uri document = data.getData();
        DriverImport job = new DriverImport();
        activeDriverImport = job;
        new Thread(() -> {
            try {
                GpuDrivers.importZip(context, document);
                job.result = "Driver imported for the next launch.";
            } catch (JSONException error) {
                job.result = "The driver ZIP has an invalid meta.json.";
            } catch (IOException error) {
                job.result = "Driver import failed. " + error.getMessage();
            } catch (SecurityException error) {
                job.result = "Android could not open the driver ZIP.";
            }
        }, "GR2port-driver-import").start();
        refreshDriver();
    }

    private void refreshDriver() {
        handler.removeCallbacks(driverPoll);
        if (driverButton == null || getActivity() == null) return;
        DriverImport job = activeDriverImport;
        String result = job == null ? null : job.result;
        boolean importing = job != null && result == null;
        driverButton.setText("GPU Driver\n" + GpuDrivers.selected(getActivity()).label);
        driverButton.setEnabled(!importing);
        if (importing) {
            showDriverStatus("Importing GPU driver…");
            handler.postDelayed(driverPoll, 200);
        } else if (job != null) {
            activeDriverImport = null;
            showDriverStatus(result);
        }
    }

    private void showDriverStatus(String message) {
        if (message.equals(driverStatus.getText().toString())) return;
        driverStatus.setText(message);
        driverStatus.setVisibility(View.VISIBLE);
    }

    private static final class DriverImport {
        volatile String result;
    }

    private JSONArray query(JSONArray changes, boolean save) {
        try {
            System.loadLibrary("gr2port");
            File config = new File(getActivity().getFilesDir(), "GR2port/config.json");
            String result = readSettings(config.getAbsolutePath(), changes.toString(), save);
            return result == null ? null : new JSONArray(result);
        } catch (JSONException | LinkageError error) {
            return null;
        }
    }

    private void showChoices(int position) {
        JSONObject row = rows.optJSONObject(position);
        JSONArray choices = row.optJSONArray("choices");
        CharSequence[] names = new CharSequence[choices.length()];
        for (int i = 0; i < names.length; ++i) {
            names[i] = choices.optString(i);
        }
        int selected = row.optInt("selected", -1);
        choiceDialog = new AlertDialog.Builder(getActivity())
                .setTitle(row.optString("label"))
                .setSingleChoiceItems(names, selected < names.length ? selected : -1,
                        (dialog, choice) -> {
                            dialog.dismiss();
                            if (choice != selected) choose(row.optInt("id"), choice);
                        })
                .setNegativeButton(android.R.string.cancel, null)
                .show();
        choiceDialog.setOnDismissListener(dialog -> choiceDialog = null);
    }

    private void choose(int id, int choice) {
        int index = edits.length();
        edits.put(new JSONArray().put(id).put(choice));
        JSONArray result = query(edits, false);
        if (result == null) {
            edits.remove(index);
            showError("Graphics settings could not be updated.");
            return;
        }
        rows = result;
        error.setVisibility(View.GONE);
        updateLabels();
    }

    private void updateLabels() {
        for (int i = 0; i < buttons.size(); ++i) {
            JSONObject row = rows.optJSONObject(i);
            buttons.get(i).setText(row.optString("label") + "\n" + row.optString("value"));
        }
    }

    private void showError(String message) {
        error.setText(message);
        error.setVisibility(View.VISIBLE);
    }
}
