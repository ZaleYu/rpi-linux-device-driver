#pragma once

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace thermal {

inline constexpr const char* kSensorService =
    "xyz.openbmc_project.RPi.KY013Sensor";
inline constexpr const char* kDefaultSensorObject =
    "/xyz/openbmc_project/sensors/temperature/KY013_Ambient";
inline constexpr const char* kConfigurationService =
    "xyz.openbmc_project.EntityManager.RPi";
inline constexpr const char* kConfigurationRoot =
    "/xyz/openbmc_project/inventory/system/board/rpi5_thermal";
inline constexpr const char* kConfigurationManagerInterface =
    "xyz.openbmc_project.RPi.Configuration.Manager";
inline constexpr const char* kConfigurationInterface =
    "xyz.openbmc_project.Configuration.RPiKY013";
inline constexpr const char* kValueInterface =
    "xyz.openbmc_project.Sensor.Value";
inline constexpr const char* kAvailabilityInterface =
    "xyz.openbmc_project.State.Decorator.Availability";
inline constexpr const char* kWarningInterface =
    "xyz.openbmc_project.Sensor.Threshold.Warning";
inline constexpr const char* kCriticalInterface =
    "xyz.openbmc_project.Sensor.Threshold.Critical";
inline constexpr const char* kTestInterface =
    "xyz.openbmc_project.RPi.Sensor.TestMode";

enum class State { normal, warning, critical, fault };

struct SensorConfiguration {
    std::string configurationPath;
    std::string name;
    std::string hwmonName;
    std::string input;
    double warningHigh = 30.0;
    double criticalHigh = 38.0;
    double hysteresis = 2.0;
    double minValue = -40.0;
    double maxValue = 125.0;
};

inline std::string dbusName(std::string value)
{
    for (char& c : value) {
        const auto uc = static_cast<unsigned char>(c);
        if (!std::isalnum(uc))
            c = '_';
    }
    if (value.empty() || std::isdigit(static_cast<unsigned char>(value[0])))
        value.insert(value.begin(), '_');
    return value;
}

inline std::string sensorObjectPath(const std::string& name)
{
    return std::string("/xyz/openbmc_project/sensors/temperature/") +
           dbusName(name);
}

inline const char* stateName(State state)
{
    switch (state) {
    case State::normal: return "NORMAL";
    case State::warning: return "WARNING";
    case State::critical: return "CRITICAL";
    case State::fault: return "FAULT";
    }
    return "UNKNOWN";
}

class ThresholdMachine {
  public:
    ThresholdMachine(double warm, double critical, double hysteresis) :
        warm_(warm), critical_(critical), hysteresis_(hysteresis)
    {
        if (!(warm_ < critical_) || hysteresis_ < 0.0)
            throw std::invalid_argument("invalid temperature thresholds");
    }

    State update(double temperature)
    {
        switch (state_) {
        case State::fault:
        case State::normal:
            if (temperature >= critical_)
                state_ = State::critical;
            else if (temperature >= warm_)
                state_ = State::warning;
            else
                state_ = State::normal;
            break;
        case State::warning:
            if (temperature >= critical_)
                state_ = State::critical;
            else if (temperature < warm_ - hysteresis_)
                state_ = State::normal;
            break;
        case State::critical:
            if (temperature < critical_ - hysteresis_)
                state_ = temperature >= warm_ ? State::warning : State::normal;
            break;
        }
        return state_;
    }

    State fault()
    {
        state_ = State::fault;
        return state_;
    }

    State state() const { return state_; }

  private:
    double warm_;
    double critical_;
    double hysteresis_;
    State state_ = State::fault;
};

inline std::string trim(std::string value)
{
    auto nonspace = [](unsigned char c) { return !std::isspace(c); };
    value.erase(value.begin(),
                std::find_if(value.begin(), value.end(), nonspace));
    value.erase(std::find_if(value.rbegin(), value.rend(), nonspace).base(),
                value.end());
    return value;
}

inline std::map<std::string, std::string> readConfig(const std::string& path)
{
    std::ifstream input(path);
    if (!input)
        throw std::runtime_error("cannot open config: " + path);

    std::map<std::string, std::string> values;
    std::string section;
    std::string line;
    while (std::getline(input, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';')
            continue;
        if (line.front() == '[' && line.back() == ']') {
            section = trim(line.substr(1, line.size() - 2));
            continue;
        }
        const auto equals = line.find('=');
        if (equals == std::string::npos)
            throw std::runtime_error("invalid config line: " + line);
        std::string key = trim(line.substr(0, equals));
        if (!section.empty())
            key = section + "." + key;
        values[key] = trim(line.substr(equals + 1));
    }
    return values;
}

template <typename T>
T configNumber(const std::map<std::string, std::string>& values,
               const std::string& key, T fallback);

template <>
inline double configNumber<double>(
    const std::map<std::string, std::string>& values,
    const std::string& key, double fallback)
{
    const auto it = values.find(key);
    return it == values.end() ? fallback : std::stod(it->second);
}

template <>
inline int configNumber<int>(
    const std::map<std::string, std::string>& values,
    const std::string& key, int fallback)
{
    const auto it = values.find(key);
    return it == values.end() ? fallback : std::stoi(it->second);
}

} // namespace thermal
