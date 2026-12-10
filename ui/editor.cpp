#include "editor.hpp"
#include "../core/session.hpp"
#include <algorithm>
#include <cctype>

namespace openpicalc::ui {
namespace {
std::string operand(const std::string& value) {
    if (value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.")==std::string::npos)
        return value;
    return "(" + value + ")";
}

int matching_paren(const std::string& text,int pos) {
    const char first=text[pos];
    const int step=first=='(' ? 1 : -1;
    int depth=1;
    for (int i=pos+step;i>=0 && i<int(text.size());i+=step) {
        if (text[i]==first) ++depth;
        else if ((text[i]=='(' || text[i]==')') && --depth==0) return i;
    }
    return -1;
}

// Return the start of a complete Frac template ending immediately before end.
int fraction_start(const std::string& text,int end,const std::vector<int>& bars) {
    if (!end || text[end-1]!=')') return -1;
    int denominator=matching_paren(text,end-1);
    if (denominator<3 || text.compare(denominator-2,3,")/(")!=0) return -1;
    if (std::find(bars.begin(),bars.end(),denominator-1)==bars.end()) return -1;
    return matching_paren(text,denominator-2);
}

// Handle the hidden delimiters of ^(...) and (...)/(...), including when a
// fraction follows another operator on the same line. Only examine the group
// immediately left of the caret, so a nested edit cannot consume its parent.
bool backspace_template(std::string& text,int& cursor,const std::vector<int>& bars) {
    int edge=cursor-1;
    if (text[edge]!='(' && text[edge]!=')') return false;
    int other=matching_paren(text,edge);
    if (other<0) return false;
    int open=std::min(edge,other), close=std::max(edge,other);
    int start=open, end=close, previous=open;
    bool empty=false;
    if (open>0 && text[open-1]=='^') {
        start=previous=open-1;
        empty=close==open+1;
    } else {
        int slash=close+1;
        if (open>=2 && text.compare(open-2,3,")/(")==0) {
            slash=open-1;
            previous=open-2; // end of numerator content
            start=matching_paren(text,previous);
        } else if (text.compare(close,3,")/(")==0) {
            end=matching_paren(text,close+2);
        } else return false;
        if (start<0 || end<0 || std::find(bars.begin(),bars.end(),slash)==bars.end()) return false;
        // A function call or exponent before a slash owns its parentheses.
        if (start>0 && (std::isalpha(static_cast<unsigned char>(text[start-1])) ||
                        text[start-1]=='^')) return false;
        empty=end-start==4;
    }
    if (edge==close) cursor=close; // re-enter the field from the right
    else if (empty) {
        text.erase(start,end-start+1);
        cursor=start;
    } else cursor=previous;
    return true;
}
}
Layout Editor::draft_layout() const {
    return layout(input,false,32,&fraction_bars);
}

void Editor::recall(size_t index, bool answer) {
    if (index >= history.size()) return;
    const auto& item = history[index];
    std::string copy=answer ? item.answer : item.input;
    std::vector<int> bars=answer ? std::vector<int>{} : item.fraction_bars;
    if (copy.size()<=limit) restore_fractions(copy,bars);
    bool single_fraction=fraction_start(copy,int(copy.size()),bars)==0;
    if (!input.empty() || (answer && !single_fraction)) {
        auto wrapped=operand(copy);
        if (wrapped!=copy) for (int& bar:bars) ++bar;
        copy=std::move(wrapped);
    }
    if (input.size() + copy.size() > limit) {
        result = "Input limit: 128 characters";
        error = true;
        return;
    }
    for (int& bar:fraction_bars) if (bar>=cursor) bar+=int(copy.size());
    for (int bar:bars) fraction_bars.push_back(cursor+bar);
    input.insert(cursor, copy);
    cursor += int(copy.size());
    latest_large = false;
    result.clear();
    error = false;
}
void Editor::press(const std::string& key) {
    if (key == "Enter") {
        if (input.empty()) return;
        if (input.find("()") != std::string::npos) {
            result = "Fill the empty slot";
            error = true;
        } else {
            auto value = Session::current().evaluate(input);
            result = value.text;
            error = !value.ok;
            if (value.ok) {
                history.push_back({input, result, fraction_bars});
                if (history.size() > history_limit) history.pop_front();
                fraction_bars.clear();
                input.clear();
                cursor = 0;
                latest_large = true;
            }
        }
        return;
    }
    if (key == "Left" || key == "Right" || key == "Next") {
        cursor = draft_layout().move(cursor,key);
        return;
    }
    if (key == "Clear") { fraction_bars.clear(); input.clear(); cursor = 0; }
    else if (key == "Del") {
        if (!cursor) return;
        int old_size=int(input.size());
        if (!backspace_template(input,cursor,fraction_bars)) input.erase(--cursor,1);
        int removed=old_size-int(input.size());
        if (removed) {
            auto erased=[&](int bar){return bar>=cursor && bar<cursor+removed;};
            fraction_bars.erase(std::remove_if(fraction_bars.begin(),fraction_bars.end(),erased),fraction_bars.end());
            for (int& bar:fraction_bars) if (bar>=cursor) bar-=removed;
        }
    } else if (key == ")" && cursor < int(input.size()) && input[cursor] == ')') {
        ++cursor;
        return;
    } else {
        std::string insert = key;
        int back = 0;
        if (key == "(") { insert = "()"; back = 1; }
        else if (key == "Frac") { insert = "()/()"; back = 4; }
        else if (key == "Power") { insert = "^()"; back = 1; }
        else if (key == "sqrt" || key == "factor" || key == "sin" || key == "cos" || key == "diff") {
            insert += "()";
            back = 1;
        }
        if (input.empty() && latest_large && !error && !result.empty() &&
            (key=="+" || key=="*" || key=="/" || key=="^" || key=="Power"))
            insert = operand(history.back().answer) + insert;
        // A stacked fraction is one base on screen. Group it for Giac only
        // when a power is actually attached to its right edge.
        int base=(key=="Power" || key=="^") ? fraction_start(input,cursor,fraction_bars) : -1;
        size_t extra=base>=0 ? 2 : 0;
        if (input.size() + insert.size() + extra > limit) { result = "Input limit: 128 characters"; error = true; return; }
        if (base>=0) {
            input.insert(base,1,'(');
            for (int& bar:fraction_bars) if (bar>=base) ++bar;
            ++cursor;
            insert.insert(0,1,')');
        }
        for (int& bar:fraction_bars) if (bar>=cursor) bar+=int(insert.size());
        if (key=="Frac") fraction_bars.push_back(cursor+2);
        input.insert(cursor, insert);
        cursor += int(insert.size()) - back;
    }
    if (key != "Clear") latest_large = false;
    result.clear();
    error = false;
}
}
