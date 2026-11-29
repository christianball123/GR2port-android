// SPDX-FileCopyrightText: 2026 GR2port contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.app.Presentation;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.StateListDrawable;
import android.graphics.fonts.Font;
import android.graphics.fonts.FontFamily;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.text.TextPaint;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Display;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ImageView;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.ProgressBar;
import android.content.res.ColorStateList;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.JSONArray;
import org.json.JSONObject;

final class CompanionPresentation extends Presentation {
    private static final int COMPACT_WIDTH = 388;
    private static final int INK = 0xff100e0d;
    private static final int PAPER = 0xfffff4d6;
    private static final int GOLD = 0xfff1ce7a;
    private static final int MUTED = 0xffc7b69c;
    private static final int PANEL = 0xff242018;
    private static final int EDGE = 0xff9a7840;
    private static final int PINK = 0xffff71a7;
    private static final int TEAL = 0xff78ded6;
    private static final int FOCUS = 0xffa0e2ff;
    private static final int SELECT_GOLD = 0xffdeb169;
    private static final Typeface SYSTEM_TEXT = Typeface.create("sans-serif", Typeface.NORMAL);
    private static final Typeface SYSTEM_BOLD = Typeface.create("sans-serif-medium", Typeface.NORMAL);
    private static final Typeface SYSTEM_HEADING = Typeface.create("sans-serif-black", Typeface.NORMAL);
    private static final String[] UPGRADE_KEYS = {"Combat", "Dodge", "GravityKick", "Grab", "Slider", "SpecialAtk"};
    private static final String[] UPGRADE_NAMES = {
            "Fighting Skill", "Evasion", "Gravity Kick", "Stasis Field", "Gravity Slide", "Special Attacks"};
    private static final int[] UPGRADE_COLORS = {PINK, 0xffffb958, 0xffe594ff, 0xffffb958, PINK, 0xffe594ff};
    private static final String[] SHAPES = {"Circle", "Crescent", "Triangle"};
    private static final int MAP = 3, MENU = 4, CAMERA = 5, HIDE = 6, COLLECTION = 7, ROLL = 8, CAPTURE = 9;
    private static native int nativeState();
    private static native String nativeMetrics();
    private static native String nativeJournal();
    private static native void nativeSetActive(boolean active);
    private static native byte[] nativeTalismanText();
    private static native byte[] nativeMissionText();
    private static native byte[] nativeMapTile(String area);
    private static native byte[][] nativeMenuArt();
    private static native byte[][] nativeMenuFonts();
    private static native boolean nativeAction(int action);
    private static native byte[] nativeTrophies();
    private static native long nativeRequestPreview();
    private static native byte[] nativePreview(long request);

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final Button[] tabs = new Button[4];
    private Button cameraTab, trophiesTab;
    private final Button[] styles = new Button[3];
    private final String[] styleNames = {"Normal", "Lunar", "Jupiter"};
    private LinearLayout root;
    private LinearLayout body;
    private ScrollView scroll;
    private TextView status;
    private final TextView[] metricValues = new TextView[3];
    private final ProgressBar[] metricBars = new ProgressBar[3];
    private TextView gems;
    private TextView cameraStatus;
    private TextView mapStatus;
    private ImageView mapImage;
    private Button mapCapture;
    private final Bitmap[] referenceImages = new Bitmap[4];
    private final String[] referenceNames = {"Map", "Missions", "Talismans", "Power Up"};
    private final String[] referenceMessages = {
            "Open the map, then capture its view here.",
            "Open the game menu and select missions, then capture the view.",
            "Open the game menu and select talismans, then capture the view.",
            "Open the game menu and select upgrades, then capture the view."
    };
    private int journalSection = 1;
    private int requestedReference;
    private long mapRequest;
    private long mapRequestTime;
    private boolean previewLoading;
    private Button cameraButton, hideButton, collectionButton, rollButton, captureButton, mapButton, journalMenuButton;
    private int tab;
    private int gameState = -1;
    private boolean stopped;
    private boolean trophyLoading;
    private JSONArray trophies;
    private String trophyError;
    private long lastTrophyRefresh;
    private JSONObject journal = new JSONObject();
    private String journalPayload = "{}";
    private boolean journalLive;
    private LinearLayout liveJournal;
    private PositionView positionView;
    private TextView areaStatus;
    private TextView mapMission;
    private TextView journalStatus;
    private final ArrayList<float[]> trail = new ArrayList<>();
    private String trailArea = "";
    private String area = "", background = "";
    private float[] currentPosition;
    private float[] backgroundPosition;
    private final LinkedHashMap<String, MapTile> mapTiles = new LinkedHashMap<>(8, .75f, true) {
        @Override protected boolean removeEldestEntry(java.util.Map.Entry<String, MapTile> eldest) {
            return size() > 6;
        }
    };
    private boolean tileLoading;
    private String trackedMission = "";
    private int inventoryPage;
    private int selectedSlot;
    private int selectedUpgrade;
    private boolean equippedOnly;
    private JSONObject skillText, missionText;
    private boolean missionLoading;
    private long missionRetry;
    private boolean skillLoading;
    private long skillRetry;
    private MenuArt menuArt;
    private Typeface menuText = SYSTEM_TEXT, menuBold = SYSTEM_BOLD, menuHeading = SYSTEM_HEADING;
    private boolean artLoading;
    private long artRetry;

