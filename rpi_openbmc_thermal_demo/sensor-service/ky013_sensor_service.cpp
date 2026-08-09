#include "thermal_common.hpp"

#include <systemd/sd-bus.h>
#include <systemd/sd-daemon.h>
#include <systemd/sd-event.h>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

class SensorService {
  public:
    explicit SensorService(const std::string& configPath)
    {
        const auto config = thermal::readConfig(configPath);
        warningHigh_ = thermal::configNumber<double>(
            config, "Threshold.Warm", 30.0);
        criticalHigh_ = thermal::configNumber<double>(
            config, "Threshold.Critical", 38.0);
        hysteresis_ = thermal::configNumber<double>(
            config, "Threshold.Hysteresis", 2.0);
        if (!(warningHigh_ < criticalHigh_) || hysteresis_ < 0.0)
            throw std::invalid_argument("invalid temperature thresholds");
    }

    ~SensorService()
    {
        sd_event_source_unref(timer_);
        sd_bus_slot_unref(valueSlot_);
        sd_bus_slot_unref(availabilitySlot_);
        sd_bus_slot_unref(warningSlot_);
        sd_bus_slot_unref(criticalSlot_);
        sd_bus_slot_unref(testSlot_);
        sd_bus_slot_unref(managerSlot_);
        sd_bus_unref(bus_);
        sd_event_unref(event_);
    }

    int run()
    {
        check(sd_event_default(&event_), "create event loop");
        check(sd_bus_default_system(&bus_), "connect to system bus");
        check(sd_bus_attach_event(bus_, event_, SD_EVENT_PRIORITY_NORMAL),
              "attach D-Bus to event loop");

        check(sd_bus_add_object_vtable(bus_, &valueSlot_, thermal::kObject,
                                       thermal::kValueInterface, valueVtable,
                                       this), "register Sensor.Value");
        check(sd_bus_add_object_vtable(bus_, &availabilitySlot_,
                                       thermal::kObject,
                                       thermal::kAvailabilityInterface,
                                       availabilityVtable, this),
              "register sensor availability");
        check(sd_bus_add_object_vtable(bus_, &warningSlot_, thermal::kObject,
                                       thermal::kWarningInterface,
                                       warningVtable, this),
              "register Warning threshold");
        check(sd_bus_add_object_vtable(bus_, &criticalSlot_, thermal::kObject,
                                       thermal::kCriticalInterface,
                                       criticalVtable, this),
              "register Critical threshold");
        check(sd_bus_add_object_vtable(bus_, &testSlot_, thermal::kObject,
                                       thermal::kTestInterface, testVtable,
                                       this), "register test mode");
        check(sd_bus_add_object_manager(bus_, &managerSlot_,
                                        "/xyz/openbmc_project/sensors"),
              "register object manager");
        check(sd_bus_request_name(bus_, thermal::kService, 0),
              "request service name");

        armTimer(1);
        update();
        sd_notify(0, "READY=1");
        std::cout << "KY-013 D-Bus sensor service ready\n";
        return sd_event_loop(event_);
    }

  private:
    static void check(int rc, const char* operation)
    {
        if (rc < 0)
            throw std::runtime_error(std::string(operation) + ": " +
                                     std::strerror(-rc));
    }

    std::string findTemperatureInput() const
    {
        const fs::path root("/sys/class/hwmon");
        if (!fs::exists(root))
            throw std::runtime_error("/sys/class/hwmon is unavailable");

        for (const auto& entry : fs::directory_iterator(root)) {
            std::ifstream name(entry.path() / "name");
            std::string value;
            if (name && std::getline(name, value) &&
                thermal::trim(value) == "rpi_ky013_hwmon") {
                const fs::path input = entry.path() / "temp1_input";
                if (fs::exists(input))
                    return input.string();
            }
        }
        throw std::runtime_error("rpi_ky013_hwmon temp1_input not found");
    }

    double readHardwareTemperature()
    {
        if (hwmonPath_.empty() || !fs::exists(hwmonPath_))
            hwmonPath_ = findTemperatureInput();

        std::ifstream input(hwmonPath_);
        long millidegrees = 0;
        if (!(input >> millidegrees)) {
            hwmonPath_.clear();
            throw std::runtime_error("failed to read KY-013 temperature");
        }
        const double temperature = millidegrees / 1000.0;
        if (!std::isfinite(temperature) || temperature < -40.0 ||
            temperature > 125.0)
            throw std::runtime_error("KY-013 temperature is out of range");
        return temperature;
    }

