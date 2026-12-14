#pragma once

#include "editor.hpp"

namespace openpicalc::ui {
enum class RowKind { draft, expression, answer, message };
struct SheetLine {
    RowKind kind;
    size_t index;
    Layout math;
    int x, axis, top, bottom;
    bool selected(const Editor& editor) const;
    bool contains_x(int px) const;
    bool select_range(Editor& editor,int x1,int y1,int x2,int y2) const;
};
struct Worksheet {
    std::vector<SheetLine> lines;
    int scroll = 0;
    int scroll_limit = 0;
    int pan_limit = 0;
    int draft_pan=0, draft_pan_limit=0;
    const SheetLine* row_at(int y) const;
    bool set_draft_pan(int offset);
    bool tap(Editor& editor, int x, int y) const;
};
// Positive scroll reveals earlier entries. Only visible lines carry drawing data.
Worksheet compose(const Editor& editor, int width, int height, int scroll=0, int pan=0, int draft_pan=0);
// Layout a whole gesture once at scroll=0. A vertical drag translates these
// coordinates; callers clip the retained rows to the worksheet viewport.
Worksheet vertical_sheet(const Editor& editor, int width, int height, int pan=0);
}
