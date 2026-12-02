// SPDX-FileCopyrightText: 2026 GR2port contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.app.Presentation;
import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.TextUtils;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.view.Display;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.LinkedHashSet;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class CompanionPresentation extends Presentation {
    private static final int MAP_TAB = 0, MISSIONS_TAB = 1, GEAR_TAB = 2, CAMERA_TAB = 3;
    private static final String[] TAB_LABELS = {"Map", "Missions", "Gear", "Camera"};
    private static final String[] TAB_SYMBOLS = {"⟐", "☷", "◇", "▣"};
    private static final int INK = 0xff111019;
    private static final int BAR = 0xff15121d;
    private static final int PANEL = 0xff191722;
    private static final int SELECTED = 0xff302137;
    private static final int PAPER = 0xfffff4dd;
    private static final int MUTED = 0xffc2b7cb;
    private static final int GOLD = 0xfff0ca79;
    private static final int EDGE = 0xff514355;
    private static final int CONTROL_EDGE = 0xff776681;
    private static final int PINK = 0xfff6529b;
    private static final Typeface TEXT = Typeface.create("sans-serif", Typeface.NORMAL);
    private static final Typeface MEDIUM = Typeface.create("sans-serif-medium", Typeface.NORMAL);
    private static final Typeface HEADING = Typeface.create("sans-serif-black", Typeface.NORMAL);
    private static final int CAMERA = 5, HIDE = 6, ROLL = 8, CAPTURE = 9;
    private static final int MAP_LEFT = 10, MAP_RIGHT = 11, MAP_UP = 12, MAP_DOWN = 13,
            MAP_ZOOM_OUT = 14, MAP_ZOOM_IN = 15, MAP_SELECT = 16, MAP_BACK = 17,
            MAP_MENU = 18, MAP_WORLD = 19, MAP_CENTER = 20, MAP_FIND_OBJECTIVE = 21;
    private static final int STATE_CAMERA = 4, STATE_VIEWFINDER_HIDDEN = 8, STATE_BUSY = 16,
            STATE_NATIVE_MAP = 32, STATE_COMPANION_MAP = 64, STATE_WAYPOINT_SET = 128,
            STATE_MAP_WORLD = 256, STATE_MAP_FOLLOWING = 512, STATE_MAP_MENU = 1024,
            STATE_DISTRICT_READY = 2048;
    private static final long MAP_TIMEOUT_MS = 3000;
    private static final long JOURNAL_INTERVAL_MS = 250;
    private static final long CAMERA_INTERVAL_MS = 1000;
    private static final Pattern MISSION_CODE = Pattern.compile("^(eps|ep|sm|cm|dm)([0-9]+).*$");
    private static final String[] SHAPES = {"Circle", "Crescent", "Triangle"};
    private static final String[] SHAPE_SYMBOLS = {"○", "☾", "△"};
    private static final String[] UPGRADE_KEYS = {"Combat", "Dodge", "GravityKick", "Grab", "Slider", "SpecialAtk"};
    private static final String[] UPGRADE_NAMES = {
            "Fighting Skill", "Evasion", "Gravity Kick", "Stasis Field", "Gravity Slide", "Special Attacks"};
    private static final String[] UPGRADE_DETAILS = {
            "Ground attacks and combos", "Dodging enemy attacks", "Kicks while shifting gravity",
            "Grabbing and throwing objects", "Sliding under shifted gravity", "Attacks that use the special gauge"};
    private static final int ART_COLORS = 5, STONE_ART = 2, UPGRADE_ART = STONE_ART + 3 * ART_COLORS;

    private static native int nativeState();
    private static native String nativeMetrics();
    private static native String nativeJournal();
    private static native void nativeSetActive(boolean active);
    private static native byte[] nativeTalismanText();
    private static native byte[] nativeMissionText();
    private static native byte[][] nativeMenuArt();
    private static native boolean nativeAction(int action);
    private static native long nativeRequestPreview();
    private static native byte[] nativePreview(long request);
    private static native void nativeSetMapRequested(boolean requested);
    private static native long nativeRequestMapFrame();
    private static native byte[] nativeMapFrame(long request);
    private static native boolean nativeMapDrag(float x, float y, boolean active);
    private static native boolean nativeMapTap(float x, float y, float radius);
    private static native long nativeRequestMissionWaypoint(String mission, boolean clear);
    private static native int nativeMissionWaypointResult(long request);

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final ExecutorService frameWorker = Executors.newSingleThreadExecutor();
    private final Button[] tabs = new Button[TAB_LABELS.length];
    private LinearLayout root, mapPanel, body, liveJournal;
    private ScrollView scroll;
    private TextView areaStatus, mapRegion, mapContext, mapMission, mapObjective, mapFollow, nativeMapStatus;
    private TextView waypointConfirmation, journalStatus, gemsValue;
    private HeaderGauge healthGauge, gravityGauge, specialGauge;
    private int liveGems = -1;
    private String metricPayload;
    private Button worldMapButton, quickMenuButton, zoomInButton, zoomOutButton, centerMapButton, selectMapButton;
    private NativeMapView nativeMapView;
    private ImageView cameraPreview;
    private TextView cameraPreviewStatus, cameraStatus;
    private Button cameraButton, hideButton, rollButton, captureButton;
    private int tab = MAP_TAB;
    private int gameState = -1;
    private boolean stopped;
    private boolean nativeMapVisible, nativeMapLoading;
    private long nativeMapRequest, nativeMapRequestTime, nativeMapFrameTime;
    private long objectiveUntil;
    private boolean objectiveReturning;
    private long nextJournalSample;
    private long cameraRequest, cameraRequestTime, nextCameraFrame;
    private boolean cameraLoading;
    private String area = "";
    private JSONObject journal = new JSONObject();
    private String journalPayload = "{}";
    private boolean journalLive;
    private String trackedMission = "";
    private String missionWaypointMessage = "";
    private long missionWaypointRequest, missionWaypointUntil;
    private boolean clearingMissionWaypoint;
    private boolean powerUp;
    private int selectedTalisman, selectedUpgrade;
    private JSONObject missionText, skillText;
    private Bitmap[] gearArt;
    private boolean missionLoading, skillLoading, artLoading;
    private long missionRetry, skillRetry, artRetry;

    CompanionPresentation(Context context, Display display) {
        super(context, display, android.R.style.Theme_Material_NoActionBar);
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        Window window = getWindow();
        if (window != null) {
            window.setBackgroundDrawable(new ColorDrawable(INK));
            window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE |
                    WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON | WindowManager.LayoutParams.FLAG_FULLSCREEN);
            window.getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
        root = column();
        root.setBackgroundColor(INK);
        createHeader();
        rule(root);

        FrameLayout content = new FrameLayout(getContext());
        root.addView(content, new LinearLayout.LayoutParams(-1, 0, 1));
        createMapPanel();
        content.addView(mapPanel, new FrameLayout.LayoutParams(-1, -1));
        scroll = new ScrollView(getContext());
        scroll.setFillViewport(true);
        body = column();
        int padding = dp(compact() ? 16 : 24);
        body.setPadding(padding, dp(16), padding, dp(16));
        body.setBackground(gradient(0xff201c2c, INK));
        scroll.addView(body);
        content.addView(scroll, new FrameLayout.LayoutParams(-1, -1));

        rule(root);
        LinearLayout nav = horizontal();
        nav.setBackgroundColor(BAR);
        for (int i = 0; i < tabs.length; i++) {
            final int page = i;
            tabs[i] = button("", () -> showPage(page));
            tabs[i].setMinHeight(dp(54));
            tabs[i].setMinimumHeight(dp(54));
            tabs[i].setTextSize(13);
            tabs[i].setContentDescription(TAB_LABELS[i]);
            nav.addView(tabs[i], weight());
        }
        root.addView(nav);
        setContentView(root);
        showPage(MAP_TAB);
    }

    private void createHeader() {
        LinearLayout brand = horizontal();
        brand.setGravity(Gravity.CENTER_VERTICAL);
        brand.setMinimumHeight(dp(40));
        brand.setPadding(dp(compact() ? 8 : 16), dp(4), dp(compact() ? 8 : 16), dp(4));
        brand.setBackgroundColor(BAR);
        if (!compact()) {
            TextView name = label("◇   Gravity Rush 2", 15, PAPER);
            name.setTypeface(Typeface.create(HEADING, Typeface.ITALIC));
            name.setMaxLines(1);
            name.setEllipsize(TextUtils.TruncateAt.END);
            brand.addView(name, weight());
        }
        LinearLayout primary = horizontal();
        boolean wrap = availableWidth() < 270;
        LinearLayout secondary = wrap ? horizontal() : primary;
        healthGauge = new HeaderGauge(primary, "Health", 0xffa8d48a);
        gravityGauge = new HeaderGauge(primary, "Gravity", 0xff78ded6);
        specialGauge = new HeaderGauge(secondary, "Special", PINK);
        LinearLayout wallet = headerStat(secondary, "Gems");
        gemsValue = headerLabel("—", 13, GOLD);
        gemsValue.setTypeface(MEDIUM);
        wallet.addView(gemsValue);
        LinearLayout stats = primary;
        if (wrap) {
            stats = column();
            stats.addView(primary);
            append(stats, secondary, 4);
        }
        brand.addView(stats, compact() ? new LinearLayout.LayoutParams(-1, -2)
                : new LinearLayout.LayoutParams(dp(312), -2));
        updateHeaderGems();
        root.addView(brand);
    }

    private LinearLayout headerStat(LinearLayout row, String name) {
        LinearLayout stat = column();
        stat.setPadding(dp(5), 0, dp(5), 0);
        stat.setScreenReaderFocusable(true);
        stat.addView(headerLabel(name, 11, MUTED));
        row.addView(stat, weight());
        return stat;
    }

    private TextView headerLabel(String text, int size, int color) {
        TextView value = label(text, size, color);
        value.setPadding(0, 0, 0, 0);
        value.setIncludeFontPadding(false);
        return value;
    }

    private final class HeaderGauge {
        private final LinearLayout stat;
        private final TextView value;
        private final ProgressBar progress;
        private final String name;

        HeaderGauge(LinearLayout row, String name, int color) {
            this.name = name;
            stat = headerStat(row, name);
            value = headerLabel("—", 13, PAPER);
            value.setTypeface(MEDIUM);
            stat.addView(value);
            progress = new ProgressBar(getContext(), null, android.R.attr.progressBarStyleHorizontal);
            progress.setMax(100);
            progress.setProgressTintList(ColorStateList.valueOf(color));
            progress.setProgressBackgroundTintList(ColorStateList.valueOf(EDGE));
            LinearLayout.LayoutParams space = new LinearLayout.LayoutParams(-1, dp(2));
            space.topMargin = dp(2);
            stat.addView(progress, space);
            update(-1, -1, false);
        }

        void update(double current, double maximum, boolean showCapacity) {
            boolean valid = Double.isFinite(current) && Double.isFinite(maximum) && current >= 0 && maximum > 0;
            int percent = valid ? (int) Math.round(Math.min(1, current / maximum) * 100) : 0;
            String shown = !valid ? "—" : showCapacity
                    ? Math.round(current) + "/" + Math.round(maximum) : percent + "%";
            if (!shown.contentEquals(value.getText()) || stat.getContentDescription() == null) {
                setText(value, shown);
                setStatDescription(stat, name, valid ? shown : "unavailable");
            }
            progress.setProgress(percent);
        }
    }

    private static void setStatDescription(LinearLayout stat, String name, String value) {
        stat.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
        stat.setContentDescription(name + ", " + value);
        for (int i = 0; i < stat.getChildCount(); i++) {
            stat.getChildAt(i).setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        }
    }

    @Override protected void onStart() {
        super.onStart();
        Window window = getWindow();
        if (window != null) window.setLayout(-1, -1);
        try {
            nativeSetActive(true);
            nativeSetMapRequested(tab == MAP_TAB);
        } catch (UnsatisfiedLinkError ignored) { }
        handler.post(poll);
    }

    @Override protected void onStop() {
        stopped = true;
        try {
            nativeSetMapRequested(false);
            nativeSetActive(false);
        } catch (UnsatisfiedLinkError ignored) { }
        handler.removeCallbacksAndMessages(null);
        worker.shutdownNow();
        frameWorker.shutdownNow();
        super.onStop();
    }

    private final Runnable poll = new Runnable() {
        @Override public void run() {
            if (stopped) return;
            int previousState = gameState;
            long now = SystemClock.elapsedRealtime();
            try {
                gameState = nativeState();
                boolean mapOpen = tab == MAP_TAB && state(STATE_NATIVE_MAP);
                boolean keepFrame = tab == MAP_TAB && gameState >= 0 && nativeMapFrameTime != 0 &&
                        now - nativeMapFrameTime < MAP_TIMEOUT_MS;
                setNativeMapVisible(mapOpen || keepFrame);
                if (tab == MAP_TAB) {
                    updateMapFrameState();
                    if (mapOpen) pollNativeMap(now);
                    pollMapObjective(now);
                }
                if (now >= nextJournalSample) {
                    nextJournalSample = now + JOURNAL_INTERVAL_MS;
                    updateJournal(nativeJournal());
                    updateMetrics(gameState >= 0 ? nativeMetrics() : null);
                    if (gameState >= 0) loadPageAssets(now);
                }
                pollMissionWaypoint(now);
                if (tab == CAMERA_TAB && gameState >= 0) pollCamera(now);
            } catch (UnsatisfiedLinkError unavailable) {
                gameState = -1;
                setNativeMapVisible(false);
                updateMetrics(null);
            }
            if (previousState != gameState) updateState();
            handler.postDelayed(this, nativeMapVisible ? 16 : 125);
        }
    };

    private boolean state(int flag) {
        return gameState >= 0 && (gameState & flag) != 0;
    }

    private void createMapPanel() {
        mapPanel = column();
        LinearLayout header = horizontal();
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(dp(16), dp(5), dp(9), dp(5));
        LinearLayout titles = column();
        areaStatus = heading("Map", 27);
        areaStatus.setMaxLines(2);
        titles.addView(areaStatus);
        mapRegion = label("", 12, MUTED);
        titles.addView(mapRegion);
        header.addView(titles, weight());
        worldMapButton = button("World", () -> mapAction(state(STATE_MAP_WORLD) ? MAP_BACK : MAP_WORLD));
        quickMenuButton = button(compact() ? "☰" : "☰  Quick menu",
                () -> mapAction(state(STATE_MAP_MENU) ? MAP_BACK : MAP_MENU));
        header.addView(worldMapButton, spacedButton());
        header.addView(quickMenuButton, spacedButton());
        mapPanel.addView(header);
        rule(mapPanel);

        FrameLayout picture = new FrameLayout(getContext());
        picture.setBackgroundColor(0xff09090f);
        nativeMapView = new NativeMapView();
        picture.addView(nativeMapView, new FrameLayout.LayoutParams(-1, -1));
        nativeMapStatus = label("Waiting for game data", 15, MUTED);
        nativeMapStatus.setGravity(Gravity.CENTER);
        nativeMapStatus.setBackgroundColor(INK);
        picture.addView(nativeMapStatus, new FrameLayout.LayoutParams(-1, -1));

        LinearLayout controls = column();
        zoomInButton = mapControl(controls, "+", "Zoom in", MAP_ZOOM_IN);
        zoomOutButton = mapControl(controls, "−", "Zoom out", MAP_ZOOM_OUT);
        centerMapButton = mapControl(controls, "◎", "Center on Kat", MAP_CENTER);
        selectMapButton = mapControl(controls, "✓", "Select district", MAP_SELECT);
        FrameLayout.LayoutParams controlSpace = new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.END);
        controlSpace.setMargins(dp(8), dp(8), dp(8), 0);
        picture.addView(controls, controlSpace);

        mapFollow = overlayLabel("", 12, PAPER);
        FrameLayout.LayoutParams followSpace = new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.START);
        followSpace.setMargins(dp(10), 0, dp(10), dp(10));
        picture.addView(mapFollow, followSpace);
        waypointConfirmation = overlayLabel("Waypoint set", 15, GOLD);
        waypointConfirmation.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        FrameLayout.LayoutParams noticeSpace = new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.END);
        noticeSpace.setMargins(dp(10), 0, dp(10), dp(10));
        picture.addView(waypointConfirmation, noticeSpace);
        mapPanel.addView(picture, new LinearLayout.LayoutParams(-1, 0, 1));
        rule(mapPanel);

        LinearLayout strip = horizontal();
        strip.setGravity(Gravity.CENTER_VERTICAL);
        strip.setBackgroundColor(BAR);
        strip.setPadding(dp(16), dp(4), dp(9), dp(4));
        LinearLayout context = column();
        mapContext = label("", 12, GOLD);
        context.addView(mapContext);
        mapMission = label("", 16, PAPER);
        mapMission.setTypeface(MEDIUM);
        mapMission.setMaxLines(2);
        mapMission.setEllipsize(TextUtils.TruncateAt.END);
        context.addView(mapMission);
        mapObjective = label("", 12, MUTED);
        mapObjective.setVisibility(View.GONE);
        context.addView(mapObjective);
        strip.addView(context, weight());
        strip.addView(button("Mission details", () -> showPage(MISSIONS_TAB)), spacedButton());
        mapPanel.addView(strip);
    }

    private Button mapControl(LinearLayout controls, String glyph, String description, int action) {
        Button control = button(glyph, () -> mapAction(action));
        control.setTextSize(21);
        control.setContentDescription(description);
        LinearLayout.LayoutParams space = new LinearLayout.LayoutParams(dp(48), -2);
        space.bottomMargin = dp(5);
        controls.addView(control, space);
        return control;
    }

    private void updateMapFrameState() {
        boolean world = state(STATE_MAP_WORLD);
        boolean inMenu = state(STATE_MAP_MENU);
        boolean hasFrame = nativeMapFrameTime != 0;
        boolean controls = hasFrame && state(STATE_NATIVE_MAP);
        if (controls || !hasFrame) nativeMapView.setCropHeader(state(STATE_COMPANION_MAP) && !world);
        worldMapButton.setEnabled(controls && !inMenu);
        quickMenuButton.setEnabled(controls && !world);
        zoomInButton.setEnabled(controls && !inMenu);
        zoomOutButton.setEnabled(controls && !inMenu);
        centerMapButton.setEnabled(controls && state(STATE_COMPANION_MAP) && !inMenu);
        selectMapButton.setVisibility(world ? View.VISIBLE : View.GONE);
        selectMapButton.setEnabled(controls);
        waypointConfirmation.setVisibility(hasFrame && state(STATE_WAYPOINT_SET) ? View.VISIBLE : View.GONE);
        if (!hasFrame) {
            setText(nativeMapStatus, gameState < 0 ? "Waiting for game data" : "Waiting for map frame");
        }
    }

    private void updateMapHeader() {
        boolean world = state(STATE_MAP_WORLD);
        boolean inMenu = state(STATE_MAP_MENU);
        String region = regionName();
        setText(areaStatus, world ? "World map" : areaName());
        setText(mapRegion, world ? region : districtSubtitle(region));
        mapRegion.setVisibility(mapRegion.length() == 0 ? View.GONE : View.VISIBLE);
        setText(worldMapButton, world ? "District" : "World");
        worldMapButton.setContentDescription(world ? "Return to district map" : "World map");
        setText(quickMenuButton, compact() ? (inMenu ? "×" : "☰") :
                inMenu ? "Close menu" : "☰  Quick menu");
        quickMenuButton.setContentDescription(inMenu ? "Close map menu" : "Quick menu");
        if (!state(STATE_NATIVE_MAP) && nativeMapFrameTime != 0) return;
        String follow = world || inMenu || !state(STATE_DISTRICT_READY) ? "" :
                state(STATE_MAP_FOLLOWING) ? "Following Kat" : "Browsing map";
        setText(mapFollow, follow);
        mapFollow.setVisibility(follow.isEmpty() || nativeMapFrameTime == 0 ? View.GONE : View.VISIBLE);
    }

    private void mapAction(int action) {
        if (nativeMapVisible && gameState >= 0) nativeAction(action);
    }

    private void showObjective() {
        showPage(MAP_TAB);
        objectiveUntil = SystemClock.elapsedRealtime() + MAP_TIMEOUT_MS;
        objectiveReturning = false;
    }

    private void pollMapObjective(long now) {
        if (objectiveUntil == 0) return;
        if (now >= objectiveUntil) {
            objectiveUntil = 0;
        } else if (state(STATE_DISTRICT_READY) && nativeAction(MAP_FIND_OBJECTIVE)) {
            objectiveUntil = 0;
        } else if (!objectiveReturning && (state(STATE_MAP_WORLD) || state(STATE_MAP_MENU))) {
            objectiveReturning = nativeAction(MAP_BACK);
        }
    }

    private void setNativeMapVisible(boolean visible) {
        if (nativeMapVisible == visible) return;
        nativeMapVisible = visible;
        nativeMapRequest = 0;
        nativeMapFrameTime = 0;
        nativeMapView.clearFrame();
        nativeMapStatus.setVisibility(View.VISIBLE);
        updateMapFrameState();
        updateMapHeader();
    }

    private void pollNativeMap(long now) {
        if (nativeMapFrameTime != 0 && now - nativeMapFrameTime >= MAP_TIMEOUT_MS) {
            nativeMapFrameTime = 0;
            nativeMapView.clearFrame();
            nativeMapStatus.setVisibility(View.VISIBLE);
            updateMapFrameState();
            updateMapHeader();
        }
        if (nativeMapLoading) return;
        if (nativeMapRequest != 0 && now - nativeMapRequestTime >= 1000) nativeMapRequest = 0;
        if (nativeMapRequest == 0) {
            nativeMapRequest = nativeRequestMapFrame();
            nativeMapRequestTime = now;
            if (nativeMapRequest == 0) return;
        }
        long request = nativeMapRequest;
        nativeMapLoading = true;
        frameWorker.execute(() -> {
            Bitmap bitmap = null;
            try {
                byte[] bytes = nativeMapFrame(request);
                if (bytes != null && bytes.length >= 8) {
                    ByteBuffer buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
                    int width = buffer.getInt(), height = buffer.getInt();
                    if (width > 0 && height > 0 && (long) width * height * 4 == buffer.remaining()) {
                        bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
                        bitmap.copyPixelsFromBuffer(buffer);
                    }
                }
            } catch (RuntimeException | UnsatisfiedLinkError ignored) { }
            Bitmap result = bitmap;
            handler.post(() -> {
                nativeMapLoading = false;
                if (stopped || !nativeMapVisible || nativeMapRequest != request || result == null) return;
                nativeMapRequest = 0;
                boolean first = nativeMapFrameTime == 0;
                nativeMapFrameTime = SystemClock.elapsedRealtime();
                nativeMapStatus.setVisibility(View.GONE);
                nativeMapView.showFrame(result);
                if (first) {
                    updateMapFrameState();
                    updateMapHeader();
                }
            });
        });
    }

    private final class NativeMapView extends ImageView {
        private final ScaleGestureDetector zoom;
        private final int touchSlop;
        private final RectF frameBounds = new RectF();
        private final Matrix placement = new Matrix();
        private float lastX, lastY, scale = 1, croppedTop;
        private boolean singleTouch, dragging, moved, cropHeader;

        NativeMapView() {
            super(CompanionPresentation.this.getContext());
            setScaleType(ScaleType.MATRIX);
            touchSlop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
            setContentDescription("Game map. Tap a marker to set a waypoint, drag to browse, or pinch to zoom.");
            zoom = new ScaleGestureDetector(getContext(), new ScaleGestureDetector.SimpleOnScaleGestureListener() {
                @Override public boolean onScaleBegin(ScaleGestureDetector detector) {
                    endDrag();
                    scale = 1;
                    return true;
                }

                @Override public boolean onScale(ScaleGestureDetector detector) {
                    scale *= detector.getScaleFactor();
                    if ((scale > 1.12f || scale < .89f) &&
                            nativeAction(scale > 1 ? MAP_ZOOM_IN : MAP_ZOOM_OUT)) scale = 1;
                    return true;
                }
            });
        }

        void showFrame(Bitmap frame) {
            Drawable previous = getDrawable();
            setImageBitmap(frame);
            Drawable current = getDrawable();
            if (previous == null || previous.getIntrinsicWidth() != current.getIntrinsicWidth() ||
                    previous.getIntrinsicHeight() != current.getIntrinsicHeight()) fitFrame();
        }

        void setCropHeader(boolean crop) {
            if (cropHeader == crop) return;
            cropHeader = crop;
            fitFrame();
        }

        @Override protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
            super.onSizeChanged(width, height, oldWidth, oldHeight);
            fitFrame();
        }

        private void fitFrame() {
            Drawable frame = getDrawable();
            if (frame == null || getWidth() == 0 || getHeight() == 0) return;
            int width = frame.getIntrinsicWidth(), height = frame.getIntrinsicHeight();
            // The Android header replaces the district title drawn in the top of the native frame.
            float trim = cropHeader ? height * .18f : 0;
            float fit = Math.min(1.25f * getWidth() / width, getHeight() / (height - trim));
            croppedTop = (getHeight() - (height - trim) * fit) / 2;
            placement.setScale(fit, fit);
            placement.postTranslate((getWidth() - width * fit) / 2,
                    croppedTop - trim * fit);
            setImageMatrix(placement);
        }

        @Override protected void onDraw(Canvas canvas) {
            if (!cropHeader) {
                super.onDraw(canvas);
                return;
            }
            int save = canvas.save();
            canvas.clipRect(0, croppedTop, getWidth(), getHeight());
            super.onDraw(canvas);
            canvas.restoreToCount(save);
        }

        void clearFrame() {
            endDrag();
            setImageDrawable(null);
        }

        private void endDrag() {
            if (dragging) nativeMapDrag(0, 0, false);
            singleTouch = false;
            dragging = false;
        }

        @Override public boolean onTouchEvent(MotionEvent event) {
            if (!nativeMapVisible) return false;
            zoom.onTouchEvent(event);
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    Drawable frame = getDrawable();
                    if (frame == null) return false;
                    frameBounds.set(frame.getBounds());
                    getImageMatrix().mapRect(frameBounds);
                    if (!frameBounds.contains(event.getX(), event.getY())) return false;
                    lastX = event.getX();
                    lastY = event.getY();
                    singleTouch = true;
                    moved = false;
                    break;
                case MotionEvent.ACTION_UP:
                    if (singleTouch && !moved && frameBounds.contains(event.getX(), event.getY()) &&
                            Math.hypot(event.getX() - lastX, event.getY() - lastY) < touchSlop) {
                        float width = frameBounds.width();
                        if (nativeMapTap((event.getX() - frameBounds.centerX()) / width,
                                (event.getY() - frameBounds.centerY()) / width, dp(23) / width)) {
                            performClick();
                        }
                    }
                    endDrag();
                    break;
                case MotionEvent.ACTION_POINTER_DOWN:
                case MotionEvent.ACTION_POINTER_UP:
                case MotionEvent.ACTION_CANCEL:
                    endDrag();
                    break;
                case MotionEvent.ACTION_MOVE:
                    if (!singleTouch || zoom.isInProgress() || event.getPointerCount() != 1) break;
                    float dx = event.getX() - lastX, dy = event.getY() - lastY;
                    if (!dragging && Math.hypot(dx, dy) < touchSlop) break;
                    moved = true;
                    dragging = nativeMapDrag(dx / frameBounds.width(), dy / frameBounds.width(), true);
                    if (!dragging) {
                        int action = Math.abs(dx) > Math.abs(dy) ? (dx > 0 ? MAP_LEFT : MAP_RIGHT)
                                                                : (dy > 0 ? MAP_UP : MAP_DOWN);
                        if (Math.max(Math.abs(dx), Math.abs(dy)) < dp(12) || !nativeAction(action)) break;
                    }
                    lastX = event.getX();
                    lastY = event.getY();
                    break;
                default:
                    break;
            }
            return true;
        }

        @Override public boolean performClick() {
            return super.performClick();
        }
    }

    private void showPage(int index) {
        if (index != MAP_TAB) {
            objectiveUntil = 0;
            setNativeMapVisible(false);
        }
        if (index != CAMERA_TAB) cameraRequest = 0;
        tab = index;
        nextJournalSample = 0;
        try {
            nativeSetMapRequested(tab == MAP_TAB && !stopped);
        } catch (UnsatisfiedLinkError ignored) { }
        mapPanel.setVisibility(tab == MAP_TAB ? View.VISIBLE : View.GONE);
        scroll.setVisibility(tab == MAP_TAB ? View.GONE : View.VISIBLE);
        scroll.scrollTo(0, 0);
        body.removeAllViews();
        liveJournal = null;
        journalStatus = null;
        cameraPreview = null;
        cameraStatus = null;
        for (int i = 0; i < tabs.length; i++) styleTab(i, i == tab);
        if (tab == MISSIONS_TAB || tab == GEAR_TAB) {
            body.addView(heading(TAB_LABELS[tab], 31));
            rule(body);
            journalStatus = label("", 13, MUTED);
            body.addView(journalStatus);
            liveJournal = column();
            body.addView(liveJournal);
            renderLiveJournal();
        } else if (tab == CAMERA_TAB) {
            renderCamera();
        }
        if (!stopped && gameState >= 0) loadPageAssets(SystemClock.elapsedRealtime());
        updateState();
    }

    private void updateState() {
        updateMapFrameState();
        updateMapHeader();
        updateMapMission();
        updateCameraControls();
    }

    private void updateMetrics(String payload) {
        if (TextUtils.equals(payload, metricPayload)) return;
        metricPayload = payload;
        JSONArray values = null;
        if (payload != null) {
            try {
                JSONObject metrics = new JSONObject(payload);
                String name = metrics.optString("area");
                if (!name.isEmpty() && !name.equals(area)) {
                    area = name;
                    updateMapHeader();
                }
                values = metrics.optJSONArray("values");
            } catch (JSONException ignored) { }
        }
        healthGauge.update(metric(values, 0), metric(values, 1), true);
        gravityGauge.update(metric(values, 2), 100, false);
        specialGauge.update(metric(values, 3), metric(values, 4), false);
        liveGems = values == null ? -1 : values.optInt(5, -1);
        updateHeaderGems();
    }

    private static double metric(JSONArray values, int index) {
        return values == null ? -1 : values.optDouble(index, -1);
    }

    private void updateHeaderGems() {
        int amount = liveGems >= 0 ? liveGems : journal.optInt("gems", -1);
        boolean recorded = amount >= 0 && liveGems < 0 && !journalLive;
        String shown = amount < 0 ? "—" : String.format(Locale.US, "%,d", amount);
        setText(gemsValue, shown);
        gemsValue.setTextColor(recorded ? MUTED : GOLD);
        setStatDescription((LinearLayout) gemsValue.getParent(), "Gems",
                amount < 0 ? "unavailable" : recorded ? shown + " last recorded" : shown);
    }

    private String areaCode() {
        int separator = area.indexOf('_');
        return separator < 0 ? area : area.substring(0, separator);
    }

    private String areaName() {
        String code = areaCode();
        String name = missionText == null ? "" : missionText.optString("area." + code);
        if (!name.isEmpty()) return name;
        switch (code) {
            case "cc": return "Auldnoir";
            case "ed": return "Pleajeune";
            case "dt": return "Vendecentre";
            case "id": return "Endestria";
            default: return "Map";
        }
    }

    private String regionName() {
        switch (areaCode()) {
            case "cc": case "ed": case "dt": case "id": return "Hekseville";
            case "go": case "up": case "po": case "lo": return "Jirga Para Lhao";
            default: return "";
        }
    }

    private String districtSubtitle(String region) {
        return areaCode().equals("cc") ? "Old Town, " + region : region;
    }

    private void updateJournal(String payload) {
        boolean live = payload != null && payload.startsWith("1");
        String data = payload == null || payload.length() < 2 ? "{}" : payload.substring(1);
        boolean freshnessChanged = journalLive != live;
        journalLive = live;
        if (data.equals(journalPayload)) {
            if (freshnessChanged) {
                updateJournalStatus();
                updateMapMission();
                updateHeaderGems();
            }
            return;
        }
        JSONObject previous = journal;
        try {
            journal = new JSONObject(data);
            journalPayload = data;
        } catch (JSONException invalid) {
            journal = new JSONObject();
            journalPayload = "{}";
        }
        trackedMission = missionGroup(journal.optString("selectedMission"));
        updateJournalStatus();
        updateMapMission();
        updateHeaderGems();
        if (tab == MISSIONS_TAB && journalChanged(previous, "CurrentMissionName",
                "ReadyMissionName", "MissionReplay", "EventCheckPoint", "availableMissions",
                "selectedMission")) renderLiveJournal();
        if (tab == GEAR_TAB && journalChanged(previous, "Level", "upgrades", "equipped", "talismans"))
            renderLiveJournal();
    }

    private boolean journalChanged(JSONObject previous, String... keys) {
        if ((previous.length() == 0) != (journal.length() == 0)) return true;
        for (String key : keys) if (!previous.optString(key).equals(journal.optString(key))) return true;
        return false;
    }

    private static String missionGroup(String code) {
        Matcher match = MISSION_CODE.matcher(code);
        return match.matches() ? match.group(1) + match.group(2) : "";
    }

    private Set<String> readyMissions() {
        Set<String> ready = new LinkedHashSet<>();
        ready.add(missionGroup(journal.optString("ReadyMissionName")));
        JSONArray available = journal.optJSONArray("availableMissions");
        if (available != null) {
            for (int i = 0; i < available.length(); i++) ready.add(missionGroup(available.optString(i)));
        }
        ready.remove("");
        ready.remove(missionGroup(journal.optString("CurrentMissionName")));
        return ready;
    }

    private String missionKind(String code) {
        Matcher match = MISSION_CODE.matcher(code);
        if (!match.matches()) return "Mission";
        switch (match.group(1)) {
            case "sm": return "Side mission";
            case "cm": return "Challenge mission";
            case "ep": case "eps": return "Episode " + match.group(2);
            default: return "Mission " + match.group(2);
        }
    }

    private String missionLabel(String code) {
        if (missionText != null) {
            String title = missionText.optString(code);
            if (title.isEmpty() && code.startsWith("eps")) title = missionText.optString("ep" + code.substring(3));
            if (!title.isEmpty()) return title;
        }
        if (code.startsWith("sm") || code.startsWith("cm")) return missionKind(code) + " " + code.substring(2);
        return missionKind(code);
    }

    private void updateMapMission() {
        String current = missionGroup(journal.optString("CurrentMissionName"));
        String selected = trackedMission.isEmpty() ? current : trackedMission;
        boolean reported = journal.has("CurrentMissionName") || journal.has("ReadyMissionName") ||
                journal.has("availableMissions");
        String context = "";
        if (!selected.isEmpty()) {
            context = !trackedMission.isEmpty() ? "Tracked mission" : "Mission in progress";
        } else {
            Set<String> ready = readyMissions();
            if (!ready.isEmpty()) {
                selected = ready.iterator().next();
                context = "Ready to start";
            }
        }
        setText(mapContext, !selected.isEmpty() && !journalLive ? "Last recorded mission" : context);
        mapContext.setVisibility(mapContext.length() == 0 ? View.GONE : View.VISIBLE);
        setText(mapMission, !selected.isEmpty() ? missionLabel(selected) :
                reported ? "No active mission" : "Waiting for mission data");
        String objective = journalLive && !current.isEmpty() && current.equals(selected) ?
                journal.optString("missionObjective").trim() : "";
        setText(mapObjective, objective);
        mapObjective.setVisibility(objective.isEmpty() ? View.GONE : View.VISIBLE);
    }

    private void updateJournalStatus() {
        if (journalStatus == null) return;
        String message = journal.length() == 0 ? "Waiting for save data" :
                journalLive ? "" : "Showing last recorded progress";
        setText(journalStatus, message);
        journalStatus.setVisibility(message.isEmpty() ? View.GONE : View.VISIBLE);
    }

    private void renderLiveJournal() {
        if (liveJournal == null) return;
        liveJournal.removeAllViews();
        updateJournalStatus();
        if (journal.length() == 0) return;
        if (tab == MISSIONS_TAB) renderMissions();
        if (tab == GEAR_TAB) renderGear();
    }

    private void renderMissions() {
        String current = missionGroup(journal.optString("CurrentMissionName"));
        Set<String> ready = readyMissions();
        if (!missionWaypointMessage.isEmpty()) {
            TextView message = label(missionWaypointMessage, 14, GOLD);
            message.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
            append(liveJournal, message, 6);
        }
        if (!current.isEmpty()) {
            LinearLayout card = column();
            card.setPadding(dp(16), dp(12), dp(16), dp(12));
            card.setBackground(accentEdge(gradient(0xff342234, 0xff211b30), Gravity.LEFT, PINK, 3));
            String title = missionLabel(current);
            boolean replay = !missionGroup(journal.optString("MissionReplay")).isEmpty();
            String progress = replay ? "Replay in progress" : "In progress";
            card.addView(label(title.equals(missionKind(current)) ? progress :
                    missionKind(current) + " · " + progress, 13, GOLD));
            card.addView(heading(title, 29));
            String checkpoint = journal.optString("EventCheckPoint");
            if (!checkpoint.isEmpty() && !checkpoint.equalsIgnoreCase("None")) {
                String checkpointLabel = checkpoint.contains(" ") ? "Checkpoint · " + checkpoint : "Checkpoint recorded";
                card.addView(label(checkpointLabel, 14, MUTED));
            }
            Button objective = button("Show objective on map", this::showObjective);
            styleButton(objective, true);
            LinearLayout.LayoutParams space = new LinearLayout.LayoutParams(-2, -2);
            space.topMargin = dp(5);
            card.addView(objective, space);
            append(liveJournal, card, 14);
        }
        boolean selectedOutsideList = !trackedMission.isEmpty() && !trackedMission.equals(current) &&
                !ready.contains(trackedMission);
        if (selectedOutsideList) {
            TextView title = label("Tracked mission", 13, GOLD);
            title.setTypeface(MEDIUM);
            append(liveJournal, title, 14);
            rule(liveJournal);
            appendReadyMission(trackedMission);
        }
        if (ready.isEmpty()) {
            if (current.isEmpty() && !selectedOutsideList) {
                boolean reported = journal.has("CurrentMissionName") || journal.has("ReadyMissionName") ||
                        journal.has("availableMissions");
                append(liveJournal, label(reported ? "No missions in progress or ready to start" :
                        "Waiting for mission data", 16, MUTED), 13);
            }
            return;
        }
        TextView title = label("Ready to start", 13, GOLD);
        title.setTypeface(MEDIUM);
        append(liveJournal, title, 14);
        rule(liveJournal);
        for (String id : ready) appendReadyMission(id);
    }

    private void appendReadyMission(String id) {
        LinearLayout row = horizontal();
        row.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout info = column();
        String name = missionLabel(id);
        String kind = missionKind(id);
        info.addView(heading(name, 18));
        if (!name.equals(kind)) info.addView(label(kind, 13, MUTED));
        row.addView(info, weight());
        boolean tracked = id.equals(trackedMission);
        String action = tracked ? "Clear waypoint" : "Set waypoint";
        Button track = button(action, () -> requestMissionWaypoint(id, tracked));
        track.setContentDescription(action + " " + name);
        track.setSelected(tracked);
        track.setEnabled(missionWaypointRequest == 0);
        row.addView(track, spacedButton());
        append(liveJournal, row, 3);
        rule(liveJournal);
    }

    private void requestMissionWaypoint(String mission, boolean clear) {
        if (missionWaypointRequest != 0) return;
        try {
            missionWaypointRequest = gameState < 0 ? 0 : nativeRequestMissionWaypoint(mission, clear);
        } catch (UnsatisfiedLinkError unavailable) {
            missionWaypointRequest = 0;
        }
        if (missionWaypointRequest == 0) {
            missionWaypointMessage = "Waypoint unavailable";
        } else {
            clearingMissionWaypoint = clear;
            missionWaypointUntil = SystemClock.elapsedRealtime() + MAP_TIMEOUT_MS;
            missionWaypointMessage = clear ? "Clearing waypoint…" : "Setting waypoint…";
        }
        if (tab == MISSIONS_TAB) renderLiveJournal();
    }

    private void pollMissionWaypoint(long now) {
        if (missionWaypointRequest == 0) return;
        int result = nativeMissionWaypointResult(missionWaypointRequest);
        if (result == 0 && now < missionWaypointUntil) return;
        missionWaypointRequest = 0;
        if (result > 0) {
            missionWaypointMessage = clearingMissionWaypoint ? "Waypoint cleared" : "Waypoint set";
        } else {
            missionWaypointMessage = clearingMissionWaypoint ? "Could not clear the waypoint" :
                    "Mission waypoint unavailable here";
        }
        if (tab == MISSIONS_TAB) renderLiveJournal();
    }

    private void renderGear() {
        LinearLayout filters = horizontal();
        Button talismans = button("Talismans", () -> selectGear(false));
        Button upgrades = button("Power Up", () -> selectGear(true));
        styleButton(talismans, !powerUp);
        styleButton(upgrades, powerUp);
        talismans.setSelected(!powerUp);
        upgrades.setSelected(powerUp);
        filters.addView(talismans);
        filters.addView(upgrades, spacedButton());
        append(liveJournal, filters, 12);
        if (powerUp) renderUpgrades();
        else renderTalismans();
    }

    private void selectGear(boolean upgrades) {
        powerUp = upgrades;
        renderLiveJournal();
        scroll.scrollTo(0, 0);
    }

    private void renderTalismans() {
        JSONArray inventory = journal.optJSONArray("talismans");
        JSONArray equipped = journal.optJSONArray("equipped");
        if (equipped == null) {
            append(liveJournal, label("Waiting for talisman data", 15, MUTED), 10);
            return;
        }
        LinearLayout list = column();
        list.addView(heading("Equipped", 19));
        JSONObject current = null;
        int currentSlot = equipped.optInt(selectedTalisman, -1);
        for (int i = 0; i < SHAPES.length; i++) {
            final int socket = i;
            int slot = equipped.optInt(i, -1);
            JSONObject item = inventoryItem(inventory, slot);
            String name = item != null ? talismanName(item) : slot == 0 ? "Empty" :
                    slot < 0 ? "Unavailable" : talismanNumber(slot);
            String shape = SHAPES[i];
            if (i == selectedTalisman) current = item;
            Bitmap icon = item == null ? null : art(STONE_ART + i * ART_COLORS +
                    Math.max(0, Math.min(ART_COLORS - 1, item.optInt("color"))));
            Button row = gearRow(name, shape, icon, SHAPE_SYMBOLS[i], i == selectedTalisman, () -> {
                selectedTalisman = socket;
                renderLiveJournal();
            });
            list.addView(row, new LinearLayout.LayoutParams(-1, -2));
            rule(list);
        }
        LinearLayout detail = detailPanel();
        detail.addView(heading(current != null ? talismanName(current) : SHAPES[selectedTalisman] + " slot", 18));
        if (current != null) {
            detail.addView(label(current.optBoolean("protected") ? "Equipped · Protected" : "Equipped", 13, GOLD));
            renderTalismanSkills(detail, current.optJSONArray("skills"));
        } else {
            detail.addView(label(currentSlot == 0 ? "Empty" :
                    currentSlot < 0 ? "Unavailable" : talismanNumber(currentSlot), 14, MUTED));
        }
        append(liveJournal, detailLayout(list, detail), 12);
    }

    private static JSONObject inventoryItem(JSONArray inventory, int slot) {
        if (inventory == null || slot <= 0) return null;
        for (int i = 0; i < inventory.length(); ++i) {
            JSONObject item = inventory.optJSONObject(i);
            if (item != null && item.optInt("slot") == slot) return item;
        }
        return null;
    }

    private static String talismanNumber(int slot) {
        return String.format(Locale.US, "Talisman %03d", slot);
    }

    private String talismanName(JSONObject item) {
        JSONObject names = skillText == null ? null : skillText.optJSONObject("names");
        String fallback = talismanNumber(item.optInt("slot"));
        return names == null ? fallback : names.optString(Integer.toString(item.optInt("nameId")), fallback);
    }

    private void renderTalismanSkills(LinearLayout detail, JSONArray skills) {
        JSONObject texts = skillText == null ? null : skillText.optJSONObject("skills");
        boolean hasSkill = false;
        if (skills != null) for (int i = 0; i < skills.length(); i++) {
            int skill = skills.optInt(i);
            if (skill == 0) continue;
            hasSkill = true;
            JSONObject text = texts == null ? null : texts.optJSONObject(Integer.toString(skill));
            detail.addView(label(text == null ? "Skill " + skill : text.optString("name", "Skill " + skill), 14, PAPER));
            if (text != null && !text.optString("detail").isEmpty())
                detail.addView(label(text.optString("detail").replace('\n', ' '), 13, MUTED));
        }
        if (!hasSkill) detail.addView(label("No skill recorded", 14, MUTED));
    }

    private void renderUpgrades() {
        JSONObject upgrades = journal.optJSONObject("upgrades");
        if (upgrades == null) {
            append(liveJournal, label("Waiting for upgrade data", 15, MUTED), 10);
            return;
        }
        LinearLayout list = column();
        list.addView(heading(journal.has("Level") ? "Base level " + number(journal, "Level") : "Upgrades", 19));
        for (int i = 0; i < UPGRADE_KEYS.length; i++) {
            final int category = i;
            JSONObject upgrade = upgrades.optJSONObject(UPGRADE_KEYS[i]);
            String level = upgrade != null && upgrade.has("level") ? "Lv. " + number(upgrade, "level") : "Unavailable";
            Button row = gearRow(UPGRADE_NAMES[i], level, art(UPGRADE_ART + i), "", i == selectedUpgrade, () -> {
                selectedUpgrade = category;
                renderLiveJournal();
            });
            list.addView(row, new LinearLayout.LayoutParams(-1, -2));
            rule(list);
        }
        LinearLayout detail = detailPanel();
        detail.addView(heading(UPGRADE_NAMES[selectedUpgrade], 18));
        JSONObject selected = upgrades.optJSONObject(UPGRADE_KEYS[selectedUpgrade]);
        if (selected != null && selected.has("level")) {
            String level = "Level " + number(selected, "level");
            if (selected.has("cap")) level += " / " + number(selected, "cap");
            detail.addView(label(level, 14, GOLD));
        }
        detail.addView(label(UPGRADE_DETAILS[selectedUpgrade], 14, MUTED));
        append(liveJournal, detailLayout(list, detail), 12);
    }

    private LinearLayout detailLayout(LinearLayout list, LinearLayout detail) {
        LinearLayout layout = compact() ? column() : horizontal();
        if (compact()) {
            layout.addView(list);
            append(layout, detail, 11);
        } else {
            layout.addView(list, weight());
            LinearLayout.LayoutParams space = new LinearLayout.LayoutParams(0, -2, .72f);
            space.setMarginStart(dp(14));
            layout.addView(detail, space);
        }
        return layout;
    }

    private LinearLayout detailPanel() {
        LinearLayout detail = column();
        detail.setPadding(dp(12), dp(10), dp(12), dp(10));
        detail.setBackground(accentEdge(new ColorDrawable(PANEL), Gravity.TOP, GOLD, 1));
        return detail;
    }

    private Button gearRow(String name, String meta, Bitmap art, String symbol, boolean selected, Runnable action) {
        String prefix = art == null && !symbol.isEmpty() ? symbol + "  " : "";
        Button row = button(prefix + name + "\n" + meta, action);
        row.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        row.setSelected(selected);
        row.setContentDescription(name + ", " + meta);
        SpannableString styled = new SpannableString(row.getText());
        int start = styled.length() - meta.length();
        styled.setSpan(new ForegroundColorSpan(MUTED), start, styled.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        styled.setSpan(new RelativeSizeSpan(.8f), start, styled.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        row.setText(styled);
        int color = selected ? SELECTED : INK;
        row.setBackground(states(selected ?
                accentEdge(new ColorDrawable(color), Gravity.LEFT, PINK, 2) : new ColorDrawable(color),
                surface(color, GOLD, 1), surface(SELECTED, PINK, 1)));
        row.setPaddingRelative(dp(9), dp(5), dp(9), dp(5));
        if (art != null) {
            Drawable icon = new BitmapDrawable(getContext().getResources(), art);
            icon.setBounds(0, 0, dp(24), dp(24));
            row.setCompoundDrawablesRelative(icon, null, null, null);
            row.setCompoundDrawablePadding(dp(8));
        }
        return row;
    }

    private Bitmap art(int index) {
        return gearArt == null || index >= gearArt.length ? null : gearArt[index];
    }

    private void renderCamera() {
        body.addView(heading("Camera", 31));
        rule(body);
        LinearLayout content = compact() ? column() : horizontal();
        FrameLayout image = new FrameLayout(getContext());
        image.setBackgroundColor(0xff09090f);
        cameraPreview = new ImageView(getContext());
        cameraPreview.setScaleType(ImageView.ScaleType.FIT_CENTER);
        cameraPreview.setContentDescription("Game view");
        image.addView(cameraPreview, new FrameLayout.LayoutParams(-1, -1));
        cameraPreviewStatus = label("Waiting for game view", 14, MUTED);
        cameraPreviewStatus.setGravity(Gravity.CENTER);
        image.addView(cameraPreviewStatus, new FrameLayout.LayoutParams(-1, -1));
        TextView caption = overlayLabel("Game view", 12, PAPER);
        FrameLayout.LayoutParams captionSpace = new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.START);
        captionSpace.setMargins(dp(6), 0, 0, dp(6));
        image.addView(caption, captionSpace);
        LinearLayout actions = column();
        cameraButton = button("Open camera", () -> send(CAMERA, ""));
        styleButton(cameraButton, true);
        actions.addView(cameraButton, new LinearLayout.LayoutParams(-1, -2));
        hideButton = button("Hide viewfinder", () -> send(HIDE, ""));
        captureButton = button("Save screenshot", () -> send(CAPTURE, "Screenshot requested"));
        rollButton = button("Picture roll", () -> send(ROLL, "Opens on the main screen"));
        append(actions, hideButton, 5);
        append(actions, captureButton, 5);
        append(actions, rollButton, 5);
        cameraStatus = label("", 13, GOLD);
        cameraStatus.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        append(actions, cameraStatus, 5);
        if (compact()) {
            content.addView(image, new LinearLayout.LayoutParams(-1, dp(170)));
            append(content, actions, 9);
        } else {
            content.addView(image, new LinearLayout.LayoutParams(0, dp(198), 1.4f));
            LinearLayout.LayoutParams space = weight();
            space.setMarginStart(dp(12));
            content.addView(actions, space);
        }
        append(body, content, 14);
        nextCameraFrame = 0;
    }

    private void updateCameraControls() {
        if (tab != CAMERA_TAB || cameraStatus == null) return;
        boolean camera = state(STATE_CAMERA);
        boolean ready = gameState >= 0 && !state(STATE_BUSY);
        setText(cameraButton, camera ? "Put away camera" : "Open camera");
        cameraButton.setEnabled(ready);
        hideButton.setVisibility(camera ? View.VISIBLE : View.GONE);
        setText(hideButton, state(STATE_VIEWFINDER_HIDDEN) ? "Show viewfinder" : "Hide viewfinder");
        hideButton.setEnabled(ready && camera);
        captureButton.setEnabled(ready);
        rollButton.setEnabled(ready && camera);
    }

    private void send(int action, String message) {
        if (gameState < 0) return;
        if (!nativeAction(action)) {
            setText(cameraStatus, "Input unavailable. Try again");
            return;
        }
        gameState |= STATE_BUSY;
        setText(cameraStatus, message);
        nextCameraFrame = 0;
        updateCameraControls();
    }

    private void pollCamera(long now) {
        if (cameraLoading) return;
        if (cameraRequest != 0 && now - cameraRequestTime >= MAP_TIMEOUT_MS) {
            cameraRequest = 0;
            nextCameraFrame = now + CAMERA_INTERVAL_MS;
        }
        if (cameraRequest == 0) {
            if (now < nextCameraFrame) return;
            cameraRequest = nativeRequestPreview();
            cameraRequestTime = now;
            if (cameraRequest == 0) {
                nextCameraFrame = now + CAMERA_INTERVAL_MS;
                return;
            }
        }
        long request = cameraRequest;
        cameraLoading = true;
        frameWorker.execute(() -> {
            Bitmap bitmap = null;
            try {
                byte[] png = nativePreview(request);
                if (png != null) bitmap = BitmapFactory.decodeByteArray(png, 0, png.length);
            } catch (RuntimeException | UnsatisfiedLinkError ignored) { }
            Bitmap result = bitmap;
            handler.post(() -> {
                cameraLoading = false;
                if (stopped || cameraPreview == null || cameraRequest != request || result == null) return;
                cameraRequest = 0;
                nextCameraFrame = SystemClock.elapsedRealtime() + CAMERA_INTERVAL_MS;
                cameraPreview.setImageBitmap(result);
                cameraPreviewStatus.setVisibility(View.GONE);
            });
        });
    }

    private void loadPageAssets(long now) {
        if ((tab == MAP_TAB || tab == MISSIONS_TAB) && missionText == null && !missionLoading && now >= missionRetry) {
            missionLoading = true;
            worker.execute(() -> {
                JSONObject result = readText(true);
                handler.post(() -> {
                    if (stopped) return;
                    missionLoading = false;
                    missionText = result;
                    missionRetry = SystemClock.elapsedRealtime() + 30000;
                    updateMapHeader();
                    updateMapMission();
                    if (tab == MISSIONS_TAB) renderLiveJournal();
                });
            });
        }
        if (tab != GEAR_TAB) return;
        if (skillText == null && !skillLoading && now >= skillRetry) {
            skillLoading = true;
            worker.execute(() -> {
                JSONObject result = readText(false);
                handler.post(() -> {
                    if (stopped) return;
                    skillLoading = false;
                    skillText = result;
                    skillRetry = SystemClock.elapsedRealtime() + 30000;
                    if (tab == GEAR_TAB) renderLiveJournal();
                });
            });
        }
        if (gearArt == null && !artLoading && now >= artRetry) {
            artLoading = true;
            worker.execute(() -> {
                Bitmap[] result = readGearArt();
                handler.post(() -> {
                    if (stopped) return;
                    artLoading = false;
                    gearArt = result;
                    artRetry = SystemClock.elapsedRealtime() + 30000;
                    if (tab == GEAR_TAB) renderLiveJournal();
                });
            });
        }
    }

    private static JSONObject readText(boolean missions) {
        try {
            byte[] bytes = missions ? nativeMissionText() : nativeTalismanText();
            return bytes == null ? null : new JSONObject(new String(bytes, StandardCharsets.UTF_8));
        } catch (RuntimeException | JSONException | UnsatisfiedLinkError unavailable) {
            return null;
        }
    }

    private static Bitmap[] readGearArt() {
        try {
            byte[][] images = nativeMenuArt();
            int end = UPGRADE_ART + UPGRADE_KEYS.length;
            if (images == null || images.length < end) return null;
            Bitmap[] art = new Bitmap[end];
            for (int i = STONE_ART; i < end; i++) {
                if (images[i] != null) art[i] = BitmapFactory.decodeByteArray(images[i], 0, images[i].length);
            }
            return art;
        } catch (RuntimeException | UnsatisfiedLinkError unavailable) {
            return null;
        }
    }

    private String number(JSONObject source, String key) {
        return String.format(Locale.US, "%,d", source.optInt(key));
    }

    private int dp(int value) {
        return Math.round(value * getContext().getResources().getDisplayMetrics().density);
    }

    private boolean compact() {
        return availableWidth() < 428;
    }

    private float availableWidth() {
        var config = getContext().getResources().getConfiguration();
        return config.screenWidthDp / Math.max(config.fontScale, 1f);
    }

    private LinearLayout column() {
        LinearLayout layout = new LinearLayout(getContext());
        layout.setOrientation(LinearLayout.VERTICAL);
        return layout;
    }

    private LinearLayout horizontal() {
        return new LinearLayout(getContext());
    }

    private LinearLayout.LayoutParams weight() {
        return new LinearLayout.LayoutParams(0, -2, 1);
    }

    private LinearLayout.LayoutParams spacedButton() {
        LinearLayout.LayoutParams space = new LinearLayout.LayoutParams(-2, -2);
        space.setMarginStart(dp(5));
        return space;
    }

    private void append(LinearLayout parent, View child, int top) {
        LinearLayout.LayoutParams space = new LinearLayout.LayoutParams(-1, -2);
        space.topMargin = dp(top);
        parent.addView(child, space);
    }

    private void rule(LinearLayout layout) {
        View line = new View(getContext());
        line.setBackgroundColor(EDGE);
        layout.addView(line, new LinearLayout.LayoutParams(-1, dp(1)));
    }

    private static void setText(TextView view, String value) {
        if (!value.contentEquals(view.getText())) view.setText(value);
    }

    private TextView label(String text, int size, int color) {
        TextView view = new TextView(getContext());
        view.setText(text);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setTypeface(TEXT);
        view.setPadding(0, dp(2), 0, dp(2));
        return view;
    }

    private TextView heading(String text, int size) {
        TextView view = label(text, size, PAPER);
        view.setTypeface(size >= 24 ? HEADING : MEDIUM);
        view.setAccessibilityHeading(true);
        return view;
    }

    private TextView overlayLabel(String text, int size, int color) {
        TextView view = label(text, size, color);
        view.setBackground(surface(INK, color == GOLD ? GOLD : 0, 5));
        view.setPadding(dp(8), dp(4), dp(8), dp(4));
        return view;
    }

    private Button button(String text, Runnable action) {
        Button view = new Button(getContext());
        view.setText(text);
        view.setAllCaps(false);
        view.setTextSize(14);
        view.setTypeface(MEDIUM);
        view.setMinWidth(dp(48));
        view.setMinimumWidth(dp(48));
        view.setMinHeight(dp(48));
        view.setMinimumHeight(dp(48));
        view.setStateListAnimator(null);
        styleButton(view, false);
        view.setOnClickListener(v -> action.run());
        return view;
    }

    private void styleButton(Button button, boolean primary) {
        int fill = primary ? GOLD : PANEL;
        button.setBackground(states(surface(fill, primary ? GOLD : CONTROL_EDGE, 6),
                surface(fill, primary ? PAPER : GOLD, 6), surface(primary ? PAPER : SELECTED, GOLD, 6)));
        button.setPadding(dp(10), dp(4), dp(10), dp(4));
        button.setTextColor(new ColorStateList(
                new int[][]{new int[]{-android.R.attr.state_enabled}, new int[]{}},
                new int[]{primary ? INK : MUTED, primary ? INK : PAPER}));
    }

    private void styleTab(int index, boolean selected) {
        Button button = tabs[index];
        button.setSelected(selected);
        String symbol = TAB_SYMBOLS[index];
        SpannableString title = new SpannableString(symbol + "\n" + TAB_LABELS[index]);
        title.setSpan(new ForegroundColorSpan(selected ? PINK : GOLD), 0, symbol.length(),
                Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        title.setSpan(new RelativeSizeSpan(1.45f), 0, symbol.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        button.setText(title);
        button.setTextColor(selected ? 0xffffd9eb : MUTED);
        Drawable background = selected
                ? accentEdge(new ColorDrawable(0xff2e1a2c), Gravity.TOP, PINK, 2) : new ColorDrawable(BAR);
        button.setBackground(states(background, surface(BAR, GOLD, 1), new ColorDrawable(SELECTED)));
        button.setPadding(dp(3), dp(4), dp(3), dp(4));
    }

    private static StateListDrawable states(Drawable normal, Drawable focus, Drawable pressed) {
        StateListDrawable drawable = new StateListDrawable();
        drawable.addState(new int[]{android.R.attr.state_pressed}, pressed);
        drawable.addState(new int[]{android.R.attr.state_focused}, focus);
        drawable.addState(new int[]{}, normal);
        return drawable;
    }

    private Drawable surface(int color, int stroke, int radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(radius));
        if (stroke != 0) shape.setStroke(dp(1), stroke);
        return shape;
    }

    private static GradientDrawable gradient(int top, int bottom) {
        return new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, new int[]{top, bottom});
    }

    private Drawable accentEdge(Drawable base, int gravity, int color, int thickness) {
        LayerDrawable accent = new LayerDrawable(new Drawable[]{base, new ColorDrawable(color)});
        accent.setLayerGravity(1, gravity);
        if (gravity == Gravity.TOP) accent.setLayerHeight(1, dp(thickness));
        else accent.setLayerWidth(1, dp(thickness));
        return accent;
    }
}
