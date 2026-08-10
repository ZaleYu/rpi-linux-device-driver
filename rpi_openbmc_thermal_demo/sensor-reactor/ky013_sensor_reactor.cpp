#include "thermal_common.hpp"

#include <systemd/sd-bus.h>
#include <systemd/sd-daemon.h>
#include <systemd/sd-event.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

void check(int rc, const char* operation)
{
    if (rc < 0)
        throw std::runtime_error(std::string(operation) + ": " +
                                 std::strerror(-rc));
}

class SensorInstance {
  public:
    SensorInstance(sd_bus* bus, thermal::SensorConfiguration config) :
        bus_(bus), config_(std::move(config)),
        objectPath_(thermal::sensorObjectPath(config_.name))
    {
        check(sd_bus_add_object_vtable(bus_, &valueSlot_, objectPath_.c_str(),
                                       thermal::kValueInterface, valueVtable,
                                       this), "register Sensor.Value");
        check(sd_bus_add_object_vtable(bus_, &availabilitySlot_,
                                       objectPath_.c_str(),
                                       thermal::kAvailabilityInterface,
                                       availabilityVtable, this),
              "register sensor availability");
        check(sd_bus_add_object_vtable(bus_, &warningSlot_, objectPath_.c_str(),
                                       thermal::kWarningInterface,
                                       warningVtable, this),
              "register warning threshold");
        check(sd_bus_add_object_vtable(bus_, &criticalSlot_, objectPath_.c_str(),
                                       thermal::kCriticalInterface,
                                       criticalVtable, this),
              "register critical threshold");
        check(sd_bus_add_object_vtable(bus_, &testSlot_, objectPath_.c_str(),
                                       thermal::kTestInterface, testVtable,
                                       this), "register test mode");
        sd_bus_emit_object_added(bus_, objectPath_.c_str());
        std::cout << "created sensor " << objectPath_ << " from "
                  << config_.configurationPath << '\n';
    }

    ~SensorInstance()
    {
        sd_bus_emit_object_removed(bus_, objectPath_.c_str());
        sd_bus_slot_unref(testSlot_);
        sd_bus_slot_unref(criticalSlot_);
        sd_bus_slot_unref(warningSlot_);
        sd_bus_slot_unref(availabilitySlot_);
        sd_bus_slot_unref(valueSlot_);
    }

    void update()
    {
        const bool oldAvailable = available_;
        const bool oldWarning = warningAlarm_;
        const bool oldCritical = criticalAlarm_;
        try {
            value_ = simulationActive_ ? injectedTemperature_ :
                                         readHardwareTemperature();
            available_ = true;
        } catch (const std::exception& error) {
            available_ = false;
            if (oldAvailable || firstUpdate_)
                std::cerr << config_.name << " unavailable: " << error.what()
                          << '\n';
        }
        updateAlarms();

        sd_bus_emit_properties_changed(bus_, objectPath_.c_str(),
                                       thermal::kValueInterface, "Value",
                                       nullptr);
        if (firstUpdate_ || available_ != oldAvailable)
            sd_bus_emit_properties_changed(bus_, objectPath_.c_str(),
                                           thermal::kAvailabilityInterface,
                                           "Available", nullptr);
        if (firstUpdate_ || warningAlarm_ != oldWarning)
            sd_bus_emit_properties_changed(bus_, objectPath_.c_str(),
                                           thermal::kWarningInterface,
                                           "WarningAlarmHigh", nullptr);
        if (firstUpdate_ || criticalAlarm_ != oldCritical)
            sd_bus_emit_properties_changed(bus_, objectPath_.c_str(),
                                           thermal::kCriticalInterface,
                                           "CriticalAlarmHigh", nullptr);
        firstUpdate_ = false;
    }

  private:
    std::string findTemperatureInput() const
    {
        const fs::path root("/sys/class/hwmon");
        if (!fs::exists(root))
            throw std::runtime_error("/sys/class/hwmon is unavailable");
        for (const auto& entry : fs::directory_iterator(root)) {
            std::ifstream name(entry.path() / "name");
            std::string value;
            if (name && std::getline(name, value) &&
                thermal::trim(value) == config_.hwmonName) {
                const fs::path input = entry.path() / config_.input;
                if (fs::exists(input))
                    return input.string();
            }
        }
        throw std::runtime_error(config_.hwmonName + " " + config_.input +
                                 " not found");
    }

