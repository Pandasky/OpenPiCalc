#pragma once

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

    // A 452-digit answer fills 17 rows. Its start lies above the visible sheet.
    for (auto key:{"2","Power","1","5","0","0","Enter"}) ed.press(key);
    check(!ed.error && ed.result.size()==452,"compute a long integer on the local session");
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
    check(edge(3)==Update::reveal_edge && ed.history_focus_source()==450,
          "switch to the other endpoint of the same selection");
    scroll+=retained.history_focus_delta(ed,height,scroll);
    check(last+scroll==height && edge(4)==Update::reveal_edge &&
          retained.history_focus_delta(ed,height,scroll)==0,"reveal only the clipped part of the last row");
    check(edge(2)==Update::repaint && ed.selection->begin()==0 &&
          ed.selection->end()==452,"All keeps the current position after a previous adjustment");
    edge(3);
    check(route.cancel_selection()==Update::repaint && !ed.selection,
          "manual scrolling cancels the selection without revealing an edge");

    // Select the final four digits on the wide screen, then unplug the keyboard.
    const auto docked=compose(ed,wide.width,wide.paper_height());
    const auto& number=row(docked,RowKind::answer);
    const auto& tail=number.math.rows.back();
    const int step=(6*number.math.plain_size+4)/8;
    const int right=number.x+tail.x+tail.width, y=number.axis+(tail.top+tail.bottom)/2;
    check(route.tap(docked,right-step/2,y)==Update::repaint &&
          retained.reveal_selection(ed,height,0)==-row(retained,RowKind::answer).top,
          "reflow of a whole oversized answer still starts at its top");
    check(number.select_range(ed,right-4*step+step/2,y,right-step/2,y) &&
          ed.selection && ed.selection->begin()==448 && ed.selection->end()==452 &&
          ed.result.substr(448)=="9376","landscape drag selects the last four digits");
    scroll=retained.reveal_selection(ed,height,0);
    check(scroll==0 && last+scroll<=height && last+scroll>0 &&
          retained.history_focus_delta(ed,height,scroll)==0,
          "unplugging the dock keeps the last four selected digits visible");
    scroll=retained.reveal_selection(ed,height,retained.scroll_limit);
    check(scroll+last==height && ed.history_focus_source()==451,
          "reflow scrolls only enough to reveal the active end when clipped");
    check(route.dispatch("Enter",false)==Update::relayout && ed.input=="9376" &&
          ed.cursor==4 && ed.history.size()==1,"after reflow Enter inserts exactly the visible selection");

    // Simulated shifted arrows on a landscape answer taller than the screen.
    ed=Editor{};
    ed.history.emplace_back("10^1023",std::string("1")+std::string(1023,'0'));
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
          ed.selection->end()==1023,"an edge swap follows the first digit without resizing");
    scroll+=landscape.history_focus_delta(ed,wide.paper_height(),scroll);
    check(line.axis+line.math.rows.front().top+scroll==0 &&
          route.dispatch("SwitchEdge",true)==Update::reveal_edge && ed.history_focus_source()==1022 &&
          bottom+scroll+landscape.history_focus_delta(ed,wide.paper_height(),scroll)==wide.paper_height(),
          "switching back reveals the last selected digit of the long answer");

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
