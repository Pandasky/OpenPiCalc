#pragma once

#include <cstdint>

namespace openpicalc::ui {
class CaretBlink {
public:
    void restart(int64_t now) { start=now; }
    bool visible(int64_t now) const {
        constexpr int64_t half_period_us=500000;
        return (now-start)%(2*half_period_us)<half_period_us;
    }
private:
    int64_t start=0;
};
}
