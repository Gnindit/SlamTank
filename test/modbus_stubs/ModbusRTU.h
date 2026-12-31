#pragma once
#include <cstdint>
#include <vector>
#define MODBUSRTU_TIMEOUT 1000
namespace Modbus { enum ResultCode { EX_SUCCESS = 0, EX_GENERAL_FAILURE = 0xe4 }; }
struct ModbusRTU {
    struct Request { uint16_t address, count; };
    std::vector<Request> requests;
    template<class T> void begin(T*, int, bool) {}
    void master() {}
    void task() {}
    bool readIreg(uint8_t, uint16_t address, uint16_t*, uint16_t count,
                  bool (*)(Modbus::ResultCode, uint16_t, void*)) {
        requests.push_back({address, count}); return true;
    }
};
