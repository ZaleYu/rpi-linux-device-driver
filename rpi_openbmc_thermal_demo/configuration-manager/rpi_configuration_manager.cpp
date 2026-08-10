#include "thermal_common.hpp"

#include <json-c/json.h>
#include <systemd/sd-bus.h>
#include <systemd/sd-daemon.h>
#include <systemd/sd-event.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

class JsonHandle {
  public:
    explicit JsonHandle(const std::string& path) : value_(json_object_from_file(path.c_str()))
    {
        if (!value_)
            throw std::runtime_error("cannot parse Entity Manager JSON: " + path);
    }
    ~JsonHandle() { json_object_put(value_); }
    json_object* get() const { return value_; }
  private:
    json_object* value_ = nullptr;
};

json_object* requiredObject(json_object* parent, const char* key,
                            json_type type)
{
    json_object* value = nullptr;
    if (!json_object_object_get_ex(parent, key, &value) ||
        !json_object_is_type(value, type))
        throw std::runtime_error(std::string("missing or invalid JSON field: ") + key);
    return value;
}

std::string requiredString(json_object* parent, const char* key)
{
    return json_object_get_string(requiredObject(parent, key, json_type_string));
}

std::string optionalString(json_object* parent, const char* key,
                           const std::string& fallback)
{
    json_object* value = nullptr;
    if (!json_object_object_get_ex(parent, key, &value))
        return fallback;
    if (!json_object_is_type(value, json_type_string))
        throw std::runtime_error(std::string("invalid JSON string: ") + key);
    return json_object_get_string(value);
}

double optionalDouble(json_object* parent, const char* key, double fallback)
{
    json_object* value = nullptr;
    if (!json_object_object_get_ex(parent, key, &value))
        return fallback;
    if (!json_object_is_type(value, json_type_double) &&
        !json_object_is_type(value, json_type_int))
        throw std::runtime_error(std::string("invalid JSON number: ") + key);
    return json_object_get_double(value);
}

std::vector<thermal::SensorConfiguration> loadConfigurations(
    const std::string& path)
{
    JsonHandle document(path);
    auto* exposes = requiredObject(document.get(), "Exposes", json_type_array);
    std::vector<thermal::SensorConfiguration> configurations;
    std::set<std::string> names;

    const auto count = json_object_array_length(exposes);
    for (std::size_t index = 0; index < count; ++index) {
        auto* expose = json_object_array_get_idx(exposes, index);
        if (!json_object_is_type(expose, json_type_object))
            throw std::runtime_error("Exposes entries must be JSON objects");
        if (requiredString(expose, "Type") != "RPiKY013")
            continue;

        thermal::SensorConfiguration config;
        config.name = requiredString(expose, "Name");
        config.hwmonName = optionalString(expose, "HwmonName", "rpi_ky013_hwmon");
        config.input = optionalString(expose, "Input", "temp1_input");
        config.hysteresis = optionalDouble(expose, "Hysteresis", 2.0);
        config.minValue = optionalDouble(expose, "MinValue", -40.0);
        config.maxValue = optionalDouble(expose, "MaxValue", 125.0);

        auto* thresholds = requiredObject(expose, "Thresholds", json_type_array);
        bool warningFound = false;
        bool criticalFound = false;
        const auto thresholdCount = json_object_array_length(thresholds);
        for (std::size_t thresholdIndex = 0; thresholdIndex < thresholdCount;
             ++thresholdIndex) {
            auto* threshold = json_object_array_get_idx(thresholds, thresholdIndex);
            const int severity = static_cast<int>(optionalDouble(
                threshold, "Severity", -1));
            const double value = optionalDouble(threshold, "Value", NAN);
            if (!std::isfinite(value))
                throw std::runtime_error("threshold Value is required");
            if (severity == 0) {
                config.warningHigh = value;
                warningFound = true;
            } else if (severity == 1) {
                config.criticalHigh = value;
                criticalFound = true;
            }
        }

        if (!warningFound || !criticalFound ||
            !(config.warningHigh < config.criticalHigh) ||
            config.hysteresis < 0.0 ||
            !(config.minValue < config.maxValue))
            throw std::runtime_error("invalid thresholds for " + config.name);
        if (!names.insert(config.name).second)
            throw std::runtime_error("duplicate sensor Name: " + config.name);

        config.configurationPath = std::string(thermal::kConfigurationRoot) +
                                   "/" + thermal::dbusName(config.name);
        configurations.push_back(std::move(config));
    }
    if (configurations.empty())
        throw std::runtime_error("no RPiKY013 entry in Exposes");
    return configurations;
}

