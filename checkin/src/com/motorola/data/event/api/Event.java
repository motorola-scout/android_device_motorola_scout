package com.motorola.data.event.api;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Minimal inert implementation of the Event API consumed by moto-checkin. */
public class Event {
    private final String tagName;
    private final String eventName;
    private final String version;
    private final long timestamp;
    private final Map<String, Object> header = new HashMap<>();
    private final Map<Object, Object> values = new HashMap<>();
    private final List<Object> positionValues = new ArrayList<>();
    private final List<Segment> segments = new ArrayList<>();

    public Event(String tag, String event, String version) {
        this(tag, event, version, System.currentTimeMillis());
    }
    public Event(String tag, String event, String version, long timestamp) {
        this.tagName = tag; this.eventName = event; this.version = version; this.timestamp = timestamp;
    }
    public void addSegment(Segment segment) { segments.add(segment); }
    public String getApkName() { return null; }
    public String getApkVerCode() { return null; }
    public String getEventName() { return eventName; }
    public Map<String, Object> getHeaderAttributes() { return header; }
    public Map<Object, Object> getNVAttributes() { return values; }
    public List<Object> getPositionBasedAttributes() { return positionValues; }
    public List<Segment> getSegments() { return segments; }
    public IEvent.Serialization getSerializationType() { return null; }
    public String getTagName() { return tagName; }
    public long getTimestamp() { return timestamp; }
    public long getTimezoneOffset() { return 0L; }
    public String getUserid() { return null; }
    public String getVersion() { return version; }
    public void publish(Object target) { }
    public void setHeaderAttribute(String key, long value) { header.put(key, value); }
    public void setHeaderAttribute(String key, String value) { header.put(key, value); }
    public void setValue(int key, double value) { values.put(key, value); }
    public void setValue(int key, int value) { values.put(key, value); }
    public void setValue(int key, long value) { values.put(key, value); }
    public void setValue(int key, String value) { values.put(key, value); }
    public void setValue(int key, ArrayList<?> value) { values.put(key, value); }
    public void setValue(int key, HashMap<?, ?> value) { values.put(key, value); }
    public void setValue(int key, boolean value) { values.put(key, value); }
    public void setValue(String key, double value) { values.put(key, value); }
    public void setValue(String key, int value) { values.put(key, value); }
    public void setValue(String key, long value) { values.put(key, value); }
    public void setValue(String key, String value) { values.put(key, value); }
    public void setValue(String key, ArrayList<?> value) { values.put(key, value); }
    public void setValue(String key, HashMap<?, ?> value) { values.put(key, value); }
    public void setValue(String key, boolean value) { values.put(key, value); }
}
