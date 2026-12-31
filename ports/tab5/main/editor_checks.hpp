#pragma once

#include "a164.hpp"
#include "display_pages.hpp"
#include "../../../core/session.hpp"
#include "../../../ui/input.hpp"
#include <algorithm>
#include <utility>

namespace openpicalc::diagnostics {
// Simulate a result arriving between two reads of the same A164 FIFO.
inline const char* check_queued_commands() {
    ui::Toolbar bar;
    DisplayPages pages;
    KeyboardQueue queue;
    queue.observe(10,true,pages,0);
    if (!queue.blocks(bar,"Up")) return "busy arrow";
    for (int i=0;i<7;++i) queue.blocks(bar,{});
    queue.observe(4,false,pages,1);
    if (!queue.blocks(bar,"Del") || !queue.blocks(bar,{}) || queue.blocks(bar,"Enter"))
        return "queued delete or fresh Enter";

    queue.observe(10,false,pages,1);
    queue.blocks(bar,"Enter");
    queue.submitted();
    for (int i=0;i<7;++i) queue.blocks(bar,{});
    queue.observe(4,false,pages,2);
    if (!queue.blocks(bar,"Enter") || !queue.blocks(bar,{}) || queue.blocks(bar,"Approx"))
        return "queued Enter or fresh approximation";
    return nullptr;
}

// Use fresh drafts and the same keyboard, worksheet coordinates and Giac session as the UI.
inline const char* check_input_modes() {
    if (auto issue=check_queued_commands()) return issue;
    using namespace ui;
    const Workspace portrait{720,1280,false}, landscape{1280,720,true};
    Keyboard keys;
    if (portrait.paper_height()!=592 || landscape.paper_height()!=664 ||
        !landscape.paper().contains(100,719) || !keys.hit(landscape,100,719).empty() ||
        keys.hit(portrait,70,1279)!="0" || keys.hit(portrait,719,1279)!="Enter" ||
        !keys.hit(portrait,70,655).empty() || keys.hit(portrait,650,660)!="Redo")
        return "touch regions";
    Editor ed;
    Toolbar menu;
    InputRouter route{ed,keys,menu};
    ed.history.push_back({"2*x+3","2*x+3"});
    for (auto k:{"Frac","1","Next","2"}) route.dispatch(k,portrait.physical);
    const int original=ed.cursor;
    // Simulate a missing layout without exhausting the device heap.
    if (route.touch_down(portrait,719,1279,true).update!=InputUpdate::relayout ||
        ed.input!="(1)/(2)" || ed.cursor!=original || ed.error || ed.history.size()!=1)
        return "touch Enter during layout retry";
    const auto before=compose(ed,720,592);
    if (before.lines.empty() || before.lines.front().kind!=RowKind::draft) return "portrait draft";
    struct Sim {
        bool wired=false;
        uint8_t raw=0xff;
        bool read(uint8_t reg,uint8_t& data) {
            if (!wired) return false;
            data=reg==0xff ? 0x6d : reg==0xfe ? 1 : reg==2 ? (raw!=0xff) : reg==0x20 ? raw : 0;
            return true;
        }
        bool normal() { return true; }
    } bus;
    tab5::A164 device;
    auto tick=[&](int64_t time,uint8_t raw=0xff) {
        bus.raw=raw;
        auto update=InputUpdate::none;
        device.poll(time,bus,[&](const std::string& key){
            update=route.dispatch(key,device.attached);
        });
        return update;
    };
    tick(0);
    bus.wired=true;
    tick(200000);
    if (device.attached) return "unconfirmed attachment";
    tick(280000);
    if (!device.attached || ed.cursor!=original) return "detect";
    tick(300000,0x83); // 3
    tick(310000,0x03); // release
    if (ed.input!="(1)/(23)") return "matrix press";
    tick(320000,0xc0); tick(330000,0xc2); // Ctrl+Z
    if (ed.input!="(1)/(2)" || !ed.can_redo()) return "undo";
    tick(340000,0xa6); tick(350000,0x40); // Ctrl+Y and Ctrl up
    if (ed.input!="(1)/(23)" || ed.cursor!=original+1) return "redo";
    tick(360000,0xbb); tick(370000,0xb1); tick(380000,0xca); // Up, Aa+Left
    if (!ed.selection || ed.selection->end()!=4) return "history selection";
    auto wide=compose(ed,1280,664);
    if (std::none_of(wide.lines.begin(),wide.lines.end(),
                     [&](const SheetLine& line){ return line.selected(ed); })) return "landscape selection";
    bus.wired=false;
    tick(400000); tick(480000);
    if (!device.attached) return "unstable unplug";
    tick(560000);
    if (device.attached || device.modifiers || !ed.selection ||
        ed.selection->end()!=4 || ed.cursor!=original+1) return "restore portrait";
    route.cancel_selection();
    route.touch_down(portrait,600,690); // Undo
    if (ed.input!="(1)/(2)" || ed.cursor!=original || ed.history.size()!=1 ||
        ed.fraction_bars!=std::vector<int>{3}) return "touch undo after unplug";
    route.touch_down(portrait,650,660); // Redo
    route.touch_down(portrait,600,690);
    route.dispatch("7",portrait.physical);
    if (ed.can_redo() || ed.input!="(1)/(27)") return "redo branch";

    for (auto k:{"Clear","1","/","3","+","1","/","6"}) route.dispatch(k,portrait.physical);
    bus.wired=true;
    tick(760000); tick(840000);
    tick(850000,0xc0); tick(860000,0xbd); // Ctrl+Enter
    tick(870000,0x3d); tick(880000,0x40); // releases
    if (device.modifiers || ed.history.size()!=2 || ed.result!="0.5" ||
        !ed.history.back().approximate) return "Ctrl+Enter";

    // Tap the original in landscape, then use A164 Enter to recall and Enter again to evaluate.
    wide=compose(ed,landscape.width,landscape.paper_height());
    auto source=std::find_if(wide.lines.begin(),wide.lines.end(),[&](const SheetLine& line) {
        return line.kind==RowKind::expression && line.index+1==ed.history.size();
    });
    if (source==wide.lines.end()) return "missing approximate expression";
    const auto down=route.touch_down(landscape,source->x,landscape.bar()+source->axis);
    if (down.wait_release || down.update!=InputUpdate::none ||
        route.tap(wide,source->x,source->axis)!=InputUpdate::repaint || !source->selected(ed) ||
        !ed.input.empty() || ed.history.size()!=2) return "touch history selection";
    if (tick(890000,0xbd)!=InputUpdate::relayout || ed.selection || ed.input!="(1)/(3)+(1)/(6)" ||
        ed.cursor!=int(ed.input.size()) || !ed.result.empty() || ed.history.size()!=2)
        return "A164 history insertion";
    int64_t now=890000;
    auto event=[&](uint8_t raw) { return tick(now+=10000,raw); };
    auto press=[&](uint8_t raw) { event(raw); event(raw&0x7f); };
    auto undo=[&] { event(0xc0); press(0xc2); event(0x40); }; // Ctrl+Z
    if (event(0xbd)!=InputUpdate::none || ed.history.size()!=2 || ed.input!="(1)/(3)+(1)/(6)")
        return "held Enter after recall";
    event(0x3d); // Enter up
    if (event(0xbd)!=InputUpdate::relayout || ed.error || !ed.input.empty() ||
        ed.history.size()!=3 || ed.result!="1/2" || ed.history.back().approximate)
        return "Enter after Ctrl release";
    event(0x3d);
    auto held_shortcut=[&](uint8_t key) {
        event(0xc0); event(key); event(key);
        event(0x40); event(key); event(key&0x7f); // Release Ctrl first.
    };
    held_shortcut(0xb9);
    if (menu.panel!=Toolbar::Panel::catalog || menu.page!=0 || menu.focus!=1)
        return "held Ctrl+K";
    press(0xba); press(0xcb); press(0xcb); // L, down twice
    event(0xbd);
    if (menu.open() || ed.input!="log()" || ed.cursor!=4 ||
        event(0xbd)!=InputUpdate::none || ed.error) return "catalog jump";
    event(0x3d);
    press(0x81); press(0x8a); press(0x8a); press(0xbd);
    if (ed.error || ed.result!="2") return "A164 log";

    // Keep using the simulated dock. No further submissions are needed.
    const auto rows=ed.history.size();
    held_shortcut(0x98);
    if (ed.input!="()/()" || ed.cursor!=1 || ed.fraction_bars.size()!=1)
        return "held Ctrl+star";
    undo();
    if (!ed.input.empty() || ed.history.size()!=rows) return "undo shortcut";
    for (auto raw:{0x81,0x82,0x8c,0x83,0x84}) press(raw); // 12+34
    event(0xb1); press(0xca); press(0xca); event(0x31); // Hold Aa for two Left presses.
    auto selected34=[&] {
        return ed.input=="12+34" && !ed.selection && ed.draft_selection &&
               ed.draft_selection->begin()==3 && ed.draft_selection->end()==5;
    };
    if (!selected34()) return "A164 draft selection";
    wide=compose(ed,landscape.width,landscape.paper_height());
    const int blank_y=landscape.paper_height()-1;
    if (wide.row_at(640,blank_y) ||
        route.drag_paper(landscape,wide,640,blank_y,0)!=InputUpdate::none ||
        !selected34() || ed.cursor!=3) return "A164 blank drag";
    // Switch to touch for the replacement, then redo it on the keyboard.
    bus.wired=false;
    tick(now+=250000);
    if (!device.disconnect_pending() || !selected34()) return "pending unplug";
    tick(now+=80000); tick(now+=80000);
    if (device.attached || device.disconnect_pending() || !selected34() || ed.cursor!=3)
        return "unplug selection";
    auto tap=[&](Bounds b) { route.touch_down(portrait,b.x+b.w/2,b.y+b.h/2); };
    tap(portrait.key(2,2,keys.columns())); // 9
    if (ed.input!="12+9" || ed.cursor!=4 || ed.draft_selection) return "unplug replace";
    tap(portrait.tab(3)); // Undo
    if (!selected34() || !ed.can_redo()) return "unplug undo";
    bus.wired=true;
    tick(now+=200000); tick(now+=80000);
    if (!device.attached || !selected34() || ed.cursor!=3) return "reattach selection";
    held_shortcut(0xa6); // Ctrl+Y
    if (ed.input!="12+9" || ed.cursor!=4 || ed.draft_selection) return "reattach redo";
    held_shortcut(0xc2); // Ctrl+Z
    if (!selected34() || ed.cursor!=3 || ed.history.size()!=rows) return "reattach undo";
    press(0x8d); // Del
    if (ed.input!="12+" || ed.cursor!=3 || ed.draft_selection || ed.history.size()!=rows)
        return "A164 delete selection";
    undo();
    if (!selected34()) return "A164 restore selection";
    press(0x80); // Escape
    if (ed.draft_selection || ed.input!="12+34") return "A164 cancel selection";

    const int cursor=ed.cursor;
    press(0xbb); // Up to the latest answer
    if (!ed.selection || !ed.selection->answer || ed.selection->index+1!=rows)
        return "A164 select latest answer";
    if (route.dispatch("Del",device.attached,true)!=InputUpdate::relayout || !ed.selection ||
        !ed.selection->answer || ed.selection->index+1!=rows || ed.history.size()!=rows ||
        ed.input!="12+34" || ed.cursor!=cursor) return "A164 Del during layout retry";
    press(0x8d);
    if (ed.selection || ed.history.size()+1!=rows || ed.input!="12+34" || ed.cursor!=cursor)
        return "A164 delete history";
    undo();
    if (device.modifiers || ed.selection || ed.draft_selection || ed.input!="12+34" ||
        ed.cursor!=cursor || ed.history.size()!=rows || ed.history.back().input!="log(100)" ||
        ed.history.back().answer!="2") return "A164 restore history";

    // Reuse the recalled, then submitted (1)/(3)+(1)/(6) above. Force each
    // endpoint past its limit, insert one digit and undo without resubmitting.
    for (bool left:{true,false}) {
        for (int i=0;i<4;++i) press(0xbb);
        if (!ed.selection || ed.selection->answer || ed.selection->index+2!=rows ||
            ed.history[rows-2].input!="(1)/(3)+(1)/(6)") return "A164 fraction source";
        event(0xb1);
        for (int i=0;i<16;++i) press(left ? 0xca : 0xcc);
        event(0x31);
        const int digit=left ? 1 : 13;
        if (!ed.selection || ed.selection->begin()!=digit || ed.selection->end()!=digit+1)
            return "A164 fraction selection limit";
        press(0xbd);
        // Escape left the caret before 34, at the active end of its old selection.
        if (ed.error || ed.selection || ed.input!=(left ? "12+134" : "12+634") ||
            ed.cursor!=cursor+1 || ed.history.size()!=rows) return "A164 fraction digit";
        undo();
        if (ed.input!="12+34" || ed.cursor!=cursor) return "A164 fraction digit undo";
    }
    // From the same two stacked fractions, take only the first denominator.
    for (int i=0;i<4;++i) press(0xbb);
    event(0xb1);
    for (int i=0;i<4;++i) press(0xca);
    event(0x31);
    event(0xc0); press(0xa0); event(0x40); // Ctrl+Tab
    if (ed.history_edge()!=Editor::Edge::start) return "A164 switch selection edge";
    event(0xb1); press(0xcc); press(0xcc); event(0x31);
    press(0xbd);
    if (ed.error || ed.input!="12+334" || ed.history.size()!=rows) return "A164 middle digit";
    undo();
    if (ed.input!="12+34" || ed.cursor!=cursor) return "A164 middle digit undo";
    return nullptr;
}

inline const char* check_approximation() {
    using namespace ui;
    for (Workspace display: {Workspace{720,1280,false},Workspace{1280,720,true}}) {
        Editor draft;
        Toolbar menu;
        Keyboard keys;
        InputRouter route{draft,keys,menu};
        auto key=[&](const char* action) { return route.dispatch(action,display.physical); };
        const auto button=display.approximate_button();
        auto approx=[&] { return route.touch_down(display,button.x+button.w/2,button.y+button.h/2); };
        const auto empty=approx();
        if (!empty.wait_release || empty.update!=InputUpdate::none) return "approx touch region";
        for (auto k:{"1","/","3","+","1","/","6"}) key(k);
        key("Menu");
        if (approx().update!=InputUpdate::repaint || !menu.open()) return "disabled under menu";
        key("Escape");
        if (approx().update!=InputUpdate::relayout) return "approx submission";
        if (draft.history.size()!=1 || draft.history.back().input!="1/3+1/6" ||
            !draft.history.back().approximate || draft.result!="0.5") return "approx answer";
        if (Session::current().evaluate("ans()").text!="0.5") return "approx ans";
        auto sheet=compose(draft,display.width,display.paper_height());
        auto answer=std::find_if(sheet.lines.begin(),sheet.lines.end(),
                                 [](const SheetLine& l){return l.kind==RowKind::answer;});
        if (answer==sheet.lines.end() || !answer->approx_width ||
            route.tap(sheet,answer->approx_left(),answer->axis)!=InputUpdate::repaint ||
            !answer->selected(draft)) return "approx answer hit";
        key("Enter");
        if (draft.input!="0.5" || draft.cursor!=3) return "approx marker copied";
        key("Clear");
        sheet=compose(draft,display.width,display.paper_height());
        auto expr=std::find_if(sheet.lines.begin(),sheet.lines.end(),
                               [](const SheetLine& l){return l.kind==RowKind::expression;});
        if (expr==sheet.lines.end()) return "missing original";
        auto tap=[&] { return route.tap(sheet,expr->x,expr->axis); };
        if (tap()!=InputUpdate::repaint || !expr->selected(draft) || !draft.input.empty() ||
            tap()!=InputUpdate::relayout || draft.selection || draft.history.size()!=1 ||
            draft.fraction_bars.size()!=2 || draft.cursor!=int(draft.input.size()))
            return "two taps recall without evaluating";
        key("Enter");
        if (draft.history.size()!=2 || draft.history.back().approximate || draft.result!="1/2")
            return "exact recall after approx";
    }
    return nullptr;
}

inline const char* check_catalog() {
    using namespace ui;
    const Workspace portrait{720,1280,false};
    Editor ed;
    Toolbar menu;
    Keyboard keys;
    InputRouter route{ed,keys,menu};
    auto tap=[&](Bounds b) { route.touch_down(portrait,b.x+b.w/2,b.y+b.h/2); };
    tap(portrait.tab(2)); // Functions
    tap(portrait.key(4,4,keys.columns()));
    if (menu.panel!=Toolbar::Panel::catalog) return "open catalog";
    tap(menu.cell(portrait,0,int(Group::powers)));
    tap(menu.row_bounds(portrait,4));
    if (ed.input!="log(,)" || ed.cursor!=5 || keys.page()!=Keyboard::Page::numbers ||
        !ed.history.empty() || menu.open()) return "base slot";
    auto number_key=[&](int row,int col) { tap(portrait.key(row,col,keys.columns())); };
    number_key(5,4); // Enter before either field is filled.
    if (!ed.error || ed.result!="Fill the base or press Next" || ed.cursor!=5 ||
        ed.input!="log(,)" || !ed.history.empty()) return "empty base focus";
    number_key(4,1); // 2
    number_key(0,4); // Next
    if (ed.error || ed.cursor!=4) return "value slot";
    number_key(2,1); // 8
    if (ed.input!="log(8,2)" || ed.cursor!=5) return "template order";
    auto formula=ed.draft_layout();
    const auto sub=formula.caret(7), value=formula.caret(5);
    if (sub.x>=value.x || sub.y<=value.y || formula.hit(sub.x,sub.y)!=7 ||
        formula.hit(value.x,value.y)!=5) return "log hit";
    number_key(5,4);
    if (ed.error || ed.result!="3" || ed.history.size()!=1) return "log base 2";
    ed.recall(0,false);
    if (ed.input!="log(8,2)" || ed.draft_layout().fields.size()!=2) return "log recall";
    ed.press("Clear");
    for (auto k:{"l","o","g","(","1","0","0",")","Enter"}) ed.press(k);
    if (ed.error || ed.result!="2") return "log base 10";
    for (auto k:{"ln","1","Enter"}) ed.press(k);
    if (ed.error || ed.result!="0") return "natural log";
    for (auto k:{"log","8",",","1","Enter"}) ed.press(k);
    if (!ed.error || ed.input!="log(8,1)") return "invalid log base";
    ed.press("Clear");
    for (auto k:{"log","2",",","8","Enter"}) ed.press(k);
    if (ed.error || ed.result!="1/3") return "log rational result";
    for (auto k:{"gcd","84","Next","30","Enter"}) ed.press(k);
    if (ed.error || ed.result!="6") return "gcd";

    const auto rows=ed.history.size();
    tap(portrait.tab(2)); number_key(2,4); // Functions, logBase
    number_key(0,2); number_key(5,4); // sqrt, Enter
    if (!ed.error || ed.result!="Fill the radicand" || ed.cursor!=10 ||
        ed.history.size()!=rows) return "nested base radical";
    number_key(3,0); number_key(5,4); // 4, Enter
    if (!ed.error || ed.result!="Fill the value" || ed.cursor!=4 ||
        ed.history.size()!=rows) return "nested base complete";
    number_key(2,1); number_key(5,4); // 8, Enter
    if (ed.error || ed.result!="3" || ed.history.size()!=rows+1 ||
        ed.history.back().input!="log(8,sqrt(4))") return "nested base result";

    for (auto key:{"1","e","2","sqrt","9","Next","+","1"}) ed.press(key);
    if (ed.input!="1e2sqrt(9)+1" || ed.cursor!=12) return "coefficient field exit";
    ed.press("Enter");
    if (ed.error || ed.result!="301.0") return "coefficient result";
    for (auto key:{"0","x","2","sqrt","9","Next","+","1","Enter"}) ed.press(key);
    if (ed.error || ed.result!="7" || ed.history.back().input!="0x2*sqrt(9)+1")
        return "hexadecimal radical coefficient";
    for (auto key:{"0","b","1","0","logBase","2","Next","8","Next","Enter"}) ed.press(key);
    if (ed.error || ed.result!="6") return "binary log coefficient";
    const auto count=ed.history.size();
    for (auto key:{"0","x","2","a","c","o","s","(","0",")","Enter"}) ed.press(key);
    if (!ed.error || ed.result!="Insert a multiplication sign" || ed.input!="0x2acos(0)" ||
        ed.history.size()!=count) return "ambiguous hexadecimal call";
    for (auto key:{"Clear","0","x","2","a","cos","0","Enter"}) ed.press(key);
    if (ed.error || ed.result!="42" || ed.history.back().input!="0x2a*cos(0)")
        return "explicit hexadecimal product";
    return nullptr;
}

inline const char* check_draft_operators() {
    ui::Keyboard keys;
    for (int row:{3,4,5}) { // Multiply, subtract and add on the numeric keyboard.
        ui::Editor editor;
        editor.press("2");
        keys.activate(row,3,editor);
        const auto draft=editor.draft_layout();
        if (draft.marks.size()!=2 || draft.marks.back().kind==ui::Mark::slot)
            return "unexpected box after operator";
        if (row==3 && draft.marks.back().kind!=ui::Mark::times) return "draft multiplication sign";
        if (draft.caret(editor.cursor).x!=draft.width) return "caret after operator";
        editor.press("3");
        editor.press("Del");
        if (editor.draft_layout().marks.size()!=2) return "box after deleting operand";
    }
    // Use the same editor on device and host. Recalling the original must
    // not regroup a product or apply an exponent to the whole quotient.
    for (bool decimal:{false,true}) {
        ui::Editor ed;
        if (decimal) {
            for (auto k:{"floor","0",".","3","*","3","/","3","-","0",".","3"}) ed.press(k);
        } else {
            for (auto k:{"9","/","3","*","*","2"}) ed.press(k);
        }
        ed.press("Enter");
        const auto expected=decimal ? "0" : "1";
        if (ed.error || ed.result!=expected) return "initial operator grouping";
        ed.press("Up"); ed.press("Up"); ed.press("Enter");
        if (ed.error || ed.input.empty() || ed.history.size()!=1) return "operator recall";
        ed.press("Enter");
        if (ed.error || ed.result!=expected || ed.history.size()!=2) return "changed operator grouping";
    }
    {
        ui::Editor ed;
        for (auto k:{"1","-","-","1","/","2","/","-","2","=","=","3","/","4","Enter"})
            ed.press(k);
        if (ed.error || ed.result!="true") return "signed quotient equality";
        for (auto k:{"Up","Up","Enter"}) ed.press(k);
        if (ed.error || ed.input.empty() || ed.history.size()!=1) return "signed quotient recall";
        ed.press("Enter");
        if (ed.error || ed.result!="true" || ed.history.size()!=2) return "signed quotient resubmission";
    }
    {
        ui::Editor ed;
        for (auto k:{"1","/","0","o","1","0","Enter"}) ed.press(k);
        if (ed.error || ed.result!="1/8" || ed.history.back().input!="1/0o10")
            return "octal divisor";
    }
    ui::Editor ed;
    for (auto k:{"9","/","3","/","2","Left","Left","Del","Enter"}) ed.press(k);
    if (!ed.error || ed.result!="Check //" || ed.input!="9//2" || ed.cursor!=2 ||
        !ed.history.empty()) return "missing divisor";
    ed.press("3"); ed.press("Enter");
    if (ed.error || ed.result!="3/2" || ed.history.size()!=1) return "correct divisor";
    return nullptr;
}

inline const char* check_product_recall() {
    ui::Editor editor;
    ui::Keyboard keys;
    for (auto key:{"2","*","x","Enter","Up","Enter"}) editor.press(key);
    if (editor.input!="2*x" || editor.cursor!=3) return "recall product answer";
    keys.activate(3,3,editor); // Multiply
    keys.activate(4,2,editor); // 3
    const auto mixed=editor.draft_layout();
    if (editor.input!="2*x*3" || editor.cursor!=5 || mixed.marks.size()!=5 ||
        mixed.marks[1].kind!=ui::Mark::dot || mixed.marks[3].kind!=ui::Mark::times)
        return "recalled dot and typed cross";
    editor.press("Enter");
    if (editor.error || editor.result!="6*x" || editor.history.size()!=2 ||
        editor.history.back().input!="2*x*3" || editor.history.back().answer!="6*x")
        return "mixed product evaluation";
    editor.recall(1,false);
    const auto copied=editor.draft_layout();
    if (copied.marks.size()!=5 || copied.marks[1].kind!=ui::Mark::dot ||
        copied.marks[3].kind!=ui::Mark::dot) return "recall both product dots";
    editor.press("Clear");
    editor.recall(1,true);
    const auto answer=editor.draft_layout();
    if (editor.input!="6*x" || editor.cursor!=3 || answer.marks.size()!=3 ||
        answer.marks[1].kind!=ui::Mark::dot)
        return "recall grouped answer";
    return nullptr;
}

// Stage the same real Giac calculations for the automated and hands-on tests.
// The visible worksheet is replaced only after all answers have been checked.
inline const char* prepare_recall_history(ui::Editor& editor) {
    if (!editor.input.empty() || !editor.history.empty() || editor.selection || editor.error ||
        !editor.result.empty() || editor.can_undo() || editor.can_redo()) return "worksheet not empty";
    ui::Editor staged;
    for (auto key:{"Frac","3","Next","4","Enter"}) staged.press(key);
    if (staged.error || staged.result!="3/4") return "first fraction";
    for (int i=2;i<=100;++i) {
        const auto number=std::to_string(i);
        staged.press(number);
        staged.press("Enter");
        if (staged.error || staged.result!=number) return "numbered row";
    }
    if (staged.history.size()!=100 || staged.history.front().answer!="3/4") return "fill 100 rows";
    editor=std::move(staged);
    return nullptr;
}

// Select by large touch targets alone. No drag or physical keyboard is required.
inline const char* check_touch_endpoints() {
    using namespace ui;
    const Workspace portrait{720,1280,false};
    for (bool root:{true,false}) {
        Editor ed;
        Keyboard keys;
        Toolbar bar;
        InputRouter route{ed,keys,bar};
        auto tap=[&](Bounds b) {
            return route.touch_down(portrait,b.x+b.w/2,b.y+b.h/2).update;
        };
        auto key=[&](int r,int c) { return tap(portrait.key(r,c,5)); };
        key(0,2); key(2,2); key(0,4); key(5,3); key(4,0); key(5,4);
        if (ed.result!="4" || ed.history.size()!=1) return "touch setup";
        const auto sheet=compose(ed,portrait.width,portrait.paper_height());
        const auto row=std::find_if(sheet.lines.begin(),sheet.lines.end(),
                                    [](const SheetLine& l){return l.kind==RowKind::expression;});
        if (row==sheet.lines.end() ||
            route.tap(sheet,row->x+row->math.width/2,row->axis)!=InputUpdate::repaint ||
            tap(portrait.select_button())!=InputUpdate::repaint ||
            route.selection_tools(portrait)!=SelectionTools::open) return "open Select";
        for (int end:{8,6}) {
            if (tap(portrait.selection_key(3))!=InputUpdate::reveal_edge || !ed.selection ||
                ed.selection->begin()!=0 || ed.selection->end()!=end)
                return "move End left";
        }
        if (!root) tap(portrait.selection_key(1));
        if (!ed.selection || ed.selection->begin()!=(root ? 0 : 5) || ed.selection->end()!=6 ||
            !ed.input.empty() || ed.can_undo()) return "move Start right";
        key(5,4);
        if (ed.error || ed.selection || ed.input!=(root ? "sqrt(9)" : "9") ||
            ed.cursor!=int(ed.input.size()) || ed.history.size()!=1 ||
            route.selection_tools(portrait)!=SelectionTools::hidden) return "insert adjusted range";
        key(5,4);
        if (ed.error || ed.result!=(root ? "3" : "9") || ed.history.size()!=2)
            return "evaluate adjusted range";
    }
    return nullptr;
}

inline const char* check_radical_recall(int width,int height) {
    using namespace ui;
    if (auto issue=check_touch_endpoints()) return issue;
    for (bool whole:{true,false}) {
        Editor ed;
        for (auto key:{"sqrt","9","Next","+","1","Enter"}) ed.press(key);
        if (ed.error || ed.result!="4" || ed.history.size()!=1 || ed.history.back().input!="sqrt(9)+1")
            return "radical setup";
        const auto sheet=compose(ed,width,height);
        auto line=std::find_if(sheet.lines.begin(),sheet.lines.end(),
                               [](const SheetLine& l){ return l.kind==RowKind::expression; });
        if (line==sheet.lines.end()) return "missing radical row";
        const auto& marks=line->math.marks;
        auto digit=std::find_if(marks.begin(),marks.end(),
                                [](const Mark& m){ return m.kind==Mark::letter && m.character=='9'; });
        if (digit==marks.end()) return "missing radicand";
        const int start=line->x+(whole ? 8 : digit->x+1);
        const int end=line->x+digit->x+digit->w-2, y=line->axis;
        if (end-start<8 || !sheet.tap(ed,start,y) || !line->selected(ed) ||
            !line->select_range(ed,start,y,end,y) || !ed.selection ||
            ed.selection->begin()!=(whole ? 0 : 5) ||
            ed.selection->end()!=6) return "radical range";
        ed.press("Enter");
        if (ed.error || ed.selection || ed.input!=(whole ? "sqrt(9)" : "9") ||
            ed.cursor!=int(ed.input.size()) || ed.history.size()!=1) return "radical insertion";
        ed.press("Enter");
        if (ed.error || ed.result!=(whole ? "3" : "9") || ed.history.size()!=2)
            return "radical evaluation";
    }
    return nullptr;
}

// Simulate the portrait endpoint controls with the same UI and Giac as the device.
inline const char* check_selection_edges() {
    using namespace ui;
    const Workspace view{720,1280,false};
    Editor ed;
    Keyboard keys;
    Toolbar bar;
    InputRouter route{ed,keys,bar};
    auto tap=[&](Bounds b) { return route.touch_down(view,b.x+b.w/2,b.y+b.h/2).update; };
    auto edge=[&](int i) { return tap(view.selection_key(i)); };
    for (auto key:{"logBase","2","Next","8","Enter"}) ed.press(key);
    if (ed.error || ed.result!="3") return "log setup";
    ed.press("Up"); ed.press("Up");
    tap(view.select_button());
    edge(3); edge(3);
    if (!ed.history_selected(6) || ed.history_selected(4) || ed.history_focus_source()!=3)
        return "log order";
    edge(2);
    edge(1); edge(1); edge(1);
    ed.press("Enter");
    if (!ed.error || !ed.input.empty() || ed.result!="Select a complete expression")
        return "partial log";
    ed.press("Clear");
    ed.press("Up"); ed.press("Up");
    ed.press("Shift+Left"); ed.press("Shift+Left"); ed.press("Shift+Left");
    for (int i=0;i<3;++i) ed.move_history_edge(Editor::Edge::start,1);
    ed.press("Enter");
    if (ed.error || ed.input!="2" || ed.history.size()!=1) return "log base";
    for (auto key:{"Power","1","0","Enter"}) ed.press(key);
    if (ed.error || ed.result!="1024") return "decimal setup";
    for (auto key:{"Up","Shift+Right","Enter"}) ed.press(key);
    if (ed.error || ed.input!="024" || ed.cursor!=3 || ed.history.size()!=2) return "zero recall";
    ed.press("Enter");
    if (ed.error || ed.result!="24" || ed.history.back().input!="024") return "decimal recall";
    for (auto key:{"1","e","-","3","Enter"}) ed.press(key);
    if (ed.error || ed.result!="0.001") return "scientific setup";
    for (auto key:{"7","Up","Up","Shift+Left","Shift+Left","Enter"}) ed.press(key);
    if (!ed.error || ed.result!="Select a complete expression" || ed.input!="7" ||
        ed.cursor!=1 || ed.history.size()!=4) return "truncated exponent";
    for (auto key:{"Clear","2","Power","2","0","0","0","Enter"}) ed.press(key);
    if (ed.error || ed.result.size()!=603) return "long answer setup";
    const int height=view.paper_height();
    const auto sheet=compose(ed,view.width,height);
    const auto line=std::find_if(sheet.lines.begin(),sheet.lines.end(),
                                 [](const SheetLine& l){return l.kind==RowKind::answer;});
    if (line==sheet.lines.end() || line->math.rows.empty() ||
        route.tap(sheet,line->x+line->math.width-8,line->axis+line->math.rows.back().bottom-8)
            !=InputUpdate::repaint) return "answer tap";
    tap(view.select_button());
    if (edge(1)!=InputUpdate::reveal_edge) return "start action";
    const int shift=sheet.history_focus_delta(ed,height);
    if (shift<=0 || line->axis+line->math.rows.front().top+shift!=0 ||
        sheet.history_focus_delta(ed,height,shift)!=0) return "start scroll";
    if (edge(3)!=InputUpdate::reveal_edge) return "end action";
    const int back=sheet.history_focus_delta(ed,height,shift);
    if (back>=0 || line->axis+line->math.rows.back().bottom+shift+back!=height)
        return "end scroll";

    // The most recently adjusted digit must remain visible after reflow.
    const Workspace wide{1280,720,true};
    auto reflow=[&](Workspace geometry,int previous) {
        const int h=geometry.paper_height();
        const auto paper=vertical_sheet(ed,geometry.width,h);
        const int offset=paper.reveal_selection(ed,h,previous);
        return paper.history_focus_delta(ed,h,offset)==0 ? offset : -1;
    };
    const int across=reflow(wide,shift+back);
    if (across<0 || reflow(view,across)<0 || ed.history_focus_source()!=int(ed.result.size())-2)
        return "selected digit after rotation";
    return nullptr;
}

// Check the actual session, then recall an editable row already evicted from Giac.
inline const char* check_history_windows(int width,int height) {
    ui::Editor editor;
    if (auto issue=prepare_recall_history(editor)) return issue;
    auto& session=openpicalc::Session::current();
    // A bad submission must preserve row 69, the oldest of the last 32 answers.
    if (session.evaluate("0/0").ok) return "accepted 0/0";
    const auto first=session.evaluate("ans(-32)");
    if (!first.ok || first.text!="69" || session.evaluate("ans(-33)").ok)
        return "32 Giac pairs";
    // The successful lookup became the latest answer. The failed one must not.
    const auto latest=session.evaluate("ans()");
    if (!latest.ok || latest.text!="69") return "ans after failed lookup";
    {
        auto sheet=ui::vertical_sheet(editor,width,height);
        const auto& oldest=sheet.lines.back();
        if (oldest.index || oldest.kind!=ui::RowKind::expression || oldest.top+sheet.scroll_limit!=0)
            return "scroll to first expression";
        if (!sheet.tap(editor,oldest.x,oldest.axis) || !oldest.selected(editor)) return "select first";
        editor.press("Enter");
    }
    if (editor.input!="(3)/(4)" || editor.fraction_bars!=std::vector<int>{3})
        return "recall first fraction";
    editor.cursor=6; // Right of 4 in the denominator.
    for (auto key:{"Del","6","Enter"}) editor.press(key);
    if (editor.error || editor.result!="1/2" || editor.history.size()!=100 ||
        editor.history.front().input!="2" || editor.history.back().input!="(3)/(6)")
        return "roll over to row 101";
    editor.select_history(0,true);
    editor.press("Del");
    if (editor.history.size()!=99 || editor.history.front().input!="3") return "delete oldest";
    editor.press("+");
    editor.press("1");
    editor.press("Enter");
    if (editor.error || editor.result!="3/2") return "continue from latest";
    return nullptr;
}

inline const char* check_polynomials() {
    ui::Editor editor;
    struct Example { const char* input; const char* answer; };
    const Example examples[] = {
        {"2*x*3","6*x"}, {"2*x+3*x","5*x"}, {"x+x","2*x"}, {"x*x","x^2"},
        {"x^(2)*x^(3)","x^5"}, {"2*(x+1)*3","6*(x+1)"}, {"(x+1)^2","(x+1)^2"},
        {"x^2/x","x^2/x"}, {"(x^2-1)/(x-1)","(x^2-1)/(x-1)"},
        {"2*sin(x)*3","2*sin(x)*3"}, {"factor(x^2-1)","(x-1)*(x+1)"},
        {"expand((x+1)^2)","x^2+2*x+1"}, {"simplify(2*x*3)","6*x"},
    };
    for (const auto& example:examples) {
        editor.press(example.input);
        editor.press("Enter");
        if (editor.error || editor.result!=example.answer ||
            editor.history.back().input!=example.input) return example.input;
    }
    return nullptr;
}

inline const char* check_expand_recall(int width,int height) {
    ui::Editor editor;
    ui::Keyboard keys;
    for (auto key:{"factor","x","Power","2","Next","-","1","Enter"}) editor.press(key);
    if (editor.result!="(x-1)*(x+1)") return "factor source";
    keys.select("Functions");
    keys.activate(1,0,editor); // expand
    if (keys.page()!=ui::Keyboard::Page::numbers || editor.input!="expand()" ||
        editor.cursor!=7 || !editor.result.empty()) return "catalog template";

    auto sheet=ui::compose(editor,width,height);
    auto answer=std::find_if(sheet.lines.begin(),sheet.lines.end(),[](const auto& line) {
        return line.kind==ui::RowKind::answer;
    });
    if (answer==sheet.lines.end()) return "missing history row";
    const auto* original=sheet.row_at(24,answer->axis);
    if (!original || original->kind!=ui::RowKind::expression || original->axis!=answer->axis)
        return "expected same-row input and answer";
    if (sheet.tap(editor,width/2,answer->axis) || editor.input!="expand()" || editor.cursor!=7)
        return "blank history touch";
    auto tap_answer=[&] { return sheet.tap(editor,answer->x+answer->math.width/2,answer->axis); };
    if (!tap_answer() || !answer->selected(editor) || editor.input!="expand()" || editor.cursor!=7)
        return "select without insertion";
    if (!tap_answer() || editor.selection || editor.input!="expand((x-1)*(x+1))" || editor.cursor!=int(editor.input.size())-1)
        return "recall factor answer";
    keys.apply("Undo",editor); // Undo
    if (editor.input!="expand()" || editor.cursor!=7 || editor.history.size()!=1)
        return "undo recalled answer";
    if (!tap_answer()) return "repeat recall";
    keys.activate(5,4,editor); // Confirm the selection without submitting.
    if (editor.input!="expand((x-1)*(x+1))" || editor.history.size()!=1) return "confirm selection";
    keys.activate(5,4,editor); // Enter
    if (editor.error || editor.result!="x^2-1" || editor.history.size()!=2 || editor.can_undo())
        return "expanded result";
    return nullptr;
}

inline const char* check_worksheet_targets(int width,int height) {
    // Target the side nearest the adjacent field, away from the centre line.
    for (bool fraction:{true,false}) {
        ui::Editor draft;
        draft.press(fraction ? "Frac" : "logBase");
        draft.press(fraction ? "9" : "2"); draft.press("Next");
        draft.press(fraction ? "5" : "8");
        const auto math=draft.draft_layout(width-2*ui::Worksheet::margin);
        const auto digit=std::find_if(math.marks.begin(),math.marks.end(),[&](const auto& m) {
            return m.kind==ui::Mark::letter && m.character==(fraction ? '9' : '2');
        });
        if (digit==math.marks.end()) return "missing template digit";
        draft.cursor=math.hit(digit->x+3*digit->w/4,digit->y+(fraction ? 7*digit->h/8 : digit->h/8));
        draft.press("Del"); draft.press(fraction ? "6" : "8");
        if (draft.input!=(fraction ? "(6)/(5)" : "log(8,8)")) return "wrong template field";
    }
    // A short answer shares the axis of a much taller fraction.
    ui::Editor editor;
    std::string source="1";
    for (int i=1;i<15;++i) source+="/1";
    editor.press(source); editor.press("Enter");
    if (editor.error || editor.result!="1") return "chained quotient";
    editor.press("Up");
    const auto page=ui::vertical_sheet(editor,width,height);
    const auto answer=std::find_if(page.lines.begin(),page.lines.end(),[&](const auto& line) {
        return line.kind==ui::RowKind::answer && line.selected(editor);
    });
    if (answer==page.lines.end() || answer->bottom-answer->top<=height)
        return "short answer in tall row";
    for (int previous:{0,page.scroll_limit}) {
        const int shift=page.reveal_selection(editor,height,previous);
        if (answer->axis-answer->math.above+shift<0 || answer->axis+answer->math.below+shift>height)
            return "hidden answer selection";
    }
    const int x=answer->x+answer->math.width/2;
    if (page.tap(editor,x,answer->top+20) || !answer->selected(editor) || !editor.input.empty())
        return "blank area above answer";
    if (!page.tap(editor,x,answer->axis) || editor.input!="1" || editor.history.size()!=1)
        return "short answer recall";

    ui::Editor root;
    root.press("sqrt"); root.press("Next");
    const auto math=root.draft_layout(width-2*ui::Worksheet::margin);
    for (const auto& m:math.marks) if (m.kind==ui::Mark::slot) {
        root.cursor=math.hit(m.x+m.w-1,m.y+m.h/2);
        root.press("9");
        return root.input=="sqrt(9)" ? nullptr : "digit outside radical";
    }
    return "missing radical placeholder";
}

inline const char* check_long_draft(int width,int height) {
    if (auto issue=check_worksheet_targets(width,height)) return issue;
    // The source still fits even though 17 editable fractions would need
    // 135 characters. Recalling it must not submit or truncate any term.
    {
        ui::Editor sum;
        std::string source="1/2";
        for (int i=1;i<17;++i) source+="+1/2";
        sum.press(source); sum.press("Enter");
        if (sum.error || sum.result!="17/2") return "long fraction sum";
        sum.recall(0,false);
        if (sum.error || sum.input!=source || sum.history.size()!=1 || !sum.fraction_bars.empty())
            return "long quotient recall";
        sum.press("Enter");
        if (sum.error || sum.result!="17/2" || sum.history.size()!=2) return "long quotient resubmission";
    }
    // A compact root fits in portrait. Longer roots need additional rows,
    // with the hook still mapped to the same source position.
    for (int count:{28,60}) {
        ui::Editor root;
        root.press("sqrt");
        root.press(std::string(count,'1'));
        const auto math=root.draft_layout(720-2*ui::Worksheet::margin);
        int digits=0,hooks=0;
        for (const auto& m:math.marks) {
            if (m.hook_left) ++hooks;
            if (m.kind!=ui::Mark::letter) continue;
            if (m.character!='1') return "visible root syntax";
            ++digits;
        }
        const auto first=math.caret(5);
        if (count==28 && (!math.rows.empty() || math.width>720-2*ui::Worksheet::margin ||
            first.height<ui::history_math_size || first.height>=ui::active_math_size))
            return "fit compact root";
        if (digits!=count || hooks!=1 || math.hit(first.x,first.y)!=5 ||
            math.move(5,"Next")!=int(root.input.size()) ||
            (count==60 && math.rows.size()<2)) return "wrapped root";
    }
    // The narrow draft exposes source syntax. The slash is part of the
    // template and only the two fields can receive the next digit.
    {
        ui::Editor draft;
        draft.press("Frac");
        draft.press(std::string(38,'1'));
        draft.press("Next");
        {
            const auto empty=draft.draft_layout(720-2*ui::Worksheet::margin);
            const auto slot=std::find_if(empty.marks.begin(),empty.marks.end(),[](const auto& m) {
                return m.kind==ui::Mark::slot;
            });
            if (!empty.literal || slot==empty.marks.end() || slot->source!=draft.cursor ||
                empty.hit(slot->x+slot->w-1,slot->y+slot->h/2)!=draft.cursor)
                return "missing wrapped denominator";
        }
        draft.press("4");
        const int bar=draft.fraction_bars.front();
        const auto text=draft.draft_layout(720-2*ui::Worksheet::margin);
        const auto gap=text.caret(bar+1);
        draft.cursor=text.hit(gap.x,gap.y);
        if (!text.literal || draft.cursor!=bar+2) return "wrapped denominator tap";
        draft.press("5");
        const auto math=draft.draft_layout(1280-2*ui::Worksheet::margin);
        if (math.literal || math.caret(draft.cursor).y<=0 || draft.input.substr(bar)!="/(54)")
            return "denominator after rotation";
    }
    ui::Editor editor;
    for (auto key:{"1","0","Power","8","0","Enter"}) editor.press(key);
    if (editor.error || editor.result!="1"+std::string(80,'0')) return "exact long integer";
    {
        const auto fresh=ui::compose(editor,width,height);
        const auto answer=std::find_if(fresh.lines.begin(),fresh.lines.end(),[](const auto& line) {
            return line.kind==ui::RowKind::answer;
        });
        if (answer==fresh.lines.end() || answer->math.rows.size()<2 ||
            answer->math.rows.back().end!=81) return "incomplete wrapped answer";
        const auto& tail=answer->math.rows.back();
        if (!fresh.tap(editor,answer->x+tail.x+4,answer->axis+tail.top+8) ||
            !answer->selected(editor)) return "select continuation";
        editor.press("Enter");
        if (std::string_view(editor.input)!=editor.history.front().answer) return "recall continuation";
    }
    editor.press("+");
    editor.press("1");
    auto sheet=ui::compose(editor,width,height);
    auto draft=std::find_if(sheet.lines.begin(),sheet.lines.end(),[](const auto& line) {
        return line.kind==ui::RowKind::draft;
    });
    if (draft==sheet.lines.end() || draft->math.rows.size()<2 ||
        draft->math.caret(editor.cursor).y<=0) return "draft did not wrap";
    auto result=std::find_if(sheet.lines.begin(),sheet.lines.end(),[](const auto& line) {
        return line.kind==ui::RowKind::answer;
    });
    if (result==sheet.lines.end() || result->math.marks.size()!=81 ||
        result->math.marks.back().source!=80) return "incomplete compact answer";
    if (!sheet.tap(editor,draft->x,draft->axis) || editor.cursor!=0) return "tap before leading digit";
    for (auto key:{"0","*","Enter"}) editor.press(key);
    if (editor.error || editor.result!="1") return "evaluate corrected long draft";
    return nullptr;
}

// Fixed editable inputs for host replay and the two manual touch trials.
inline std::string long_submission(bool failed) {
    std::string text=failed ? "0/0" : "7";
    text.reserve(127);
    for (int i=0;i<4;++i) text+="+(subst(expand((x+1)^256),x,1))";
    return text;
}

// Deliver the same answer on either side of Undo. With eight edits the
// oldest retained empty snapshot may belong to Clear, not to submission.
inline const char* check_submission_undo() {
    using namespace ui;
    for (bool cleared:{false,true}) for (bool finish_first:{false,true}) {
        Editor ed;
        ed.press("1/3+1/6");
        const auto request=ed.begin_submission(false);
        if (!request) return "undo submission";
        auto answer=Session::current().evaluate(*request,Session::Evaluation::standard,
                                                Session::Syntax::calculator);
        if (!answer.ok || answer.text!="1/2") return "undo arithmetic";
        if (cleared) { ed.press("8"); ed.press("Clear"); }
        for (char c='1';c<='8';++c) ed.press(std::string(1,c));
        if (finish_first) ed.finish_submission(std::move(answer));
        for (int i=0;i<8;++i) ed.press("Undo");
        if (!finish_first) ed.finish_submission(std::move(answer));
        if (ed.busy() || ed.history.size()!=1 || ed.history.back().answer!="1/2" ||
            !ed.input.empty() || ed.cursor || ed.can_undo() || !ed.can_redo())
            return "undo depth";
        ed.press("Redo");
        if (ed.input!="1") return "redo after submission";
        ed.press("Undo");
        ed.press("+");
        if (ed.input!=(cleared ? "+" : "(1/2)+"))
            return cleared ? "resumed after Clear" : "lost answer after Undo";
    }
    return nullptr;
}

inline const char* check_fraction_undo() {
    ui::Editor editor;
    ui::Keyboard keys;
    for (auto key:{"Frac","1","2","Next","3","4","5"}) editor.press(key);
    const auto cursor=editor.cursor;
    const auto bars=editor.fraction_bars;
    keys.activate(3,4,editor); // Clear
    if (!editor.input.empty()) return "clear fraction";
    keys.apply("Undo",editor); // Undo
    if (editor.input!="(12)/(345)" || editor.fraction_bars!=bars || editor.cursor!=cursor ||
        editor.draft_layout().caret(cursor).y<=0) return "restore denominator caret";
    keys.activate(5,4,editor); // Enter
    if (editor.error || editor.result!="4/115") return "restored fraction result";
    return nullptr;
}
}
