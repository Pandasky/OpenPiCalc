#pragma once

// Included by m2.cpp alongside the draft and input routing checks.
void history_undo_checks() {
    Editor ed;
    Keyboard keys;
    Toolbar bar;
    InputRouter route{ed,keys,bar};
    for (auto key:{"9","Enter","Frac","3","Next","4","Approx","7","Enter",
                   "Frac","1","Next","2"}) ed.press(key);
    const auto sheet=compose(ed,720,592);
    const auto& original=row(sheet,RowKind::expression,1);
    check(route.tap(sheet,original.x+2,original.axis)==InputUpdate::repaint &&
          route.dispatch("Del",false)==InputUpdate::relayout && !ed.selection &&
          ed.history.size()==2 && ed.history.front().answer=="9" && ed.history.back().answer=="7",
          "tap and Del remove the middle pair");
    check(route.dispatch("Undo",false)==InputUpdate::relayout && !ed.selection &&
          ed.history.size()==3 && ed.history[1].input=="(3)/(4)" && ed.history[1].answer=="0.75" &&
          ed.history[1].fraction_bars==std::vector<int>{3} && ed.history[1].approximate &&
          row(compose(ed,720,592),RowKind::answer,1).approx_width>0,
          "touch Undo restores the original fraction and approximate answer in place");
    check(route.dispatch("Redo",true)==InputUpdate::relayout && ed.history.size()==2 &&
          ed.history.front().input=="9" && ed.history.back().input=="7" && !ed.selection,
          "the decoded Ctrl+Y action deletes the same pair again");
    for (auto key:{"Undo","Up","Del","Left","Undo"}) route.dispatch(key,true);
    check(!ed.selection && ed.history.size()==3 && ed.history.back().answer=="7" &&
          ed.input=="(1)/(2)" && ed.cursor==6 && ed.fraction_bars==std::vector<int>{3},
          "undoing Del on the latest answer restores the draft and denominator caret");
    route.dispatch("Undo",true);
    check(ed.history.size()==3 && ed.input=="(1)/()" && ed.cursor==5,
          "only the next Undo removes the denominator digit");

    Editor assigned;
    for (auto key:{"undocheck:=0","Enter","undocheck:=undocheck+1","Enter","17","Enter"})
        assigned.press(key);
    assigned.select_history(1,true);
    for (auto key:{"Del","Undo","Redo","Undo"}) assigned.press(key);
    auto& cas=openpicalc::Session::current();
    check(assigned.history.size()==3 && assigned.history[1].answer=="1" &&
          cas.evaluate("ans()").text=="17" && cas.evaluate("undocheck").text=="1" &&
          cas.evaluate("purge(undocheck)").ok,
          "restoring an assignment leaves ans and the binding unchanged");
    assigned.press("Up"); assigned.press("Del");
    check(assigned.history.size()==2 && !assigned.latest_large && assigned.result.empty(),
          "deleting the newest result disables continuation");
    assigned.press("Undo");
    check(!assigned.selection && assigned.latest_large && assigned.result=="17" && assigned.can_redo(),
          "Undo restores the newest result for continuation");
    assigned.press("+");
    check(assigned.input=="17+" && !assigned.can_redo(),"continuing the restored answer discards Redo");

    Editor full;
    for (int i=1;i<=100;++i) { full.press(std::to_string(i)); full.press("Enter"); }
    auto erase=[&](size_t index) { full.select_history(index,false); full.press("Del"); };
    erase(0); full.press("Undo");
    check(full.history.size()==100 && full.history.front().input=="1" && full.history.back().answer=="100",
          "restoring the oldest pair at capacity keeps the newest pair");
    // Nine steps. The deletion of 1 falls outside the shared eight-step window.
    full.press("Redo");
    type(full,"12"); erase(1); // 3
    type(full,"34"); erase(0); // 2
    type(full,"56");
    for (int i=0;i<3;++i) full.press("Undo");
    check(full.input=="1234" && full.history.size()==98 && full.history[0].input=="2" &&
          full.history[1].input=="4","undo interleaves digit edits and deletions in reverse order");
    for (int i=0;i<5;++i) full.press("Undo");
    check(!full.can_undo() && full.input.empty() && full.history.size()==99 &&
          full.history[0].input=="2" && full.history[1].input=="3",
          "draft and history deletions share the last eight steps");
    for (int i=0;i<7;++i) full.press("Redo");
    check(full.can_undo() && full.can_redo() && full.input=="12345" &&
          full.history.size()==97 && full.history.front().input=="4",
          "Redo replays each edit at its original position");
    full.press("Enter");
    check(!full.error && full.result=="12345" && full.history.size()==98 &&
          !full.can_undo() && !full.can_redo(),"successful evaluation clears both stacks");
}
