#ifndef STATEBEACON_H
#define STATEBEACON_H

#include <cstddef>
#include <cstdint>

// Payload of the non-connectable BLE advertisement the display broadcasts so passive accessories can follow the
// machine without joining the controller link. Pure data, no Arduino/BLE dependency: the display encodes it, the
// accessory decodes it, and both build against this one header.
//
// Manufacturer-specific data, little endian, SIZE bytes (company id first, as the BLE spec lays it out):
//   0..1   company id 0xFFFF (reserved for testing / unregistered use)
//   2..3   magic "GM"
//   4      PROTOCOL_VERSION
//   5      seq, bumped by the sender whenever the content changes
//   6      mode (MODE_* of the display: 0 standby, 1 brew, 2 steam, 3 water, 4 grind)
//   7      flags (FLAG_*)
//   8..12  tank light:    r, g, b, brightness, effect
//   13..17 barista lights: r, g, b, brightness, effect
// Advertisements are unauthenticated: receivers must only use this for indication, never for anything safety related.
namespace state_beacon {

static constexpr uint16_t COMPANY_ID = 0xFFFF;
static constexpr uint8_t MAGIC0 = 'G';
static constexpr uint8_t MAGIC1 = 'M';
static constexpr uint8_t PROTOCOL_VERSION = 1;
static constexpr size_t SIZE = 18;

static constexpr uint8_t FLAG_BREWING = 1 << 0;
// The lights carry unsaved values being tried out in the web UI: show them as they are, and follow them quickly.
static constexpr uint8_t FLAG_PREVIEW = 1 << 1;

// Effect ids. Receivers treat anything they do not know as EFFECT_SOLID.
static constexpr uint8_t EFFECT_SOLID = 0;

struct Light {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t brightness = 0;
    uint8_t effect = EFFECT_SOLID;

    bool operator==(const Light &o) const {
        return r == o.r && g == o.g && b == o.b && brightness == o.brightness && effect == o.effect;
    }
};

// Warm incandescent orange at full brightness: what a light shows before any beacon has been heard, and the display's default
// setting (Settings.h keeps the same color as a hex string).
inline Light defaultLight() { return Light{0xFF, 0x50, 0x00, 255, EFFECT_SOLID}; }

struct State {
    uint8_t seq = 0;
    uint8_t mode = 0;
    bool brewing = false;
    bool preview = false;
    Light tank;
    Light barista;

    // seq is bookkeeping and excluded, so the sender can tell whether anything actually changed.
    bool sameContent(const State &o) const {
        return mode == o.mode && brewing == o.brewing && preview == o.preview && tank == o.tank && barista == o.barista;
    }
};

inline size_t encodeLight(uint8_t *out, const Light &l) {
    out[0] = l.r;
    out[1] = l.g;
    out[2] = l.b;
    out[3] = l.brightness;
    out[4] = l.effect;
    return 5;
}

inline Light decodeLight(const uint8_t *in) {
    Light l;
    l.r = in[0];
    l.g = in[1];
    l.b = in[2];
    l.brightness = in[3];
    l.effect = in[4];
    return l;
}

// Writes SIZE bytes; returns SIZE, or 0 when the buffer is too small.
inline size_t encode(const State &s, uint8_t *out, size_t capacity) {
    if (out == nullptr || capacity < SIZE)
        return 0;
    out[0] = static_cast<uint8_t>(COMPANY_ID & 0xFF);
    out[1] = static_cast<uint8_t>(COMPANY_ID >> 8);
    out[2] = MAGIC0;
    out[3] = MAGIC1;
    out[4] = PROTOCOL_VERSION;
    out[5] = s.seq;
    out[6] = s.mode;
    out[7] = static_cast<uint8_t>((s.brewing ? FLAG_BREWING : 0) | (s.preview ? FLAG_PREVIEW : 0));
    encodeLight(out + 8, s.tank);
    encodeLight(out + 13, s.barista);
    return SIZE;
}

// Accepts manufacturer data of exactly this version; longer payloads from a newer sender with the same version are
// tolerated so fields can be appended without breaking old receivers.
inline bool decode(const uint8_t *data, size_t length, State &out) {
    if (data == nullptr || length < SIZE)
        return false;
    if (data[0] != (COMPANY_ID & 0xFF) || data[1] != (COMPANY_ID >> 8))
        return false;
    if (data[2] != MAGIC0 || data[3] != MAGIC1 || data[4] != PROTOCOL_VERSION)
        return false;
    out.seq = data[5];
    out.mode = data[6];
    out.brewing = (data[7] & FLAG_BREWING) != 0;
    out.preview = (data[7] & FLAG_PREVIEW) != 0;
    out.tank = decodeLight(data + 8);
    out.barista = decodeLight(data + 13);
    return true;
}

} // namespace state_beacon

#endif // STATEBEACON_H
