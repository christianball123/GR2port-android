// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.util.SparseArray;
import android.view.DisplayCutout;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.WindowInsets;
import java.util.ArrayList;

final class TouchControls extends View {
    private static final int L3 = 0, R3 = 1, OPTIONS = 2, UP = 3, RIGHT = 4,
            DOWN = 5, LEFT = 6, L2 = 7, R2 = 8, L1 = 9, R1 = 10,
            TRIANGLE = 11, CIRCLE = 12, CROSS = 13, SQUARE = 14, TOUCH_CLICK = 15,
            LEFT_STICK = 16, RIGHT_STICK = 17, TOUCH_FIRST = 18, TOUCH_SECOND = 19,
            DPAD = 20;
    private static final int TAP_CLICK_MS = 100;
    private static native void nativeInput(int control, int x, int y, boolean down,
                                           boolean touchpadOnly);

    private static final class Control {
        final int id;
        final String label;
        final RectF bounds;
        final boolean round;
        boolean held;
        int x = 128, y = 128, directions;

        Control(int id, String label, RectF bounds, boolean round) {
            this.id = id;
            this.label = label;
            this.bounds = bounds;
            this.round = round;
        }
    }

    private final ArrayList<Control> controls = new ArrayList<>();
    private final SparseArray<Control> fingers = new SparseArray<>();
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final int touchSlop;
    private float scale = 1;
    private int touchCount;
    private int insetLeft, insetTop, insetRight, insetBottom;
    private boolean touchpadOnly;
    private boolean tapEligible, touchpadClickHeld;
    private float tapX, tapY;
    private final Runnable pressTouchpad = () -> {
        touchpadClickHeld = true;
        sendInput(TOUCH_CLICK, 0, 0, true);
    };
    private final Runnable releaseTap = this::releaseAll;

    TouchControls(Context context) {
        super(context);
        touchSlop = ViewConfiguration.get(context).getScaledTouchSlop();
        setFocusable(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        paint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        paint.setTextAlign(Paint.Align.CENTER);
    }

    void setTouchpadOnly(boolean only) {
        if (touchpadOnly != only) layoutControls(only);
    }

    @Override public WindowInsets onApplyWindowInsets(WindowInsets insets) {
        DisplayCutout cutout = insets.getDisplayCutout();
        insetLeft = cutout == null ? 0 : cutout.getSafeInsetLeft();
        insetRight = cutout == null ? 0 : cutout.getSafeInsetRight();
        insetTop = cutout == null ? 0 : cutout.getSafeInsetTop();
        insetBottom = cutout == null ? 0 : cutout.getSafeInsetBottom();
        layoutControls(touchpadOnly);
        return super.onApplyWindowInsets(insets);
    }

    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        layoutControls(touchpadOnly);
    }

    private void add(int id, String label, float cx, float cy, float w, float h, boolean round) {
        controls.add(new Control(id, label,
                new RectF(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2), round));
    }

    private void layoutControls(boolean only) {
        releaseAll();
        touchpadOnly = only;
        controls.clear();
        float w = getWidth() - insetLeft - insetRight;
        float h = getHeight() - insetTop - insetBottom;
        if (w <= 0 || h <= 0) return;
        scale = Math.min(w / 640f, h / 360f);
        float left = insetLeft, right = getWidth() - insetRight;
        float top = insetTop, bottom = getHeight() - insetBottom;
        float middle = (left + right) / 2;
        if (touchpadOnly) {
            add(TOUCH_FIRST, "", middle, (top + bottom) / 2, w, h, false);
            add(TOUCH_SECOND, "", middle, (top + bottom) / 2, w, h, false);
            invalidate();
            return;
        }

        add(L2, "L2", left + 45*scale, top + 30*scale, 66*scale, 44*scale, false);
        add(L1, "L1", left + 119*scale, top + 30*scale, 66*scale, 44*scale, false);
        add(R1, "R1", right - 119*scale, top + 30*scale, 66*scale, 44*scale, false);
        add(R2, "R2", right - 45*scale, top + 30*scale, 66*scale, 44*scale, false);
        add(OPTIONS, "OPTIONS", middle + 122*scale, top + 30*scale, 76*scale, 44*scale, false);
        add(TOUCH_FIRST, "TOUCH PAD", middle, top + 35*scale, 144*scale, 56*scale, false);
        add(TOUCH_SECOND, "", middle, top + 35*scale, 144*scale, 56*scale, false);

        float padX = left + 76*scale, faceX = right - 76*scale;
        float padY = bottom - 227*scale;
        add(DPAD, "", padX, padY, 116*scale, 116*scale, false);
        add(TRIANGLE, "△", faceX, padY - 40*scale, 42*scale, 42*scale, true);
        add(CROSS, "×", faceX, padY + 40*scale, 42*scale, 42*scale, true);
        add(SQUARE, "□", faceX - 40*scale, padY, 42*scale, 42*scale, true);
        add(CIRCLE, "○", faceX + 40*scale, padY, 42*scale, 42*scale, true);
        add(LEFT_STICK, "L", left + 76*scale, bottom - 76*scale, 112*scale, 112*scale, true);
        add(RIGHT_STICK, "R", right - 76*scale, bottom - 76*scale, 112*scale, 112*scale, true);
        add(L3, "L3", left + 157*scale, bottom - 36*scale, 44*scale, 44*scale, true);
        add(R3, "R3", right - 157*scale, bottom - 36*scale, 44*scale, 44*scale, true);
        invalidate();
    }

