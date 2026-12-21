#pragma once

#include "editor.hpp"

namespace openpicalc::ui {
enum class RowKind { draft, expression, answer, message, submitted, progress };
struct SheetLine {
    RowKind kind;
    size_t index;
    Layout math;
    static constexpr int padding=16;
    int x, axis, top, bottom;
    // A prefix sits outside the editable answer, on its first visual row only.
    int approx_width=0;
    int approx_left() const { return x+(math.rows.empty() ? 0 : math.rows.front().x)-approx_width; }
    bool selected(const Editor& editor) const;
    bool contains(int px,int py) const;
    bool select_range(Editor& editor,int x1,int y1,int x2,int y2) const;
};
struct Worksheet {
    std::vector<SheetLine,StorageAllocator<SheetLine>> lines;
    int scroll = 0;
    int scroll_limit = 0;
    static constexpr int margin=24;
    int reveal_selection(Editor& editor,int height,int previous_scroll) const;
    // Relative motion for the active selection endpoint. A retained sheet is
    // displayed at 'shift'; compose() already includes its translation.
    int history_focus_delta(const Editor& editor,int height,int shift=0) const;
    const SheetLine* row_at(int x,int y) const;
    bool tap(Editor& editor, int x, int y) const;
};
// Positive scroll reveals earlier entries. Only visible lines carry drawing data.
Worksheet compose(const Editor& editor, int width, int height, int scroll=0);
// Layout a whole gesture once at scroll=0. A vertical drag translates these
// coordinates; callers clip the retained rows to the worksheet viewport.
Worksheet vertical_sheet(const Editor& editor, int width, int height);
}
