#include "editor.hpp"
#include "../core/session.hpp"
#include <algorithm>

namespace pocketcas::ui {
namespace {
std::string operand(const std::string& value) {
    if (value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.")==std::string::npos)
        return value;
    return "(" + value + ")";
}
}
void Editor::recall(size_t index, bool answer) {
    if (index >= history.size()) return;
    const auto& item = history[index];
    std::string copy = answer ? operand(item.answer) : item.input;
    if (!input.empty() && !answer) copy = operand(copy);
    if (input.size() + copy.size() > limit) {
        result = "Input limit: 128 characters";
        error = true;
        return;
    }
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
                history.push_back({input, result});
                if (history.size() > history_limit) history.pop_front();
                input.clear();
                cursor = 0;
                latest_large = true;
            }
        }
        return;
    }
    if (key == "Left" || key == "Right" || key == "Next") {
        cursor = layout(input).move(cursor,key);
        return;
    }
    if (key == "Clear") { input.clear(); cursor = 0; }
    else if (key == "Del") {
        if (!cursor) return;
        input.erase(--cursor, 1);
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
        if (input.size() + insert.size() > limit) { result = "Input limit: 128 characters"; error = true; return; }
        input.insert(cursor, insert);
        cursor += int(insert.size()) - back;
    }
    if (key != "Clear") latest_large = false;
    result.clear();
    error = false;
}
}
