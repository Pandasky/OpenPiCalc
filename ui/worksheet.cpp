#include "worksheet.hpp"
#include <algorithm>
#include <cstdlib>
#include <limits>

namespace openpicalc::ui {
namespace {
// Very long Giac output stays readable as plain text without recursively parsing it.
Layout plain(const std::string& text, int size, int pan, int width) {
    Layout line;
    const int step = (6*size+4)/8;
    line.above = line.below = size/2;
    line.width = int(text.size())*step;
    int offset = std::clamp(pan, 0, std::max(0,line.width-width));
    int last = std::min(int(text.size()), (offset+width)/step+2);
    for (int i=offset/step; i<last; ++i)
        line.marks.push_back({text[i]=='*' ? Mark::dot : Mark::letter,
                              i*step,-line.above,step,size,size,text[i],i});
    return line;
}
}
static Worksheet compose_rows(const Editor& editor, int width, int height, int scroll, int pan, int previous_draft_pan, bool retain) {
    Worksheet sheet;
    const int margin = 24;
    const int available = std::max(1,width-2*margin);
    sheet.scroll = std::max(0,scroll);
    int y = height + sheet.scroll;
    auto append = [&](RowKind kind,size_t index,Layout math) {
        // Give a short draft the same editing space as a one-level fraction.
        const int min_height = kind==RowKind::draft ? std::min(84,height) : 40;
        const int band = std::max(min_height, math.above + math.below + 10);
        const int top = y-band;
        int x = margin;
        int axis = top + (band-math.above-math.below)/2 + math.above;
        int overflow = std::max(0,math.width-available);
        if (kind==RowKind::draft) {
            const auto caret = math.caret(editor.cursor);
            sheet.draft_pan_limit=overflow ? overflow+4 : 0;
            const int min_pan=std::max(0,caret.x-std::max(1,available-4));
            sheet.draft_pan=std::min(sheet.draft_pan_limit,std::clamp(previous_draft_pan,min_pan,caret.x));
            x-=sheet.draft_pan;
            if (axis+caret.y-caret.height/2 < 0 && !sheet.scroll) {
                int adjustment = -(axis+caret.y-caret.height/2);
                axis += adjustment;
                y += adjustment;
            }
        } else if (overflow) {
            x -= std::clamp(pan,0,overflow);
        } else if (kind==RowKind::answer) {
            x += available-math.width;
        }
        sheet.lines.push_back({kind,index,std::move(math),x,axis,y-band,y});
        y -= band;
    };
    if (editor.error) append(RowKind::message,0,plain(editor.result,24,pan,available));
    append(RowKind::draft,0,editor.draft_layout());
    for (size_t i=editor.history.size(); i>0 && (retain || y>0); --i) {
        const auto& entry = editor.history[i-1];
        int size = i==editor.history.size() && editor.latest_large ? 32 : 26;
        y -= 6;
        auto answer = entry.answer.size()>Editor::limit ? plain(entry.answer,size,pan,available)
                                                      : layout(entry.answer,true,size);
        append(RowKind::answer,i-1,std::move(answer));
        append(RowKind::expression,i-1,layout(entry.input,false,size,&entry.fraction_bars,true));
    }
    // Top-align a short worksheet and stop scrolling at the oldest entry.
    const int excess = std::max(0,y);
    if (retain) sheet.scroll_limit = std::max(0,-y);
    sheet.scroll = std::max(0,sheet.scroll-excess);
    for (auto& line : sheet.lines) {
        line.top -= excess;
        line.bottom -= excess;
        line.axis -= excess;
    }
    auto& lines=sheet.lines;
    if (!retain) {
        lines.erase(std::remove_if(lines.begin(),lines.end(),[height](const SheetLine& line) {
            return line.bottom<=0 || line.top>=height;
        }),lines.end());
    }
    for (const auto& line : lines)
        if (line.kind!=RowKind::draft)
            sheet.pan_limit=std::max(sheet.pan_limit,line.math.width-available);
    return sheet;
}
Worksheet compose(const Editor& editor,int width,int height,int scroll,int pan,int draft_pan) {
    return compose_rows(editor,width,height,scroll,pan,draft_pan,false);
}
Worksheet vertical_sheet(const Editor& editor,int width,int height,int pan) {
    return compose_rows(editor,width,height,0,pan,0,true);
}
const SheetLine* Worksheet::row_at(int y) const {
    for (const auto& line:lines)
        if (line.top<=y && y<line.bottom) return &line;
    return nullptr;
}

bool Worksheet::set_draft_pan(int offset) {
    const int next=std::clamp(offset,0,draft_pan_limit);
    if (next==draft_pan) return false;
    for (auto& line:lines) {
        if (line.kind==RowKind::draft) {
            line.x+=draft_pan-next;
            break;
        }
    }
    draft_pan=next;
    return true;
}

bool SheetLine::selected(const Editor& editor) const {
    return editor.selection && editor.selection->index==index &&
           kind==(editor.selection->answer ? RowKind::answer : RowKind::expression);
}

bool SheetLine::contains_x(int px) const {
    constexpr int padding=16;
    return px>=x-padding && px<x+math.width+padding;
}

bool SheetLine::select_range(Editor& editor,int x1,int y1,int x2,int y2) const {
    if (!selected(editor) || !contains_x(x1)) return false;
    // Use visible glyphs, including numerator and denominator on separate axes.
    auto nearest=[&](int px,int py) {
        int offset=-1, best=std::numeric_limits<int>::max();
        for (const auto& mark:math.marks) {
            if (mark.kind!=Mark::letter && mark.kind!=Mark::dot) continue;
            int dx=px-x-mark.x-mark.w/2, dy=py-axis-mark.y-mark.h/2;
            int distance=std::abs(dx)+3*std::abs(dy);
            if (distance<best) { best=distance; offset=mark.source; }
        }
        return offset;
    };
    int from=nearest(x1,y1), to=nearest(x2,y2);
    if (from<0 || to<0) return false;
    editor.selection->anchor=from+(from>to);
    editor.selection->focus=to+(from<=to);
    return true;
}

bool Worksheet::tap(Editor& editor,int x,int y) const {
    const auto* line=row_at(y);
    if (!line || line->kind==RowKind::message) return false;
    if (line->kind==RowKind::draft) {
        if (editor.selection) editor.press("Escape");
        else editor.cursor=line->math.hit(x-line->x,y-line->axis);
    } else {
        if (!line->contains_x(x)) return false;
        if (line->selected(editor)) editor.press("Enter");
        else editor.select_history(line->index,line->kind==RowKind::answer);
    }
    return true;
}
}
