#include "thermal_common.hpp"

#include <systemd/sd-bus.h>

#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>

class BusHandle {
  public:
    BusHandle()
    {
        const int rc = sd_bus_default_system(&bus_);
        if (rc < 0)
            throw std::runtime_error(std::string("connect to system bus: ") +
                                     std::strerror(-rc));
    }
    ~BusHandle() { sd_bus_unref(bus_); }
    sd_bus* get() const { return bus_; }
  private:
    sd_bus* bus_ = nullptr;
};

static void check(int rc, const char* operation)
{
    if (rc < 0)
        throw std::runtime_error(std::string(operation) + ": " +
                                 std::strerror(-rc));
}

static void callSet(sd_bus* bus, double temperature)
{
    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    const int rc = sd_bus_call_method(bus, thermal::kSensorService,
                                      thermal::kDefaultSensorObject,
                                      thermal::kTestInterface,
                                      "InjectTemperature", &error, &reply,
                                      "d", temperature);
    sd_bus_message_unref(reply);
    if (rc < 0) {
        const std::string detail = error.message ? error.message :
                                                   std::strerror(-rc);
        sd_bus_error_free(&error);
        throw std::runtime_error("InjectTemperature: " + detail);
    }
    sd_bus_error_free(&error);
    std::cout << "simulation set to " << temperature << " C\n";
}

static void callClear(sd_bus* bus)
{
    check(sd_bus_call_method(bus, thermal::kSensorService,
                             thermal::kDefaultSensorObject,
                             thermal::kTestInterface, "ClearInjection",
                             nullptr, nullptr, ""),
          "ClearInjection");
    std::cout << "hardware mode restored\n";
}

static void status(sd_bus* bus)
{
    double value = 0.0;
    double injected = 0.0;
    int available = 0;
    int simulation = 0;
    check(sd_bus_get_property_trivial(bus, thermal::kSensorService,
                                      thermal::kDefaultSensorObject,
                                      thermal::kValueInterface, "Value",
                                      nullptr, 'd', &value), "read Value");
    check(sd_bus_get_property_trivial(bus, thermal::kSensorService,
                                      thermal::kDefaultSensorObject,
                                      thermal::kAvailabilityInterface,
                                      "Available",
                                      nullptr, 'b', &available),
          "read Available");
    check(sd_bus_get_property_trivial(bus, thermal::kSensorService,
                                      thermal::kDefaultSensorObject,
                                      thermal::kTestInterface,
                                      "SimulationActive", nullptr, 'b',
                                      &simulation), "read SimulationActive");
    check(sd_bus_get_property_trivial(bus, thermal::kSensorService,
                                      thermal::kDefaultSensorObject,
                                      thermal::kTestInterface,
                                      "InjectedTemperature", nullptr, 'd',
                                      &injected), "read InjectedTemperature");
    std::cout << std::fixed << std::setprecision(3)
              << "mode=" << (simulation ? "SIMULATED" : "HARDWARE")
              << " value=" << value << " C"
              << " available=" << (available ? "true" : "false");
    if (simulation)
        std::cout << " injected=" << injected << " C";
    std::cout << '\n';
}

static void usage(const char* program)
{
    std::cerr << "usage: " << program << " set <degrees-C>|clear|status\n";
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        usage(argv[0]);
        return 2;
    }
    try {
        BusHandle bus;
        const std::string command = argv[1];
        if (command == "set" && argc == 3) {
            char* end = nullptr;
            const double temperature = std::strtod(argv[2], &end);
            if (!end || *end != '\0')
                throw std::invalid_argument("temperature is not a number");
            callSet(bus.get(), temperature);
        } else if (command == "clear" && argc == 2) {
            callClear(bus.get());
        } else if (command == "status" && argc == 2) {
            status(bus.get());
        } else {
            usage(argv[0]);
            return 2;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "thermal_test_ctl: " << error.what() << '\n';
        return 1;
    }
}
