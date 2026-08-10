#include "thermal_common.hpp"

#include <systemd/sd-bus.h>
#include <systemd/sd-daemon.h>
#include <systemd/sd-event.h>

#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

namespace {

class LedPolicy {
  public:
    explicit LedPolicy(const std::string& configPath) :
        config_(thermal::readConfig(configPath)),
        sensorObject_(getString("Sensor.ObjectPath",
                                thermal::kDefaultSensorObject)),
        timeoutSeconds_(thermal::configNumber<int>(
            config_, "Timing.SensorTimeoutSeconds", 5)),
        brightness_(thermal::configNumber<int>(config_, "LED.Brightness", 255)),
        redPath_(getString("LED.RedPath",
                          "/sys/class/leds/rpi_rgb_pwm:red/brightness")),
        greenPath_(getString("LED.GreenPath",
                            "/sys/class/leds/rpi_rgb_pwm:green/brightness")),
        bluePath_(getString("LED.BluePath",
                           "/sys/class/leds/rpi_rgb_pwm:blue/brightness"))
    {
        if (timeoutSeconds_ < 1 || brightness_ < 1 || brightness_ > 255 ||
            sensorObject_.empty() || sensorObject_.front() != '/')
            throw std::invalid_argument("invalid policy configuration");
    }

    ~LedPolicy()
    {
        setLed(0, 0, 0);
        sd_event_source_unref(timer_);
        sd_bus_slot_unref(propertiesSlot_);
        sd_bus_slot_unref(ownerSlot_);
        sd_bus_unref(bus_);
        sd_event_unref(event_);
    }

    int run()
    {
        check(sd_event_default(&event_), "create event loop");
        check(sd_bus_default_system(&bus_), "connect to system bus");
        check(sd_bus_attach_event(bus_, event_, SD_EVENT_PRIORITY_NORMAL),
              "attach D-Bus to event loop");
        check(sd_bus_match_signal(bus_, &propertiesSlot_,
                                  thermal::kSensorService,
                                  sensorObject_.c_str(),
                                  "org.freedesktop.DBus.Properties",
                                  "PropertiesChanged", onPropertiesChanged,
                                  this), "subscribe to sensor properties");
        check(sd_bus_match_signal(bus_, &ownerSlot_, "org.freedesktop.DBus",
                                  "/org/freedesktop/DBus",
                                  "org.freedesktop.DBus", "NameOwnerChanged",
                                  onNameOwnerChanged, this),
              "subscribe to sensor ownership");
        refreshProperties();
        armTimer(1);
        sd_notify(0, "READY=1");
        std::cout << "thermal LED alarm consumer ready for " << sensorObject_
                  << '\n';
        return sd_event_loop(event_);
    }

  private:
    static void check(int rc, const char* operation)
    {
        if (rc < 0)
            throw std::runtime_error(std::string(operation) + ": " +
                                     std::strerror(-rc));
    }

    std::string getString(const std::string& key,
                          const std::string& fallback) const
    {
        const auto it = config_.find(key);
        return it == config_.end() ? fallback : it->second;
    }

    static void writeBrightness(const std::string& path, int value)
    {
        std::ofstream output(path);
        if (!(output << value << '\n'))
            throw std::runtime_error("cannot write LED: " + path);
    }

    void setLed(int red, int green, int blue) noexcept
    {
        try {
            writeBrightness(redPath_, red);
            writeBrightness(greenPath_, green);
            writeBrightness(bluePath_, blue);
        } catch (const std::exception& error) {
            std::cerr << "LED update failed: " << error.what() << '\n';
        }
    }

    void applyState(thermal::State state)
    {
        if (state != lastApplied_) {
            std::cout << "LED policy state: " << thermal::stateName(state)
                      << '\n';
            lastApplied_ = state;
        }
        switch (state) {
        case thermal::State::normal:
            setLed(0, brightness_, 0);
            break;
        case thermal::State::warning:
            setLed(brightness_, brightness_, 0);
            break;
        case thermal::State::critical:
            setLed(brightness_, 0, 0);
            break;
        case thermal::State::fault:
            faultBlinkOn_ = !faultBlinkOn_;
            setLed(0, 0, faultBlinkOn_ ? brightness_ : 0);
            break;
        }
    }

    void evaluate()
    {
        const auto now = std::chrono::steady_clock::now();
        const bool stale = !receivedHeartbeat_ ||
            std::chrono::duration_cast<std::chrono::seconds>(now - lastUpdate_)
                    .count() > timeoutSeconds_;
        if (!available_ || stale)
            applyState(thermal::State::fault);
        else if (criticalAlarm_)
            applyState(thermal::State::critical);
        else if (warningAlarm_)
            applyState(thermal::State::warning);
        else
            applyState(thermal::State::normal);
    }

