#pragma once

#include <string>

namespace openpicalc {
struct Result {
    bool ok;
    std::string text;
    // Fits the inline string on both target libraries, even during recovery.
    static Result no_memory() { return {false, "out of memory"}; }
};

// M1 uses one sequential calculator session per process.
class Session {
public:
    static Session& current();
    Result evaluate(const std::string& expression);
#ifndef OPENPICALC_RAW_GIAC
    enum class Angle { radians, degrees, gradians };
    Angle angle() const;
    void set_angle(Angle unit);
#endif
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

private:
    Session() = default;
};
}

// Keep existing frontends source-compatible after the project rename.
namespace pocketcas = openpicalc;