class ConfigurationManager {
  public:
    explicit ConfigurationManager(std::string path) : path_(std::move(path)) {}

    ~ConfigurationManager()
    {
        objects_.clear();
        sd_event_source_unref(timer_);
        sd_bus_slot_unref(managerInterfaceSlot_);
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
                                        thermal::kConfigurationRoot),
              "register configuration object manager");
        check(sd_bus_add_object_vtable(bus_, &managerInterfaceSlot_,
                                       thermal::kConfigurationRoot,
                                       thermal::kConfigurationManagerInterface,
                                       managerVtable, this),
              "register configuration manager interface");
        reload(false);
        check(sd_bus_request_name(bus_, thermal::kConfigurationService, 0),
              "request configuration service name");
        armTimer(1000000);
        sd_notify(0, "READY=1");
        std::cout << "RPi Entity Manager-style configuration service ready\n";
        return sd_event_loop(event_);
    }

  private:
    struct PublishedObject {
        explicit PublishedObject(thermal::SensorConfiguration value) :
            config(std::move(value)) {}
        ~PublishedObject() { sd_bus_slot_unref(slot); }
        thermal::SensorConfiguration config;
        sd_bus_slot* slot = nullptr;
    };

    static void check(int rc, const char* operation)
    {
        if (rc < 0)
            throw std::runtime_error(std::string(operation) + ": " +
                                     std::strerror(-rc));
    }

    void reload(bool emitSignal)
    {
        auto configurations = loadConfigurations(path_);
        for (const auto& object : objects_)
            sd_bus_emit_object_removed(bus_, object->config.configurationPath.c_str());
        objects_.clear();

        for (auto& configuration : configurations) {
            auto object = std::make_unique<PublishedObject>(std::move(configuration));
            check(sd_bus_add_object_vtable(
                      bus_, &object->slot,
                      object->config.configurationPath.c_str(),
                      thermal::kConfigurationInterface, configurationVtable,
                      object.get()),
                  "publish sensor configuration");
            sd_bus_emit_object_added(bus_, object->config.configurationPath.c_str());
            objects_.push_back(std::move(object));
        }
        modified_ = fs::last_write_time(path_);
        if (emitSignal)
            check(sd_bus_emit_signal(bus_, thermal::kConfigurationRoot,
                                     thermal::kConfigurationManagerInterface,
                                     "ConfigurationsChanged", ""),
                  "emit ConfigurationsChanged");
        std::cout << "published " << objects_.size() << " sensor configuration(s)\n";
    }

    static int listConfigurations(sd_bus_message* message, void* userdata,
                                  sd_bus_error*)
    {
        auto* self = static_cast<ConfigurationManager*>(userdata);
        sd_bus_message* reply = nullptr;
        int rc = sd_bus_message_new_method_return(message, &reply);
        if (rc < 0)
            return rc;
        rc = sd_bus_message_open_container(reply, SD_BUS_TYPE_ARRAY,
                                           "(ssssddddd)");
        for (const auto& object : self->objects_) {
            if (rc < 0)
                break;
            const auto& c = object->config;
            rc = sd_bus_message_append(reply, "(ssssddddd)",
                                       c.configurationPath.c_str(), c.name.c_str(),
                                       c.hwmonName.c_str(), c.input.c_str(),
                                       c.warningHigh, c.criticalHigh, c.hysteresis,
                                       c.minValue, c.maxValue);
        }
        if (rc >= 0)
            rc = sd_bus_message_close_container(reply);
        if (rc >= 0)
            rc = sd_bus_send(self->bus_, reply, nullptr);
        sd_bus_message_unref(reply);
        return rc;
    }

    static int getString(sd_bus*, const char*, const char*, const char* property,
                         sd_bus_message* reply, void* userdata, sd_bus_error*)
    {
        const auto& c = static_cast<PublishedObject*>(userdata)->config;
        const std::string* value = nullptr;
        if (std::strcmp(property, "Name") == 0)
            value = &c.name;
        else if (std::strcmp(property, "HwmonName") == 0)
            value = &c.hwmonName;
        else
            value = &c.input;
        return sd_bus_message_append(reply, "s", value->c_str());
    }

    static int getDouble(sd_bus*, const char*, const char*, const char* property,
                         sd_bus_message* reply, void* userdata, sd_bus_error*)
    {
        const auto& c = static_cast<PublishedObject*>(userdata)->config;
        double value = 0.0;
        if (std::strcmp(property, "WarningHigh") == 0)
            value = c.warningHigh;
        else if (std::strcmp(property, "CriticalHigh") == 0)
            value = c.criticalHigh;
        else if (std::strcmp(property, "Hysteresis") == 0)
            value = c.hysteresis;
        else if (std::strcmp(property, "MinValue") == 0)
            value = c.minValue;
        else
            value = c.maxValue;
        return sd_bus_message_append(reply, "d", value);
    }

    void armTimer(uint64_t delayUsec)
    {
        uint64_t now = 0;
        check(sd_event_now(event_, CLOCK_MONOTONIC, &now), "read event time");
        if (!timer_)
            check(sd_event_add_time(event_, &timer_, CLOCK_MONOTONIC,
                                    now + delayUsec, 1000, onTimer, this),
                  "create configuration watch timer");
        else {
            check(sd_event_source_set_time(timer_, now + delayUsec),
                  "set configuration watch timer");
            check(sd_event_source_set_enabled(timer_, SD_EVENT_ONESHOT),
                  "enable configuration watch timer");
        }
    }

    static int onTimer(sd_event_source*, uint64_t, void* userdata)
    {
        auto* self = static_cast<ConfigurationManager*>(userdata);
        try {
            if (fs::last_write_time(self->path_) != self->modified_)
                self->reload(true);
        } catch (const std::exception& error) {
            std::cerr << "configuration reload rejected; keeping last good configuration: "
                      << error.what() << '\n';
        }
        self->armTimer(2000000);
        return 0;
    }

    static const sd_bus_vtable managerVtable[];
    static const sd_bus_vtable configurationVtable[];

    std::string path_;
    fs::file_time_type modified_{};
    std::vector<std::unique_ptr<PublishedObject>> objects_;
    sd_bus* bus_ = nullptr;
    sd_event* event_ = nullptr;
    sd_event_source* timer_ = nullptr;
    sd_bus_slot* managerInterfaceSlot_ = nullptr;
    sd_bus_slot* objectManagerSlot_ = nullptr;
};

const sd_bus_vtable ConfigurationManager::managerVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("ListConfigurations", "", "a(ssssddddd)",
                  listConfigurations, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("ConfigurationsChanged", "", 0),
    SD_BUS_VTABLE_END
};

const sd_bus_vtable ConfigurationManager::configurationVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Name", "s", getString, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("HwmonName", "s", getString, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Input", "s", getString, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("WarningHigh", "d", getDouble, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("CriticalHigh", "d", getDouble, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Hysteresis", "d", getDouble, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("MinValue", "d", getDouble, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("MaxValue", "d", getDouble, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_VTABLE_END
};

} // namespace

int main(int argc, char** argv)
{
    const std::string path = argc > 1 ? argv[1] :
        "/etc/rpi-openbmc-thermal-demo/entity-manager/rpi5_ky013_thermal_board.json";
    try {
        ConfigurationManager manager(path);
        return manager.run();
    } catch (const std::exception& error) {
        std::cerr << "rpi_configuration_manager: " << error.what() << '\n';
        return 1;
    }
}