    bool getBoolProperty(const char* interface, const char* property,
                         bool& value)
    {
        int raw = 0;
        const int rc = sd_bus_get_property_trivial(
            bus_, thermal::kSensorService, sensorObject_.c_str(), interface,
            property, nullptr, 'b', &raw);
        if (rc < 0)
            return false;
        value = raw != 0;
        return true;
    }

    void refreshProperties()
    {
        bool available = false;
        bool warning = false;
        bool critical = false;
        double heartbeat = 0.0;
        const bool ok = getBoolProperty(thermal::kAvailabilityInterface,
                                        "Available", available) &&
            getBoolProperty(thermal::kWarningInterface, "WarningAlarmHigh",
                            warning) &&
            getBoolProperty(thermal::kCriticalInterface, "CriticalAlarmHigh",
                            critical) &&
            sd_bus_get_property_trivial(
                bus_, thermal::kSensorService, sensorObject_.c_str(),
                thermal::kValueInterface, "Value", nullptr, 'd',
                &heartbeat) >= 0;
        if (ok) {
            available_ = available;
            warningAlarm_ = warning;
            criticalAlarm_ = critical;
            receivedHeartbeat_ = true;
            lastUpdate_ = std::chrono::steady_clock::now();
        } else {
            available_ = false;
            receivedHeartbeat_ = false;
        }
        evaluate();
    }

    static int onPropertiesChanged(sd_bus_message*, void* userdata,
                                   sd_bus_error*)
    {
        static_cast<LedPolicy*>(userdata)->refreshProperties();
        return 0;
    }

    static int onNameOwnerChanged(sd_bus_message* message, void* userdata,
                                  sd_bus_error*)
    {
        auto* self = static_cast<LedPolicy*>(userdata);
        const char* name = nullptr;
        const char* oldOwner = nullptr;
        const char* newOwner = nullptr;
        const int rc = sd_bus_message_read(message, "sss", &name, &oldOwner,
                                           &newOwner);
        if (rc < 0)
            return rc;
        if (std::strcmp(name, thermal::kSensorService) != 0)
            return 0;
        if (!newOwner || !*newOwner) {
            self->available_ = false;
            self->receivedHeartbeat_ = false;
            self->evaluate();
        } else {
            self->refreshProperties();
        }
        return 0;
    }

    void armTimer(uint64_t delayUsec)
    {
        uint64_t now = 0;
        check(sd_event_now(event_, CLOCK_MONOTONIC, &now), "read event time");
        if (!timer_)
            check(sd_event_add_time(event_, &timer_, CLOCK_MONOTONIC,
                                    now + delayUsec, 1000, onTimer, this),
                  "create policy timer");
        else {
            check(sd_event_source_set_time(timer_, now + delayUsec),
                  "set policy timer");
            check(sd_event_source_set_enabled(timer_, SD_EVENT_ONESHOT),
                  "enable policy timer");
        }
    }

    static int onTimer(sd_event_source*, uint64_t, void* userdata)
    {
        auto* self = static_cast<LedPolicy*>(userdata);
        self->evaluate();
        self->armTimer(1000000);
        return 0;
    }

    std::map<std::string, std::string> config_;
    std::string sensorObject_;
    int timeoutSeconds_;
    int brightness_;
    std::string redPath_;
    std::string greenPath_;
    std::string bluePath_;
    sd_bus* bus_ = nullptr;
    sd_event* event_ = nullptr;
    sd_event_source* timer_ = nullptr;
    sd_bus_slot* propertiesSlot_ = nullptr;
    sd_bus_slot* ownerSlot_ = nullptr;
    bool available_ = false;
    bool warningAlarm_ = false;
    bool criticalAlarm_ = false;
    bool receivedHeartbeat_ = false;
    bool faultBlinkOn_ = false;
    thermal::State lastApplied_ = thermal::State::fault;
    std::chrono::steady_clock::time_point lastUpdate_ =
        std::chrono::steady_clock::now();
};

} // namespace

int main(int argc, char** argv)
{
    const std::string config = argc > 1 ? argv[1] :
        "/etc/rpi-openbmc-thermal-demo/thermal-policy.conf";
    try {
        LedPolicy policy(config);
        return policy.run();
    } catch (const std::exception& error) {
        std::cerr << "thermal_led_policy: " << error.what() << '\n';
        return 1;
    }
}
