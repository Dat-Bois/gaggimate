#ifndef BEACONPLUGIN_H
#define BEACONPLUGIN_H
#include <Arduino.h>
#include <StateBeacon.h>
#include <display/core/Plugin.h>

class NimBLEAdvertising;

// Broadcasts machine state (mode, brewing) plus the configured light colors as a non-connectable BLE advertisement,
// so a passive accessory (barista lights) can follow the machine without joining the controller link.
class BeaconPlugin : public Plugin {
  public:
    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

  private:
    state_beacon::State buildState() const;
    void publish(const state_beacon::State &state);
    void stop();

    Controller *controller = nullptr;
    NimBLEAdvertising *advertising = nullptr;
    state_beacon::State lastState{};
    bool havePublished = false;
    uint8_t seq = 0;
    unsigned long lastUpdate = 0;
};

#endif // BEACONPLUGIN_H
