#include "../src/modbus_manager.cpp"
#include <cassert>
#include <cmath>
#include <limits>
int main() {
#ifdef EXPECT_ALL_CHANNELS
    for (const auto& c : Config::channels) assert(c.enabled == bool(EXPECT_ALL_CHANNELS));
#endif
    modbusBegin(); modbusLoop();
    assert(bus.requests.size() == 1 && bus.requests[0].address == Config::floatAddress && bus.requests[0].count == 8);
    for (size_t i = 0; i < 4; ++i) {
        // Disabled channels can contain any float, including NaN, without faults.
        const float value = Config::channels[i].enabled ? 12.0f : std::numeric_limits<float>::quiet_NaN();
        uint32_t bits; std::memcpy(&bits, &value, sizeof(bits));
        buffer[2*i] = bits >> 16; buffer[2*i+1] = bits & 0xffff;
        state.channels[i].valid = state.channels[i].rangeError = true;
        state.channelLastGood[i] = 999; // Old state must be discarded for inactive channels.
    }
    finished(Modbus::EX_SUCCESS, 0, nullptr);
    assert(state.floatSequence == 1 && state.successes == 1 && state.errors == 0);
    for (size_t i = 0; i < 4; ++i) {
        if (Config::channels[i].enabled) {
            assert(state.latest[i].valid && !state.latest[i].rangeError);
            assert(state.channels[i].value == (i ? 5.0f : 125.0f));
        } else {
            assert(std::isnan(state.latest[i].module));
            assert(!state.latest[i].valid && !state.channels[i].valid && !state.channels[i].rangeError);
            assert(state.latest[i].milliamps == 0 && state.channelLastGood[i] == 0);
        }
    }
    fakeMicros += 10000; modbusLoop();
    assert(bus.requests.back().address == Config::rawAddress && bus.requests.back().count == 4);
    finished(Modbus::EX_SUCCESS, 0, nullptr);
    fakeMicros += 10000; modbusLoop();
    assert(bus.requests.back().address == Config::integerAddress && bus.requests.back().count == 4);
    finished(Modbus::EX_SUCCESS, 0, nullptr);
    // Communication failures are global, even with no active sensors.
    finished(Modbus::EX_GENERAL_FAILURE, 0, nullptr);
    assert(state.errors == 1 && !state.blockOk[0] && state.lastError == Modbus::EX_GENERAL_FAILURE);
    puts("Modbus channel enable flags, raw registers, skipped scaling and communication errors: OK");
}