    double readHardwareTemperature()
    {
        if (hwmonPath_.empty() || !fs::exists(hwmonPath_))
            hwmonPath_ = findTemperatureInput();
        std::ifstream input(hwmonPath_);
        long millidegrees = 0;
        if (!(input >> millidegrees)) {
            hwmonPath_.clear();
            throw std::runtime_error("failed to read hwmon input");
        }
        const double temperature = millidegrees / 1000.0;
        if (!std::isfinite(temperature) || temperature < config_.minValue ||
            temperature > config_.maxValue)
            throw std::runtime_error("temperature is outside configured range");
        return temperature;
    }

    void updateAlarms()
    {
        if (!available_) {
            warningAlarm_ = false;
            criticalAlarm_ = false;
            return;
        }
        criticalAlarm_ = criticalAlarm_ ?
            value_ >= config_.criticalHigh - config_.hysteresis :
            value_ >= config_.criticalHigh;
        warningAlarm_ = warningAlarm_ ?
            value_ >= config_.warningHigh - config_.hysteresis :
            value_ >= config_.warningHigh;
    }

    static int getValue(sd_bus*, const char*, const char*, const char*,
                        sd_bus_message* reply, void* userdata, sd_bus_error*)
    {
        return sd_bus_message_append(reply, "d",
            static_cast<SensorInstance*>(userdata)->value_);
    }
    static int getAvailable(sd_bus*, const char*, const char*, const char*,
                            sd_bus_message* reply, void* userdata, sd_bus_error*)
    {
        return sd_bus_message_append(reply, "b",
            static_cast<SensorInstance*>(userdata)->available_);
    }
    static int getUnit(sd_bus*, const char*, const char*, const char*,
                       sd_bus_message* reply, void*, sd_bus_error*)
    {
        return sd_bus_message_append(
            reply, "s", "xyz.openbmc_project.Sensor.Value.Unit.DegreesC");
    }
    static int getRange(sd_bus*, const char*, const char*, const char* property,
                        sd_bus_message* reply, void* userdata, sd_bus_error*)
    {
        const auto* self = static_cast<SensorInstance*>(userdata);
        const double value = std::strcmp(property, "MinValue") == 0 ?
            self->config_.minValue : self->config_.maxValue;
        return sd_bus_message_append(reply, "d", value);
    }
    static int getThreshold(sd_bus*, const char*, const char*,
                            const char* property, sd_bus_message* reply,
                            void* userdata, sd_bus_error*)
    {
        const auto* self = static_cast<SensorInstance*>(userdata);
        const double value = std::strcmp(property, "WarningHigh") == 0 ?
            self->config_.warningHigh : self->config_.criticalHigh;
        return sd_bus_message_append(reply, "d", value);
    }
    static int getAlarm(sd_bus*, const char*, const char*, const char* property,
                        sd_bus_message* reply, void* userdata, sd_bus_error*)
    {
        const auto* self = static_cast<SensorInstance*>(userdata);
        const bool value = std::strcmp(property, "WarningAlarmHigh") == 0 ?
            self->warningAlarm_ : self->criticalAlarm_;
        return sd_bus_message_append(reply, "b", value);
    }
    static int getSimulationActive(sd_bus*, const char*, const char*,
                                   const char*, sd_bus_message* reply,
                                   void* userdata, sd_bus_error*)
    {
        return sd_bus_message_append(reply, "b",
            static_cast<SensorInstance*>(userdata)->simulationActive_);
    }
    static int getInjectedTemperature(sd_bus*, const char*, const char*,
                                      const char*, sd_bus_message* reply,
                                      void* userdata, sd_bus_error*)
    {
        return sd_bus_message_append(reply, "d",
            static_cast<SensorInstance*>(userdata)->injectedTemperature_);
    }
    static int injectTemperature(sd_bus_message* message, void* userdata,
                                 sd_bus_error* error)
    {
        auto* self = static_cast<SensorInstance*>(userdata);
        double temperature = 0.0;
        int rc = sd_bus_message_read(message, "d", &temperature);
        if (rc < 0)
            return rc;
        if (!std::isfinite(temperature) || temperature < self->config_.minValue ||
            temperature > self->config_.maxValue)
            return sd_bus_error_setf(error, SD_BUS_ERROR_INVALID_ARGS,
                                     "temperature is outside configured range");
        self->simulationActive_ = true;
        self->injectedTemperature_ = temperature;
        sd_bus_emit_properties_changed(self->bus_, self->objectPath_.c_str(),
                                       thermal::kTestInterface,
                                       "SimulationActive",
                                       "InjectedTemperature", nullptr);
        self->update();
        return sd_bus_reply_method_return(message, "");
    }
    static int clearInjection(sd_bus_message* message, void* userdata,
                              sd_bus_error*)
    {
        auto* self = static_cast<SensorInstance*>(userdata);
        self->simulationActive_ = false;
        self->hwmonPath_.clear();
        sd_bus_emit_properties_changed(self->bus_, self->objectPath_.c_str(),
                                       thermal::kTestInterface,
                                       "SimulationActive", nullptr);
        self->update();
        return sd_bus_reply_method_return(message, "");
    }

