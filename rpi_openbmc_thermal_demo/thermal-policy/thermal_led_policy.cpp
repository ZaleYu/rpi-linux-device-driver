#include "thermal_common.hpp"

#include <systemd/sd-bus.h>
#include <systemd/sd-daemon.h>
#include <systemd/sd-event.h>

#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

class LedPolicy {
  public:
    explicit LedPolicy(const std::string& configPath) :
        config_(thermal::readConfig(configPath)),
        machine_(thermal::configNumber<double>(config_, "Threshold.Warm", 30.0),
                 thermal::configNumber<double>(config_, "Threshold.Critical", 38.0),
                 thermal::configNumber<double>(config_, "Threshold.Hysteresis", 2.0)),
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
        if (timeoutSeconds_ < 1 || brightness_ < 1 || brightness_ > 255)
            throw std::invalid_argument("invalid timing or LED configuration");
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
        check(sd_bus_match_signal(bus_, &propertiesSlot_, thermal::kService,
                                  thermal::kObject,
                                  "org.freedesktop.DBus.Properties",
                                  "PropertiesChanged", onPropertiesChanged,
                                  this), "subscribe to sensor properties");
        check(sd_bus_match_signal(bus_, &ownerSlot_,
                                  "org.freedesktop.DBus",
                                  "/org/freedesktop/DBus",
                                  "org.freedesktop.DBus", "NameOwnerChanged",
                                  onNameOwnerChanged, this),
              "subscribe to service ownership");

        refreshProperties();
        armTimer(1);
        sd_notify(0, "READY=1");
        std::cout << "thermal LED policy ready\n";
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
        const bool stale = !receivedValue_ ||
            std::chrono::duration_cast<std::chrono::seconds>(now - lastUpdate_)
                    .count() > timeoutSeconds_;
        if (!available_ || stale) {
            applyState(machine_.fault());
            return;
        }
        faultBlinkOn_ = false;
        applyState(machine_.update(value_));
    }

    bool getDoubleProperty(const char* interface, const char* property,
                           double& value)
    {
        return sd_bus_get_property_trivial(bus_, thermal::kService,
                                           thermal::kObject, interface,
                                           property, nullptr, 'd', &value) >= 0;
    }

    bool getBoolProperty(const char* interface, const char* property,
                         bool& value)
    {
        int raw = 0;
        const int rc = sd_bus_get_property_trivial(
            bus_, thermal::kService, thermal::kObject, interface, property,
            nullptr, 'b', &raw);
        if (rc < 0)
            return false;
        value = raw != 0;
        return true;
    }

    void refreshProperties()
    {
        double value = 0.0;
        bool available = false;
        if (getDoubleProperty(thermal::kValueInterface, "Value", value) &&
            getBoolProperty(thermal::kAvailabilityInterface, "Available",
                            available)) {
            value_ = value;
            available_ = available;
            receivedValue_ = true;
            lastUpdate_ = std::chrono::steady_clock::now();
        } else {
            available_ = false;
            receivedValue_ = false;
        }
        evaluate();
    }

    static int onPropertiesChanged(sd_bus_message* message, void* userdata,
                                   sd_bus_error*)
    {
        auto* self = static_cast<LedPolicy*>(userdata);
        const char* interface = nullptr;
        int rc = sd_bus_message_read(message, "s", &interface);
        if (rc < 0 || (std::string(interface) != thermal::kValueInterface &&
                       std::string(interface) !=
                           thermal::kAvailabilityInterface))
            return rc < 0 ? rc : 0;

        rc = sd_bus_message_enter_container(message, SD_BUS_TYPE_ARRAY, "{sv}");
        if (rc < 0)
            return rc;
        while ((rc = sd_bus_message_enter_container(
                    message, SD_BUS_TYPE_DICT_ENTRY, "sv")) > 0) {
            const char* key = nullptr;
            rc = sd_bus_message_read(message, "s", &key);
            if (rc < 0)
                return rc;
            rc = sd_bus_message_enter_container(message, SD_BUS_TYPE_VARIANT,
                                                nullptr);
            if (rc < 0)
                return rc;
            if (std::string(key) == "Value") {
                rc = sd_bus_message_read(message, "d", &self->value_);
                self->receivedValue_ = rc >= 0;
            } else if (std::string(key) == "Available") {
                int raw = 0;
                rc = sd_bus_message_read(message, "b", &raw);
                self->available_ = raw != 0;
            } else {
                rc = sd_bus_message_skip(message, nullptr);
            }
            if (rc < 0)
                return rc;
            rc = sd_bus_message_exit_container(message);
            if (rc < 0)
                return rc;
            rc = sd_bus_message_exit_container(message);
            if (rc < 0)
                return rc;
        }
        if (rc < 0)
            return rc;
        rc = sd_bus_message_exit_container(message);
        if (rc < 0)
            return rc;

        self->lastUpdate_ = std::chrono::steady_clock::now();
        self->evaluate();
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
        if (std::string(name) != thermal::kService)
            return 0;
        if (!newOwner || !*newOwner) {
            self->available_ = false;
            self->receivedValue_ = false;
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
        if (!timer_) {
            check(sd_event_add_time(event_, &timer_, CLOCK_MONOTONIC,
                                    now + delayUsec, 1000, onTimer, this),
                  "create policy timer");
        } else {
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
    thermal::ThresholdMachine machine_;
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

    double value_ = 0.0;
    bool available_ = false;
    bool receivedValue_ = false;
    bool faultBlinkOn_ = false;
    thermal::State lastApplied_ = thermal::State::fault;
    std::chrono::steady_clock::time_point lastUpdate_ =
        std::chrono::steady_clock::now();
};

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
