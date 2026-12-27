#pragma once

#include <cstddef>
#include <string_view>

namespace openpicalc::tokens {
inline bool digit(std::string_view s,std::size_t i) {
    return i<s.size() && s[i]>='0' && s[i]<='9';
}

inline std::size_t quoted_end(std::string_view s,std::size_t pos) {
    const char quote=s[pos++];
    while (pos<s.size()) {
        const char ch=s[pos++];
        if (ch==quote) break;
        if (ch=='\\' && pos<s.size()) ++pos;
    }
    return pos;
}

struct Decimal {
    std::size_t end;
    std::size_t exponent=std::string_view::npos;
    bool point=false;

    bool integer() const { return !point && exponent==std::string_view::npos; }
};

// Start at a digit or a leading decimal point. Leave the range operator
// and an e without exponent digits for the next token (e.g. 2e or 2exp(x)).
inline Decimal decimal(std::string_view s,std::size_t start) {
    Decimal number{start};
    auto& i=number.end;
    while (digit(s,i)) ++i;
    if (i<s.size() && s[i]=='.' && (i+1==s.size() || s[i+1]!='.')) {
        number.point=true;
        ++i;
        while (digit(s,i)) ++i;
    }
    if (i<s.size() && (s[i]=='e' || s[i]=='E')) {
        auto digits=i+1;
        if (digits<s.size() && (s[digits]=='+' || s[digits]=='-')) ++digits;
        if (digit(s,digits)) {
            number.exponent=i;
            i=digits;
            while (digit(s,i)) ++i;
        }
    }
    return number;
}
}
