#include "BeaconPlugin.h"
#include <NimBLEDevice.h>
#include <display/core/Controller.h>
#include <display/core/constants.h>
#include <display/plugins/WebSocketHandler.h>
#include <string>

namespace {
constexpr unsigned long UPDATE_INTERVAL_MS = 100;
// The web UI repeats its preview every second; without that (page closed, connection lost) the saved colors return.
constexpr unsigned long PREVIEW_TIMEOUT_MS = 3000;
// 0.625 ms units: 100-110 ms. A few packets a second, negligible next to the controller link.
constexpr uint16_t ADV_INTERVAL_MIN = 0xA0;
constexpr uint16_t ADV_INTERVAL_MAX = 0xB0;

// "#RRGGBB" from the web UI color picker; anything malformed turns the light off.
state_beacon::Light makeLight(const String &hex, int brightness) {
    state_beacon::Light light;
    const char *s = hex.c_str();
    if (*s == '#')
        ++s;
    if (strlen(s) != 6)
        return light;
    char *end = nullptr;
    const unsigned long rgb = strtoul(s, &end, 16);
    if (end == nullptr || *end != '\0')
        return light;
    light.r = (rgb >> 16) & 0xFF;
    light.g = (rgb >> 8) & 0xFF;
    light.b = rgb & 0xFF;
    light.brightness = static_cast<uint8_t>(std::clamp(brightness, 0, 255));
    return light;
}
} // namespace

void BeaconPlugin::setup(Controller *controller, PluginManager *pluginManager) {
    this->controller = controller;
    pluginManager->on("webui:ws:register",
                      [this](Event const &event) { registerWsHandlers(event.getPointer<WebSocketHandler>("ws")); });
}

void BeaconPlugin::registerWsHandlers(WebSocketHandler *ws) {
    if (ws == nullptr)
        return;
    ws->registerRequestHandler("req:beacon:preview", [this](uint32_t, JsonDocument &request) {
        const auto tank = makeLight(request["tankColor"].as<String>(), request["tankBrightness"].as<int>());
        const auto barista = makeLight(request["baristaColor"].as<String>(), request["baristaBrightness"].as<int>());
        std::lock_guard<std::mutex> guard(previewLock);
        previewTank = tank;
        previewBarista = barista;
        previewAt = millis();
        previewActive = true;
    });
    ws->registerRequestHandler("req:beacon:preview:stop", [this](uint32_t, JsonDocument &) {
        std::lock_guard<std::mutex> guard(previewLock);
        previewActive = false;
    });
}

state_beacon::State BeaconPlugin::buildState() {
    const Settings &settings = controller->getSettings();
    state_beacon::State state;
    state.mode = static_cast<uint8_t>(controller->getMode());
    state.brewing = state.mode != MODE_STANDBY && controller->isBrewActive();
    state.tank = makeLight(settings.getBeaconTankColor(), settings.getBeaconTankBrightness());
    state.barista = makeLight(settings.getBeaconBaristaColor(), settings.getBeaconBaristaBrightness());
    std::lock_guard<std::mutex> guard(previewLock);
    if (previewActive && millis() - previewAt < PREVIEW_TIMEOUT_MS) {
        state.preview = true;
        state.tank = previewTank;
        state.barista = previewBarista;
    } else {
        previewActive = false;
    }
    return state;
}

void BeaconPlugin::publish(const state_beacon::State &state) {
    uint8_t payload[state_beacon::SIZE];
    if (state_beacon::encode(state, payload, sizeof(payload)) != state_beacon::SIZE)
        return;
    NimBLEAdvertisementData data;
    data.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
    data.setManufacturerData(std::string(reinterpret_cast<const char *>(payload), sizeof(payload)));
    if (advertising->isAdvertising())
        advertising->stop();
    advertising->setAdvertisementType(BLE_GAP_CONN_MODE_NON);
    advertising->setMinInterval(ADV_INTERVAL_MIN);
    advertising->setMaxInterval(ADV_INTERVAL_MAX);
    advertising->setAdvertisementData(data);
    advertising->start();
    lastState = state;
    havePublished = true;
}

void BeaconPlugin::stop() {
    if (advertising != nullptr && advertising->isAdvertising())
        advertising->stop();
    havePublished = false;
}

void BeaconPlugin::loop() {
    const unsigned long now = millis();
    if (now - lastUpdate < UPDATE_INTERVAL_MS)
        return;
    lastUpdate = now;

    if (!controller->getSettings().isBeaconEnabled()) {
        stop();
        return;
    }
    // The controller link brings NimBLE up; wait for it rather than racing its init.
    if (!NimBLEDevice::getInitialized())
        return;
    if (advertising == nullptr)
        advertising = NimBLEDevice::getAdvertising();
    if (advertising == nullptr)
        return;

    state_beacon::State state = buildState();
    const bool changed = !havePublished || !state.sameContent(lastState);
    if (changed) {
        state.seq = ++seq;
        publish(state);
    } else if (!advertising->isAdvertising()) {
        publish(lastState); // something stopped the advertisement; bring it back with the same content
    }
}