    private void shape(Canvas canvas, RectF bounds, boolean round, boolean held) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(held ? 0xe04d5362 : 0x9c131722);
        if (round) canvas.drawOval(bounds, paint);
        else canvas.drawRoundRect(bounds, 9*scale, 9*scale, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.5f*scale);
        paint.setColor(held ? 0xffffffff : 0xc8ffffff);
        if (round) canvas.drawOval(bounds, paint);
        else canvas.drawRoundRect(bounds, 9*scale, 9*scale, paint);
        paint.setStyle(Paint.Style.FILL);
    }

    private void label(Canvas canvas, String text, float x, float y, float size) {
        paint.setColor(0xffffffff);
        paint.setTextSize(size*scale);
        canvas.drawText(text, x, y - (paint.ascent() + paint.descent()) / 2, paint);
    }

    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (touchpadOnly) return;
        for (Control c : controls) {
            if (c.id == TOUCH_SECOND) continue;
            RectF b = c.bounds;
            if (c.id == DPAD) {
                String[] arrows = {"▲", "▶", "▼", "◀"};
                for (int i = 0; i < 4; i++) {
                    float x = b.centerX() + (i == 1 ? 37 : i == 3 ? -37 : 0)*scale;
                    float y = b.centerY() + (i == 2 ? 37 : i == 0 ? -37 : 0)*scale;
                    RectF key = new RectF(x - 20*scale, y - 20*scale, x + 20*scale, y + 20*scale);
                    shape(canvas, key, false, (c.directions & (1 << i)) != 0);
                    label(canvas, arrows[i], x, y, 19);
                }
                continue;
            }
            shape(canvas, b, c.round, c.id == TOUCH_FIRST ? touchCount > 0 : c.held);
            if (c.id == LEFT_STICK || c.id == RIGHT_STICK) {
                float x = b.centerX() + (c.x - 128) / 128f * 29*scale;
                float y = b.centerY() + (c.y - 128) / 128f * 29*scale;
                RectF knob = new RectF(x - 23*scale, y - 23*scale, x + 23*scale, y + 23*scale);
                shape(canvas, knob, true, c.held);
                label(canvas, c.label, x, y, 17);
            } else {
                label(canvas, c.label, b.centerX(), b.centerY(),
                        c.id >= TRIANGLE && c.id <= SQUARE ? 27 : 13);
            }
        }
    }

    private Control hit(float x, float y) {
        for (Control c : controls) {
            if (!c.held && c.bounds.contains(x, y)) return c;
        }
        return null;
    }

    boolean containsControl(float x, float y) {
        if (touchpadOnly) return false;
        for (Control c : controls) {
            if (c.bounds.contains(x, y)) return true;
        }
        return false;
    }

    private static int coordinate(float value) {
        return Math.max(0, Math.min(255, Math.round(value)));
    }

    private void sendInput(int control, int x, int y, boolean down) {
        nativeInput(control, x, y, down, touchpadOnly);
    }

    private void updateDirections(Control c, int next) {
        int changes = c.directions ^ next;
        for (int i = 0; i < 4; i++) {
            if ((changes & (1 << i)) != 0) sendInput(UP + i, 0, 0, (next & (1 << i)) != 0);
        }
        c.directions = next;
    }

    private void move(Control c, float x, float y, boolean initial) {
        RectF b = c.bounds;
        if (c.id == LEFT_STICK || c.id == RIGHT_STICK) {
            float dx = (x - b.centerX()) / (b.width() * .35f);
            float dy = (y - b.centerY()) / (b.height() * .35f);
            float length = Math.max(1, (float)Math.hypot(dx, dy));
            int nx = coordinate(128 + 128*dx / length);
            int ny = coordinate(128 + 128*dy / length);
            if (nx != c.x || ny != c.y || initial) {
                c.x = nx;
                c.y = ny;
                sendInput(c.id, nx, ny, true);
            }
        } else if (c.id == DPAD) {
            float dx = x - b.centerX(), dy = y - b.centerY();
            float threshold = 15*scale;
            int next = (dy < -threshold ? 1 : 0) | (dx > threshold ? 2 : 0) |
                    (dy > threshold ? 4 : 0) | (dx < -threshold ? 8 : 0);
            updateDirections(c, next);
        } else if (c.id == TOUCH_FIRST || c.id == TOUCH_SECOND) {
            int nx = coordinate((x - b.left) * 255 / b.width());
            int ny = coordinate((y - b.top) * 255 / b.height());
            if (initial || nx != c.x || ny != c.y) {
                c.x = nx;
                c.y = ny;
                sendInput(c.id, nx, ny, true);
            }
            if (initial && touchCount++ == 0 && !touchpadOnly) sendInput(TOUCH_CLICK, 0, 0, true);
        } else if (initial) {
            sendInput(c.id, 0, 0, true);
        }
    }

    private void release(Control c) {
        if (c.id == DPAD) {
            updateDirections(c, 0);
        } else {
            if ((c.id == TOUCH_FIRST || c.id == TOUCH_SECOND) && --touchCount == 0 &&
                    (!touchpadOnly || touchpadClickHeld)) {
                touchpadClickHeld = false;
                sendInput(TOUCH_CLICK, 0, 0, false);
            }
            sendInput(c.id, c.x, c.y, false);
        }
        c.held = false;
        c.x = c.y = 128;
    }

    void releaseAll() {
        removeCallbacks(releaseTap);
        cancelTap();
        for (int i = 0; i < fingers.size(); i++) release(fingers.valueAt(i));
        fingers.clear();
        invalidate();
    }

    private void cancelTap() {
        tapEligible = false;
        removeCallbacks(pressTouchpad);
    }

    private void updateTap(MotionEvent event) {
        if (!tapEligible) return;
        if (event.getPointerCount() != 1 || (event.getFlags() & MotionEvent.FLAG_CANCELED) != 0) {
            cancelTap();
            return;
        }
        for (int h = 0; h < event.getHistorySize(); h++) {
            if (Math.hypot(event.getHistoricalX(0, h) - tapX, event.getHistoricalY(0, h) - tapY) > touchSlop) {
                cancelTap();
                return;
            }
        }
        if (Math.hypot(event.getX() - tapX, event.getY() - tapY) > touchSlop) cancelTap();
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked(), index = event.getActionIndex();
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            boolean first = action == MotionEvent.ACTION_DOWN;
            if (first) releaseAll();
            else cancelTap();
            if (touchpadOnly && event.getToolType(index) != MotionEvent.TOOL_TYPE_FINGER) return !first;
            Control c = hit(event.getX(index), event.getY(index));
            if (c == null) return action != MotionEvent.ACTION_DOWN;
            fingers.put(event.getPointerId(index), c);
            c.held = true;
            move(c, event.getX(index), event.getY(index), true);
            if (first && touchpadOnly) {
                tapX = event.getX();
                tapY = event.getY();
                tapEligible = true;
                // Wait for the companion's four-finger tap before sending a held click.
                postDelayed(pressTouchpad, FourFingerTap.MAX_TAP_MS + 1);
            }
        } else if (action == MotionEvent.ACTION_MOVE) {
            updateTap(event);
            for (int i = 0; i < event.getPointerCount(); i++) {
                Control c = fingers.get(event.getPointerId(i));
                if (c != null) move(c, event.getX(i), event.getY(i), false);
            }
        } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) {
            updateTap(event);
            int pointer = event.getPointerId(index);
            Control c = fingers.get(pointer);
            if (c != null) {
                if (touchpadOnly && (event.getFlags() & MotionEvent.FLAG_CANCELED) == 0) {
                    move(c, event.getX(index), event.getY(index), false);
                    if (action == MotionEvent.ACTION_UP && tapEligible && !touchpadClickHeld) {
                        cancelTap();
                        pressTouchpad.run();
                        postDelayed(releaseTap, TAP_CLICK_MS);
                        return true;
                    }
                }
                release(c);
                fingers.remove(pointer);
            }
            if (action == MotionEvent.ACTION_UP) releaseAll();
        } else if (action == MotionEvent.ACTION_CANCEL) {
            releaseAll();
        }
        invalidate();
        return true;
    }
}
