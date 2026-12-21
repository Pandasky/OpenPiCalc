#pragma once

void log_selection_checks() {
    const Workspace v{720,1280,false};
    Editor ed;
    Keyboard keys;
    Toolbar menu;
    InputRouter route{ed,keys,menu};
    auto tap=[&](Bounds b) { route.touch_down(v,b.x+b.w/2,b.y+b.h/2); };
    auto key=[&](int r,int c) { tap(v.key(r,c,5)); };
    auto enter=[&] { key(5,4); };
    tap(v.tab(2)); key(2,4); // Functions, logBase
    key(4,1); key(0,4); key(2,1); enter(); // 2, Next, 8
    check(!ed.error && ed.result=="3" && ed.history.size()==1 && ed.history[0].input=="log(8,2)",
          "submit log base 2 of 8 from the touch keyboard");

    auto select=[&] {
        const auto sheet=compose(ed,v.width,v.paper_height());
        const auto& line=row(sheet,RowKind::expression,0);
        route.tap(sheet,line.x+line.math.width/2,line.axis);
        tap(v.select_button());
        check(route.selection_tools(v)==SelectionTools::open,"open Select on the original log");
    };
    // Read the highlighted glyphs in drawing order. The source stores the base last.
    auto expect=[&](const char* wanted) {
        const auto sheet=compose(ed,v.width,v.paper_height());
        const auto& line=row(sheet,RowKind::expression,0);
        std::string shown;
        for (const auto& m:line.math.marks)
            if (m.kind==Mark::letter && ed.history_selected(m.source)) shown+=m.character;
        check(line.selected(ed) && shown==wanted,"log highlight follows the visible endpoints");
    };
    auto move=[&](int i) { tap(v.selection_key(i)); };
    select();
    expect("log2(8)");
    for (auto part:{"log2(8","log2(","log2"}) { move(3); expect(part); }
    for (auto part:{"og2","g2","2"}) { move(1); expect(part); }
    move(1); expect("2");
    move(0); expect("g2");
    move(1); move(4); expect("2(");
    move(3); expect("2");
    enter();
    check(!ed.error && ed.input=="2" && ed.cursor==1 && ed.history.size()==1,"insert just the subscript");
    enter();
    check(ed.result=="2" && ed.history.size()==2,"evaluate the isolated base on the next Enter");

    select();
    for (auto part:{"og2(8)","g2(8)","2(8)","(8)","8)"}) { move(1); expect(part); }
    move(3); expect("8");
    enter();
    check(!ed.error && ed.input=="8" && ed.history.size()==2,"insert only the log value");
    enter();
    check(ed.result=="8" && ed.history.size()==3,"evaluate the isolated value");

    select();
    move(1); move(3); move(2); expect("log2(8)");
    enter();
    check(ed.input=="log(8,2)" && ed.cursor==8 && ed.history.size()==3,"All restores calculator argument order");
    enter();
    check(ed.result=="3" && ed.history.size()==4,"complete log still evaluates exactly");

    for (auto k:{"Frac","7","Next"}) ed.press(k);
    select();
    move(1); move(1); move(1); expect("2(8)");
    enter();
    check(ed.error && ed.result=="Select a complete expression" && ed.input=="(7)/()" &&
          ed.cursor==5 && ed.fraction_bars==std::vector<int>{3} && ed.history.size()==4,
          "an orphaned log subscript cannot insert a hidden comma into a fraction");
    ed.press("Undo");
    check(!ed.error && ed.input=="()/()" && ed.history.size()==4,"rejecting a partial log adds no undo step");

    // Simulate the keyboard actions on a fresh row, then drag over the visible parentheses.
    Editor copy;
    copy.history.emplace_back("log(8,2)","3");
    copy.press("Up"); copy.press("Up");
    copy.press("Shift+Left"); copy.press("Shift+Left");
    check(copy.history_selected(6) && copy.history_selected(3) && !copy.history_selected(4) &&
          !copy.history_selected(7),"shifted left removes the close and value before the base");
    copy.press("Shift+Right");
    check(copy.history_selected(4) && !copy.history_selected(7),"shifted right restores the value first");
    const auto wide=compose(copy,1280,664);
    const auto& log=row(wide,RowKind::expression);
    auto x=[&](int source) {
        for (const auto& m:log.math.marks) if (m.source==source) return log.x+m.x+m.w/2;
        return -1;
    };
    check(x(3)>=0 && x(7)>x(3) && log.select_range(copy,x(7),log.axis,x(3),log.axis) &&
          !copy.history_selected(6) && copy.history_selected(4),"reverse drag over (8) excludes the subscript");
    copy.press("Enter");
    check(!copy.error && copy.input=="8","parenthesized value never becomes a tuple");

    copy.press("Undo");
    copy.select_history(0,false);
    for (int i=0;i<4;++i) copy.press("Shift+Left");
    copy.press("Enter");
    check(copy.error && copy.result=="Select a complete expression" && copy.input.empty(),
          "a bare log label cannot become a variable");

    auto extract=[](const char* source,int start,int end,const char* expected) {
        Editor e;
        e.history.emplace_back(source,"3");
        e.select_history(0,false);
        for (int i=0;i<start;++i) e.move_history_edge(Editor::Edge::start,1);
        for (int i=0;i<end;++i) e.move_history_edge(Editor::Edge::end,-1);
        e.press("Enter");
        check(!e.error && e.input==expected && e.history.size()==1,"extract one complete nested or ordinary call");
    };
    extract("log(100,10)",3,5,"10");
    extract("log(log(256,2),2)",5,1,"log(256,2)");
    extract("log(8,log(4,2))",3,3,"log(4,2)");
    extract("sqrt(log(8,2))",1,0,"log(8,2)");
    extract("gcd(8,2)+1",0,2,"gcd(8,2)");
    extract("log(100)+1",0,2,"log(100)");
    extract("log((16)/(4),2)",5,1,"(16)/(4)");

    // A template wider than the worksheet is printed as log(value,base).
    const std::string big="log("+std::string(30,'1')+",2)";
    // A partial selection keeps its contents across a change of layout.
    // A new whole selection must use the order on the current screen.
    for (bool all_button:{true,false}) {
        Editor e;
        Keyboard keyboard;
        Toolbar bar;
        InputRouter router{e,keyboard,bar};
        e.history.emplace_back(big,"3");
        e.latest_large=true;
        const auto landscape=vertical_sheet(e,1280,664);
        const auto portrait=vertical_sheet(e,720,592);
        const int base=int(big.size())-2, value_end=base-2;
        e.press("Up"); e.press("Up");
        landscape.reveal_selection(e,664,0);
        e.press("Shift+Left"); e.press("Shift+Left");
        check(e.history_selected(base) && !e.history_selected(value_end),"landscape shows the base first");
        portrait.reveal_selection(e,592,0);
        check(e.history_selected(base) && !e.history_selected(value_end),"rotation preserves selected glyphs");
        auto press=[&](Bounds b) { router.touch_down(v,b.x+b.w/2,b.y+b.h/2); };
        press(v.select_button());
        if (all_button) press(v.selection_key(2));
        else { press(v.selection_key(4)); press(v.selection_key(4)); }
        press(v.selection_key(3)); press(v.selection_key(3));
        check(!e.history_selected(base) && e.history_selected(value_end),
              "after restoring the whole item, shrink in portrait source order");
        landscape.reveal_selection(e,664,0);
        check(!e.history_selected(base) && e.history_selected(value_end),"reconnect keeps the range");
        for (const char* key:{"Shift+Right","Shift+Right","Shift+Left","Shift+Left"})
            router.dispatch(key,true);
        check(e.history_selected(base) && !e.history_selected(value_end),
              "expanding to the full item restores landscape display order");
    }
    for (bool physical:{false,true}) {
        Editor e;
        e.history.emplace_back(big,"3");
        e.latest_large=true;
        auto narrow=vertical_sheet(e,720,592);
        const auto& line=row(narrow,RowKind::expression);
        check(line.math.literal,"large log wraps as literal source");
        if (physical) {
            e.press("Up"); e.press("Up");
            narrow.reveal_selection(e,592,0);
        } else narrow.tap(e,line.x,line.axis);
        e.press("Shift+Left"); e.press("Shift+Left");
        check(!e.history_selected(int(big.size())-2) && e.history_selected(4),
              "in literal notation the base is immediately before the closing parenthesis");
        e.press("Enter");
        check(e.error && e.input.empty(),"reject a cut across a linear log template");
    }
}
