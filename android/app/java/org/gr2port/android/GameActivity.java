// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.hardware.display.DisplayManager;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.view.Display;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.WindowManager;
import java.io.File;
import org.libsdl.app.SDLActivity;

public final class GameActivity extends SDLActivity {
    private boolean restarting;
    private boolean started;
    private boolean frameGenerationRequested;
    private DisplayManager displays;
    private CompanionPresentation companion;
    private TouchControls touchControls;
    private InputManager inputs;
    private boolean resumed;
    private final FourFingerTap companionTap = new FourFingerTap();
    private final Handler companionHandler = new Handler(Looper.getMainLooper());
    private static native boolean nativeCompanionEnabled();
    private static native boolean nativeToggleCompanion();
    private static native boolean nativeWantsFrameGeneration();
    private static native void nativeSetFrameGenerationRefreshRate(float rate);
    private static native boolean nativePhysicalControllerPresent();
    private static native boolean nativePhysicalControllerNeedsTouchpad();

    private final InputManager.InputDeviceListener inputListener = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int id) { updateTouchControls(); }
        @Override public void onInputDeviceRemoved(int id) { updateTouchControls(); }
        @Override public void onInputDeviceChanged(int id) { updateTouchControls(); }
    };

    private final DisplayManager.DisplayListener displayListener = new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int id) { updateCompanion(); }
        @Override public void onDisplayChanged(int id) {
            Display display = getDisplay();
            if (frameGenerationRequested && started && display != null &&
                    id == display.getDisplayId()) {
                nativeSetFrameGenerationRefreshRate(display.getMode().getRefreshRate());
            }
            updateCompanion();
        }
        @Override public void onDisplayRemoved(int id) { updateCompanion(); }
    };

    private final Runnable companionPoll = new Runnable() {
        @Override public void run() {
            if (!started) return;
            updateCompanion();
            updateTouchControls();
            companionHandler.postDelayed(this, 500);
        }
    };

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (!mBrokenLibraries && mLayout != null) {
            touchControls = new TouchControls(this);
            touchControls.setVisibility(View.GONE);
            mLayout.setMotionEventSplittingEnabled(true);
            mLayout.addView(touchControls, new ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            inputs = getSystemService(InputManager.class);
            if (inputs != null) inputs.registerInputDeviceListener(inputListener, companionHandler);
        }
        try {
            frameGenerationRequested = nativeWantsFrameGeneration();
        } catch (UnsatisfiedLinkError ignored) { }
        displays = getSystemService(DisplayManager.class);
        if (displays != null) displays.registerDisplayListener(displayListener, companionHandler);
    }

    @Override protected void onStart() {
        super.onStart();
        started = true;
        if (frameGenerationRequested) requestFrameGenerationMode();
        companionHandler.post(companionPoll);
    }

    @Override protected void onStop() {
        started = false;
        if (frameGenerationRequested) nativeSetFrameGenerationRefreshRate(0);
        companionHandler.removeCallbacks(companionPoll);
        closeCompanion();
        super.onStop();
    }

    @Override protected void onResume() {
        super.onResume();
        resumed = true;
        updateTouchControls();
    }

    @Override protected void onPause() {
        resumed = false;
        updateTouchControls();
        super.onPause();
    }

    @Override public void onWindowFocusChanged(boolean hasFocus) {
        if (!hasFocus && touchControls != null) touchControls.releaseAll();
        super.onWindowFocusChanged(hasFocus);
    }

    private void updateTouchControls() {
        if (touchControls == null) return;
        boolean connected = nativePhysicalControllerPresent();
        if (!connected) {
            for (int id : InputDevice.getDeviceIds()) {
                InputDevice device = InputDevice.getDevice(id);
                if (device != null && !device.isVirtual() &&
                        (device.supportsSource(InputDevice.SOURCE_GAMEPAD) ||
                         device.supportsSource(InputDevice.SOURCE_JOYSTICK))) {
                    connected = true;
                    break;
                }
            }
        }
        boolean touchpadOnly = connected && nativePhysicalControllerNeedsTouchpad();
        boolean visible = resumed && !restarting && !isFinishing() && (!connected || touchpadOnly);
        touchControls.setTouchpadOnly(touchpadOnly);
        if (touchControls.getVisibility() == (visible ? View.VISIBLE : View.GONE)) return;
        if (!visible) touchControls.releaseAll();
        touchControls.setVisibility(visible ? View.VISIBLE : View.GONE);
    }

    private void requestFrameGenerationMode() {
        Display display = getDisplay();
        if (display == null) return;
        Display.Mode current = display.getMode();
        nativeSetFrameGenerationRefreshRate(current.getRefreshRate());
        Display.Mode preferred = null;
        for (Display.Mode mode : display.getSupportedModes()) {
            float distance = Math.abs(mode.getRefreshRate() - 60f);
            if (mode.getPhysicalWidth() == current.getPhysicalWidth() &&
                    mode.getPhysicalHeight() == current.getPhysicalHeight() && distance <= 0.6f &&
                    (preferred == null || distance < Math.abs(preferred.getRefreshRate() - 60f))) {
                preferred = mode;
            }
        }
        WindowManager.LayoutParams attributes = getWindow().getAttributes();
        int modeId = preferred != null ? preferred.getModeId() : 0;
        if (attributes.preferredDisplayModeId != modeId) {
            attributes.preferredDisplayModeId = modeId;
            getWindow().setAttributes(attributes);
        }
    }

    @Override protected void onDestroy() {
        started = false;
        if (inputs != null) inputs.unregisterInputDeviceListener(inputListener);
        if (touchControls != null) touchControls.releaseAll();
        companionHandler.removeCallbacks(companionPoll);
        if (displays != null) displays.unregisterDisplayListener(displayListener);
        closeCompanion();
        super.onDestroy();
    }

    private void closeCompanion() {
        if (companion != null) {
            companion.dismiss();
            companion = null;
        }
    }

    private Display findCompanionDisplay() {
        if (displays == null) return null;
        int mainId = getDisplay() == null ? Display.DEFAULT_DISPLAY : getDisplay().getDisplayId();
        for (Display display : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) {
            if (display.getDisplayId() == mainId || !display.isValid() ||
                    display.getState() != Display.STATE_ON ||
                    (display.getFlags() & Display.FLAG_PRIVATE) != 0) continue;
            Display.Mode mode = display.getMode();
            if (Math.max(mode.getPhysicalWidth(), mode.getPhysicalHeight()) == 1240 &&
                    Math.min(mode.getPhysicalWidth(), mode.getPhysicalHeight()) == 1080) {
                return display;
            }
        }
        return null;
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        Display main = getDisplay();
        int action = event.getActionMasked();
        boolean onControl = false;
        if (touchControls != null && touchControls.isShown() &&
                (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN)) {
            int index = event.getActionIndex();
            int[] location = new int[2];
            touchControls.getLocationInWindow(location);
            onControl = touchControls.containsControl(event.getX(index) - location[0],
                    event.getY(index) - location[1]);
            if (onControl) companionTap.disqualify();
        }
        boolean canStart = action == MotionEvent.ACTION_DOWN && !onControl && started &&
                !restarting && !isFinishing() && main != null &&
                main.getDisplayId() == Display.DEFAULT_DISPLAY && findCompanionDisplay() != null;
        float slop = ViewConfiguration.get(this).getScaledTouchSlop();
        switch (companionTap.onTouch(event, slop, canStart)) {
            case PASS:
                return super.dispatchTouchEvent(event);
            case CAPTURE:
                MotionEvent cancel = MotionEvent.obtainNoHistory(event);
                cancel.setAction(MotionEvent.ACTION_CANCEL);
                super.dispatchTouchEvent(cancel);
                cancel.recycle();
                return true;
            case TOGGLE:
                if (started && !restarting && !isFinishing() && findCompanionDisplay() != null) {
                    try {
                        if (nativeToggleCompanion()) updateCompanion();
                    } catch (UnsatisfiedLinkError ignored) { }
                }
                return true;
            case CONSUME:
                return true;
        }
        return super.dispatchTouchEvent(event);
    }

    private void updateCompanion() {
        if (!started || displays == null || isFinishing() || restarting) return;
        Display target = findCompanionDisplay();
        boolean enabled = false;
        if (target != null) {
            try {
                enabled = nativeCompanionEnabled();
            } catch (UnsatisfiedLinkError ignored) { }
        }
        if (!enabled) {
            closeCompanion();
            return;
        }
        if (companion != null && companion.isShowing() &&
                companion.getDisplay().getDisplayId() == target.getDisplayId()) return;
        closeCompanion();
        try {
            companion = new CompanionPresentation(this, target);
            companion.show();
        } catch (WindowManager.InvalidDisplayException unavailable) {
            closeCompanion();
        }
    }

    public void requestRestart() {
        runOnUiThread(() -> {
            if (restarting || isFinishing()) {
                return;
            }
            Intent restart = new Intent(this, RestartActivity.class);
            restart.putExtra(RestartActivity.GAME_PID, Process.myPid());
            startActivity(restart);
            restarting = true;
            updateTouchControls();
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

    public String[] getVulkanDriverConfiguration() {
        return GpuDrivers.nativeConfiguration(this);
    }

    @Override
    protected String[] getArguments() {
        final File game = GameImport.gameDirectory(this);
        if (new File(getFilesDir(), "renderer-smoke").delete()) {
            return new String[] { "--android-renderer-smoke" };
        }
        if (new File(getFilesDir(), "audio-smoke").delete()) {
            return new String[] { "--android-audio-smoke" };
        }
        return game == null ? new String[0] : new String[] { "--game", game.getAbsolutePath() };
    }
}