    void updateAlarms()
    {
        if (!available_) {
            warningAlarm_ = false;
            criticalAlarm_ = false;
            return;
        }

        if (criticalAlarm_)
            criticalAlarm_ = value_ >= criticalHigh_ - hysteresis_;
        else
            criticalAlarm_ = value_ >= criticalHigh_;

        if (warningAlarm_)
            warningAlarm_ = value_ >= warningHigh_ - hysteresis_;
        else
            warningAlarm_ = value_ >= warningHigh_;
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
                std::cerr << "sensor unavailable: " << error.what() << '\n';
        }
        updateAlarms();

        /*
         * Emit a one-second heartbeat even when the numerical value is
         * unchanged. The policy daemon uses this event to detect a stale or
         * wedged publisher independently of D-Bus name ownership.
         */
        sd_bus_emit_properties_changed(bus_, thermal::kObject,
                                       thermal::kValueInterface,
                                       "Value", nullptr);
        if (firstUpdate_ || available_ != oldAvailable) {
            sd_bus_emit_properties_changed(bus_, thermal::kObject,
                                           thermal::kAvailabilityInterface,
                                           "Available", nullptr);
        }
        if (firstUpdate_ || warningAlarm_ != oldWarning) {
            sd_bus_emit_properties_changed(bus_, thermal::kObject,
                                           thermal::kWarningInterface,
                                           "WarningAlarmHigh", nullptr);
        }
        if (firstUpdate_ || criticalAlarm_ != oldCritical) {
            sd_bus_emit_properties_changed(bus_, thermal::kObject,
                                           thermal::kCriticalInterface,
                                           "CriticalAlarmHigh", nullptr);
        }
        firstUpdate_ = false;
    }

    void armTimer(uint64_t delayUsec)
    {
        uint64_t now = 0;
        check(sd_event_now(event_, CLOCK_MONOTONIC, &now), "read event time");
        if (!timer_) {
            check(sd_event_add_time(event_, &timer_, CLOCK_MONOTONIC,
                                    now + delayUsec, 1000, onTimer, this),
                  "create sample timer");
        } else {
            check(sd_event_source_set_time(timer_, now + delayUsec),
                  "set sample timer");
            check(sd_event_source_set_enabled(timer_, SD_EVENT_ONESHOT),
                  "enable sample timer");
        }
    }

    static int onTimer(sd_event_source*, uint64_t, void* userdata)
    {
        auto* self = static_cast<SensorService*>(userdata);
        self->update();
        self->armTimer(1000000);
        return 0;
    }

    static int getValue(sd_bus*, const char*, const char*, const char*,
                        sd_bus_message* reply, void* userdata, sd_bus_error*)
    {
        auto* self = static_cast<SensorService*>(userdata);
        return sd_bus_message_append(reply, "d", self->value_);
    }

    static int getAvailable(sd_bus*, const char*, const char*, const char*,
                            sd_bus_message* reply, void* userdata,
                            sd_bus_error*)
    {
        auto* self = static_cast<SensorService*>(userdata);
        return sd_bus_message_append(reply, "b", self->available_);
    }

    static int getRange(sd_bus*, const char*, const char*,
                        const char* property, sd_bus_message* reply, void*,
                        sd_bus_error*)
    {
        const double range = std::string(property) == "MinValue" ? -40.0 :
                                                                   125.0;
        return sd_bus_message_append(reply, "d", range);
    }

    static int getUnit(sd_bus*, const char*, const char*, const char*,
                       sd_bus_message* reply, void*, sd_bus_error*)
    {
        return sd_bus_message_append(
            reply, "s", "xyz.openbmc_project.Sensor.Value.Unit.DegreesC");
    }

    static int getWarningHigh(sd_bus*, const char*, const char*, const char*,
                              sd_bus_message* reply, void* userdata,
                              sd_bus_error*)
    {
        auto* self = static_cast<SensorService*>(userdata);
        return sd_bus_message_append(reply, "d", self->warningHigh_);
    }

    static int getCriticalHigh(sd_bus*, const char*, const char*, const char*,
                               sd_bus_message* reply, void* userdata,
                               sd_bus_error*)
    {
        auto* self = static_cast<SensorService*>(userdata);
        return sd_bus_message_append(reply, "d", self->criticalHigh_);
    }

    static int getWarningAlarm(sd_bus*, const char*, const char*, const char*,
                               sd_bus_message* reply, void* userdata,
                               sd_bus_error*)
    {
        auto* self = static_cast<SensorService*>(userdata);
        return sd_bus_message_append(reply, "b", self->warningAlarm_);
    }

    static int getCriticalAlarm(sd_bus*, const char*, const char*, const char*,
                                sd_bus_message* reply, void* userdata,
                                sd_bus_error*)
    {
        auto* self = static_cast<SensorService*>(userdata);
        return sd_bus_message_append(reply, "b", self->criticalAlarm_);
    }

    static int getSimulationActive(sd_bus*, const char*, const char*,
                                   const char*, sd_bus_message* reply,
                                   void* userdata, sd_bus_error*)
    {
        auto* self = static_cast<SensorService*>(userdata);
        return sd_bus_message_append(reply, "b", self->simulationActive_);
    }

    static int getInjectedTemperature(sd_bus*, const char*, const char*,
                                      const char*, sd_bus_message* reply,
                                      void* userdata, sd_bus_error*)
    {
        auto* self = static_cast<SensorService*>(userdata);
        return sd_bus_message_append(reply, "d", self->injectedTemperature_);
    }

    static int injectTemperature(sd_bus_message* message, void* userdata,
                                 sd_bus_error* error)
    {
        auto* self = static_cast<SensorService*>(userdata);
        double temperature = 0.0;
        int rc = sd_bus_message_read(message, "d", &temperature);
        if (rc < 0)
            return rc;
        if (!std::isfinite(temperature) || temperature < -40.0 ||
            temperature > 125.0) {
            return sd_bus_error_setf(error, SD_BUS_ERROR_INVALID_ARGS,
                                     "temperature must be -40..125 degrees C");
        }

        self->simulationActive_ = true;
        self->injectedTemperature_ = temperature;
        std::cout << "SIMULATED temperature enabled: " << temperature
                  << " C\n";
        sd_bus_emit_properties_changed(self->bus_, thermal::kObject,
                                       thermal::kTestInterface,
                                       "SimulationActive",
                                       "InjectedTemperature", nullptr);
        self->update();
        return sd_bus_reply_method_return(message, "");
    }

    static int clearInjection(sd_bus_message* message, void* userdata,
                              sd_bus_error*)
    {
        auto* self = static_cast<SensorService*>(userdata);
        self->simulationActive_ = false;
        std::cout << "SIMULATED temperature disabled; hardware mode restored\n";
        sd_bus_emit_properties_changed(self->bus_, thermal::kObject,
                                       thermal::kTestInterface,
                                       "SimulationActive", nullptr);
        self->hwmonPath_.clear();
        self->update();
        return sd_bus_reply_method_return(message, "");
    }

    static const sd_bus_vtable valueVtable[];
    static const sd_bus_vtable availabilityVtable[];
    static const sd_bus_vtable warningVtable[];
    static const sd_bus_vtable criticalVtable[];
    static const sd_bus_vtable testVtable[];

    sd_bus* bus_ = nullptr;
    sd_event* event_ = nullptr;
    sd_event_source* timer_ = nullptr;
    sd_bus_slot* valueSlot_ = nullptr;
    sd_bus_slot* availabilitySlot_ = nullptr;
    sd_bus_slot* warningSlot_ = nullptr;
    sd_bus_slot* criticalSlot_ = nullptr;
    sd_bus_slot* testSlot_ = nullptr;
    sd_bus_slot* managerSlot_ = nullptr;

    std::string hwmonPath_;
    double value_ = 0.0;
    double injectedTemperature_ = 25.0;
    double warningHigh_ = 30.0;
    double criticalHigh_ = 38.0;
    double hysteresis_ = 2.0;
    bool available_ = false;
    bool simulationActive_ = false;
    bool warningAlarm_ = false;
    bool criticalAlarm_ = false;
    bool firstUpdate_ = true;
};