    static const sd_bus_vtable valueVtable[];
    static const sd_bus_vtable availabilityVtable[];
    static const sd_bus_vtable warningVtable[];
    static const sd_bus_vtable criticalVtable[];
    static const sd_bus_vtable testVtable[];

    sd_bus* bus_;
    thermal::SensorConfiguration config_;
    std::string objectPath_;
    std::string hwmonPath_;
    sd_bus_slot* valueSlot_ = nullptr;
    sd_bus_slot* availabilitySlot_ = nullptr;
    sd_bus_slot* warningSlot_ = nullptr;
    sd_bus_slot* criticalSlot_ = nullptr;
    sd_bus_slot* testSlot_ = nullptr;
    double value_ = 0.0;
    double injectedTemperature_ = 25.0;
    bool available_ = false;
    bool simulationActive_ = false;
    bool warningAlarm_ = false;
    bool criticalAlarm_ = false;
    bool firstUpdate_ = true;
};

const sd_bus_vtable SensorInstance::valueVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Value", "d", getValue, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("Unit", "s", getUnit, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("MinValue", "d", getRange, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("MaxValue", "d", getRange, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_VTABLE_END
};
const sd_bus_vtable SensorInstance::availabilityVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Available", "b", getAvailable, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END
};
const sd_bus_vtable SensorInstance::warningVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("WarningHigh", "d", getThreshold, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("WarningAlarmHigh", "b", getAlarm, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END
};
const sd_bus_vtable SensorInstance::criticalVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("CriticalHigh", "d", getThreshold, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("CriticalAlarmHigh", "b", getAlarm, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END
};
const sd_bus_vtable SensorInstance::testVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("InjectTemperature", "d", "", injectTemperature, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ClearInjection", "", "", clearInjection, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_PROPERTY("SimulationActive", "b", getSimulationActive, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("InjectedTemperature", "d", getInjectedTemperature, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END
};

class SensorReactor {
  public:
    ~SensorReactor()
    {
        sensors_.clear();
        sd_event_source_unref(timer_);
        sd_bus_slot_unref(configurationSignalSlot_);
        sd_bus_slot_unref(ownerSlot_);
        sd_bus_slot_unref(objectManagerSlot_);
        sd_bus_unref(bus_);
        sd_event_unref(event_);
    }

    int run()
    {
        check(sd_event_default(&event_), "create event loop");
        check(sd_bus_default_system(&bus_), "connect to system bus");
        check(sd_bus_attach_event(bus_, event_, SD_EVENT_PRIORITY_NORMAL),
              "attach D-Bus to event loop");
        check(sd_bus_add_object_manager(bus_, &objectManagerSlot_,
                                        "/xyz/openbmc_project/sensors"),
              "register sensor object manager");
        check(sd_bus_match_signal(bus_, &configurationSignalSlot_,
                                  thermal::kConfigurationService,
                                  thermal::kConfigurationRoot,
                                  thermal::kConfigurationManagerInterface,
                                  "ConfigurationsChanged",
                                  onConfigurationsChanged, this),
              "subscribe to configuration changes");
        check(sd_bus_match_signal(bus_, &ownerSlot_, "org.freedesktop.DBus",
                                  "/org/freedesktop/DBus",
                                  "org.freedesktop.DBus", "NameOwnerChanged",
                                  onNameOwnerChanged, this),
              "subscribe to configuration ownership");
        check(sd_bus_request_name(bus_, thermal::kSensorService, 0),
              "request sensor service name");
        rebuild(false);
        armTimer(1);
        sd_notify(0, "READY=1");
        std::cout << "KY-013 dynamic sensor reactor ready\n";
        return sd_event_loop(event_);
    }

  private:
    std::vector<thermal::SensorConfiguration> fetchConfigurations()
    {
        sd_bus_error error = SD_BUS_ERROR_NULL;
        sd_bus_message* reply = nullptr;
        const int callRc = sd_bus_call_method(
            bus_, thermal::kConfigurationService, thermal::kConfigurationRoot,
            thermal::kConfigurationManagerInterface, "ListConfigurations",
            &error, &reply, "");
        if (callRc < 0) {
            const std::string detail = error.message ? error.message :
                                                       std::strerror(-callRc);
            sd_bus_error_free(&error);
            sd_bus_message_unref(reply);
            throw std::runtime_error("ListConfigurations: " + detail);
        }
        sd_bus_error_free(&error);

        std::vector<thermal::SensorConfiguration> result;
        int rc = sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY,
                                                "(ssssddddd)");
        while (rc > 0 && (rc = sd_bus_message_enter_container(
                              reply, SD_BUS_TYPE_STRUCT, "ssssddddd")) > 0) {
            const char* path = nullptr;
            const char* name = nullptr;
            const char* hwmon = nullptr;
            const char* input = nullptr;
            thermal::SensorConfiguration config;
            rc = sd_bus_message_read(reply, "ssssddddd", &path, &name, &hwmon,
                                     &input, &config.warningHigh,
                                     &config.criticalHigh, &config.hysteresis,
                                     &config.minValue, &config.maxValue);
            if (rc < 0)
                break;
            config.configurationPath = path;
            config.name = name;
            config.hwmonName = hwmon;
            config.input = input;
            result.push_back(std::move(config));
            rc = sd_bus_message_exit_container(reply);
        }
        if (rc >= 0)
            rc = sd_bus_message_exit_container(reply);
        sd_bus_message_unref(reply);
        check(rc, "decode sensor configurations");
        return result;
    }

    void rebuild(bool logFailure)
    {
        try {
            auto configurations = fetchConfigurations();
            sensors_.clear();
            for (auto& configuration : configurations)
                sensors_.push_back(std::make_unique<SensorInstance>(
                    bus_, std::move(configuration)));
            for (auto& sensor : sensors_)
                sensor->update();
        } catch (const std::exception& error) {
            sensors_.clear();
            if (logFailure)
                std::cerr << "configuration unavailable: " << error.what() << '\n';
        }
    }

    static int onConfigurationsChanged(sd_bus_message*, void* userdata,
                                       sd_bus_error*)
    {
        static_cast<SensorReactor*>(userdata)->rebuild(true);
        return 0;
    }

    static int onNameOwnerChanged(sd_bus_message* message, void* userdata,
                                  sd_bus_error*)
    {
        auto* self = static_cast<SensorReactor*>(userdata);
        const char* name = nullptr;
        const char* oldOwner = nullptr;
        const char* newOwner = nullptr;
        const int rc = sd_bus_message_read(message, "sss", &name, &oldOwner,
                                           &newOwner);
        if (rc < 0)
            return rc;
        if (std::strcmp(name, thermal::kConfigurationService) == 0) {
            if (!newOwner || !*newOwner)
                self->sensors_.clear();
            else
                self->rebuild(true);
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
                  "create sample timer");
        else {
            check(sd_event_source_set_time(timer_, now + delayUsec),
                  "set sample timer");
            check(sd_event_source_set_enabled(timer_, SD_EVENT_ONESHOT),
                  "enable sample timer");
        }
    }

    static int onTimer(sd_event_source*, uint64_t, void* userdata)
    {
        auto* self = static_cast<SensorReactor*>(userdata);
        for (auto& sensor : self->sensors_)
            sensor->update();
        self->armTimer(1000000);
        return 0;
    }

    sd_bus* bus_ = nullptr;
    sd_event* event_ = nullptr;
    sd_event_source* timer_ = nullptr;
    sd_bus_slot* objectManagerSlot_ = nullptr;
    sd_bus_slot* configurationSignalSlot_ = nullptr;
    sd_bus_slot* ownerSlot_ = nullptr;
    std::vector<std::unique_ptr<SensorInstance>> sensors_;
};

} // namespace

int main()
{
    try {
        SensorReactor reactor;
        return reactor.run();
    } catch (const std::exception& error) {
        std::cerr << "ky013_sensor_reactor: " << error.what() << '\n';
        return 1;
    }
}
