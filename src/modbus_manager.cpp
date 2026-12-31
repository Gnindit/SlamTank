#include "modbus_manager.h"
#include <Arduino.h>
#include <ModbusRTU.h>
#include <esp_timer.h>
#include <cstring>
namespace {
ModbusRTU bus;
HardwareSerial serial485(1);
ModbusState state;
uint16_t buffer[8] = {};
uint8_t block = 0, attempt = 0;
bool waiting = false;
uint64_t due = 0, cycleStart = 0;
const uint16_t addresses[] = {Config::floatAddress, Config::rawAddress, Config::integerAddress};

bool finished(Modbus::ResultCode result, uint16_t, void*) {
    waiting = false;
    const auto now = uptimeMs();
    state.lastResult = result;
    state.blockOk[block] = result == Modbus::EX_SUCCESS;
    if (result == Modbus::EX_SUCCESS) {
        ++state.successes;
        state.blockValid[block] = true;
        state.lastGood[block] = now;
        if (block == 0) {
            ++state.floatSequence;
            std::memcpy(state.floatWords, buffer, sizeof(state.floatWords));
            for (size_t i = 0; i < 4; ++i) {
                if (!Config::channels[i].enabled) {
                    state.latest[i] = {};
                    state.latest[i].module = decodeFloat(buffer[i*2], buffer[i*2+1], Config::wordOrder);
                    state.channels[i] = {};
                    state.channelLastGood[i] = 0;
                    continue; // Keep diagnostics, skip scaling and measurement validation.
                }
                state.latest[i] = scaleReading(decodeFloat(buffer[i*2], buffer[i*2+1], Config::wordOrder), Config::channels[i]);
                if (state.latest[i].valid) {
                    state.channels[i] = state.latest[i];
                    state.channelLastGood[i] = now;
                }
            }
        } else if (block == 1) {
            std::memcpy(state.raw, buffer, sizeof(state.raw));
        } else {
            for (size_t i = 0; i < 4; ++i) {
                const int32_t v = buffer[i] >= 0x8000 ? int32_t(buffer[i]) - 65536 : buffer[i];
                state.integers[i] = static_cast<int16_t>(v);
            }
        }
        Serial.printf("Modbus OK FC04 @0x%04X (%u register)\n", addresses[block], block == 0 ? 8 : 4);
    } else {
        ++state.errors;
        state.lastError = result;
        Serial.printf("Modbus FEL @0x%04X kod=0x%02X forsok=%u\n", addresses[block], result, attempt + 1);
        if (attempt++ < Config::retries) { due = now + Config::retryMs; return true; }
    }
    attempt = 0;
    block = (block + 1) % 3;
    due = block == 0 ? (cycleStart + Config::pollMs > now ? cycleStart + Config::pollMs : now + 10) : now + 10;
    return true;
}
}
uint64_t uptimeMs() { return static_cast<uint64_t>(esp_timer_get_time()) / 1000; }
const ModbusState& modbusState() { return state; }
void modbusBegin() {
    if (Config::rs485Rx < 0 || Config::rs485Tx < 0 || Config::rs485Rx == Config::rs485Tx) {
        Serial.println("RS485 avstangt: konfigurera RX/TX i include/config.h");
        return;
    }
    if (Config::ch1Control >= 0) {
        pinMode(Config::ch1Control, OUTPUT);
        digitalWrite(Config::ch1Control, Config::ch1EnableHigh ? HIGH : LOW);
    }
    if (Config::rs485DeRe >= 0) {
        pinMode(Config::rs485DeRe, OUTPUT);
        digitalWrite(Config::rs485DeRe, Config::rs485TxEnableHigh ? LOW : HIGH);
    }
    serial485.begin(Config::baud, SERIAL_8N1, Config::rs485Rx, Config::rs485Tx);
    bus.begin(&serial485, Config::rs485DeRe, Config::rs485TxEnableHigh);
    bus.master();
    static_assert(Config::timeoutMs == MODBUSRTU_TIMEOUT, "Timeout must match library setting");
    state.enabled = true;
}
void modbusLoop() {
    if (!state.enabled) return;
    bus.task(); // Hanterar mottagning/timeout utan att vänta på svar.
    const auto now = uptimeMs();
    if (waiting || now < due) return;
    if (block == 0 && attempt == 0) cycleStart = now;
    waiting = true;
    if (!bus.readIreg(Config::slaveId, addresses[block], buffer, block == 0 ? 8 : 4, finished)) {
        finished(Modbus::EX_GENERAL_FAILURE, 0, nullptr);
    }
}
