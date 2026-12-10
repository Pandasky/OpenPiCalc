#include "session.hpp"

// Giac gen.h exposes this C ABI on desktop and embedded builds.
extern "C" const char* caseval(const char*);

namespace openpicalc {
Session& Session::current() {
    static Session session;
    return session;
}

Result Session::evaluate(const std::string& expression) {
    if (expression.empty() || expression.find('\0') != std::string::npos)
        return {false, "invalid input"};
    // This reserved caseval request returns a binary context pointer.
    if (expression == "caseval contextptr")
        return {false, "reserved Giac request"};
    const char* raw = caseval(expression.c_str());
    if (!raw)
        return {false, "no result"};
    std::string text(raw);
    // Giac also uses undef for mathematically undefined results.
    return {text != "undef", text};
}
}