const sd_bus_vtable SensorService::valueVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Value", "d", getValue, 0,
                    SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("Unit", "s", getUnit, 0,
                    SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("MinValue", "d", getRange, 0,
                    SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("MaxValue", "d", getRange, 0,
                    SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_VTABLE_END
};

const sd_bus_vtable SensorService::availabilityVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Available", "b", getAvailable, 0,
                    SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END
};

const sd_bus_vtable SensorService::warningVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("WarningHigh", "d", getWarningHigh, 0,
                    SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("WarningAlarmHigh", "b", getWarningAlarm, 0,
                    SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END
};

const sd_bus_vtable SensorService::criticalVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("CriticalHigh", "d", getCriticalHigh, 0,
                    SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("CriticalAlarmHigh", "b", getCriticalAlarm, 0,
                    SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END
};

const sd_bus_vtable SensorService::testVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("InjectTemperature", "d", "", injectTemperature,
                  SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ClearInjection", "", "", clearInjection,
                  SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_PROPERTY("SimulationActive", "b", getSimulationActive, 0,
                    SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("InjectedTemperature", "d", getInjectedTemperature, 0,
                    SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END
};

int main(int argc, char** argv)
{
    const std::string config = argc > 1 ? argv[1] :
        "/etc/rpi-openbmc-thermal-demo/thermal-policy.conf";
    try {
        SensorService service(config);
        return service.run();
    } catch (const std::exception& error) {
        std::cerr << "ky013_sensor_service: " << error.what() << '\n';
        return 1;
    }
}
