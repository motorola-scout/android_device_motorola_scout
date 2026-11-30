package com.motorola.data.event.api;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Inert data holder for wrapper compatibility; no telemetry is sent. */
public final class Segment {
    private final String name;
    private final Map<String, Object> values = new HashMap<>();

    public Segment(String name) { this.name = name; }
    public String getSegmentName() { return name; }
    public Map<String, Object> getNVAttributes() { return values; }
    public List<Object> getPositionBasedAttributes() { return new ArrayList<>(); }
    public void setNameValue(String key, String value) { values.put(key, value); }
    public void setNameValue(String key, boolean value) { values.put(key, value); }
    public void setNameValue(String key, double value) { values.put(key, value); }
    public void setNameValue(String key, int value) { values.put(key, value); }
    public void setNameValue(String key, long value) { values.put(key, value); }
}
