#pragma once

namespace input_parity {
constexpr Workspace tall{720,1280,false}, wide{1280,720,true};

struct Calculator {
    Editor ed;
    Keyboard keys;
    Toolbar bar;
    InputRouter route{ed,keys,bar};
    openpicalc::tab5::A164 dock;
    A164Queue bus;
    int64_t now=0;
    Calculator() {
        bus.addr=dock.address;
        bus.mode=0;
        send({});
        send({});
    }
    InputUpdate send(std::initializer_list<uint8_t> sequence) {
        bus.events=sequence;
        auto update=InputUpdate::none;
        dock.poll(now+=100000,bus,[&](const std::string& action) {
            update=route.dispatch(action,true);
        });
        return update;
    }
    InputUpdate press(uint8_t key) { return send({key,uint8_t(key&127)}); }
    InputUpdate chord(uint8_t mod,uint8_t key) {
        return send({mod,key,uint8_t(key&127),uint8_t(mod&127)});
    }
    void tap(Bounds box) {
        route.touch_down(tall,box.x+box.w/2,box.y+box.h/2);
    }
    void select_original(bool physical) {
        if (physical) {
            press(0xbb); press(0xbb);
        } else {
            const auto page=compose(ed,tall.width,tall.paper_height());
            const auto& line=row(page,RowKind::expression);
            route.tap(page,line.x+2,line.axis);
            tap(tall.select_button());
        }
    }
    void shrink(bool physical,int start,int end) {
        for (int i=0;i<end;++i) {
            if (physical) chord(0xb1,0xca);
            else tap(tall.selection_key(3));
        }
        if (physical && start && end) chord(0xc0,0xa0); // Ctrl+Tab
        for (int i=0;i<start;++i) {
            if (physical) chord(0xb1,0xcc);
            else tap(tall.selection_key(1));
        }
    }
    void enter(bool physical) {
        if (physical) press(0xbd);
        else tap(tall.key(5,4,keys.columns()));
    }
};

void fraction_boundary_checks() {
    // Both entry paths show a single fraction under the radical or in the exponent.
    // Removing the denominator and bar must not complete a different expression.
    for (bool power:{false,true}) for (bool shared:{false,true}) {
        for (bool physical:{false,true}) {
            Calculator c;
            auto& ed=c.ed;
            if (power) ed.press("4");
            if (shared) type(ed,power ? "**" : "sqrt");
            else ed.press(power ? "Power" : "sqrt");
            ed.press("Frac"); ed.press(power ? "3" : "9");
            ed.press("Next"); ed.press(power ? "2" : "4");
            c.enter(physical);
            check(!ed.error && ed.history.size()==1 && (power || ed.result=="3/2"),
                  "nested fraction accepts typed and template prefixes");
            const auto answer=ed.result;
            type(ed,"2*");
            c.select_original(physical);
            c.shrink(physical,0,2);
            c.enter(physical);
            check(ed.error && ed.result=="Select a complete expression" && ed.input=="2*" &&
                  ed.cursor==2 && ed.history.size()==1 && !ed.selection,
                  "partial fraction cannot turn a root or power into a different expression");
            ed.press("Undo");
            check(!ed.error && ed.input=="2","rejecting a partial fraction adds no undo step");
            ed.press("Clear");
            c.select_original(physical);
            c.enter(physical);
            check(ed.fraction_bars.size()==1 && ed.history.size()==1,
                  "complete root or power still inserts one editable fraction");
            c.enter(physical);
            check(!ed.error && ed.result==answer && ed.history.size()==2,
                  "complete fraction preserves the original result");
        }
    }
    Calculator c;
    type(c.ed,"sqrt(9)/(4)");
    c.press(0xbd);
    c.select_original(true);
    c.shrink(true,0,2);
    c.press(0xbd);
    check(!c.ed.error && c.ed.input=="sqrt(9)" && c.ed.fraction_bars.empty(),
          "ordinary division after a whole root still allows recalling that root");
}

struct QueuedCalculator : Calculator {
    openpicalc::KeyboardQueue queue;
    openpicalc::DisplayPages pages;
    int submissions=0;
    std::optional<std::string> request;
    void start(bool approximate=false) {
        request=ed.begin_submission(approximate);
        queue.submitted();
    }
    void finish() {
        check(request.has_value(),"queued submission has an expression");
        ed.finish_submission(openpicalc::Session::current().evaluate(*request));
        request.reset();
    }
    void poll(uint32_t epoch=100) {
        auto depth=[&](uint8_t n){ queue.observe(n,ed.busy(),pages,epoch); };
        dock.poll_packets(now+=100000,bus,depth,[&](const std::string& action) {
            if (queue.blocks(bar,action)) return;
            const auto update=route.dispatch(action,true);
            if (update==InputUpdate::submit_exact || update==InputUpdate::submit_approx) {
                ++submissions;
                start(update==InputUpdate::submit_approx);
            }
        });
        if (!dock.attached) queue={};
    }
    QueuedCalculator() {
        route.defer_submission=true;
        pages.submit(1,100);
    }
};

void missed_history_checks() {
    for (bool busy:{false,true}) for (uint8_t arrow:{0xbb,0xcb})
    for (uint8_t edge:{0xca,0xcc}) for (int shifts:{1,2,6,10})
    for (int op:{0,1,2}) { // Enter, Del, Ctrl+Enter
        QueuedCalculator c;
        auto& ed=c.ed;
        ed.history.emplace_back("7","7");
        if (busy) { type(ed,"1+1"); c.start(); }
        else c.pages.replace_worksheet(wide.paper());
        type(ed,"12+34");
        auto& q=c.bus.events;
        q={arrow,uint8_t(arrow&127),0xb1};
        for (int i=0;i<shifts;++i) q.insert(q.end(),{edge,uint8_t(edge&127)});
        q.push_back(0x31);
        if (op==2) q.push_back(0xc0);
        const uint8_t confirm=op==1 ? 0x8d : 0xbd;
        q.insert(q.end(),{confirm,uint8_t(confirm&127)});
        if (op==2) q.push_back(0x40);
        c.poll();
        if (busy) c.finish();
        c.pages.submit(2,101);
        for (int i=0;i<3 && !q.empty();++i) c.poll(103);
        check(q.empty() && !c.submissions && ed.input=="12+34" && ed.cursor==5 &&
              !ed.selection && !ed.draft_selection && ed.history.size()==(busy ? 2u : 1u),
              "a missed history selection cannot submit or delete the draft across polls");
        q={0x8d,0x0d};
        c.poll(103);
        check(ed.input=="12+3","a fresh Del still edits the draft");
    }
}

void queued_submission_checks() {
    for (bool approximate:{false,true}) for (bool start_here:{false,true}) {
        QueuedCalculator c;
        auto& q=c.bus.events;
        type(c.ed,"1+1");
        if (start_here) q={0xbd,0x3d};
        else c.start();
        q.insert(q.end(),{0x81,1,0x82,2,0x83,3,0x84,4});
        if (approximate) q.push_back(0xc0);
        q.insert(q.end(),{0xbd,0x3d});
        if (approximate) q.push_back(0x40);
        c.poll();
        c.finish();
        c.poll();
        check(c.submissions==int(start_here) && !c.ed.busy() && c.ed.input=="1234" &&
              c.ed.history.size()==1,"Enter queued while busy never submits after completion");
        q={0xbd,0x3d};
        c.poll();
        check(c.submissions==1+int(start_here) && c.ed.busy(),"a new Enter submits immediately");
    }
    for (bool stale:{false,true}) {
        QueuedCalculator c;
        auto& q=c.bus.events;
        c.ed.history.emplace_back("7","7");
        c.pages.replace_worksheet(wide.paper());
        q={0x81,1,0x82,2,0x83,3,0x84,4,0xbb,0x3b};
        c.poll();
        if (!stale) c.pages.submit(2,101);
        q.insert(q.end(),{0xbd,0x3d});
        c.poll(103);
        check(c.submissions==int(!stale) && !c.ed.selection,
              "old arrow protects a new confirmation only if history is still stale");
    }
    {
        QueuedCalculator c;
        type(c.ed,"1+1");
        c.start();
        c.bus.events={0xc0,0xb9,0x39,0x40,0xb5,0x35,0xbd,0x3d}; // Ctrl+K, F, Enter
        c.poll();
        c.finish();
        check(c.ed.input=="factor()" && c.ed.cursor==7 && !c.submissions && !c.bar.open(),
              "busy Enter can still confirm a catalog template");
    }
    QueuedCalculator c;
    auto& q=c.bus.events;
    c.dock={};
    type(c.ed,"1+1");
    c.start();
    q={0x81,1,0xbd,0x3d};
    c.poll();
    c.poll();
    check(c.dock.attached && q.size()==4,"first connection rotates before dispatch");
    c.finish();
    q.insert(q.end(),{0x82,2,0xbd,0x3d});
    c.poll();
    check(c.submissions==1 && q.empty() && c.ed.busy() && c.ed.input.empty(),
          "Enter from attachment stays blocked but new Enter works in the same read");
    c.finish();
    check(c.ed.history.back().input=="12" && c.ed.result=="12","only the new confirmation submitted both digits");
}

void range_checks() {
    const std::string source="12+34+56";
    int count=0;
    for (int first=0;first<8;++first) for (int end=first+1;end<=8;++end) {
        for (bool physical:{false,true}) {
            Calculator c;
            c.ed.history.emplace_back(source,"102");
            c.select_original(physical);
            c.shrink(physical,first,8-end);
            const auto& range=c.ed.selection;
            if (!range || range->begin()!=first || range->end()!=end ||
                c.ed.history_focus_source()!=(first ? first : end-1)) {
                std::cerr<<"range "<<first<<".."<<end<<" physical="<<physical<<'\n';
                check(false,"touch and A164 match the requested range");
            }
        }
        ++count;
    }
    check(count==36,"range parity across all 36 nonempty intervals in 12+34+56");

    for (bool physical:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        type(ed,source);
        c.enter(physical);
        check(ed.result=="102","middle term fixture starts from a real history entry");
        type(ed,"2*");
        c.select_original(physical);
        c.shrink(physical,3,3);
        check(ed.history_edge()==Editor::Edge::start && ed.history_focus_source()==3,
              "the middle term is active at 3");
        const auto& view=physical ? tall : wide;
        vertical_sheet(ed,view.width,view.paper_height()).reveal_selection(ed,view.paper_height(),0);
        c.enter(!physical);
        check(ed.input=="2*34" && ed.cursor==4 && !ed.selection && ed.history.size()==1,
              "handoff confirms the middle term without submission");
        if (physical) c.tap(tall.tab(3)); else c.chord(0xc0,0xc2);
        check(ed.input=="2*" && ed.cursor==2 && ed.can_redo(),"undo removes just the inserted middle term");
        if (physical) c.chord(0xc0,0xa6); else c.tap(tall.tab(4));
        c.enter(physical);
        check(ed.result=="68" && ed.history.size()==2 && ed.history.back().input=="2*34",
              "redo and explicit Enter compute 68 once");
    }
}

void held_shortcut_checks() {
    for (uint8_t key:{0xb9,0x98}) {
        const auto up=uint8_t(key&127);
        for (bool split:{false,true}) for (bool ctrl_first:{false,true}) {
            Calculator c;
            if (split) {
                c.send({0xc0,key});
                c.send({key});
            } else c.send({0xc0,key,key});
            if (ctrl_first) c.send({0x40,key,up});
            else c.send({up,0x40});
            auto& ed=c.ed;
            if (key==0xb9) {
                check(c.bar.panel==Toolbar::Panel::catalog && c.bar.page==0 &&
                      c.bar.focus==1 && ed.input.empty(),
                      "held Ctrl+K opens the catalog once without a stray search");
                c.press(0xb5); c.press(0xbd);
                check(ed.input=="factor()" && ed.cursor==7 && ed.history.empty() && !c.bar.open(),
                      "F Enter inserts factor after repeated K packets without submitting f");
                c.chord(0xc0,key);
                check(c.bar.open(),"a new Ctrl+K after key-up opens the catalog again");
            } else {
                check(ed.input=="()/()" && ed.cursor==1 && ed.fraction_bars==std::vector<int>{2},
                      "held Ctrl+star inserts exactly one empty fraction");
                c.press(0x89); c.press(0xa0); c.press(0x85); c.press(0xbd);
                check(ed.result=="9/5" && ed.history.size()==1,
                      "a fraction after repeated star packets computes exactly once");
                c.chord(0xc0,key);
                check(ed.input=="()/()","a new Ctrl+star after key-up opens a new fraction");
            }
        }
        // Unplug with no key-up, then type the same key normally after docking.
        Calculator c;
        c.send({0xc0,key});
        c.bus.addr=0;
        c.now+=250000;
        for (int i=0;i<3;++i) c.send({});
        check(!c.dock.attached && !c.dock.modifiers,"unplug resets held shortcut modifiers");
        c.bus.addr=c.dock.address;
        c.now+=200000;
        c.send({}); c.send({});
        c.press(0x80);
        c.ed.press("Clear");
        c.send({key,key,up});
        check(c.dock.attached && c.ed.input==(key==0xb9 ? "kk" : "**"),
              "ordinary K and star still repeat after docking without key-up");
    }
}

void undo_packet_checks() {
    for (bool redo:{false,true}) for (bool split:{false,true}) for (bool ctrl_first:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        type(ed,"12+34");
        if (redo) { c.chord(0xc0,0xc2); c.chord(0xc0,0xc2); }
        const uint8_t key=redo ? 0xa6 : 0xc2, up=key&127;
        if (split) { c.send({0xc0,key}); c.send({key}); }
        else c.send({0xc0,key,key});
        if (ctrl_first) c.send({0x40,key,up});
        else c.send({up,0x40});
        check(ed.input=="12+3" && ed.cursor==4 && ed.can_redo() && ed.history.empty(),
              "one held undo or redo changes exactly one digit with no stray letter");
        c.tap(tall.tab(4));
        check(ed.input=="12+34" && !ed.can_redo(),"touch redo survives a held keyboard shortcut");
        c.send({key,key,up});
        check(ed.input==(redo ? "12+34yy" : "12+34zz"),"released shortcuts allow ordinary letter repeats");
    }
    Calculator c;
    c.press(0x87); c.press(0xbd); c.press(0xbb); c.press(0x8d);
    c.send({0xc0,0xc2,0x40,0xc2,0x42});
    check(c.ed.history.size()==1 && c.ed.history.back().answer=="7" && c.ed.input.empty() &&
          c.ed.can_redo(),"repeated Z restores the deleted pair with no draft");
    c.send({0xc0,0xa6,0x40,0xa6,0x26});
    check(c.ed.history.empty() && c.ed.input.empty(),"repeated Y redoes the deletion with no draft");
}

std::string italic_letters(const Layout& math) {
    std::string result;
    for (const auto& mark:math.marks)
        if (mark.italic) result+=mark.character;
    return result;
}

void math_type_checks() {
    check(italic_letters(layout("0xFE+0o10+0b11+1e-2+.5E+2+10x"))=="x",
          "radix digits and scientific exponents stay upright next to a variable");
    check(italic_letters(layout("0x")).empty() && italic_letters(layout("x0x"))=="xx",
          "a pending prefix stays upright without splitting a longer identifier");
    check(italic_letters(layout("exp(x)+sin(y)+cos(z)+f(t)+pi"))=="xyzt",
          "function names stay upright while their arguments are italic");
    check(italic_letters(layout("log(x,y)+x^2+sqrt(a/b)"))=="yxxab",
          "italic variables follow display order across a log base, power and radical");
    check(italic_letters(layout("x1e+myexp+foo_bar"))=="xemyexpfoobar" &&
          italic_letters(layout("true+false+undef+infinity",true)).empty(),
          "variable letters keep their own style and status words stay upright");
    check(italic_letters(layout("\"x\"+`name`+x",true))=="x","quoted text stays upright");

    Editor ed;
    type(ed,"x+exp(x)+0x2*x");
    auto narrow=ed.draft_layout(96);
    auto wide=ed.draft_layout(1200);
    check(!narrow.rows.empty() && italic_letters(narrow)=="xxx" && italic_letters(wide)=="xxx",
          "wrapping a function or prefix preserves the variable style");
    for (const auto& m:narrow.marks) if (m.italic) {
        const auto caret=narrow.caret(m.source);
        check(m.x==caret.x && m.y+m.h/2==caret.y && narrow.hit(m.x+1,caret.y)==m.source,
              "italic letter stays in its original caret and hit cell");
    }
    std::string answer(138,'7');
    answer+="+0xFE+exp(x)+y";
    ed.history.emplace_back("x",answer);
    auto page=compose(ed,720,1100);
    const auto& plain=row(page,RowKind::answer).math;
    MathLetters letters(answer);
    std::string vars;
    for (const auto& line:plain.rows)
        for (int i=line.begin;i<line.end;++i) if (letters.italic_at(i)) vars+=answer[i];
    check(plain.plain_size && plain.rows.size()>1 && vars=="xy",
          "long answer styling spans rows without allocating glyphs for the whole result");
}

void letter_x_checks() {
    // The same draft uses x as part of a prefix and as a variable, with a real product between.
    enum class Route { numbers, letters, physical };
    for (auto route:{Route::numbers,Route::letters,Route::physical}) {
        Calculator c;
        const bool physical=route==Route::physical;
        if (physical) {
            for (auto code:{0x8a,0xc3,0x82,0x98,0xc3}) c.press(code); // 0x2*x
        } else {
            auto key=[&](int r,int col) { c.tap(tall.key(r,col,c.keys.columns())); };
            auto x=[&] {
                if (route==Route::numbers) key(1,0);
                else { c.tap(tall.tab(1)); key(3,5); c.tap(tall.tab(0)); }
            };
            key(5,0); x(); key(4,1); key(3,3); x();
        }
        const auto draft=c.ed.draft_layout();
        check(c.ed.input=="0x2*x" && c.ed.cursor==5 && draft.marks.at(3).kind==Mark::times &&
              letters(draft)=="0x2x","prefix and variable x stay distinct from the multiplication key");
        c.enter(physical);
        check(c.ed.result=="2*x" && c.ed.history.size()==1,"hexadecimal coefficient multiplies symbolic x");
        auto sheet=compose(c.ed,physical ? 1280 : 720,540);
        check(italic_letters(draft)=="x" && draft.marks.at(4).italic &&
              italic_letters(row(sheet,RowKind::expression).math)=="x" &&
              italic_letters(row(sheet,RowKind::answer).math)=="x",
              "draft, original and answer distinguish the variable from the radix prefix");
        c.select_original(physical);
        c.enter(physical);
        const auto recalled=c.ed.draft_layout();
        check(c.ed.input=="0x2*x" && recalled.marks.at(3).kind==Mark::dot &&
              !recalled.marks.at(1).italic && recalled.marks.at(4).italic && c.ed.history.size()==1,
              "recalling the product keeps a dot and the two x roles without re-evaluation");
    }
}

void coefficient_checks() {
    for (bool physical:{false,true}) for (bool log:{false,true})
    for (std::string prefix:{"1e2","0x2"}) {
        Calculator c;
        auto& ed=c.ed;
        auto key=[&](int r,int col) { c.tap(tall.key(r,col,c.keys.columns())); };
        if (physical) {
            if (prefix=="1e2") { c.press(0x81); c.press(0xa3); }
            else { c.press(0x8a); c.press(0xc3); } // 0x
            c.press(0x82);
            c.chord(0xc0,0xb9);
            c.press(log ? 0xba : 0xb3); // L or S
            for (int i=0;i<(log ? 3 : 2);++i) c.press(0xcb);
            c.press(0xbd);
        } else {
            if (prefix=="1e2") { key(4,0); c.tap(tall.tab(1)); key(0,4); c.tap(tall.tab(0)); }
            else { key(5,0); key(1,0); }
            key(4,1);
            if (log) { c.tap(tall.tab(2)); key(2,4); }
            else key(0,2);
        }
        check(ed.input==prefix+(log ? "log(,)" : "sqrt()") && ed.cursor==8 && ed.history.empty(),
              "a numeric coefficient keeps the first template field editable");
        c.enter(physical);
        check(ed.error && ed.cursor==8 && ed.result==(log ? "Fill the base or press Next" : "Fill the radicand"),
              "incomplete template after a coefficient keeps its correct first field");
        if (log) {
            if (physical) { c.press(0x82); c.press(0xa0); }
            else { key(4,1); key(0,4); }
            check(ed.input==prefix+"log(,2)" && ed.cursor==7,"Next leaves the base for the argument");
        }
        if (physical) { c.press(log ? 0x88 : 0x89); c.press(0xa0); c.press(0x8c); c.press(0x81); }
        else { key(2,log ? 1 : 2); key(0,4); key(5,3); key(4,0); }
        check(ed.input==prefix+(log ? "log(8,2)+1" : "sqrt(9)+1") && ed.cursor==int(ed.input.size()),
              "Next after the last field puts addition on the baseline");
        c.enter(physical);
        const char* expected=prefix=="1e2" ? "301.0" : "7";
        check(!ed.error && ed.result==expected && ed.history.size()==1,
              "coefficient multiplies the template before addition");
        c.select_original(physical);
        c.enter(physical);
        check(ed.input==prefix+(log ? "*log(8,2)+1" : "*sqrt(9)+1") && ed.history.size()==1,
              "recall makes coefficient multiplication explicit without evaluating");
        c.enter(physical);
        check(ed.result==expected && ed.history.size()==2,"coefficient survives recall and resubmission");
    }
    int cases=0;
    for (std::string prefix:{"1E2","1e+2","1.2e3","1.2E-3","1.e2",".12e3","100","x+1e2","0o2","0b10"}) {
        for (const auto& fn:functions) {
            Editor ed;
            type(ed,prefix);
            ed.press(fn.action);
            const bool base=std::string_view(fn.action)=="logBase";
            bool valid=ed.draft_layout().fields.size()==(base || fn.binary ? 2u : 1u);
            ed.press("Del");
            valid&=ed.input==prefix && ed.cursor==int(prefix.size());
            ed.press("Undo");
            ed.press("2"); ed.press("Next");
            if (base || fn.binary) { ed.press("8"); ed.press("Next"); }
            const auto call=base ? std::string("log(8,2)") : std::string(fn.action)+(fn.binary ? "(2,8)" : "(2)");
            if (!valid || ed.input!=prefix+call || ed.cursor!=int(ed.input.size())) {
                std::cerr<<"prefix="<<prefix<<" action="<<fn.action<<" draft="<<ed.input<<'\n';
                check(false,"enter, delete, undo and exit a template after a coefficient");
            }
            ++cases;
        }
    }
    check(cases==240,"all catalog templates preserve fields and navigation after ten coefficients");
    for (std::string name:{"x1e2sqrt","e2sqrt","_1E2log","x1e2diff","y2log","x0x2sqrt","z0b10log","n0o7sqrt"})
        check(function_before(name,int(name.size())).empty(),"an identifier containing digits stays whole");
}

void shortcut_checks() {
    Calculator c;
    auto& ed=c.ed;
    ed.press("Frac"); ed.press("7");
    const int pos=ed.cursor;
    check(c.chord(0xc0,0xa0)==InputUpdate::none && ed.cursor==pos &&
          c.press(0xa0)==InputUpdate::relayout && ed.cursor==5,
          "Ctrl+Tab leaves the draft alone and plain Tab still visits the denominator");
    c.press(0x89);
    c.chord(0xb1,0xca);
    check(c.chord(0xc0,0xa0)==InputUpdate::none && ed.draft_selection && ed.cursor==5,
          "Ctrl+Tab cannot move a selected draft digit");
    c.press(0x80);
    c.press(0xbd);
    c.select_original(true);
    check(c.chord(0xc0,0xa0)==InputUpdate::none && !ed.history_edge(),
          "Ctrl+Tab leaves a whole history item ready for either direction");
    c.chord(0xb1,0xcc);
    check(ed.history_edge()==Editor::Edge::start,"Aa+Right activates the start of a fraction");
    const auto before=*ed.selection;
    check(c.send({0xc0,0xa0,0xa0,0x40,0xa0,0x20})==InputUpdate::reveal_edge &&
          ed.history_edge()==Editor::Edge::end && ed.selection->anchor==before.focus &&
          ed.selection->focus==before.anchor,"holding Ctrl+Tab swaps once even if Ctrl comes up first");
    c.chord(0xb1,0xca);
    check(ed.history_focus_source()==3 && c.chord(0xc0,0xa0)==InputUpdate::reveal_edge &&
          ed.history_edge()==Editor::Edge::start && ed.history_focus_source()==3,
          "edge swap works on a single fraction bar");
    c.chord(0xb1,0xca);
    check(ed.history_selected(1) && !ed.history_selected(5),"the new end can expand a one-symbol selection");
    c.chord(0xc0,0xb9);
    const int focus=c.bar.focus;
    check(c.chord(0xc0,0xa0)==InputUpdate::none && c.bar.panel==Toolbar::Panel::catalog &&
          c.bar.focus==focus && ed.history_edge()==Editor::Edge::start,
          "Ctrl+Tab leaves the open catalog and its selection intact");
    c.press(0x80);
    ed.press("Escape");
    type(ed,"1+2");
    ed.begin_submission(false);
    ed.press("5");
    check(ed.busy() && c.chord(0xc0,0xa0)==InputUpdate::none && ed.input=="5",
          "Ctrl+Tab during calculation cannot affect the following draft");
}

void template_checks() {
    for (bool physical:{false,true}) {
        for (bool base:{true,false}) {
            Calculator c;
            type(c.ed,"log(8,2)");
            c.enter(physical);
            c.select_original(physical);
            c.shrink(physical,base ? 3 : 5,base ? 3 : 1);
            c.enter(physical);
            check(c.ed.input==(base ? "2" : "8") && !c.ed.error && c.ed.history.size()==1,
                  "range parity for the base and argument in display order");
        }
        Calculator c;
        type(c.ed,"sqrt"); c.ed.press("Frac"); c.ed.press("9"); c.ed.press("Next"); c.ed.press("4");
        c.enter(physical);
        c.select_original(physical);
        c.shrink(physical,1,2);
        c.enter(physical);
        check(c.ed.input=="9" && !c.ed.error,"a numerator alone remains reusable within a radical");
    }
}

void draft_checks() {
    for (bool physical:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        auto key=[&](int r,int col) { c.tap(tall.key(r,col,c.keys.columns())); };
        // Start with 1 / log_3(81). Select both digits of the argument in
        // opposite directions, then change input modes for the replacement.
        if (physical) {
            c.chord(0xc0,0x98); c.press(0x81); c.press(0xa0);
            c.chord(0xc0,0xb9); c.press(0xba);
            for (int i=0;i<3;++i) c.press(0xcb);
            c.press(0xbd); c.press(0x83); c.press(0xa0); c.press(0x88); c.press(0x81);
        } else {
            key(0,1); key(4,0); key(0,4);
            c.tap(tall.tab(2)); key(2,4);
            key(4,2); key(0,4); key(2,1); key(4,0);
        }
        check(ed.input=="(1)/(log(81,3))" && ed.cursor==11 && ed.history.empty(),
              "draft parity before selecting the log argument inside a denominator");
        if (physical) {
            c.chord(0xb1,0xca); c.chord(0xb1,0xca);
        } else {
            const auto sheet=compose(ed,tall.width,tall.paper_height());
            const auto& line=row(sheet,RowKind::draft);
            auto digit=[&](int offset) {
                for (const auto& m:line.math.marks)
                    if (m.source==offset && m.kind==Mark::letter)
                        return std::make_pair(line.x+m.x+m.w/2,line.axis+m.y+m.h/2);
                return std::make_pair(-1,-1);
            };
            const auto a=digit(9), b=digit(10);
            check(b.first-a.first>=8 && line.select_range(ed,a.first,a.second,b.first,b.second),
                  "drag selects the complete argument in its field");
        }
        const auto& rotated=physical ? tall : wide;
        auto selected=[&] {
            const auto page=compose(ed,rotated.width,rotated.paper_height());
            return ed.draft_selection && ed.draft_selection->begin()==9 && ed.draft_selection->end()==11 &&
                   ed.cursor==(physical ? 9 : 11) && row(page,RowKind::draft).math.same_run(9,11);
        };
        check(selected(),"changing layout preserves both the selected argument and its direction");
        if (physical) key(2,2); else c.press(0x89);
        check(!ed.draft_selection && ed.input=="(1)/(log(9,3))" && ed.cursor==10 &&
              ed.fraction_bars==std::vector<int>{3},"cross-screen replacement changes only the argument");
        if (physical) c.chord(0xc0,0xc2); else c.tap(tall.tab(3));
        check(ed.input=="(1)/(log(81,3))" && selected(),"undo restores the argument, focus and highlight");
        if (physical) c.tap(tall.tab(4)); else c.chord(0xc0,0xa6);
        c.enter(!physical);
        check(ed.result=="1/2" && ed.history.size()==1 && ed.history.back().input=="(1)/(log(9,3))",
              "cross-screen redo and Enter submit the edited denominator once");
    }
}

void radical_drag_checks() {
    for (bool reverse:{false,true}) for (const auto& view:{tall,wide}) {
        Calculator c;
        auto& ed=c.ed;
        type(ed,"sqrt"); ed.press("Frac"); ed.press("9"); ed.press("Next"); ed.press("4");
        c.enter(view.physical);
        const auto sheet=compose(ed,view.width,view.paper_height());
        const auto& line=row(sheet,RowKind::expression);
        c.route.tap(sheet,line.x+8,line.axis);
        const auto numerator=line.math.caret(5);
        const int y=line.axis+numerator.y, hook=line.x+8;
        const int digit=line.x+numerator.x+math_advance('9',numerator.height)/2;
        check(line.select_range(ed,reverse ? digit : hook,y,reverse ? hook : digit,y) &&
              ed.history_selected(0) && ed.history_selected(5) && !ed.history_selected(7),
              "drag highlights the radical hook and numerator, leaving out the bar");
        c.enter(!view.physical);
        check(ed.error && ed.result=="Select a complete expression" && ed.input.empty() &&
              ed.history.size()==1,"both drag directions reject the incomplete radical");
    }
}

bool shows_radical(const Layout& math) {
    const auto& marks=math.marks;
    return letters(math).find("sqrt")==std::string::npos &&
           std::any_of(marks.begin(),marks.end(),[](const Mark& m) { return m.hook_left!=0; }) &&
           std::any_of(marks.begin(),marks.end(),[](const Mark& m) {
               return m.kind==Mark::line && m.source==0 && m.h==0 && m.w>4;
           });
}

void filled_field_checks() {
    // A touch inside a digit can be closer to the axis of a neighbouring
    // field. Check both sides of every cell, including the pixels near a bar.
    for (auto view:{tall,wide}) {
        for (auto key:{"Frac","logBase","Power"}) {
            Calculator c;
            auto& ed=c.ed;
            const bool fraction=std::string_view(key)=="Frac", log=std::string_view(key)=="logBase";
            if (!fraction && !log) ed.press("2");
            ed.press(key);
            if (fraction || log) { ed.press(fraction ? "9" : "2"); ed.press("Next"); }
            ed.press(fraction ? "5" : log ? "8" : "3");
            const auto sheet=compose(ed,view.width,view.paper_height());
            const auto& line=row(sheet,RowKind::draft);
            int digits=0;
            bool aligned=true;
            for (const auto& m:line.math.marks) {
                if (m.character<'0' || m.character>'9') continue;
                ++digits;
                for (int y=0;y<m.h;++y) for (int x=0;x<m.w;++x)
                    aligned &= line.math.hit(m.x+x,m.y+y)==m.source+(2*x>m.w);
            }
            check(digits==2 && aligned,"tap inside a digit stays on the nearer edge of that digit");

            // Touch in either orientation, then change the number using the other keyboard.
            const char target=fraction ? '9' : '2';
            const auto& marks=line.math.marks;
            const auto it=std::find_if(marks.begin(),marks.end(),[&](const Mark& m){return m.character==target;});
            check(it!=marks.end(),"locate the numerator, log base or power base");
            c.route.tap(sheet,line.x+it->x+3*it->w/4,line.axis+it->y+(fraction ? 7*it->h/8 : 2));
            const auto& rotated=view.physical ? tall : wide;
            const auto next=compose(ed,rotated.width,rotated.paper_height());
            const auto caret=row(next,RowKind::draft).math.caret(ed.cursor);
            check(ed.cursor==it->source+1 && caret.tappable && caret.offset==ed.cursor,
                  "rotation keeps the insertion point in the tapped field");
            if (view.physical) {
                c.tap(tall.key(2,4,c.keys.columns())); // Del
                c.tap(tall.key(fraction ? 3 : 2,fraction ? 2 : 1,c.keys.columns())); // 6 or 8
            } else {
                c.press(0x8d); c.press(fraction ? 0x86 : 0x88);
            }
            check(ed.input==(fraction ? "(6)/(5)" : log ? "log(8,8)" : "8^(3)"),
                  "replace only the digit touched before switching keyboards");
            c.enter(!view.physical);
            check(!ed.error && ed.result==(fraction ? "6/5" : log ? "1" : "512") && ed.history.size()==1,
                  "corrected nested input evaluates once");
        }
    }
}

void slot_hit_checks() {
    for (auto view:{tall,wide}) {
        for (auto action:{"sqrt","Frac","logBase","Power","sin","diff","factor","("}) {
            Editor ed;
            if (std::string_view(action)=="Power") ed.press("2");
            ed.press(action);
            const auto math=ed.draft_layout(view.width-2*Worksheet::margin);
            int count=0;
            bool inside=true;
            for (const auto& slot:math.marks) if (slot.kind==Mark::slot) {
                ++count;
                const auto caret=math.caret(slot.source);
                inside &= caret.offset==slot.source && caret.tappable &&
                          caret.x==slot.x-2 && caret.y==slot.y+slot.h/2;
                for (int y=slot.y;y<slot.y+slot.h;++y)
                    for (int x=slot.x;x<slot.x+slot.w;++x)
                        inside &= math.hit(x,y)==slot.source;
            }
            const bool pair=std::string_view(action)=="Frac" || std::string_view(action)=="logBase" ||
                            std::string_view(action)=="diff";
            check(count==(pair ? 2 : 1) && inside,"every pixel inside a placeholder targets its own field");
        }

        // The second radical wraps in both orientations. Tap its right edge,
        // fill it in the other input mode, and leave just the inner field.
        Calculator c;
        auto& ed=c.ed;
        ed.press("sqrt"); ed.press(std::string(60,'1')); ed.press("+"); ed.press("sqrt");
        ed.press("Next");
        const auto sheet=compose(ed,view.width,view.paper_height());
        const auto& line=row(sheet,RowKind::draft);
        const auto& marks=line.math.marks;
        const auto slot=std::find_if(marks.begin(),marks.end(),[](const Mark& m){ return m.kind==Mark::slot; });
        check(slot!=marks.end() && slot->y>0 && ed.cursor==int(ed.input.size())-1,
              "start outside the empty inner radical on a continuation row");
        c.route.tap(sheet,line.x+slot->x+slot->w-1,line.axis+slot->y+slot->h/2);
        const auto& rotated=view.physical ? tall : wide;
        const auto next=compose(ed,rotated.width,rotated.paper_height());
        const auto caret=row(next,RowKind::draft).math.caret(ed.cursor);
        check(ed.cursor==slot->source && caret.tappable && caret.offset==slot->source,
              "the right border of a wrapped placeholder enters the same field after rotation");
        if (view.physical) {
            c.tap(tall.key(2,2,c.keys.columns())); c.tap(tall.key(0,4,c.keys.columns()));
        } else {
            c.press(0x89); c.press(0xa0); // 9, Tab
        }
        check(ed.input=="sqrt("+std::string(60,'1')+"+sqrt(9))" && ed.cursor==int(ed.input.size())-1,
              "after rotation the digit fills the inner radical and Next exits only that field");
    }
}

void wrapped_slot_checks() {
    const std::string digits=std::string(36,'0')+"54";
    for (bool numerator:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        ed.press("Frac");
        if (numerator) ed.press("Next");
        ed.press(digits);
        c.enter(false);
        const int pos=numerator ? 1 : ed.fraction_bars.front()+2;
        check(ed.error && ed.history.empty() && ed.cursor==pos &&
              ed.result==(numerator ? "Fill the numerator" : "Fill the denominator"),
              "missing-field feedback targets the empty part of a long fraction");
        ed.press("Next");
        const auto page=compose(ed,tall.width,tall.paper_height());
        const auto& line=row(page,RowKind::draft);
        const auto& marks=line.math.marks;
        const auto it=std::find_if(marks.begin(),marks.end(),[](const Mark& m){ return m.kind==Mark::slot; });
        check(line.math.literal && it!=marks.end() && it->source==pos && ed.cursor!=pos,
              "the empty fraction field stays visible when focus moves away");
        c.route.tap(page,line.x+it->x+it->w-1,line.axis+it->y+it->h/2);
        const auto full=ed.draft_layout(wide.width-2*Worksheet::margin);
        check(ed.cursor==pos && !full.literal && full.caret(pos).tappable,
              "tapping a wrapped field keeps the same insertion point after docking");
        c.press(0x85); c.press(0x84); // 54
        c.chord(0xc0,0xc2); c.chord(0xc0,0xa6); // Undo, Redo
        c.press(0xa0); c.enter(true);
        check(!ed.error && ed.result=="1" && ed.history.size()==1,
              "complete the fraction using the physical keyboard after a touch correction");
    }

    // An empty pair straddles the portrait margin if the delimiters wrap independently.
    Editor pair;
    for (auto k:{"1","0","Power","2","3","Enter","Up","Enter",".","("}) pair.press(k);
    const auto parens=pair.draft_layout(tall.width-2*Worksheet::margin);
    const auto& marks=parens.marks;
    check(marks.size()>=3 && parens.rows.size()==2 && marks[marks.size()-2].kind==Mark::slot &&
          marks[marks.size()-3].y==marks.back().y &&
          parens.caret(pair.cursor).y==marks.back().y+marks.back().h/2,
          "empty parentheses, placeholder and caret move to the next line together");

    // Starting with Power leaves a base before the exponent. It has no
    // source character of its own, including when nested under a radical.
    for (bool root:{false,true}) {
        Editor power;
        if (root) power.press("sqrt");
        power.press("Power"); power.press(std::string(37,'0')+"2");
        const auto narrow=power.draft_layout(tall.width-2*Worksheet::margin);
        auto slot=std::find_if(narrow.marks.begin(),narrow.marks.end(),[](const Mark& m){return m.kind==Mark::slot;});
        check(narrow.literal && slot!=narrow.marks.end() && slot->source==(root ? 5 : 0),
              "a long exponent keeps its empty base on the wrapped draft");
        power.cursor=narrow.hit(slot->x+slot->w-1,slot->y+slot->h/2);
        power.press("3"); power.press("Enter");
        check(!power.error && power.result==(root ? "3" : "9"),"fill a wrapped base without changing its exponent");
    }

    // Compare by source position. A wrapped log lists its value before its base.
    for (auto key:{"Frac","Power","logBase","diff","sin","sqrt","(","^"}) {
        Editor nested;
        nested.press("sqrt"); nested.press(std::string(60,'1'));
        if (std::string_view(key)!="Power" && std::string_view(key)!="^") nested.press("+");
        nested.press(key);
        std::bitset<Editor::limit+1> expected;
        for (const auto& m:nested.draft_layout().marks)
            if (m.kind==Mark::slot) expected.set(m.source);
        for (auto view:{tall,wide}) {
            const auto math=nested.draft_layout(view.width-2*Worksheet::margin);
            auto missing=expected;
            bool valid=math.literal && expected.any();
            for (const auto& m:math.marks) if (m.kind==Mark::slot) {
                const auto caret=math.caret(m.source);
                valid &= missing.test(m.source) && caret.tappable && caret.offset==m.source &&
                         caret.x==m.x-2 && caret.y==m.y+m.h/2 &&
                         math.hit(m.x,m.y)==m.source && math.hit(m.x+m.w-1,m.y+m.h-1)==m.source;
                missing.reset(m.source);
            }
            check(valid && missing.none(),"wrapped placeholders have distinct sources, aligned carets and tappable corners");
        }
    }

    // Preserve original field order even when log(value,base) is shown as text.
    Editor ed;
    ed.press("sqrt"); ed.press(std::string(36,'0')+"79+"); ed.press("logBase");
    ed.press("Enter");
    check(ed.error && ed.result=="Fill the base or press Next" && ed.cursor==int(ed.input.size())-2,
          "an empty log inside a long radical still asks for the base first");
    ed.press("Next"); ed.press("Enter");
    check(ed.error && ed.result=="Fill the value" && ed.input.find("log(,10)")!=std::string::npos,
          "skipping a wrapped log base leaves the argument empty");
    ed.press("100"); ed.press("Next"); ed.press("Next"); ed.press("Enter");
    check(!ed.error && ed.result=="9" && ed.history.size()==1,
          "complete the nested log and calculate the radical exactly");
}

void wrapped_caret_checks() {
    const std::string digits=std::string(36,'0')+"54";
    auto tap_offset=[](Calculator& c,int offset) {
        const auto sheet=compose(c.ed,tall.width,tall.paper_height());
        const auto& line=row(sheet,RowKind::draft);
        const auto where=line.math.caret(offset);
        check(line.math.literal,"portrait shows the overwide template as text");
        c.route.tap(sheet,line.x+where.x,line.axis+where.y);
    };
    for (bool physical:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        ed.press("Frac"); type(ed,digits); ed.press("Next"); ed.press("4");
        const auto original=ed.input;
        const int bar=ed.fraction_bars.front();
        tap_offset(c,bar); // after numerator ')'
        check(ed.cursor==bar-1,"tap before wrapped slash stays in numerator");
        tap_offset(c,bar+1); // before denominator '('
        check(ed.cursor==bar+2,"tap after wrapped slash enters denominator");
        if (physical) c.press(0x85);
        else c.tap(tall.key(3,1,5));
        const auto wide_draft=ed.draft_layout(wide.width-2*Worksheet::margin);
        check(!wide_draft.literal && ed.input=="("+digits+")/(54)" &&
              fraction_spans(ed.input,ed.fraction_bars).size()==1 &&
              wide_draft.caret(ed.cursor).y>0,"insert 5 into the denominator after rotation");
        c.tap(tall.tab(3));
        check(ed.cursor==bar+2 && ed.input==original && ed.fraction_bars.front()==bar,
              "undo restores the legal denominator position");
        c.chord(0xc0,0xa6);
        c.enter(physical);
        check(!ed.error && ed.result=="1" && ed.history.size()==1,
              "redo keeps both parts of the fraction through submission");
    }
    // Compare every source boundary with the structured display, including
    // the shared opening parenthesis in sqrt followed directly by Frac.
    for (int pattern=0;pattern<5;++pattern) {
        Calculator c;
        auto& ed=c.ed;
        if (pattern==0 || pattern==1) ed.press("sqrt");
        if (pattern==2) type(ed,"sqrt");
        if (pattern==3) { ed.press("2"); ed.press("Power"); }
        if (pattern==4) { ed.press("logBase"); ed.press("2"); ed.press("Next"); }
        if (pattern==1 || pattern==2) ed.press("Frac");
        ed.press(std::string(pattern==3 ? 48 : 38,'1'));
        if (pattern==1 || pattern==2) { ed.press("Next"); ed.press("4"); }
        const auto narrow=ed.draft_layout(tall.width-2*Worksheet::margin);
        const auto full=ed.draft_layout(wide.width-2*Worksheet::margin);
        if (pattern<3)
            check(shows_radical(narrow) && shows_radical(full),"the radical stays visible across rotation");
        else
            check(narrow.literal && !full.literal,"switch from text back to mathematical layout");
        check(std::all_of(narrow.stops.begin(),narrow.stops.end(),[&](const auto& stop) {
            int pos=narrow.hit(stop.x,stop.y);
            const auto target=full.caret(pos);
            return target.tappable && target.offset==pos;
        }),"every wrapped tap lands at a visible math caret");
        if (pattern==0) {
            const auto sheet=compose(ed,tall.width,tall.paper_height());
            const auto& line=row(sheet,RowKind::draft);
            const auto left=line.math.caret(0);
            c.route.tap(sheet,line.x+left.x+1,line.axis+left.y);
            check(ed.cursor==0,"tap on the left of the hook places the caret before the radical");
            c.press(0x82);
            check(ed.input=="2sqrt("+std::string(38,'1')+")","rotation cannot split a radical name");
            c.chord(0xc0,0xc2);
            const auto inside=line.math.caret(5);
            c.route.tap(sheet,line.x+inside.x+1,line.axis+inside.y);
            check(ed.cursor==5,"tap just inside the radical enters its first field");
            c.press(0xa0);
            check(ed.cursor==int(ed.input.size()),"Tab exits the wrapped radical after docking");
        }
    }
}

void wrapped_fraction_checks() {
    std::string numerator="9";
    for (int i=0;i<13;++i) numerator+="+0";
    const auto fraction="("+numerator+")/(4)";
    Calculator c;
    auto& ed=c.ed;
    type(ed,"sqrt"); ed.press("Frac"); type(ed,numerator); ed.press("Next"); ed.press("4");
    const auto draft=ed.draft_layout(tall.width-2*Worksheet::margin);
    const int pos=ed.cursor;
    const auto caret=draft.caret(pos);
    check(shows_radical(draft) && letters(draft)==numerator+"4" && ed.input=="sqrt"+fraction &&
          caret.y>0 && draft.hit(caret.x,caret.y)==pos && draft.field_at(pos) && draft.field_at(pos)->end==pos,
          "portrait keeps the denominator editable under the radical");
    c.enter(true);
    const auto h=vertical_sheet(ed,wide.width,wide.paper_height());
    const auto v=vertical_sheet(ed,tall.width,tall.paper_height());
    for (const auto* page:{&h,&v}) {
        const auto& math=row(*page,RowKind::expression).math;
        check(shows_radical(math) && letters(math)==numerator+"4" && ed.result=="3/2",
              "both orientations keep the grouped radical in history");
    }
    c.select_original(true);
    h.reveal_selection(ed,wide.paper_height(),0);
    c.shrink(true,0,2);
    v.reveal_selection(ed,tall.paper_height(),0);
    c.enter(false);
    check(ed.error && ed.input.empty() && ed.history.size()==1,
          "changing orientation cannot complete a root using only its numerator");
    c.select_original(false);
    c.enter(false);
    check(ed.input=="sqrt"+fraction && ed.fraction_bars.size()==1 && ed.cursor==int(ed.input.size()),
          "visible grouping does not duplicate source parentheses on recall");
    c.enter(false);
    check(ed.result=="3/2" && ed.history.size()==2,"wrapped radical recomputes without losing the divisor");

    std::vector<int> bars;
    const int bar=int(numerator.size())+2;
    for (const std::string prefix:{"4^","1/"}) {
        bars={int(prefix.size())+bar};
        const auto text=prefix+fraction;
        check(letters(layout(text,false,active_math_size,&bars,true,160))==prefix+"("+fraction+")",
              "linear fallback preserves a fraction used as exponent or divisor");
    }
    bars={bar};
    check(letters(layout(fraction+"^2",false,active_math_size,&bars,true,160))=="("+fraction+")^2",
          "linear fallback preserves a fraction used as power base");
    bars.clear();
    for (bool shared:{false,true}) {
        if (shared) bars={4+bar};
        const auto wrapped=layout("sqrt"+fraction,false,active_math_size,&bars,true,160);
        check(shows_radical(wrapped) && letters(wrapped)==(shared ? fraction : numerator+"/(4)"),
              "a narrow radical still distinguishes an inner fraction from division outside it");
        // The same source has different root scopes depending on the Frac marker.
        bool correct_scope=true;
        for (const auto& digit:wrapped.marks) {
            if (digit.kind!=Mark::letter || digit.character<'0' || digit.character>'9') continue;
            const int x=digit.x+digit.w/2;
            const auto* line=wrapped.row_at(digit.y+digit.h/2);
            const bool covered=std::any_of(wrapped.marks.begin(),wrapped.marks.end(),[&](const Mark& m) {
                return m.kind==Mark::line && m.h==0 && m.y<digit.y && wrapped.row_at(m.y)==line &&
                       m.x<=x && x<m.x+m.w;
            });
            if (covered!=(shared || digit.character!='4')) correct_scope=false;
        }
        check(correct_scope,"continuation bars cover exactly the digits inside the radical");
    }
}

void checks() {
    filled_field_checks();
    slot_hit_checks();
    wrapped_slot_checks();
    wrapped_caret_checks();
    wrapped_fraction_checks();
    draft_checks();
    radical_drag_checks();
    range_checks();
    shortcut_checks();
    held_shortcut_checks();
    undo_packet_checks();
    math_type_checks();
    letter_x_checks();
    coefficient_checks();
    template_checks();
    fraction_boundary_checks();
    missed_history_checks();
    queued_submission_checks();
}
}
