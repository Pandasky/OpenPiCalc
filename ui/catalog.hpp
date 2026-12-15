#pragma once
#include <string_view>

namespace openpicalc::ui {
enum class Group { all, algebra, numbers, trig, powers };
struct Function {
    const char* action;
    const char* signature;
    Group group;
    bool binary=false;
};

// Both keyboard paths insert the same editable calls. Keep the index alphabetical.
inline constexpr Function functions[]={
    {"abs",      "abs(x)",           Group::numbers},
    {"acos",     "acos(x)",          Group::trig},
    {"asin",     "asin(x)",          Group::trig},
    {"atan",     "atan(x)",          Group::trig},
    {"ceil",     "ceil(x)",          Group::numbers},
    {"cos",      "cos(x)",           Group::trig},
    {"denom",    "denom(fraction)",  Group::numbers},
    {"diff",     "diff(expr,var)",   Group::algebra,true},
    {"exact",    "exact(value)",     Group::numbers},
    {"exp",      "exp(x)",           Group::powers},
    {"expand",   "expand(expr)",     Group::algebra},
    {"factor",   "factor(expr)",     Group::algebra},
    {"floor",    "floor(x)",         Group::numbers},
    {"gcd",      "gcd(a,b)",         Group::numbers,true},
    {"lcm",      "lcm(a,b)",         Group::numbers,true},
    {"ln",       "ln(value)     natural", Group::powers},
    {"log",      "log(value)    base 10", Group::powers},
    {"logBase",  "log(value,base)   base first", Group::powers},
    {"numer",    "numer(fraction)",  Group::numbers},
    {"round",    "round(x)",         Group::numbers},
    {"simplify", "simplify(expr)",   Group::algebra},
    {"sin",      "sin(x)",           Group::trig},
    {"sqrt",     "sqrt(x)",          Group::powers},
    {"tan",      "tan(x)",           Group::trig}
};

inline const Function* function_named(std::string_view name) {
    if (name.size()<2 || name=="logBase") return nullptr; // logBase is a template for log.
    for (const auto& fn:functions) if (name==fn.action) return &fn;
    return nullptr;
}
}
