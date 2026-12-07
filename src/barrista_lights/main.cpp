// Barista lights: ESP32-C3 accessory that follows the machine by passively listening to the display's state beacon
// (see lib/StateBeacon). It never connects to anything and cannot influence the machine.
#include <Arduino.h>
#include <FastLED.h>
#include <NimBLEDevice.h>
#include <StateBeacon.h>
#include <string>

#ifndef TANK_LED_PIN
#define TANK_LED_PIN 7
#endif
#ifndef BARISTA_LED_PIN
#define BARISTA_LED_PIN 6
#endif
#ifndef BARISTA_LED_COUNT
#define BARISTA_LED_COUNT 4
#endif
// Strip length on the barista pin. BARISTA_ACTIVE_PIXELS (comma separated indices) limits which of them light up, e.g. to
// test on a long strip; unset, every pixel of the strip is used.
#ifdef BARISTA_ACTIVE_PIXELS
constexpr uint16_t BARISTA_ACTIVE[] = {BARISTA_ACTIVE_PIXELS};
#endif
#ifndef LED_COLOR_ORDER
#define LED_COLOR_ORDER GRB
#endif
// Testing aid: run the brew animation from power-on until the first beacon, instead of the solid default color.
#ifndef BOOT_BREATHE
#define BOOT_BREATHE 0
#endif

namespace {
constexpr uint8_t MODE_STANDBY = 0;
constexpr uint8_t STANDBY_BRIGHTNESS = 51; // 20% of full output, whatever the brightness setting
constexpr uint8_t MODE_STEAM = 2;
constexpr unsigned long BREATHE_PERIOD_MS = 3500; // bright -> dim -> bright
constexpr uint8_t BREATHE_FLOOR = 128;            // dimmest point, out of 255 (50% of the set brightness)
constexpr unsigned long BEACON_TIMEOUT_MS = 1000; // no packet for this long: the display is gone, lights off
constexpr unsigned long FRAME_MS = 20;

CRGB tankLed[1];
CRGB baristaLeds[BARISTA_LED_COUNT];

// Written by the BLE host task, read by loop().
portMUX_TYPE stateLock = portMUX_INITIALIZER_UNLOCKED;
state_beacon::State beaconState;
unsigned long lastBeaconAt = 0;
bool haveBeacon = false;

class BeaconListener : public NimBLEAdvertisedDeviceCallbacks {
    void onResult(NimBLEAdvertisedDevice *device) override {
        if (!device->haveManufacturerData())
            return;
        const std::string data = device->getManufacturerData();
        state_beacon::State decoded;
        if (!state_beacon::decode(reinterpret_cast<const uint8_t *>(data.data()), data.size(), decoded))
            return;
        portENTER_CRITICAL(&stateLock);
        beaconState = decoded;
        lastBeaconAt = millis();
        haveBeacon = true;
        portEXIT_CRITICAL(&stateLock);
    }
} listener;

// Only EFFECT_SOLID exists so far; unknown effect ids fall back to it so newer senders stay usable.
CRGB renderSolid(const state_beacon::Light &light) {
    CRGB color(light.r, light.g, light.b);
    color.nscale8(light.brightness);
    return color;
}

// Smooth swell between the set color and BREATHE_FLOOR of it, starting at full.
CRGB renderBreathe(unsigned long now, CRGB color) {
    const uint8_t phase = static_cast<uint8_t>((now % BREATHE_PERIOD_MS) * 256 / BREATHE_PERIOD_MS);
    color.nscale8(BREATHE_FLOOR + scale8(cos8(phase), 255 - BREATHE_FLOOR));
    return color;
}

void startScan() {
    NimBLEScan *scan = NimBLEDevice::getScan();
    scan->setAdvertisedDeviceCallbacks(&listener, true); // repeats of one advertiser are the whole point
    scan->setActiveScan(false);
    scan->setInterval(100);
    scan->setWindow(99); // near-continuous: the packet interval is ~100 ms
    scan->setMaxResults(0);
    scan->setDuplicateFilter(false);
    scan->start(0, nullptr, false);
}
} // namespace

