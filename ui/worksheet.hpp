#pragma once

#include "editor.hpp"

namespace openpicalc::ui {
enum class RowKind { draft, expression, answer, message };
struct SheetLine {
    RowKind kind;
    size_t index;
    Layout math;
    int x, axis, top, bottom;
};
struct Worksheet {
    std::vector<SheetLine> lines;
    int scroll = 0;
    int scroll_limit = 0;
    int pan_limit = 0;
    bool tap(Editor& editor, int x, int y) const;
};
// Positive scroll reveals earlier entries. Only visible lines carry drawing data.
Worksheet compose(const Editor& editor, int width, int height, int scroll=0, int pan=0);
// Layout a whole gesture once at scroll=0. A vertical drag translates these
// coordinates; callers clip the retained rows to the worksheet viewport.
Worksheet vertical_sheet(const Editor& editor, int width, int height, int pan=0);
}
