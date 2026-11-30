// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.gr2port.android;

import android.graphics.PointF;
import android.util.SparseArray;
import android.view.MotionEvent;

final class FourFingerTap {
    enum Result { PASS, CAPTURE, CONSUME, TOGGLE }

    private static final int FINGERS = 4;
    static final int MAX_TAP_MS = 350;
    private final SparseArray<PointF> origins = new SparseArray<>(FINGERS);
    private boolean eligible;
    private boolean captured;
    private boolean releasing;

    void disqualify() { eligible = false; }

    Result onTouch(MotionEvent event, float slop, boolean startEnabled) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            origins.clear();
            captured = false;
            releasing = false;
            eligible = startEnabled;
        }
        if (eligible) {
            if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
                int index = event.getActionIndex();
                origins.put(event.getPointerId(index), new PointF(event.getX(index), event.getY(index)));
            }
            eligible = event.getEventTime() - event.getDownTime() <= MAX_TAP_MS
                    && (event.getFlags() & MotionEvent.FLAG_CANCELED) == 0
                    && action != MotionEvent.ACTION_CANCEL && event.getPointerCount() <= FINGERS
                    && !(releasing && action == MotionEvent.ACTION_POINTER_DOWN)
                    && withinSlop(event, slop);
            if (action == MotionEvent.ACTION_POINTER_UP) releasing = true;
        }
        if (eligible && !captured && !releasing && event.getPointerCount() == FINGERS) {
            captured = true;
            return Result.CAPTURE;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
            Result result = captured ? (eligible ? Result.TOGGLE : Result.CONSUME) : Result.PASS;
            captured = false;
            eligible = false;
            return result;
        }
        return captured ? Result.CONSUME : Result.PASS;
    }

    private boolean withinSlop(MotionEvent event, float slop) {
        float limit = slop * slop;
        for (int i = 0; i < event.getPointerCount(); i++) {
            PointF origin = origins.get(event.getPointerId(i));
            if (event.getToolType(i) != MotionEvent.TOOL_TYPE_FINGER || origin == null) return false;
            for (int h = 0; h < event.getHistorySize(); h++) {
                if (distanceSquared(origin, event.getHistoricalX(i, h),
                        event.getHistoricalY(i, h)) > limit) return false;
            }
            if (distanceSquared(origin, event.getX(i), event.getY(i)) > limit) return false;
        }
        return true;
    }

    private static float distanceSquared(PointF origin, float x, float y) {
        float dx = x - origin.x;
        float dy = y - origin.y;
        return dx * dx + dy * dy;
    }
}
