// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.app.DialogFragment;
import android.content.DialogInterface;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.util.ArrayList;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

public final class LauncherGraphics extends DialogFragment {
    private static final String EDITS = "edits";
    private final ArrayList<Button> buttons = new ArrayList<>();
    private JSONArray edits = new JSONArray();
    private JSONArray rows;
    private TextView error;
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
        buttons.clear();
        rows = query(edits, false);
        if (rows == null) {
            showError("Graphics settings could not be read.");
        } else {
            for (int index = 0; index < rows.length(); ++index) {
                final int position = index;
                Button button = new Button(activity);
                button.setAllCaps(false);
                button.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
                button.setMinHeight(dp(56));
                button.setOnClickListener(view -> showChoices(position));
                buttons.add(button);
                list.addView(button, new LinearLayout.LayoutParams(-1, -2));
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
