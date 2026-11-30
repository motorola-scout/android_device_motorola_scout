package com.motorola.android.provider;

import com.motorola.data.event.api.Event;

/** Compatibility event required by Motorola clients on non-Motorola frameworks. */
public final class CheckinEvent extends Event {
    public CheckinEvent(String tag, String segmentName, String version) {
        super(tag, segmentName, version);
    }

    public CheckinEvent(String tag, String segmentName, String version, long timestamp) {
        super(tag, segmentName, version, timestamp);
    }

    @Override
    public void publish(Object target) {
        // Check-in is deliberately disabled on this ROM; never emit Moto telemetry.
    }
}
