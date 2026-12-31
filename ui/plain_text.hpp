#pragma once

#include "editor.hpp"
#include <cctype>

// Long answers have source ranges per row, not a glyph record per character.
// The function name occupies one cell. Parentheses still delimit its argument
// even if the matching ')' is several rows below the sign.
namespace openpicalc::ui::plain_text {
inline bool root(std::string_view text,int pos) {
    if (pos<0 || pos+4>int(text.size()) || text[pos]!='s' || text.substr(pos,4)!="sqrt") return false;
    if (pos+4<int(text.size())) {
        const auto after=static_cast<unsigned char>(text[pos+4]);
        if (after=='_' || std::isalnum(after)) return false;
    }
    if (!pos) return true;
    const auto prev=static_cast<unsigned char>(text[pos-1]);
    if (std::isxdigit(prev)) return function_before(text,pos+4)=="sqrt";
    return prev!='_' && !std::isalpha(prev);
}
inline int next(std::string_view text,int source) {
    return source+(root(text,source) ? 4 : 1);
}
inline bool hidden(std::string_view text,int source) {
    switch (text[source]) {
        case 'q': return root(text,source-1);
        case 'r': return root(text,source-2);
        case 't': return root(text,source-3);
        default: return false;
    }
}
// A radical keeps space for its 14 px hook. Status messages use the UI font.
inline int advance(std::string_view text,int i,int end,int size,bool math=true) {
    return math && end==i+1 ? math_advance(text[i],size) : (6*size+4)/8;
}
inline int offset(std::string_view text,const MathRow& row,int source,int size) {
    int x=0;
    for (int i=row.begin;i<source;) {
        const int end=next(text,i);
        x+=advance(text,i,end,size);
        i=end;
    }
    return x;
}
inline int hit(std::string_view text,const MathRow& row,int x,int size) {
    int i=row.begin;
    while (i<row.end) {
        const int end=next(text,i);
        x-=advance(text,i,end,size);
        if (x<0 || end>=row.end) break;
        i=end;
    }
    return i;
}
}
