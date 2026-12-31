#include "worksheet.hpp"
#include "plain_text.hpp"
#include <algorithm>
#include <cstdlib>
#include <limits>

namespace openpicalc::ui {
namespace {
// Keep only row boundaries for unbounded Giac text. The display reads visible
// characters from the original answer instead of allocating a Mark for each one.
Layout plain(std::string_view text,int size,int width,RowKind kind) {
    Layout result;
    const bool math=kind==RowKind::answer, right=kind!=RowKind::message;
    const int length=int(text.size());
    result.plain_size=size;
    result.above=size/2;
    for (int begin=0;begin<length;) {
        int end=begin, used=0;
        while (end<length) {
            const int next=plain_text::next(text,end);
            const int step=plain_text::advance(text,end,next,size,math);
            if (used && used+step>width) break;
            // Do not strand the radical or its opening parenthesis on this row.
            if (used && next>end+1 && used+3*step>width) break;
            used+=step;
            end=next;
        }
        if (!begin) result.width=end==length ? used : width;
        const int x=right ? result.width-used : 0;
        const int top=int(result.rows.size())*(size+8)-result.above;
        result.rows.push_back({x,top,used,top+size,begin,end});
        result.below=top+size;
        begin=end;
    }
    return result;
}

// An expression and its answer can share an axis but have very different
// heights. Keep each target near its own ink and inside the shared row.
std::pair<int,int> history_band(const SheetLine& line,int padding) {
    return {std::max(line.top,line.axis-line.math.above-padding),
            std::min(line.bottom,line.axis+line.math.below+padding)};
}
}
static Worksheet compose_rows(const Editor& editor,int width,int height,int scroll,bool retain) {
    Worksheet sheet;
    const auto* staged=editor.staged();
    if (retain) sheet.lines.reserve(2*editor.history.size()+(staged ? 4 : 2));
    const int margin=Worksheet::margin;
    const int available=std::max(1,width-2*margin);
    sheet.scroll=std::max(0,scroll);
    int y=height+sheet.scroll;
    auto append=[&](RowKind kind,size_t index,Layout math) {
        // Retain the space above and below a single editing line as its font changes.
        constexpr int draft_padding=26;
        const int min_height=kind==RowKind::draft ? std::min(active_math_size+2*draft_padding,height) : 40;
        const int band=std::max(min_height,math.above+math.below+10);
        int axis=y-band+(band-math.above-math.below)/2+math.above;
        const bool right=kind==RowKind::answer || kind==RowKind::progress;
        const int x=right ? margin+available-math.width : margin;
        if (kind==RowKind::draft && !retain && !sheet.scroll) {
            const auto caret=math.caret(editor.cursor);
            const int adjustment=std::max(0,caret.height/2-axis-caret.y);
            axis+=adjustment;
            y+=adjustment;
            sheet.scroll+=adjustment;
        }
        sheet.lines.push_back({kind,index,std::move(math),x,axis,y-band,y});
        y-=band;
    };
    if (editor.error) append(RowKind::message,0,plain(editor.result,24,available,RowKind::message));
    append(RowKind::draft,0,editor.draft_layout(available));
    // Place the submitted pair above the draft, after reserving its caret
    // space. Neither row indexes history until the calculation succeeds.
    if (staged && (retain || y>0)) {
        y-=6;
        const auto message=editor.submission_message();
        if (!message.empty())
            append(RowKind::progress,0,plain(message,24,available,RowKind::progress));
        if (retain || y>0)
            append(RowKind::submitted,0,layout(staged->input,false,active_math_size,&staged->fraction_bars,true,available));
    }
    for (size_t i=editor.history.size(); i>0 && (retain || y>0); --i) {
        const auto& entry=editor.history[i-1];
        const int size=i==editor.history.size() && editor.latest_large ? active_math_size : history_math_size;
        y-=6;
        const int prefix=entry.approximate ? size : 0;
        const int answer_width=std::max(1,available-prefix);
        auto answer=entry.answer.size()>Editor::limit ? plain(entry.answer,size,answer_width,RowKind::answer)
                                                      : layout(entry.answer,true,size,nullptr,true,answer_width);
        auto expression=layout(entry.input,false,size,&entry.fraction_bars,true,available);
        // Leave both tap targets intact and a small inactive gap between them.
        constexpr int gap=2*SheetLine::padding+8;
        if (expression.width+gap+prefix+answer.width>available) {
            append(RowKind::answer,i-1,std::move(answer));
            sheet.lines.back().approx_width=prefix;
            append(RowKind::expression,i-1,std::move(expression));
            continue;
        }

        // Share a math axis even when exponents and fractions have different heights.
        const int above=std::max(expression.above,answer.above);
        const int below=std::max(expression.below,answer.below);
        const int band=std::max(40,above+below+10);
        const int axis=y-band+(band-above-below)/2+above;
        const int right=margin+available-answer.width;
        sheet.lines.push_back({RowKind::answer,i-1,std::move(answer),right,axis,y-band,y,prefix});
        sheet.lines.push_back({RowKind::expression,i-1,std::move(expression),margin,axis,y-band,y});
        y-=band;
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
    return sheet;
}
Worksheet compose(const Editor& editor,int width,int height,int scroll) {
    return compose_rows(editor,width,height,scroll,false);
}
Worksheet vertical_sheet(const Editor& editor,int width,int height) {
    return compose_rows(editor,width,height,0,true);
}
int Worksheet::reveal_selection(Editor& editor,int height,int previous_scroll) const {
    int offset=std::clamp(previous_scroll,0,scroll_limit);
    for (const auto& line:lines) if (line.selected(editor)) {
        // Keyboard navigation can select a row before it is laid out. Preserve
        // the meaning of an existing partial selection across a rotation.
        auto& range=*editor.selection;
        const auto& record=editor.history[range.index];
        const auto& text=range.answer ? record.answer : record.input;
        range.view_literal=line.math.literal;
        if (range.begin()==0 && range.end()==int(text.size())) range.literal=range.view_literal;
        else if (line.bottom-line.top>height) {
            // Reflow can put a partial selection offscreen. Keep its active
            // endpoint visible without jumping back to the top of a tall row.
            offset+=history_focus_delta(editor,height,offset);
            break;
        }
        // Keep the pair together when it fits. If only the selected item
        // fits, its taller neighbour must not push it outside the viewport.
        const int spare=height-line.math.above-line.math.below;
        const auto [top,bottom]=line.bottom-line.top>height && spare>=0
            ? history_band(line,std::min(SheetLine::padding,spare/2))
            : std::pair{line.top,line.bottom};
        if (bottom+offset>height) offset=height-bottom;
        if (top+offset<0) offset=-top;
        break;
    }
    return std::clamp(offset,0,scroll_limit);
}
int Worksheet::history_focus_delta(const Editor& editor,int height,int shift) const {
    const int source=editor.history_focus_source();
    if (source<0 || height<=0) return 0;
    for (const auto& line:lines) if (line.selected(editor)) {
        const auto& math=line.math;
        const int axis=line.axis+shift;
        // Keep an oversized symbol covering the viewport without bouncing
        // between its top and bottom each time an endpoint moves.
        auto delta=[&](int top,int bottom) {
            const int a=-axis-top, b=height-axis-bottom;
            return std::clamp(0,std::min(a,b),std::max(a,b));
        };
        if (math.plain_size) {
            // Plain answers can be much longer than the editable input limit.
            auto it=std::upper_bound(math.rows.begin(),math.rows.end(),source,
                [](int pos,const MathRow& row){ return pos<row.end; });
            if (it!=math.rows.end() && source>=it->begin) return delta(it->top,it->bottom);
            return 0;
        }
        // A single visual row may contain many different fraction or power
        // levels. Follow just the highlighted glyph, not the entire row.
        int top=std::numeric_limits<int>::max(), bottom=std::numeric_limits<int>::min();
        for (const auto& mark:math.marks) {
            if (mark.source!=source || !mark.highlightable()) continue;
            const auto bounds=mark.highlight_bounds();
            // All continuation bars use the same source offset. Reveal the
            // hook rather than the combined height of a multi-row radical.
            if (mark.hook_left) return delta(bounds.y,bounds.y+bounds.h);
            top=std::min(top,bounds.y);
            bottom=std::max(bottom,bounds.y+bounds.h);
        }
        return top<bottom ? delta(top,bottom) : 0;
    }
    return 0;
}
const SheetLine* Worksheet::row_at(int x,int y) const {
    for (const auto& line:lines) {
        if (line.contains(x,y)) return &line;
    }
    return nullptr;
}

bool SheetLine::selected(const Editor& editor) const {
    return !editor.busy() && editor.selection && editor.selection->index==index &&
           kind==(editor.selection->answer ? RowKind::answer : RowKind::expression);
}

bool SheetLine::contains(int px,int py) const {
    if (py<top || py>=bottom) return false;
    if (kind==RowKind::draft) return true;
    if (kind==RowKind::expression || kind==RowKind::answer) {
        const auto [first,last]=history_band(*this,padding);
        if (py<first || py>=last) return false;
    }
    const auto* row=math.row_at(py-axis);
    int left=x+(row ? row->x : 0);
    int width=row ? row->width : math.width;
    const int prefix=(!row || row==&math.rows.front()) ? approx_width : 0;
    return px>=left-prefix-padding && px<left+width+padding;
}

bool SheetLine::select_range(Editor& editor,int x1,int y1,int x2,int y2) const {
    const bool draft=kind==RowKind::draft;
    if (!contains(x1,y1) || (draft ? bool(editor.selection) : !selected(editor))) return false;
    // A wide template can wrap as literal source in portrait. Do not anchor
    // a drag to punctuation that will disappear when the same row fits again.
    const auto* visible=draft ? nullptr : editor.history_highlights();
    // Use visible glyphs, including numerator and denominator on separate axes.
    auto nearest=[&](int px,int py,bool start) {
        const auto* row=math.row_at(py-axis);
        if (row && math.plain_size) {
            return plain_text::hit(editor.history[index].answer,*row,px-x-row->x,math.plain_size);
        }
        int offset=-1, best=std::numeric_limits<int>::max();
        for (const auto& mark:math.marks) {
            if (row && (mark.y<row->top || mark.y>=row->bottom)) continue;
            // The long radical bar must not compete with the digits or fractions below.
            // A drag starting on the hook selects the radical in history.
            // In the draft it cannot start a text range in the next digit.
            if (mark.hook_left && (!draft || start)) {
                const auto hook=mark.hook_bounds();
                // The left padding of a leading radical belongs to that symbol.
                // Keep the exact right edge so a digit can still be selected alone.
                int local_x=px-x;
                if (hook.x==0 && local_x>=-padding && local_x<0) local_x=0;
                if (hook.contains(local_x,py-axis)) return draft ? -1 : mark.source;
            }
            if (mark.kind!=Mark::letter && mark.kind!=Mark::dot && mark.kind!=Mark::times) continue;
            if (visible && !(*visible)[mark.source]) continue;
            // A drag starting in the blank margin must not select the last digit.
            if (draft && start &&
                (px<x+mark.x-6 || px>x+mark.x+mark.w+6 ||
                 py<axis+mark.y-8 || py>axis+mark.y+mark.h+8)) continue;
            // A narrow neighbour may have a closer centre than the wide glyph under the finger.
            if (mark.highlight_bounds().contains(px-x,py-axis)) return mark.source;
            int dx=px-x-mark.x-mark.w/2, dy=py-axis-mark.y-mark.h/2;
            int distance=std::abs(dx)+3*std::abs(dy);
            if (distance<best) { best=distance; offset=mark.source; }
        }
        return offset;
    };
    const int from=nearest(x1,y1,true), to=nearest(x2,y2,false);
    if (draft) {
        if (from>=0 && to>=0 && editor.select_draft(from+(from>to),to+(from<=to),math)) return true;
        // A new drag from whitespace or across a template must not leave an old
        // highlight active. The caller needs a repaint when we cancel it.
        if (!editor.draft_selection) return false;
        editor.draft_selection.reset();
        return true;
    }
    if (from<0 || to<0) return false;
    editor.selection->literal=editor.selection->view_literal=math.literal;
    const int a=editor.history_position(from), b=editor.history_position(to);
    const int last=std::max(a,b);
    const int end=math.plain_size ? plain_text::next(editor.history[index].answer,last) : last+1;
    editor.selection->anchor=a>b ? end : a;
    editor.selection->focus=a>b ? b : end;
    return true;
}

bool Worksheet::tap(Editor& editor,int x,int y) const {
    const auto* line=row_at(x,y);
    if (!line || line->kind==RowKind::message || line->kind==RowKind::progress) return false;
    if (line->kind==RowKind::draft) {
        if (editor.selection) editor.press("Escape");
        else {
            editor.draft_selection.reset();
            editor.cursor=line->math.hit(x-line->x,y-line->axis);
        }
    } else {
        if (editor.busy()) return false;
        if (line->kind==RowKind::submitted) return editor.recall_failed();
        if (line->selected(editor)) editor.press("Enter");
        else editor.select_history(line->index,line->kind==RowKind::answer,line->math.literal);
    }
    return true;
}
}
