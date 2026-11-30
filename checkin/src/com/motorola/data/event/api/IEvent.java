package com.motorola.data.event.api;

/** Minimal binary compatibility surface for the stock Moto check-in wrapper. */
public interface IEvent {
    enum Serialization {
        JSON, PROTOBUF
    }
}