    CompanionPresentation(Context context, Display display) {
        super(context, display, android.R.style.Theme_Material_NoActionBar);
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        Window window = getWindow();
        if (window != null) {
            window.setBackgroundDrawable(new ColorDrawable(INK));
            window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE |
                    WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON |
                    WindowManager.LayoutParams.FLAG_FULLSCREEN);
            window.getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
        root = vertical();
        root.setBackground(menuGround());
        root.setPadding(dp(12), dp(6), dp(12), dp(6));
        status = label("Waiting for game", 14, MUTED, false);
        status.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        LinearLayout gauges = horizontal();
        String[] gaugeNames = {"Life", "Gravity", "Special"};
        int[] gaugeColors = {0xffb9db87, TEAL, PINK};
        for (int i = 0; i < gaugeNames.length; i++) {
            LinearLayout gauge = vertical();
            TextView title = label(gaugeNames[i], 13, MUTED, true);
            title.setPadding(0, 0, 0, 0);
            gauge.addView(title);
            metricValues[i] = label("—", 15, PAPER, false);
            metricValues[i].setPadding(0, 0, 0, dp(3));
            gauge.addView(metricValues[i]);
            metricBars[i] = new ProgressBar(getContext(), null, android.R.attr.progressBarStyleHorizontal);
            metricBars[i].setMax(1000);
            metricBars[i].setProgressTintList(ColorStateList.valueOf(gaugeColors[i]));
            metricBars[i].setProgressBackgroundTintList(ColorStateList.valueOf(PANEL));
            gauge.addView(metricBars[i], new LinearLayout.LayoutParams(-1, dp(4)));
            gauges.addView(gauge, weighted());
        }
        LinearLayout wallet = vertical();
        TextView walletTitle = label("Gems", 13, MUTED, true);
        walletTitle.setPadding(0, 0, 0, 0);
        walletTitle.setGravity(Gravity.END);
        wallet.addView(walletTitle);
        gems = label("—", 17, PINK, true);
        gems.setPadding(0, 0, 0, 0);
        gems.setTypeface(menuHeading);
        gems.setGravity(Gravity.END);
        wallet.addView(gems);
        gauges.addView(wallet, weighted());
        root.addView(gauges);
        LinearLayout nav = horizontal();
        boolean compactNav = compactWidth() < COMPACT_WIDTH;
        for (int i = 0; i < referenceNames.length; i++) {
            if (compactNav && i == 2) {
                root.addView(nav);
                nav = horizontal();
            }
            final int index = i;
            tabs[i] = button(referenceNames[i], () -> {
                if (index != 0) journalSection = index;
                showPage(index == 0 ? 0 : 1);
            });
            tabs[i].setTextSize(16);
            nav.addView(tabs[i], weighted());
        }
        root.addView(nav);
        scroll = new ScrollView(getContext());
        scroll.setFillViewport(true);
        scroll.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> {
            if (b - t != oldB - oldT) fitMapToViewport();
        });
        body = vertical();
        body.setPadding(0, dp(3), 0, dp(8));
        scroll.addView(body);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        line(root, 2);
        root.addView(status);
        LinearLayout footer = horizontal();
        for (int i = 0; i < styles.length; i++) {
            final int action = i;
            styles[i] = button(styleNames[i], () -> send(action));
            styles[i].setTextSize(14);
            footer.addView(styles[i], weighted());
        }
        if (compactNav) {
            root.addView(footer);
            footer = horizontal();
        }
        cameraTab = button("Camera", () -> showPage(2));
        trophiesTab = button("Trophies", () -> showPage(3));
        cameraTab.setTextSize(14);
        trophiesTab.setTextSize(14);
        footer.addView(cameraTab, weighted());
        footer.addView(trophiesTab, weighted());
        root.addView(footer);
        setContentView(root);
        showPage(0);
    }

    @Override protected void onStart() {
        super.onStart();
        Window window = getWindow();
        if (window != null) window.setLayout(-1, -1);
        try {
            nativeSetActive(true);
        } catch (UnsatisfiedLinkError unavailable) {
            showStatus("Companion unavailable");
        }
        handler.post(poll);
    }

    @Override protected void onStop() {
        stopped = true;
        try {
            nativeSetActive(false);
        } catch (UnsatisfiedLinkError ignored) { }
        handler.removeCallbacksAndMessages(null);
        worker.shutdownNow();
        super.onStop();
    }

    private final Runnable poll = new Runnable() {
        @Override public void run() {
            if (stopped) return;
            final int previousState = gameState;
            try {
                gameState = nativeState();
                updateJournal(nativeJournal());
                updateMetrics(nativeMetrics());
            } catch (UnsatisfiedLinkError unavailable) {
                gameState = -1;
                updateMetrics(null);
                updateJournal(null);
            }
            if (previousState != gameState) updateState();
            if (tab == 0) updateMap();
            if (tab == 0 || (tab == 1 && journalSection == 1)) loadMissionText();
            if (tab == 1 && journalSection == 2) loadSkillText();
            if (gameState >= 0 && menuArt == null && !artLoading &&
                    android.os.SystemClock.elapsedRealtime() >= artRetry) loadMenuArt();
            pollPreview();
            if (tab == 3 && gameState >= 0 &&
                    android.os.SystemClock.elapsedRealtime() - lastTrophyRefresh > 10000) refreshTrophies();
            handler.postDelayed(this, 250);
        }
    };

    private static final class MenuArt {
        static final int COLORS = 5;
        static final int UPGRADE_OFFSET = 2 + 3 * COLORS;
        static final int RIBBON_OFFSET = UPGRADE_OFFSET + UPGRADE_KEYS.length;
        static final int BACKDROP_OFFSET = RIBBON_OFFSET + 2;
        static final int COMMAND_OFFSET = BACKDROP_OFFSET + 2;
        static final int COUNT = COMMAND_OFFSET + 2;
        final Bitmap[] images;

        MenuArt(byte[][] pngs) {
            images = new Bitmap[pngs.length];
            for (int i = 0; i < pngs.length; i++) {
                byte[] png = pngs[i];
                if (png != null) images[i] = BitmapFactory.decodeByteArray(png, 0, png.length);
            }
        }

        Bitmap chart() { return images[0]; }
        Bitmap pointer() { return images[1]; }
        Bitmap stone(int shape, int color) { return images[2 + shape * COLORS + color]; }
        Bitmap upgrade(int category) { return images[UPGRADE_OFFSET + category]; }
        Bitmap ribbon(boolean selected) { return images[RIBBON_OFFSET + (selected ? 1 : 0)]; }
        Bitmap goldSweep() { return images[BACKDROP_OFFSET]; }
        Bitmap stars() { return images[BACKDROP_OFFSET + 1]; }
        Bitmap command(boolean selected) { return images[COMMAND_OFFSET + (selected ? 1 : 0)]; }
    }

    private void loadMenuArt() {
        artLoading = true;
        worker.execute(() -> {
            MenuArt art = null;
            try {
                byte[][] pngs = nativeMenuArt();
                if (pngs != null && pngs.length == MenuArt.COUNT) {
                    art = new MenuArt(pngs);
                }
            } catch (RuntimeException | UnsatisfiedLinkError ignored) { }
            Typeface[] fonts = loadMenuFonts();
            MenuArt result = art;
            handler.post(() -> {
                if (stopped) return;
                artLoading = false;
                menuArt = result;
                artRetry = android.os.SystemClock.elapsedRealtime() + 30000;
                if (fonts != null) {
                    menuText = fonts[0] != null ? fonts[0] : SYSTEM_TEXT;
                    menuBold = fonts[1] != null ? fonts[1] : SYSTEM_BOLD;
                    menuHeading = fonts[2] != null ? fonts[2] : SYSTEM_HEADING;
                }
                if (menuArt != null) {
                    root.setBackground(new LayerDrawable(new Drawable[]{menuGround(),
                            new MenuBackdrop(menuArt.goldSweep(), menuArt.stars())}));
                }
                refreshMenuStyle(root);
                updateState();
                if (positionView != null) positionView.invalidate();
                if (liveJournal != null && journalSection != 1) renderLiveJournal();
            });
        });
    }

    private static Typeface[] loadMenuFonts() {
        byte[][] assets;
        try {
            assets = nativeMenuFonts();
        } catch (RuntimeException | UnsatisfiedLinkError unavailable) {
            return null;
        }
        if (assets == null || assets.length != 3) return null;
        Typeface[] fonts = new Typeface[assets.length];
        for (int i = 0; i < assets.length; i++) {
            if (assets[i] == null) continue;
            try {
                ByteBuffer buffer = ByteBuffer.allocateDirect(assets[i].length);
                buffer.put(assets[i]).rewind();
                Font font = new Font.Builder(buffer).build();
                FontFamily family = new FontFamily.Builder(font).build();
                fonts[i] = new Typeface.CustomFallbackBuilder(family).setStyle(font.getStyle()).build();
            } catch (IOException | RuntimeException ignored) { }
        }
        return fonts;
    }

    private void refreshMenuStyle(View view) {
        if (view instanceof TextView) {
            TextView text = (TextView) view;
            Typeface previous = text.getTypeface();
            if (previous == SYSTEM_HEADING) text.setTypeface(menuHeading);
            else if (previous == SYSTEM_BOLD) text.setTypeface(menuBold);
            else if (previous == SYSTEM_TEXT) text.setTypeface(menuText);
            view.invalidate();
        } else if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) refreshMenuStyle(group.getChildAt(i));
        }
    }

    private void updateMetrics(String payload) {
        float[] values = null;
        String area = "", background = "";
        backgroundPosition = null;
        if (payload != null) {
            try {
                JSONObject snapshot = new JSONObject(payload);
                area = snapshot.optString("area", "");
                background = snapshot.optString("background", "");
                JSONArray position = snapshot.optJSONArray("backgroundPosition");
                if (position != null && position.length() == 2) {
                    backgroundPosition = new float[]{
                            (float) position.getDouble(0), (float) position.getDouble(1)};
                }
                JSONArray metrics = snapshot.getJSONArray("values");
                if (metrics.length() == 10) {
                    values = new float[10];
                    for (int i = 0; i < 10; i++) values[i] = (float)metrics.getDouble(i);
                }
            } catch (org.json.JSONException invalid) {
                values = null;
                area = "";
                background = "";
            }
        }
        String areaKey = area.isEmpty() ? "" : background + "/" + area;
        if (!areaKey.equals(trailArea)) {
            trailArea = areaKey;
            trail.clear();
        }
        this.area = area;
        this.background = background;
        boolean available = values != null && values.length >= 6;
        float[] current = available ? new float[]{values[0], values[2], values[3]} : new float[]{-1, -1, -1};
        float[] maximum = available ? new float[]{values[1], 100, values[4]} : new float[]{0, 0, 0};
        for (int i = 0; i < metricBars.length; i++) {
            boolean valid = current[i] >= 0 && maximum[i] > 0;
            metricValues[i].setText(valid ? Math.round(current[i]) + " / " + Math.round(maximum[i]) : "—");
            metricValues[i].setContentDescription(valid ? null : "Unavailable");
            metricBars[i].setProgress(valid ? Math.round(1000 * Math.min(1, current[i] / maximum[i])) : 0);
            metricBars[i].setAlpha(valid ? 1f : 0.45f);
        }
        boolean hasGems = available && values[5] >= 0;
        gems.setText(hasGems ? String.format(Locale.US, "%,d", (int)values[5]) : "—");
        gems.setContentDescription(hasGems ? null : "Unavailable");
        currentPosition = available && values[6] == 1 && !trailArea.isEmpty()
                ? new float[]{values[7], values[8], values[9]} : null;
        if (currentPosition != null) {
            float[] last = trail.isEmpty() ? null : trail.get(trail.size() - 1);
            if (last != null && Math.hypot(currentPosition[0] - last[0], currentPosition[2] - last[2]) > 150) {
                trail.clear();
                last = null;
            }
            if (last == null || Math.hypot(currentPosition[0] - last[0], currentPosition[2] - last[2]) >= 1) {
                if (trail.size() == 300) trail.remove(0);
                trail.add(currentPosition);
            }
        }
    }

    private void updateJournal(String payload) {
        boolean live = payload != null && payload.startsWith("1");
        payload = payload == null || payload.length() < 2 ? "{}" : payload.substring(1);
        boolean freshnessChanged = journalLive != live;
        journalLive = live;
        if (payload.equals(journalPayload)) {
            if (freshnessChanged) {
                updateJournalStatus();
                updateMapMission();
            }
            return;
        }
        try {
            journal = new JSONObject(payload);
            journalPayload = payload;
        } catch (org.json.JSONException invalid) {
            journal = new JSONObject();
            journalPayload = "{}";
        }
        if (liveJournal != null) renderLiveJournal();
        updateMapMission();
    }

    private void send(int action) {
        if (gameState < 0) return;
        if (!nativeAction(action)) {
            showStatus("Input unavailable; try again");
            handler.postDelayed(this::updateState, 2500);
        } else {
            gameState |= 16;
            updateState();
        }
    }

    private void showPage(int index) {
        tab = index;
        scroll.scrollTo(0, 0);
        body.removeAllViews();
        liveJournal = null;
        positionView = null;
        areaStatus = null;
        journalStatus = null;
        mapMission = null;
        cameraStatus = null;
        mapStatus = null;
        mapImage = null;
        mapCapture = null;
        journalMenuButton = null;
        cameraButton = hideButton = collectionButton = rollButton = captureButton = mapButton = null;
        switch (tab) {
            case 0:
                boolean shortScreen = getContext().getResources().getConfiguration().screenHeightDp < 376;
                int mapGap = dp(shortScreen ? 2 : 5);
                areaStatus = label("", 17, INK, true);
                areaStatus.setTypeface(menuHeading);
                areaStatus.setGravity(Gravity.CENTER);
                areaStatus.setAccessibilityHeading(true);
                areaStatus.setBackground(surface(PINK, 0, 14));
                LinearLayout.LayoutParams areaHeader = new LinearLayout.LayoutParams(-2, -2);
                areaHeader.gravity = Gravity.CENTER;
                areaHeader.setMargins(dp(10), 0, dp(10), mapGap);
                int titlePadding = dp(shortScreen ? 2 : 4);
                areaStatus.setPadding(dp(12), titlePadding, dp(12), titlePadding);
                areaStatus.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> fitMapToViewport());
                body.addView(areaStatus, areaHeader);
                positionView = new PositionView(getContext());
                body.addView(positionView, new LinearLayout.LayoutParams(-1, dp(170)));
                mapMission = label("", 16, PAPER, false);
                mapMission.setBackground(surface(INK, EDGE, 18));
                int missionPadding = dp(shortScreen ? 4 : 6);
                mapMission.setPadding(dp(12), missionPadding, dp(12), missionPadding);
                LinearLayout.LayoutParams caption = new LinearLayout.LayoutParams(-1, -2);
                caption.setMargins(0, mapGap, 0, 0);
                mapMission.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> fitMapToViewport());
                body.addView(mapMission, caption);
                updateMap();
                updateMapMission();
                renderReference(0);
                break;
            case 1:
                journalStatus = label("", 14, MUTED, false);
                body.addView(journalStatus);
                updateJournalStatus();
                liveJournal = vertical();
                body.addView(liveJournal);
                renderLiveJournal();
                if (journalSection == 1) loadMissionText();
                if (journalSection == 2) loadSkillText();
                journalMenuButton = row("Open game menu", () -> send(MENU));
                break;
            case 2:
                heading("Camera");
                cameraStatus = label("", 17, PAPER, false);
                body.addView(cameraStatus);
                cameraButton = row("Camera", () -> send(CAMERA));
                hideButton = row("Hide viewfinder UI", () -> send(HIDE));
                LinearLayout photoRow = horizontal();
                collectionButton = button("Collection", () -> send(COLLECTION));
                rollButton = button("Picture roll", () -> send(ROLL));
                photoRow.addView(collectionButton, weighted());
                photoRow.addView(rollButton, weighted());
                body.addView(photoRow);
                captureButton = row("Save screenshot", () -> send(CAPTURE));
                break;
            case 3:
                renderTrophies();
                refreshTrophies();
                break;
        }
        updateState();
    }

    private void fitMapToViewport() {
        if (positionView == null || mapMission == null || scroll.getHeight() == 0) return;
        LinearLayout.LayoutParams header = (LinearLayout.LayoutParams) areaStatus.getLayoutParams();
        LinearLayout.LayoutParams caption = (LinearLayout.LayoutParams) mapMission.getLayoutParams();
        int reserved = areaStatus.getHeight() + mapMission.getHeight() +
                body.getPaddingTop() + body.getPaddingBottom() + header.bottomMargin + caption.topMargin;
        int height = Math.max(dp(100), Math.min(dp(330), scroll.getHeight() - reserved));
        ViewGroup.LayoutParams params = positionView.getLayoutParams();
        if (params.height != height) {
            params.height = height;
            positionView.setLayoutParams(params);
        }
    }

    private String number(JSONObject source, String key) {
        return source != null && source.has(key) ? String.format(Locale.US, "%,d", source.optInt(key)) : "Unavailable";
    }

    private void journalEntry(String title, String detail) {
        journalEntry(title, detail, false, null, null);
    }

    private void journalEntry(String title, String detail, boolean selected, String actionLabel, Runnable action) {
        LinearLayout entry = horizontal();
        entry.setGravity(Gravity.CENTER_VERTICAL);
        entry.setBackground(surface(INK, selected ? FOCUS : EDGE, 20, selected ? 2 : 1));
        entry.setPadding(dp(14), dp(1), dp(5), dp(1));
        LinearLayout text = vertical();
        text.addView(label(title, 17, PAPER, true));
        text.addView(label(detail, 14, GOLD, false));
        entry.addView(text, new LinearLayout.LayoutParams(0, -2, 1));
        if (action != null) {
            Button actionButton = button(actionLabel, action);
            actionButton.setTextSize(14);
            actionButton.setContentDescription(actionLabel + " " + title);
            entry.addView(actionButton, new LinearLayout.LayoutParams(-2, -2));
        }
        LinearLayout.LayoutParams space = new LinearLayout.LayoutParams(-1, -2);
        space.setMargins(0, dp(2), 0, dp(3));
        liveJournal.addView(entry, space);
    }

    private static final java.util.regex.Pattern MISSION_CODE =
            java.util.regex.Pattern.compile("^(eps|ep|sm|cm|dm)([0-9]+).*$");

    private String missionLabel(String code) {
        if (code.isEmpty() || code.equalsIgnoreCase("None")) return "No active mission";
        if (code.matches("ft\\d+.*")) return "Free roam";
        java.util.regex.Matcher m = MISSION_CODE.matcher(code);
        if (!m.matches()) return code;
        String kind;
        switch (m.group(1)) {
            case "ep": kind = "Episode"; break;
            case "eps": kind = "Episode stage"; break;
            case "sm": kind = "Side mission"; break;
            case "cm": kind = "Challenge mission"; break;
            default: kind = "Mission"; break;
        }
        String group = m.group(1) + m.group(2);
        String title = missionText == null ? "" : missionText.optString(group, "");
        if (title.isEmpty() && missionText != null && group.startsWith("eps")) {
            title = missionText.optString("ep" + m.group(2), "");
        }
        return kind + " " + m.group(2) + (title.isEmpty() ? "" : " · " + title);
    }

    private void updateJournalStatus() {
        if (journalStatus == null) return;
        String message = journal.length() == 0 ? "Waiting for save data" :
                journalLive ? "" : "Showing last recorded progress";
        if (!message.contentEquals(journalStatus.getText())) journalStatus.setText(message);
        journalStatus.setVisibility(message.isEmpty() ? View.GONE : View.VISIBLE);
    }

    private void updateMapMission() {
        if (mapMission == null) return;
        if (!journal.has("CurrentMissionName")) {
            mapMission.setText("Waiting for mission data");
            return;
        }
        String mission = trackedMission.isEmpty() ? journal.optString("CurrentMissionName") : trackedMission;
        String state = trackedMission.isEmpty() ? "Current mission" : "Tracked mission";
        if (!journalLive) state = "Last recorded mission";
        SpannableString caption = new SpannableString(state + "\n" + missionLabel(mission));
        caption.setSpan(new ForegroundColorSpan(GOLD), 0, state.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        mapMission.setText(caption);
    }

    private void trackMission(String mission) {
        trackedMission = mission;
        renderLiveJournal();
    }

    private void loadMissionText() {
        if (stopped || gameState < 0 || missionLoading || missionText != null ||
                android.os.SystemClock.elapsedRealtime() < missionRetry) return;
        missionLoading = true;
        worker.execute(() -> {
            JSONObject data = null;
            try {
                byte[] bytes = nativeMissionText();
                if (bytes != null) data = new JSONObject(new String(bytes, StandardCharsets.UTF_8));
            } catch (Exception | UnsatisfiedLinkError ignored) { }
            final JSONObject result = data;
            handler.post(() -> {
                if (stopped) return;
                missionLoading = false;
                missionText = result;
                missionRetry = android.os.SystemClock.elapsedRealtime() + 30000;
                if (liveJournal != null && journalSection == 1) renderLiveJournal();
                updateMapMission();
                updateMap();
            });
        });
    }

    private void loadSkillText() {
        if (stopped || gameState < 0 || skillLoading || skillText != null ||
                android.os.SystemClock.elapsedRealtime() < skillRetry) return;
        skillLoading = true;
        worker.execute(() -> {
            JSONObject data = null;
            try {
                byte[] bytes = nativeTalismanText();
                if (bytes != null) data = new JSONObject(new String(bytes, StandardCharsets.UTF_8));
            } catch (Exception | UnsatisfiedLinkError ignored) { }
            final JSONObject result = data;
            handler.post(() -> {
                if (stopped) return;
                skillLoading = false;
                skillText = result;
                skillRetry = android.os.SystemClock.elapsedRealtime() + 30000;
                if (liveJournal != null && journalSection == 2) renderLiveJournal();
            });
        });
    }

    private static final class MapTile {
        final Bitmap image;
        final float left, right, bottom, top;

        MapTile(Bitmap image, ByteBuffer bounds) {
            this.image = image;
            left = bounds.getFloat();
            right = bounds.getFloat();
            bottom = bounds.getFloat();
            top = bounds.getFloat();
        }

        float u(float x) { return (x / 59f - left) / (right - left); }
        float v(float z) { return (z / 59f + top) / (top - bottom); }
    }

    private void updateMap() {
        if (positionView == null) return;
        MapTile tile = mapTiles.get(area);
        boolean useBackground = false;
        String pending = "";
        if (!area.isEmpty() && !mapTiles.containsKey(area)) {
            pending = area;
        } else if (tile == null && backgroundPosition != null && !background.equals(area)) {
            tile = mapTiles.get(background);
            useBackground = tile != null;
            if (!background.isEmpty() && !mapTiles.containsKey(background)) pending = background;
        }
        if (!pending.isEmpty() && !tileLoading && !stopped && gameState >= 0) loadTile(pending);
        String message = area.isEmpty() ? "Waiting for Kat’s location" :
                (tile != null ? areaName(useBackground ? background : area) :
                        pending.isEmpty() ? "Local flight trail" : "Loading area map");
        if (!message.contentEquals(areaStatus.getText())) areaStatus.setText(message);
        positionView.tile = tile;
        positionView.useBackground = useBackground;
        positionView.invalidate();
    }

    private String areaName(String code) {
        String region = code.split("_", 2)[0];
        String name = missionText == null ? "" : missionText.optString("area." + region);
        return name.isEmpty() ? "Current area" : name;
    }

    private void loadTile(String name) {
        tileLoading = true;
        worker.execute(() -> {
            MapTile tile = null;
            try {
                byte[] bytes = nativeMapTile(name);
                int header = 4 * Float.BYTES;
                if (bytes != null && bytes.length > header) {
                    Bitmap bitmap = BitmapFactory.decodeByteArray(bytes, header, bytes.length - header);
                    if (bitmap != null) {
                        tile = new MapTile(bitmap, ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN));
                    }
                }
            } catch (Exception | UnsatisfiedLinkError ignored) { }
            final MapTile result = tile;
            handler.post(() -> {
                if (stopped) return;
                tileLoading = false;
                mapTiles.put(name, result);
                updateMap();
            });
        });
    }

    private void renderLiveJournal() {
        liveJournal.removeAllViews();
        updateJournalStatus();
        if (journal.length() == 0) return;
        switch (journalSection) {
            case 1:
                String current = journal.optString("CurrentMissionName", "");
                journalEntry("Current mission", journal.has("CurrentMissionName") ? missionLabel(current) : "Awaiting mission data",
                        trackedMission.isEmpty() && journal.has("CurrentMissionName"), null, null);
                JSONObject active = journal.optJSONObject("activeMissionProgress");
                if (active != null) {
                    journalEntry("Recorded stages", missionProgress(active));
                }
                String checkpoint = journal.optString("EventCheckPoint", "");
                if (!checkpoint.isEmpty() && !checkpoint.equalsIgnoreCase("None")) journalEntry("Checkpoint", checkpoint);
                String replay = journal.optString("MissionReplay", "");
                if (!replay.isEmpty() && !replay.equalsIgnoreCase("None")) journalEntry("Mission replay", missionLabel(replay));
                if (journal.optInt("ClearEpisodeNum") > 0) {
                    journalEntry("Story progress", "Cleared through episode " + number(journal, "ClearEpisodeNum"));
                }
                String ready = journal.optString("ReadyMissionName", "");
                if (!ready.isEmpty() && !ready.equalsIgnoreCase("None") && !ready.equals(current)) {
                    journalEntry("Ready mission", missionLabel(ready), false, "Track",
                            ready.equals(trackedMission) ? null : () -> trackMission(ready));
                }
                JSONArray flags = journal.optJSONArray("missionFlags");
                if (!trackedMission.isEmpty()) {
                    String progress = "";
                    if (flags != null) {
                        for (int i = 0; i < flags.length(); i++) {
                            JSONObject group = flags.optJSONObject(i);
                            if (group != null && trackedMission.equals(group.optString("id"))) {
                                progress = " · " + missionProgress(group);
                                break;
                            }
                        }
                    }
                    journalEntry("Tracked mission", missionLabel(trackedMission) + progress,
                            true, "Follow current", () -> trackMission(""));
                }
                if (flags != null) {
                    for (int i = 0; i < flags.length(); i++) {
                        JSONObject group = flags.optJSONObject(i);
                        if (group == null || group.optInt("marked") <= 0) continue;
                        String id = group.optString("id");
                        if (id.equals(trackedMission) || (active != null && id.equals(active.optString("id")))) continue;
                        journalEntry(missionLabel(id), missionProgress(group), false, "Track", () -> trackMission(id));
                    }
                }
                break;
            case 2:
                renderInventory();
                break;
            case 3:
                renderUpgrades();
                break;
        }
    }

    private String missionProgress(JSONObject mission) {
        return number(mission, "marked") + " / " + number(mission, "total") + " stages recorded";
    }

    private String talismanName(JSONObject item) {
        JSONObject names = skillText == null ? null : skillText.optJSONObject("names");
        String name = names == null ? "" : names.optString(Integer.toString(item.optInt("nameId")), "");
        return name.isEmpty() ? String.format(Locale.US, "Talisman %03d", item.optInt("slot")) : name;
    }

    private JSONObject talismanSkill(int id) {
        JSONObject skills = skillText == null ? null : skillText.optJSONObject("skills");
        return skills == null ? null : skills.optJSONObject(Integer.toString(id));
    }

    private void renderInventory() {
        JSONArray items = journal.optJSONArray("talismans");
        JSONArray equipped = journal.optJSONArray("equipped");
        if (equipped != null) {
            LinearLayout slots = horizontal();
            for (int i = 0; i < SHAPES.length; i++) {
                int slot = equipped.optInt(i, -1);
                String name = slot < 0 ? "Unavailable" : slot == 0 ? "Empty" : String.format(Locale.US, "Talisman %03d", slot);
                int color = 0;
                if (items != null && slot > 0) {
                    for (int j = 0; j < items.length(); j++) {
                        JSONObject item = items.optJSONObject(j);
                        if (item != null && item.optInt("slot") == slot) {
                            name = talismanName(item);
                            color = stoneColor(item);
                            break;
                        }
                    }
                }
                LinearLayout socket = horizontal();
                socket.setGravity(Gravity.CENTER_VERTICAL);
                socket.setBackground(surface(PANEL, EDGE, 8));
                socket.setPadding(dp(5), dp(4), dp(5), dp(4));
                socket.setMinimumHeight(dp(54));
                Bitmap icon = slot > 0 && menuArt != null ? menuArt.stone(i, color) : null;
                if (icon != null) {
                    ImageView stone = new ImageView(getContext());
                    stone.setImageBitmap(icon);
                    socket.addView(stone, new LinearLayout.LayoutParams(dp(28), dp(28)));
                }
                LinearLayout socketText = vertical();
                TextView shapeLabel = label(SHAPES[i], 13, GOLD, true);
                shapeLabel.setGravity(Gravity.CENTER);
                shapeLabel.setPadding(0, 0, 0, 0);
                socketText.addView(shapeLabel);
                TextView itemName = label(name, 14, PAPER, false);
                itemName.setGravity(Gravity.CENTER);
                itemName.setPadding(0, 0, 0, 0);
                itemName.setMaxLines(2);
                itemName.setEllipsize(TextUtils.TruncateAt.END);
                socketText.addView(itemName);
                socket.addView(socketText, new LinearLayout.LayoutParams(0, -2, 1));
                slots.addView(socket, weighted());
            }
            liveJournal.addView(slots);
        }
        if (items == null) {
            liveJournal.addView(label("Awaiting inventory data", 15, MUTED, false));
            return;
        }
        ArrayList<JSONObject> shown = new ArrayList<>();
        for (int i = 0; i < items.length(); i++) {
            JSONObject item = items.optJSONObject(i);
            if (item != null && (!equippedOnly || item.optBoolean("equipped"))) shown.add(item);
        }
        LinearLayout filters = horizontal();
        for (int i = 0; i < 2; i++) {
            final boolean filter = i == 1;
            Button choice = button(filter ? "Equipped" : "All · " + items.length(), () -> {
                equippedOnly = filter;
                inventoryPage = 0;
                renderLiveJournal();
            });
            styleButton(choice, equippedOnly == filter);
            filters.addView(choice, weighted());
        }
        liveJournal.addView(filters);
        float width = compactWidth();
        boolean wide = width >= COMPACT_WIDTH;
        final int columns = width < 275 || (wide && width < 456) ? 3 : 4;
        final int perPage = columns * 3;
        int pages = Math.max(1, (shown.size() + perPage - 1) / perPage);
        inventoryPage = Math.min(inventoryPage, pages - 1);
        if (shown.isEmpty()) {
            liveJournal.addView(label(equippedOnly ? "No equipped talismans" : "No talismans", 15, MUTED, false));
            return;
        }
        int start = inventoryPage * perPage;
        int end = Math.min(shown.size(), start + perPage);
        JSONObject selected = shown.get(start);
        for (int i = start; i < end; i++) {
            if (shown.get(i).optInt("slot") == selectedSlot) selected = shown.get(i);
        }
        selectedSlot = selected.optInt("slot");
        LinearLayout inventory = wide ? horizontal() : vertical();
        LinearLayout grid = vertical();
        for (int i = start; i < end; i += columns) {
            LinearLayout row = horizontal();
            for (int col = 0; col < columns; col++) {
                if (i + col >= end) {
                    row.addView(new View(getContext()), weighted());
                    continue;
                }
                JSONObject item = shown.get(i + col);
                int slot = item.optInt("slot");
                int shape = Math.max(0, Math.min(2, item.optInt("shape") - 1));
                Bitmap stone = menuArt == null ? null : menuArt.stone(shape, stoneColor(item));
                String id = String.format(Locale.US, "%03d", slot);
                String text = stone == null ? SHAPES[shape] + "\n" + id : id;
                Button cell = button(text, () -> {
                    selectedSlot = slot;
                    renderLiveJournal();
                });
                cell.setTextSize(13);
                cell.setContentDescription(talismanName(item) + ", slot " + slot +
                        (item.optBoolean("equipped") ? ", equipped" : "") +
                        (item.optBoolean("protected") ? ", protected" : ""));
                if (stone != null) setButtonArt(cell, new Badge(stone, 0), 34);
                styleTile(cell, slot == selectedSlot, 6);
                cell.setPadding(dp(6), dp(7), dp(6), dp(7));
                row.addView(cell, weighted());
            }
            grid.addView(row);
        }
        if (pages > 1) {
            LinearLayout nav = horizontal();
            Button prev = button("‹", () -> { inventoryPage--; renderLiveJournal(); });
            prev.setContentDescription("Previous inventory page");
            prev.setTextSize(20);
            prev.setEnabled(inventoryPage > 0);
            nav.addView(prev, weighted());
            TextView page = label((inventoryPage + 1) + " / " + pages, 14, PAPER, true);
            page.setGravity(Gravity.CENTER);
            nav.addView(page, weighted());
            Button next = button("›", () -> { inventoryPage++; renderLiveJournal(); });
            next.setContentDescription("Next inventory page");
            next.setTextSize(20);
            next.setEnabled(inventoryPage + 1 < pages);
            nav.addView(next, weighted());
            grid.addView(nav);
        }
        LinearLayout detail = inventoryDetail(selected);
        inventory.addView(grid, wide ? weighted() : new LinearLayout.LayoutParams(-1, -2));
        inventory.addView(detail, wide ? weighted() : new LinearLayout.LayoutParams(-1, -2));
        liveJournal.addView(inventory);
    }

    private int stoneColor(JSONObject item) {
        return Math.max(0, Math.min(MenuArt.COLORS - 1, item.optInt("color")));
    }

    private LinearLayout inventoryDetail(JSONObject item) {
        LinearLayout detail = vertical();
        detail.setBackground(surface(INK, EDGE, 7));
        detail.setPadding(dp(10), dp(8), dp(10), dp(8));
        TextView name = label(talismanName(item), 15, INK, true);
        name.setBackground(surface(GOLD, GOLD, 9));
        name.setPadding(dp(9), dp(4), dp(9), dp(4));
        detail.addView(name);
        String state = item.optBoolean("equipped") ? "Equipped" : "In inventory";
        if (item.optBoolean("protected")) state += " · Protected";
        detail.addView(label(state, 14, GOLD, false));
        JSONArray skills = item.optJSONArray("skills");
        boolean hasSkill = false;
        if (skills != null) for (int i = 0; i < skills.length(); i++) {
            int skill = skills.optInt(i);
            if (skill == 0) continue;
            hasSkill = true;
            JSONObject text = talismanSkill(skill);
            detail.addView(label(text == null ? "Skill " + skill : text.optString("name", "Skill " + skill),
                    14, PAPER, true));
            if (text != null && !text.optString("detail").isEmpty()) {
                detail.addView(label(text.optString("detail").replace('\n', ' '), 14, MUTED, false));
            }
        }
        if (!hasSkill) detail.addView(label("No skill recorded", 14, MUTED, false));
        return detail;
    }

    private void renderUpgrades() {
        JSONObject upgrades = journal.optJSONObject("upgrades");
        if (upgrades == null) {
            liveJournal.addView(label("Awaiting upgrade data", 15, MUTED, false));
            return;
        }
        TextView summary = label("Base level " + number(journal, "Level"), 15, GOLD, true);
        summary.setGravity(Gravity.CENTER);
        liveJournal.addView(summary);
        int columns = compactWidth() < 330 ? 2 : 3;
        for (int i = 0; i < UPGRADE_KEYS.length; i += columns) {
            LinearLayout row = horizontal();
            for (int col = 0; col < columns; col++) {
                int category = i + col;
                JSONObject upgrade = upgrades.optJSONObject(UPGRADE_KEYS[category]);
                String level = upgrade == null || !upgrade.has("level") ? "Unavailable" :
                        "Lv. " + number(upgrade, "level") +
                        (upgrade.has("cap") ? " / " + number(upgrade, "cap") : "");
                Button choice = button(UPGRADE_NAMES[category] + "\n" + level, () -> {
                    selectedUpgrade = category;
                    renderLiveJournal();
                });
                choice.setTextSize(14);
                boolean selected = selectedUpgrade == category;
                Bitmap art = menuArt == null ? null : menuArt.upgrade(category);
                if (art != null) {
                    setTileColors(choice, selected, 0, 0, 8, selected ? GOLD : PAPER);
                    setButtonArt(choice, new Badge(art, UPGRADE_COLORS[category], selected), 44);
                    choice.setPadding(dp(6), dp(2), dp(6), dp(2));
                } else {
                    styleTile(choice, selected, 8);
                }
                row.addView(choice, weighted());
            }
            liveJournal.addView(row);
        }
        JSONObject current = upgrades.optJSONObject(UPGRADE_KEYS[selectedUpgrade]);
        if (current == null || !current.has("level") || !current.has("cap")) return;
        int level = current.optInt("level"), cap = current.optInt("cap");
        if (cap > 0) {
            liveJournal.addView(new UpgradePath(getContext(), level, cap),
                    new LinearLayout.LayoutParams(-1, dp(30)));
        }
    }

    private final class UpgradePath extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final int level, cap;

        UpgradePath(Context context, int level, int cap) {
            super(context);
            this.level = level;
            this.cap = cap;
            setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        }

        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            int nodes = Math.min(cap, 14) + 1;
            float start = dp(18), step = (getWidth() - 2 * start) / (nodes - 1);
            float y = getHeight() / 2f;
            float lastX = start, lastY = y + dp(7);
            for (int i = 0; i < nodes; i++) {
                float x = start + step * i;
                float nodeY = y + dp(i % 2 == 0 ? 7 : -7);
                paint.setColor(i * cap <= level * (nodes - 1) ? GOLD : EDGE);
                paint.setStrokeWidth(dp(2));
                if (i > 0) canvas.drawLine(lastX, lastY, x, nodeY, paint);
                canvas.drawCircle(x, nodeY, dp(4), paint);
                lastX = x;
                lastY = nodeY;
            }
        }
    }

    private final class PositionView extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        private final TextPaint chartText = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        private final RectF mapRect = new RectF();
        private final RectF adornment = new RectF();
        private final Path path = new Path();
        private MapTile tile;
        private boolean useBackground;
        private boolean outside;

        PositionView(Context context) {
            super(context);
            setContentDescription("Live map showing Kat’s position");
        }

        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            float w = getWidth(), h = getHeight();
            if (menuArt != null && menuArt.chart() != null) {
                adornment.set(0, 0, w, h);
                canvas.drawBitmap(menuArt.chart(), null, adornment, paint);
            } else {
                canvas.drawColor(INK);
            }
            outside = false;
            float[] current = currentPosition;
            if (tile != null) {
                drawTile(canvas, w, h, current);
            } else {
                drawTrail(canvas, w, h, current);
            }
            if (current != null) {
                String elevation = String.format(Locale.US, "Elevation %.0f", current[1]);
                chartLabel(canvas, outside ? elevation + "  ·  Outside mapped area" : elevation,
                        w / 2, h - dp(10));
            }
        }

        private void drawTile(Canvas canvas, float w, float h, float[] current) {
            float scale = Math.min((w - dp(24)) / tile.image.getWidth(),
                    (h - dp(34)) / tile.image.getHeight());
            if (scale <= 0) return;
            float halfWidth = tile.image.getWidth() * scale / 2;
            float halfHeight = tile.image.getHeight() * scale / 2;
            mapRect.set(w / 2 - halfWidth, h / 2 - halfHeight - dp(4),
                    w / 2 + halfWidth, h / 2 + halfHeight - dp(4));
            canvas.drawBitmap(tile.image, null, mapRect, paint);
            if (current == null) return;

            float u = tile.u(useBackground ? backgroundPosition[0] : current[0]);
            float v = tile.v(useBackground ? backgroundPosition[1] : current[2]);
            if (!useBackground && !trail.isEmpty()) {
                canvas.save();
                canvas.clipRect(mapRect);
                path.rewind();
                for (int i = 0; i < trail.size(); i++) {
                    float[] point = trail.get(i);
                    float x = mapRect.left + tile.u(point[0]) * mapRect.width();
                    float y = mapRect.top + tile.v(point[2]) * mapRect.height();
                    if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
                }
                path.lineTo(mapRect.left + u * mapRect.width(), mapRect.top + v * mapRect.height());
                drawPath(canvas, INK, 4);
                drawPath(canvas, GOLD, 2);
                canvas.restore();
            }
            float x = mapRect.left + Math.max(0, Math.min(1, u)) * mapRect.width();
            float y = mapRect.top + Math.max(0, Math.min(1, v)) * mapRect.height();
            drawPlayer(canvas, x, y, current);
            outside = u < 0 || u > 1 || v < 0 || v > 1;
        }

        private void drawTrail(Canvas canvas, float w, float h, float[] current) {
            if (current == null) {
                chartLabel(canvas, "Awaiting player position", w / 2, h / 2);
                return;
            }
            float radius = 50;
            for (float[] point : trail) radius = Math.max(radius, Math.max(Math.abs(point[0] - current[0]), Math.abs(point[2] - current[2])));
            float scale = Math.min(w, h) * .42f / radius;
            path.rewind();
            boolean first = true;
            for (float[] point : trail) {
                float x = w / 2 + (point[0] - current[0]) * scale;
                float y = h / 2 + (point[2] - current[2]) * scale;
                if (first) path.moveTo(x, y); else path.lineTo(x, y);
                first = false;
            }
            if (!first) path.lineTo(w / 2, h / 2);
            drawPath(canvas, GOLD, 2);
            drawPlayer(canvas, w / 2, h / 2, current);
            chartLabel(canvas, String.format(Locale.US, "X %.0f  /  Z %.0f", current[0], current[2]),
                    w / 2, dp(23));
        }

        private void drawPath(Canvas canvas, int color, int width) {
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(dp(width));
            paint.setColor(color);
            canvas.drawPath(path, paint);
            paint.setStyle(Paint.Style.FILL);
        }

        private void chartLabel(Canvas canvas, String text, float center, float y) {
            if (center < dp(15)) return;
            chartText.setTextSize(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 14,
                    getResources().getDisplayMetrics()));
            chartText.setTypeface(menuText);
            chartText.setTextAlign(Paint.Align.CENTER);
            y = Math.max(dp(2) - chartText.ascent(), Math.min(y, getHeight() - chartText.descent() - dp(2)));
            String caption = TextUtils.ellipsize(text, chartText, 2 * center - dp(24),
                    TextUtils.TruncateAt.END).toString();
            float half = chartText.measureText(caption) / 2 + dp(9);
            adornment.set(center - half, y + chartText.ascent() - dp(2),
                    center + half, y + chartText.descent() + dp(2));
            paint.setColor(INK);
            canvas.drawRoundRect(adornment, dp(9), dp(9), paint);
            paint.setColor(EDGE);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(dp(1));
            canvas.drawRoundRect(adornment, dp(9), dp(9), paint);
            paint.setStyle(Paint.Style.FILL);
            chartText.setColor(GOLD);
            canvas.drawText(caption, center, y, chartText);
        }

        private void drawPlayer(Canvas canvas, float x, float y, float[] current) {
            paint.setColor(0xff1b504f);
            canvas.drawCircle(x, y, dp(16), paint);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(dp(2));
            paint.setColor(TEAL);
            canvas.drawCircle(x, y, dp(15), paint);
            paint.setStyle(Paint.Style.FILL);
            Bitmap pointer = menuArt == null ? null : menuArt.pointer();
            if (pointer == null || useBackground || trail.size() < 2) {
                paint.setColor(PAPER);
                canvas.drawCircle(x, y, dp(5), paint);
                return;
            }
            float[] previous = trail.get(trail.size() - 2);
            float angle = (float) Math.toDegrees(Math.atan2(current[0] - previous[0], previous[2] - current[2]));
            canvas.save();
            canvas.rotate(angle, x, y);
            adornment.set(x - dp(19), y - dp(19), x + dp(19), y + dp(19));
            canvas.drawBitmap(pointer, null, adornment, paint);
            canvas.restore();
        }
    }

    private void renderReference(int reference) {
        mapImage = new ImageView(getContext());
        mapImage.setAdjustViewBounds(true);
        mapImage.setScaleType(ImageView.ScaleType.FIT_CENTER);
        mapImage.setContentDescription("Captured " + referenceNames[reference] + " view");
        Bitmap bitmap = referenceImages[reference];
        if (bitmap != null) mapImage.setImageBitmap(bitmap);
        body.addView(mapImage, new LinearLayout.LayoutParams(-1, bitmap == null ? 0 : -2));
        LinearLayout controls = horizontal();
        mapButton = button(reference == 0 ? "Open map" : "Open game menu",
                () -> send(reference == 0 ? MAP : MENU));
        mapCapture = button("Capture view", () -> captureReference(reference));
        controls.addView(mapButton, weighted());
        controls.addView(mapCapture, weighted());
        body.addView(controls);
        mapStatus = label(referenceMessages[reference], 13, MUTED, false);
        body.addView(mapStatus);
    }

    private void captureReference(int reference) {
        if (gameState < 0 || mapRequest != 0) return;
        mapRequest = nativeRequestPreview();
        if (mapRequest == 0) return;
        requestedReference = reference;
        mapRequestTime = android.os.SystemClock.elapsedRealtime();
        referenceMessages[reference] = "Capturing game view...";
        if (mapStatus != null) mapStatus.setText(referenceMessages[reference]);
        updateState();
    }

    private boolean showingReference(int reference) {
        return (tab == 0 && reference == 0) || (tab == 1 && journalSection == reference);
    }

    private void pollPreview() {
        if (mapRequest == 0 || previewLoading || stopped) return;
        if (android.os.SystemClock.elapsedRealtime() - mapRequestTime > 8000) {
            mapRequest = 0;
            referenceMessages[requestedReference] = "No frame received. Open the game view and try again.";
            if (showingReference(requestedReference) && mapStatus != null)
                mapStatus.setText(referenceMessages[requestedReference]);
            updateState();
            return;
        }
        final long request = mapRequest;
        previewLoading = true;
        worker.execute(() -> {
            Bitmap bitmap = null;
            try {
                byte[] data = nativePreview(request);
                if (data != null) bitmap = BitmapFactory.decodeByteArray(data, 0, data.length);
            } catch (Exception | UnsatisfiedLinkError ignored) {
                // The next poll retries until the request times out.
            }
            final Bitmap result = bitmap;
            handler.post(() -> {
                previewLoading = false;
                if (stopped || request != mapRequest) return;
                if (result == null) return;
                mapRequest = 0;
                referenceImages[requestedReference] = result;
                referenceMessages[requestedReference] = "Saved view. Capture again to refresh.";
                if (showingReference(requestedReference)) showPage(tab);
                else updateState();
            });
        });
    }

    private void refreshTrophies() {
        if (trophyLoading || gameState < 0 || stopped) return;
        trophyLoading = true;
        lastTrophyRefresh = android.os.SystemClock.elapsedRealtime();
        worker.execute(() -> {
            JSONArray data = null;
            String error = null;
            try {
                byte[] bytes = nativeTrophies();
                if (bytes != null) data = new JSONArray(new String(bytes, StandardCharsets.UTF_8));
                else error = "Trophy records unavailable";
            } catch (Exception | UnsatisfiedLinkError failure) {
                error = "Trophy records unavailable";
            }
            final JSONArray result = data;
            final String message = error;
            handler.post(() -> {
                if (stopped) return;
                trophyLoading = false;
                trophies = result;
                trophyError = message;
                if (tab == 3) {
                    body.removeAllViews();
                    renderTrophies();
                }
            });
        });
    }

    private void renderTrophies() {
        heading("Trophies");
        if (trophies == null || trophies.length() == 0) {
            body.addView(label(trophyError != null ? trophyError :
                    (gameState < 0 ? "Waiting for game" : "No trophy records available"), 17, MUTED, false));
            return;
        }
        int earned = 0;
        for (int i = 0; i < trophies.length(); i++) {
            JSONObject item = trophies.optJSONObject(i);
            if (item != null && item.optBoolean("earned")) earned++;
        }
        body.addView(label(earned + " / " + trophies.length() + " earned", 16, GOLD, true));
        for (int i = 0; i < trophies.length(); i++) {
            JSONObject item = trophies.optJSONObject(i);
            if (item == null) continue;
            line(body, 6);
            boolean unlocked = item.optBoolean("earned");
            String grade = item.optString("grade");
            String metal = grade.equals("P") ? "Platinum" : grade.equals("G") ? "Gold" :
                    grade.equals("S") ? "Silver" : "Bronze";
            body.addView(label(item.optString("name"), 17, unlocked ? PAPER : MUTED, true));
            body.addView(label(metal + "  ·  " + (unlocked ? "Earned" : "Locked"), 14, GOLD, false));
            String detail = item.optString("detail");
            if (!detail.isEmpty()) body.addView(label(detail, 14, MUTED, false));
        }
    }

    private void showStatus(String message) {
        if (!message.contentEquals(status.getText())) status.setText(message);
        status.setVisibility(message.isEmpty() ? View.GONE : View.VISIBLE);
    }

    private void updateState() {
        boolean ready = gameState >= 0;
        boolean camera = ready && (gameState & 4) != 0;
        boolean busy = ready && (gameState & 16) != 0;
        int style = ready ? gameState & 3 : -1;
        showStatus(!ready ? "Waiting for game" : camera && tab != 2 ? "Camera active" : "");
        for (int i = 0; i < styles.length; i++) {
            styleButton(styles[i], style == i);
            styles[i].setEnabled(ready && !camera && !busy && style != i);
        }
        int page = tab == 1 ? journalSection : tab == 0 ? 0 : -1;
        for (int i = 0; i < tabs.length; i++) stylePrimary(tabs[i], i == page);
        styleButton(cameraTab, tab == 2);
        styleButton(trophiesTab, tab == 3);
        if (mapButton != null) mapButton.setEnabled(ready && !busy && !camera);
        if (journalMenuButton != null) journalMenuButton.setEnabled(ready && !busy && !camera);
        if (mapCapture != null) mapCapture.setEnabled(ready && !busy && mapRequest == 0);
        if (cameraStatus != null) {
            cameraStatus.setText(camera ? "Camera is open" : "Camera is put away");
            cameraButton.setText(camera ? "Camera open" : "Open camera");
            cameraButton.setEnabled(ready && !busy && !camera);
            hideButton.setText(camera && (gameState & 8) != 0 ? "Show viewfinder UI" : "Hide viewfinder UI");
            hideButton.setEnabled(camera && !busy);
            collectionButton.setEnabled(camera && !busy);
            rollButton.setEnabled(camera && !busy);
            captureButton.setEnabled(ready && !busy);
        }
    }

    private int dp(int value) {
        return Math.round(value * getContext().getResources().getDisplayMetrics().density);
    }

    private float compactWidth() {
        var config = getContext().getResources().getConfiguration();
        return config.screenWidthDp / Math.max(config.fontScale, 1f);
    }

    private LinearLayout vertical() {
        LinearLayout layout = new LinearLayout(getContext());
        layout.setOrientation(LinearLayout.VERTICAL);
        return layout;
    }

    private LinearLayout horizontal() {
        LinearLayout layout = new LinearLayout(getContext());
        layout.setOrientation(LinearLayout.HORIZONTAL);
        return layout;
    }

    private LinearLayout.LayoutParams weighted() {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, -2, 1);
        params.setMargins(dp(2), dp(3), dp(2), dp(3));
        return params;
    }

    private TextView label(String text, int size, int color, boolean bold) {
        TextView label = new TextView(getContext());
        label.setText(text);
        label.setTextSize(size);
        label.setTextColor(color);
        label.setTypeface(bold ? menuBold : menuText);
        label.setIncludeFontPadding(false);
        label.setPadding(0, dp(3), 0, dp(3));
        return label;
    }

    private Button button(String text, Runnable action) {
        Button button = new Button(getContext());
        button.setText(text);
        button.setTextSize(15);
        button.setIncludeFontPadding(false);
        button.setLetterSpacing(0);
        button.setAllCaps(false);
        button.setMinHeight(dp(48));
        button.setMinimumHeight(dp(48));
        button.setMinWidth(0);
        button.setMinimumWidth(0);
        button.setPadding(dp(9), dp(6), dp(9), dp(6));
        button.setGravity(Gravity.CENTER);
        button.setTypeface(menuText);
        button.setStateListAnimator(null);
        styleButton(button, false);
        button.setOnClickListener(v -> action.run());
        return button;
    }

    private void styleButton(Button button, boolean selected) {
        styleControl(button, selected, false);
    }

    private void stylePrimary(Button button, boolean selected) {
        styleControl(button, selected, true);
    }

    private void styleControl(Button button, boolean selected, boolean primary) {
        if (button.getBackground() instanceof MenuControl) {
            MenuControl control = (MenuControl) button.getBackground();
            if (control.primary == primary && control.selected == selected) return;
        }
        button.setSelected(selected);
        button.setBackground(new MenuControl(primary, selected));
        button.setPadding(dp(6), dp(10), dp(6), dp(10));
        int foreground = primary || selected ? INK : GOLD;
        button.setTextColor(new ColorStateList(
                new int[][]{new int[]{-android.R.attr.state_enabled}, new int[]{}},
                new int[]{selected ? foreground : MUTED, foreground}));
    }

    private void styleTile(Button button, boolean selected, int radius) {
        setTileColors(button, selected, selected ? 0xff312138 : INK, selected ? FOCUS : EDGE, radius, PAPER);
    }

    private void setTileColors(Button button, boolean selected, int color, int edge,
                               int radius, int textColor) {
        button.setSelected(selected);
        StateListDrawable drawable = new StateListDrawable();
        drawable.addState(new int[]{android.R.attr.state_focused}, surface(color, FOCUS, radius, 2));
        drawable.addState(new int[]{android.R.attr.state_pressed}, surface(color, PAPER, radius, 2));
        drawable.addState(new int[]{}, surface(color, edge, radius, selected ? 2 : 1));
        button.setBackground(drawable);
        button.setPadding(dp(8), dp(7), dp(8), dp(7));
        button.setTextColor(new ColorStateList(
                new int[][]{new int[]{-android.R.attr.state_enabled}, new int[]{}},
                new int[]{selected ? textColor : MUTED, textColor}));
    }

    private GradientDrawable surface(int color, int edge, int radius) {
        return surface(color, edge, radius, 1);
    }

    private GradientDrawable surface(int color, int edge, int radius, int stroke) {
        GradientDrawable material = new GradientDrawable();
        material.setColor(color);
        material.setCornerRadius(dp(radius));
        if (edge != 0) material.setStroke(dp(stroke), edge);
        return material;
    }

    private void setButtonArt(Button button, Drawable drawable, int size) {
        drawable.setBounds(0, 0, dp(size), dp(size));
        button.setCompoundDrawables(null, drawable, null, null);
        button.setCompoundDrawablePadding(dp(3));
    }

    private abstract static class PaintedDrawable extends Drawable {
        final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); }
        @Override public void setColorFilter(android.graphics.ColorFilter filter) { paint.setColorFilter(filter); }
        @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
    }

    private GradientDrawable menuGround() {
        return new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xff1d1224, INK, 0xff17182d});
    }

    private static final class MenuBackdrop extends PaintedDrawable {
        private final Bitmap sweep, stars;
        private final RectF destination = new RectF();

        MenuBackdrop(Bitmap sweep, Bitmap stars) {
            this.sweep = sweep;
            this.stars = stars;
        }

        @Override public void draw(Canvas canvas) {
            var bounds = getBounds();
            if (sweep != null) {
                float width = bounds.width() * .8f;
                float height = width * sweep.getHeight() / sweep.getWidth();
                destination.set(bounds.right - width, bounds.bottom - height, bounds.right, bounds.bottom);
                paint.setAlpha(43);
                canvas.drawBitmap(sweep, null, destination, paint);
            }
            if (stars != null) {
                float height = bounds.height() * .83f;
                float width = height * stars.getWidth() / stars.getHeight();
                float right = bounds.right - bounds.width() * .08f;
                destination.set(right - width, bounds.bottom - height, right, bounds.bottom);
                paint.setAlpha(78);
                canvas.drawBitmap(stars, null, destination, paint);
            }
        }
    }

    private final class MenuControl extends PaintedDrawable {
        private final boolean primary, selected;
        private final RectF face = new RectF();
        private final RectF strip = new RectF();
        private final Rect crop = new Rect();

        MenuControl(boolean primary, boolean selected) {
            this.primary = primary;
            this.selected = selected;
        }

        @Override public boolean isStateful() { return true; }

        @Override protected boolean onStateChange(int[] states) {
            invalidateSelf();
            return true;
        }

        @Override public void draw(Canvas canvas) {
            var bounds = getBounds();
            float half = Math.max(dp(13), bounds.height() / 2f - dp(11));
            face.set(bounds.left + dp(2), bounds.exactCenterY() - half,
                    bounds.right - dp(2), bounds.exactCenterY() + half);
            if (face.isEmpty()) return;
            Bitmap sprite = menuArt == null ? null : primary ? menuArt.ribbon(selected) : menuArt.command(selected);
            if (sprite == null) {
                paint.setColor(primary ? (selected ? PINK : TEAL) : (selected ? SELECT_GOLD : INK));
                canvas.drawRoundRect(face, half, half, paint);
                if (!primary && !selected) drawRim(canvas, EDGE, 1);
            } else if (primary) {
                crop.set(12, selected ? 10 : 11, 572, selected ? 74 : 76);
                paint.setColor(PAPER);
                canvas.drawBitmap(sprite, crop, face, paint);
            } else {
                if (selected) crop.set(15, 33, 112, 94);
                else crop.set(14, 10, 115, 55);
                drawPlate(canvas, sprite);
            }
            int edge = selected ? FOCUS : 0;
            for (int state : getState()) {
                if (state == android.R.attr.state_pressed) edge = PAPER;
                if (state == android.R.attr.state_focused) edge = FOCUS;
            }
            if (edge != 0) {
                if (selected) {
                    face.inset(-dp(1), -dp(2));
                    drawRim(canvas, 0xff8d67f3, 2);
                    face.inset(dp(1), dp(2));
                }
                drawRim(canvas, edge, 1);
            }
        }

        private void drawPlate(Canvas canvas, Bitmap sprite) {
            int left = crop.left, right = crop.right;
            int cap = crop.height() / 2;
            float width = Math.min(face.width() / 2, face.height() / 2);
            paint.setColor(PAPER);
            strip.set(face.left, face.top, face.left + width, face.bottom);
            crop.right = left + cap;
            canvas.drawBitmap(sprite, crop, strip, paint);
            strip.left = strip.right;
            strip.right = face.right - width;
            crop.left = crop.right;
            crop.right = right - cap;
            if (!strip.isEmpty()) canvas.drawBitmap(sprite, crop, strip, paint);
            strip.left = strip.right;
            strip.right = face.right;
            crop.left = crop.right;
            crop.right = right;
            canvas.drawBitmap(sprite, crop, strip, paint);
        }

        private void drawRim(Canvas canvas, int color, int width) {
            paint.setColor(color);
            paint.setStrokeWidth(dp(width));
            paint.setStyle(Paint.Style.STROKE);
            float radius = face.height() / 2;
            canvas.drawRoundRect(face, radius, radius, paint);
            paint.setStyle(Paint.Style.FILL);
        }
    }

    private static final class Badge extends PaintedDrawable {
        private final Bitmap sprite;
        private final int color;
        private final boolean selected;
        private final RectF image = new RectF();
        private Shader shine;

        Badge(Bitmap sprite, int color) {
            this(sprite, color, false);
        }

        Badge(Bitmap sprite, int color, boolean selected) {
            this.sprite = sprite;
            this.color = color;
            this.selected = selected;
        }

        @Override protected void onBoundsChange(android.graphics.Rect bounds) {
            float radius = Math.min(bounds.width(), bounds.height()) / 2f;
            if (color == 0 || radius <= 0) return;
            shine = new RadialGradient(bounds.exactCenterX() - radius * .13f,
                    bounds.exactCenterY() - radius * .3f, radius * 1.2f,
                    new int[]{0xffffecbe, color, 0xff332319},
                    new float[]{0f, .55f, 1f}, Shader.TileMode.CLAMP);
        }

        @Override public void draw(Canvas canvas) {
            var bounds = getBounds();
            float x = bounds.exactCenterX(), y = bounds.exactCenterY();
            float radius = Math.min(bounds.width(), bounds.height()) / 2f;
            float icon = radius;
            if (color != 0) {
                if (selected) {
                    paint.setColor(FOCUS);
                    paint.setStyle(Paint.Style.STROKE);
                    paint.setStrokeWidth(Math.max(1f, radius * .07f));
                    canvas.drawCircle(x, y, radius * .96f, paint);
                    paint.setStyle(Paint.Style.FILL);
                }
                paint.setColor(color);
                paint.setShader(shine);
                canvas.drawCircle(x, y, radius * .9f, paint);
                paint.setShader(null);
                icon *= .86f;
            }
            image.set(x - icon, y - icon, x + icon, y + icon);
            canvas.drawBitmap(sprite, null, image, paint);
        }

    }

    private Button row(String text, Runnable action) {
        Button button = button(text, action);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.setMargins(0, dp(6), 0, dp(6));
        body.addView(button, params);
        return button;
    }

    private void heading(String text) {
        TextView title = label(text, 19, INK, true);
        title.setTypeface(menuHeading);
        title.setGravity(Gravity.CENTER);
        title.setAccessibilityHeading(true);
        title.setBackground(surface(PINK, 0, 14));
        title.setPadding(dp(28), dp(4), dp(28), dp(4));
        LinearLayout.LayoutParams plaque = new LinearLayout.LayoutParams(-2, -2);
        plaque.gravity = Gravity.CENTER;
        plaque.setMargins(dp(8), dp(3), dp(8), dp(6));
        body.addView(title, plaque);
    }

    private void line(LinearLayout layout, int margin) {
        View rule = new View(getContext());
        rule.setBackgroundColor(EDGE);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, dp(1));
        params.setMargins(0, dp(margin), 0, dp(margin));
        layout.addView(rule, params);
    }
}
