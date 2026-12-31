#pragma once

#include "../ui/plain_text.hpp"

void selection_scroll_checks() {
    using Update=InputUpdate;
    const Workspace portrait{720,1280,false}, wide{1280,720,true};
    const int height=portrait.paper_height();
    Editor ed;
    Keyboard keys;
    Toolbar menu;
    InputRouter route{ed,keys,menu,true};
    auto tap=[&](Bounds b) {
        return route.touch_down(portrait,b.x+b.w/2,b.y+b.h/2).update;
    };
    auto edge=[&](int i) { return tap(portrait.selection_key(i)); };

    // Proportional text must have the same cell boundaries for painting,
    // dragging, and history highlights, including the last pixel of a digit.
    {
        Editor e;
        type(e,"1.2");
        const auto draft=compose(e,portrait.width,height);
        const auto& line=row(draft,RowKind::draft);
        const auto& dot=line.math.marks.at(1);
        const int left=line.x+dot.x-1, right=line.x+dot.x+dot.w;
        for (bool reverse:{false,true}) {
            check(line.select_range(e,reverse ? right : left,line.axis,
                                    reverse ? left : right,line.axis) &&
                  e.draft_selection && e.draft_selection->begin()==0 && e.draft_selection->end()==3,
                  "digit edges on both sides of a decimal point belong to the digits");
        }
        const auto normal=layout("sin(x)+1.2");
        check(normal.width<10*math_advance('0',active_math_size) && dot.w<line.math.marks.front().w &&
              math_advance('0',active_math_size)==math_advance('1',active_math_size),
              "narrow punctuation and letters save space without changing digit alignment");
        for (const auto& m:normal.marks)
            check(normal.caret(m.source).x==m.x && normal.hit(m.x,0)==m.source &&
                  normal.hit(m.x+m.w-1,0)==m.source+1,
                  "both edges of a compact formula map to adjacent caret positions");
        const std::string text=std::string(132,'7')+"+sin(x)+1.2";
        e.history.emplace_back("x",text);
        const auto sheet=compose(e,portrait.width,height);
        const auto& answer=row(sheet,RowKind::answer);
        const int size=answer.math.plain_size;
        bool aligned=true;
        for (const auto& part:answer.math.rows) {
            int x=0;
            for (int i=part.begin;i<part.end;++i) {
                const int next=x+math_advance(text[i],size);
                aligned &= plain_text::offset(text,part,i,size)==x &&
                           plain_text::hit(text,part,x,size)==i &&
                           plain_text::hit(text,part,next-1,size)==i;
                x=next;
            }
            aligned &= x==part.width && part.x+x==answer.math.width;
        }
        check(size && answer.math.rows.size()>1 && aligned,
              "long mixed-width answers keep hit ranges, highlights and right alignment in sync");
    }

    // Keep the short answer's touch padding but reject distant whitespace.
    for (auto view:{portrait,wide}) {
        Editor e;
        e.press("1/1/1/1"); e.press("Enter");
        const auto page=compose(e,view.width,view.paper_height());
        const auto& answer=row(page,RowKind::answer);
        const int x=answer.x+answer.math.width/2;
        const int top=answer.axis-answer.math.above;
        check(answer.axis==row(page,RowKind::expression).axis &&
              !page.tap(e,x,answer.top+20) && !e.selection &&
              page.tap(e,x,top-SheetLine::padding) && answer.selected(e),
              "only taps near a short answer select it beside a tall expression");
    }

    // A 603-digit answer fills several rows. Its start lies above the visible sheet.
    for (auto key:{"2","Power","2","0","0","0","Enter"}) ed.press(key);
    check(!ed.error && ed.result.size()==603,"compute a long integer on the local session");
    const auto sheet=compose(ed,portrait.width,height);
    const auto& answer=row(sheet,RowKind::answer);
    const int first=answer.axis+answer.math.rows.front().top;
    const int last=answer.axis+answer.math.rows.back().bottom;
    check(first<0 && last<=height && sheet.history_focus_delta(ed,height)==0,
          "without a selection a clipped answer stays put");
    check(route.tap(sheet,answer.x+answer.math.width-8,last-8)==Update::repaint &&
          tap(portrait.select_button())==Update::repaint,
          "selecting an answer or opening Select never scrolls it");
    check(edge(0)==Update::repaint,"a blocked boundary cannot scroll");
    check(edge(1)==Update::reveal_edge &&
          ed.history_focus_source()==1,"moving Start requests exactly one focus update");
    int scroll=sheet.history_focus_delta(ed,height);
    check(scroll==-first,"reveal the first digit with the smallest positive scroll");
    const auto retained=vertical_sheet(ed,portrait.width,height);
    check(scroll<=retained.scroll_limit && edge(1)==Update::reveal_edge &&
          retained.history_focus_delta(ed,height,scroll)==0,"leave the visible start on the same pixel");
    check(edge(3)==Update::reveal_edge && ed.history_focus_source()==601,
          "switch to the other endpoint of the same selection");
    scroll+=retained.history_focus_delta(ed,height,scroll);
    check(last+scroll==height && edge(4)==Update::reveal_edge &&
          retained.history_focus_delta(ed,height,scroll)==0,"reveal only the clipped part of the last row");
    check(edge(2)==Update::repaint && ed.selection->begin()==0 &&
          ed.selection->end()==603,"All keeps the current position after a previous adjustment");
    edge(3);
    check(route.cancel_selection()==Update::repaint && !ed.selection,
          "manual scrolling cancels the selection without revealing an edge");

    // Select the final four digits on the wide screen, then unplug the keyboard.
    const auto docked=compose(ed,wide.width,wide.paper_height());
    const auto& number=row(docked,RowKind::answer);
    const auto& tail=number.math.rows.back();
    const int step=math_advance('0',number.math.plain_size);
    const int right=number.x+tail.x+tail.width, y=number.axis+(tail.top+tail.bottom)/2;
    check(route.tap(docked,right-step/2,y)==Update::repaint &&
          retained.reveal_selection(ed,height,0)==-row(retained,RowKind::answer).top,
          "reflow of a whole oversized answer still starts at its top");
    check(number.select_range(ed,right-4*step+step/2,y,right-step/2,y) &&
          ed.selection && ed.selection->begin()==599 && ed.selection->end()==603 &&
          ed.result.substr(599)=="9376","landscape drag selects the last four digits");
    scroll=retained.reveal_selection(ed,height,0);
    check(scroll==0 && last+scroll<=height && last+scroll>0 &&
          retained.history_focus_delta(ed,height,scroll)==0,
          "unplugging the dock keeps the last four selected digits visible");
    scroll=retained.reveal_selection(ed,height,retained.scroll_limit);
    check(scroll+last==height && ed.history_focus_source()==602,
          "reflow scrolls only enough to reveal the active end when clipped");
    check(route.dispatch("Enter",false)==Update::relayout && ed.input=="9376" &&
          ed.cursor==4 && ed.history.size()==1,"after reflow Enter inserts exactly the visible selection");

    // Simulated shifted arrows on a landscape answer taller than the screen.
    ed=Editor{};
    ed.history.emplace_back("10^1151",std::string("1")+std::string(1151,'0'));
    ed.latest_large=true;
    const auto landscape=vertical_sheet(ed,wide.width,wide.paper_height());
    check(route.dispatch("Up",true)==Update::relayout,
          "initial physical history navigation still reveals the whole entry");
    scroll=landscape.reveal_selection(ed,wide.paper_height(),0);
    const auto& line=row(landscape,RowKind::answer);
    const int bottom=line.axis+line.math.rows.back().bottom;
    check(bottom+scroll>wide.paper_height() && route.dispatch("Shift+Left",true)==Update::reveal_edge,
          "a shifted arrow follows the last digit of a tall answer");
    scroll+=landscape.history_focus_delta(ed,wide.paper_height(),scroll);
    check(bottom+scroll==wide.paper_height() && route.dispatch("Shift+Right",true)==Update::reveal_edge &&
          landscape.history_focus_delta(ed,wide.paper_height(),scroll)==0,
          "reversing a shifted arrow does not jump back to the first row");

    route.dispatch("Shift+Left",true);
    check(route.dispatch("SwitchEdge",true)==Update::reveal_edge && ed.history_focus_source()==0 &&
          ed.selection->end()==1151,"an edge swap follows the first digit without resizing");
    scroll+=landscape.history_focus_delta(ed,wide.paper_height(),scroll);
    check(line.axis+line.math.rows.front().top+scroll==0 &&
          route.dispatch("SwitchEdge",true)==Update::reveal_edge && ed.history_focus_source()==1150 &&
          bottom+scroll+landscape.history_focus_delta(ed,wide.paper_height(),scroll)==wide.paper_height(),
          "switching back reveals the last selected digit of the long answer");

    // The name of a root is one visual cell in an unbounded result. The
    // parentheses remain visible and the raw history retains the Giac text.
    {
        Editor long_root;
        const int columns=(portrait.width-2*Worksheet::margin)/math_advance('1',active_math_size);
        const std::string text=std::string(columns-2,'1')+"+sqrt(9)+"+std::string(420,'2');
        long_root.history.emplace_back("x",text);
        long_root.latest_large=true;
        const auto narrow=vertical_sheet(long_root,portrait.width,height);
        const auto& answer=row(narrow,RowKind::answer);
        const auto& second=answer.math.rows.at(1);
        const int size=answer.math.plain_size, root=int(text.find("sqrt"));
        const int hook=plain_text::advance(text,root,root+4,size);
        const int paren=math_advance('(',size), digit=math_advance('9',size);
        const int remaining=portrait.width-2*Worksheet::margin-answer.math.rows.front().width;
        check(remaining>=hook && remaining<hook+paren+digit,
              "the sign alone fits but its argument would be stranded");
        check(answer.math.marks.empty() && second.begin==root && plain_text::root(text,second.begin) &&
              plain_text::offset(text,second,root+7,size)==hook+2*paren+digit &&
              plain_text::hit(text,second,hook+paren,size)==root+5,
              "long answer keeps a single root sign with its argument on the next row");
        check(plain_text::root("sqrt",0) && !plain_text::root("sqrt2",0) &&
              !plain_text::root("mysqrt(9)",2) && !plain_text::root("x1sqrt(9)",2) &&
              plain_text::root("0xAsqrt(9)",3) && !plain_text::root("x0xAsqrt(9)",4),
              "an identifier ending in a root name remains an identifier");
        long_root.select_history(0,true);
        const int x=answer.x+second.x+hook/2, y=answer.axis+second.top+size/2;
        const int close=answer.x+second.x+hook+paren+digit+paren/2;
        check(answer.select_range(long_root,close,y,x,y) &&
              long_root.selection->begin()==root && long_root.selection->end()==root+7,
              "reverse drag from the closing parenthesis to the root sign selects the full call");
        const auto rotated=vertical_sheet(long_root,wide.width,wide.paper_height());
        rotated.reveal_selection(long_root,wide.paper_height(),0);
        long_root.press("Enter");
        check(long_root.input=="sqrt(9)" && long_root.history.size()==1,
              "a selected long-answer radical survives rotation and inserts the complete call");
        long_root.press("Clear");
        long_root.select_history(0,true);
        check(answer.select_range(long_root,x,y,close,y),"select a root and its argument");
        long_root.move_history_edge(Editor::Edge::start,1);
        check(long_root.selection->begin()==root+4,"one step skips the root name");
        long_root.move_history_edge(Editor::Edge::start,-1);
        for (int n=0;n<3;++n) long_root.move_history_edge(Editor::Edge::end,-1);
        check(long_root.selection->begin()==root && long_root.selection->end()==root+4 &&
              long_root.history_focus_source()==root,"a single root sign never exposes name fragments");
        long_root.press("Enter");
        check(long_root.error && long_root.input.empty() &&
              long_root.result=="Select a complete expression","a root sign alone is not a variable");
    }

    // Mark-based expressions, including a very tall single-axis formula.
    std::string fraction="12";
    for (int i=0;i<17;++i) fraction="("+fraction+")/(45)";
    for (const auto& input:{std::string(115,'1'),fraction}) {
        ed=Editor{};
        for (int i=0;i<14;++i) ed.history.emplace_back("1","1");
        ed.history.emplace_back(input,"1");
        for (int i=0;i<14;++i) ed.history.emplace_back("1","1");
        const auto paper=vertical_sheet(ed,portrait.width,height);
        const auto& expr=row(paper,RowKind::expression,14);
        check(input==fraction ? expr.bottom-expr.top>height : expr.math.rows.size()>1,
              "selection fixture spans several rows or exceeds the viewport");
        ed.select_history(14,false);
        for (auto side:{Editor::Edge::start,Editor::Edge::end}) {
            ed.move_history_edge(side,side==Editor::Edge::start ? 1 : -1);
            const auto& marks=expr.math.marks;
            const auto m=std::find_if(marks.begin(),marks.end(),[&](const Mark& mark) {
                return mark.source==ed.history_focus_source() && mark.kind==Mark::letter;
            });
            check(m!=marks.end(),"active boundary identifies a visible digit inside its field");
            const int at_edge=(side==Editor::Edge::start ? 0 : height-m->h)-expr.axis-m->y;
            const int clip=side==Editor::Edge::start ? 3 : -3;
            check(at_edge-clip>=0 && at_edge-clip<=paper.scroll_limit &&
                  paper.history_focus_delta(ed,height,at_edge-clip)==clip &&
                  paper.history_focus_delta(ed,height,at_edge)==0,
                  "move three pixels for a three-pixel cut, without aligning the whole expression");
        }
    }
}
