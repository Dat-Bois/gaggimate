#ifndef BEACONPLUGIN_H
#define BEACONPLUGIN_H
#include <Arduino.h>
#include <StateBeacon.h>
#include <display/core/Plugin.h>
#include <mutex>

class NimBLEAdvertising;
class WebSocketHandler;

// Broadcasts machine state (mode, brewing) plus the configured light colors as a non-connectable BLE advertisement,
// so a passive accessory (barista lights) can follow the machine without joining the controller link.
class BeaconPlugin : public Plugin {
  public:
    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

  private:
    void registerWsHandlers(WebSocketHandler *ws);
    state_beacon::State buildState();
    void publish(const state_beacon::State &state);
    void stop();

    Controller *controller = nullptr;
    NimBLEAdvertising *advertising = nullptr;
    state_beacon::State lastState{};
    bool havePublished = false;
    uint8_t seq = 0;
    unsigned long lastUpdate = 0;

    // Unsaved colors from the web UI. Written on the AsyncTCP task, read by loop(). Never persisted.
    std::mutex previewLock;
    state_beacon::Light previewTank;
    state_beacon::Light previewBarista;
    unsigned long previewAt = 0;
    bool previewActive = false;
};

#endif // BEACONPLUGIN_H
