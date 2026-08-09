#include "thermal_common.hpp"

#include <cassert>
#include <iostream>

int main()
{
    thermal::ThresholdMachine policy(30.0, 38.0, 2.0);

    assert(policy.update(25.0) == thermal::State::normal);
    assert(policy.update(30.0) == thermal::State::warning);
    assert(policy.update(29.0) == thermal::State::warning);
    assert(policy.update(27.9) == thermal::State::normal);
    assert(policy.update(40.0) == thermal::State::critical);
    assert(policy.update(37.0) == thermal::State::critical);
    assert(policy.update(35.9) == thermal::State::warning);
    assert(policy.fault() == thermal::State::fault);
    assert(policy.update(25.0) == thermal::State::normal);

    std::cout << "threshold and hysteresis tests passed\n";
    return 0;
}