void setup() {
    Serial.begin(115200);
    FastLED.addLeds<WS2812B, TANK_LED_PIN, LED_COLOR_ORDER>(tankLed, 1);
    FastLED.addLeds<WS2812B, BARISTA_LED_PIN, LED_COLOR_ORDER>(baristaLeds, BARISTA_LED_COUNT);
    FastLED.setBrightness(255); // brightness comes from the beacon, applied per light
    FastLED.clear(true);

    NimBLEDevice::init("");
    startScan();
    Serial.println("Barista lights listening for the GaggiMate state beacon");
}

void loop() {
    static unsigned long lastFrame = 0;
    static CRGB lastTank = CRGB::Black;
    static CRGB lastBarista = CRGB::Black;
    static bool first = true;
    static uint32_t lastLogged = UINT32_MAX;

    const unsigned long now = millis();
    if (now - lastFrame < FRAME_MS)
        return;
    lastFrame = now;

    if (!NimBLEDevice::getScan()->isScanning())
        startScan();

    state_beacon::State state;
    unsigned long seenAt;
    bool seen;
    portENTER_CRITICAL(&stateLock);
    state = beaconState;
    seenAt = lastBeaconAt;
    seen = haveBeacon;
    portEXIT_CRITICAL(&stateLock);

    const bool live = seen && now - seenAt < BEACON_TIMEOUT_MS;
    const bool awake = live && state.mode != MODE_STANDBY;
    CRGB tank = awake ? renderSolid(state.tank) : CRGB::Black;
    CRGB barista = awake ? renderSolid(state.barista) : CRGB::Black;
    bool breathe = false;
    // Standby: both lights keep their color at a fixed dim level.
    if (live && state.mode == MODE_STANDBY) {
        state_beacon::Light dimTank = state.tank;
        state_beacon::Light dimBarista = state.barista;
        dimTank.brightness = dimBarista.brightness = STANDBY_BRIGHTNESS;
        tank = renderSolid(dimTank);
        barista = renderSolid(dimBarista);
    }
    // Group head lights: white in steam mode, breathing during an active brew. The tank light always follows its setting.
    if (awake && state.mode == MODE_STEAM) {
        barista = CRGB(255, 255, 255).nscale8(state.barista.brightness);
    } else if (awake && state.brewing) {
        breathe = true;
    }
    // Until the first beacon arrives the lights show the default warm incandescent orange, so a freshly powered accessory is
    // visibly on. Once a beacon has been heard, the beacon decides (and losing it turns the lights off).
    if (!seen) {
        tank = renderSolid(state_beacon::defaultLight());
        barista = tank;
        breathe = BOOT_BREATHE;
    }

    if (breathe)
        barista = renderBreathe(now, barista);

    // show() blocks interrupts while it clocks the pixels out, so only call it when something changed.
    if (first || tank != lastTank || barista != lastBarista) {
        tankLed[0] = tank;
#ifdef BARISTA_ACTIVE_PIXELS
        fill_solid(baristaLeds, BARISTA_LED_COUNT, CRGB::Black);
        for (const uint16_t index : BARISTA_ACTIVE) {
            if (index < BARISTA_LED_COUNT)
                baristaLeds[index] = barista;
        }
#else
        fill_solid(baristaLeds, BARISTA_LED_COUNT, barista);
#endif
        FastLED.show();
        lastTank = tank;
        lastBarista = barista;
        first = false;
    }

    // Log on state changes only; the color cycle changes the pixels every frame.
    const uint32_t logKey = (seen << 17) | (live << 16) | (state.brewing << 8) | state.mode;
    if (logKey != lastLogged) {
        lastLogged = logKey;
        Serial.printf("seen=%d live=%d mode=%u brewing=%d tank=%02x%02x%02x barista=%02x%02x%02x\n", seen, live, state.mode,
                      state.brewing, tank.r, tank.g, tank.b, barista.r, barista.g, barista.b);
    }
}
