#pragma once

#include <string>

namespace pocketcas {
struct Result {
    bool ok;
    std::string text;
};

// M1 uses one sequential calculator session per process.
class Session {
public:
    static Session& current();
    Result evaluate(const std::string& expression);
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

private:
    Session() = default;
};
}
