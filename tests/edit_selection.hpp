#pragma once

void edit_selection_checks() {
    const Workspace touch{720,1280,false};
    Editor ed;
    Keyboard keys;
    Toolbar bar;
    InputRouter router{ed,keys,bar};
    auto key=[&](std::string_view action) { return router.dispatch(action,true); };
    auto page=[&] { return compose(ed,touch.width,touch.paper_height()); };
    auto selected=[&](int begin,int end) {
        return !ed.selection && ed.draft_selection && ed.draft_selection->begin()==begin &&
               ed.draft_selection->end()==end;
    };
    auto drag=[&](int first,int last) {
        const auto sheet=page();
        const auto& line=row(sheet,RowKind::draft);
        auto glyph=[&](int offset) -> const Mark& {
            for (const auto& m:line.math.marks)
                if (m.source==offset && (m.kind==Mark::letter || m.kind==Mark::dot || m.kind==Mark::times))
                    return m;
            std::cerr<<"Missing draft glyph at "<<offset<<'\n';
            std::exit(2);
        };
        const auto& a=glyph(first);
        const auto& b=glyph(last);
        return line.select_range(ed,line.x+a.x+a.w/2,line.axis+a.y+a.h/2,
                                  line.x+b.x+b.w/2,line.axis+b.y+b.h/2);
    };
    auto tap_caret=[&](int offset) {
        const auto sheet=page();
        const auto& line=row(sheet,RowKind::draft);
        const auto stop=line.math.caret(offset);
        router.tap(sheet,line.x+stop.x,line.axis+stop.y);
    };

    ed.history.emplace_back("6*7","42");
    type(ed,"12+345");
    check(drag(3,4) && selected(3,5) && ed.cursor==5,"forward draft drag includes both endpoint digits");
    const auto seven=touch.key(2,0,keys.columns());
    router.touch_down(touch,seven.x+seven.w/2,seven.y+seven.h/2);
    check(ed.input=="12+75" && ed.cursor==4 && !ed.draft_selection,"touch digit replaces the selected digits");
    key("Undo");
    check(ed.input=="12+345" && selected(3,5) && ed.cursor==5,"Ctrl+Z restores text and selection together");
    key("Redo");
    check(ed.input=="12+75" && ed.cursor==4 && !ed.draft_selection,"Ctrl+Y restores replacement and caret");
    key("Undo"); key("Escape");
    check(!ed.draft_selection && ed.input=="12+345","Escape cancels draft selection without editing");
    check(drag(4,3) && selected(3,5) && ed.cursor==3,"reverse drag keeps the left end active");
    key("Del");
    check(ed.input=="12+5" && ed.cursor==3 && !ed.draft_selection && !ed.can_redo(),
          "deleting a reverse range leaves the next digit intact and starts a new undo branch");
    key("Undo");
    check(ed.input=="12+345" && selected(3,5) && ed.cursor==3,"one undo restores the reverse selection");
    tap_caret(6);
    check(!ed.draft_selection && ed.cursor==6,"one draft tap cancels selection and places the caret");

    key("Shift+Left"); key("Shift+Left");
    check(selected(4,6) && ed.cursor==4,"A164 extends left from the caret");
    key("Shift+Right");
    check(selected(5,6) && ed.cursor==5,"opposite shifted arrow shrinks from the active end");
    tap_caret(0); key("Shift+Right"); key("Shift+Right");
    check(selected(0,2) && ed.cursor==2,"A164 extends right from the first stop");
    const auto sheet=page();
    const auto& answer=row(sheet,RowKind::answer);
    check(router.tap(sheet,answer.x+2,answer.axis)==InputUpdate::repaint &&
          answer.selected(ed) && !ed.draft_selection,"tapping history transfers focus out of the draft");
    key("Shift+Left");
    check(ed.selection && ed.selection->end()==1 && !ed.draft_selection && ed.input=="12+345",
          "shifted arrows adjust only the focused history range");
    tap_caret(5);
    check(!ed.selection && !ed.draft_selection && ed.cursor==2,"first draft tap only dismisses history");
    tap_caret(5); key("Shift+Left"); key("Up");
    check(answer.selected(ed) && !ed.draft_selection && ed.input=="12+345",
          "Up switches a draft selection to the newest history answer");

    ed.reset_draft();
    for (auto action:{"Frac","1","2","3","Next","4","5","6"}) key(action);
    check(drag(1,2) && selected(1,3),"select numerator digits on their own axis");
    key("9");
    check(ed.input=="(93)/(456)" && ed.cursor==2 && ed.fraction_bars==std::vector<int>{4} &&
          ed.draft_layout().caret(ed.cursor).y<0,"shortening a numerator moves the bar and keeps its caret above");
    check(drag(8,7) && selected(7,9),"select denominator digits in reverse");
    key("Del");
    check(ed.input=="(93)/(4)" && ed.cursor==7 && ed.fraction_bars==std::vector<int>{4} &&
          ed.draft_layout().caret(ed.cursor).y>0,"denominator deletion retains the fraction and lower caret");
    key("Undo");
    check(ed.input=="(93)/(456)" && selected(7,9) && ed.cursor==7,"restore the denominator selection");
    key("Escape");
    check(!drag(1,8) && !ed.draft_selection && ed.input=="(93)/(456)",
          "a drag cannot span numerator and denominator");
    tap_caret(6); key("Shift+Left");
    check(!ed.draft_selection && ed.cursor==6,"shifted arrow cannot select the hidden denominator delimiter");

    check(drag(1,2) && drag(1,8) && !ed.draft_selection,
          "crossing into the denominator cancels a partial drag");
    check(drag(1,2),"start a new numerator range");
    const auto scrolled=page();
    const auto& draft=row(scrolled,RowKind::draft);
    check(draft.select_range(ed,draft.x+560,draft.axis,draft.x,draft.axis) && !ed.draft_selection,
          "dragging from the margin cancels a stale selection");

    ed.reset_draft();
    key("sqrt"); ed.press(std::string(28,'1'));
    const auto root_sheet=page();
    const auto& root=row(root_sheet,RowKind::draft);
    check(!ed.select_draft(1,4,root.math) &&
          !root.select_range(ed,root.x+1,root.axis,root.x+12,root.axis) &&
          !root.select_range(ed,root.x+12,root.axis,root.x+1,root.axis) && !ed.draft_selection,
          "dragging across the hook cannot select hidden radical syntax");
    check(drag(5,7) && selected(5,8) && ed.draft_layout(1232).same_run(5,8),
          "radicand selection survives a change of orientation");
    ed.reset_draft();
    ed.press("x^2-1"); // The raw form in a recalled Giac answer has no exponent parentheses.
    key("Shift+Left"); key("Shift+Left"); key("Shift+Left");
    check(selected(3,5) && drag(2,4) && !ed.draft_selection,
          "a raw exponent and the baseline are separate editing regions");

    ed.reset_draft();
    for (auto action:{"diff","1","2","Next","3","4"}) key(action);
    check(ed.input=="diff(12,34)" && !drag(5,9) && !ed.draft_selection,
          "two arguments sharing an axis remain separate selection regions");

    ed.reset_draft();
    const std::string digits="0123456789012345678901234567890123456789";
    type(ed,digits);
    const auto wrapped=page();
    const auto& rows=row(wrapped,RowKind::draft).math.rows;
    check(rows.size()>1,"portrait digit run wraps in the worksheet");
    const int split=rows[1].begin;
    check(drag(split-2,split+1) && selected(split-2,split+2),"one visible run stays selectable across a wrap");
    key("Del");
    check(ed.input==digits.substr(0,split-2)+digits.substr(split+2) && ed.cursor==split-2,
          "wrapped deletion uses source offsets from both rows");

    ed.reset_draft();
    const auto full=std::string(Editor::limit-2,'7')+"34";
    ed.press(full);
    key("Shift+Left"); router.dispatch("factor",false);
    check(ed.error && ed.input==full && selected(Editor::limit-1,Editor::limit) && ed.cursor==Editor::limit-1,
          "oversized template replacement preserves the full draft and selection");
    key("9");
    check(!ed.error && ed.input==full.substr(0,Editor::limit-1)+"9" && ed.cursor==Editor::limit && !ed.draft_selection,
          "equal length replacement succeeds at the input limit");
    key("Undo"); key("Undo");
    check(ed.input.empty() && !ed.can_undo(),"rejected replacement adds no undo step");

    ed.reset_draft();
    ed.history.emplace_back("22*x","22*x");
    key("Up"); key("Enter"); key("*"); key("3");
    auto product_styles=[&](Mark::Kind first) {
        const auto layout=ed.draft_layout();
        return layout.marks.at(1).kind==first && layout.marks.at(3).kind==Mark::times;
    };
    check(drag(1,0) && selected(0,2),"select the coefficient of a recalled product");
    key("5");
    check(ed.input=="5*x*3" && product_styles(Mark::dot),"recalled dot and new cross move with the suffix");
    check(drag(3,1) && selected(1,4),"both multiplication signs can anchor a draft selection");
    tap_caret(2); key("Shift+Left"); key("*");
    check(ed.input=="5*x*3" && product_styles(Mark::times),"retyping a selected dot creates a fresh cross");
    key("Undo");
    check(selected(1,2) && product_styles(Mark::dot),"undo restores the dot even when ASCII text is unchanged");
}
