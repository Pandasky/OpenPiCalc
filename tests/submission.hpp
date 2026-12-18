#pragma once

// Separate request and completion deterministically. No thread or board is
// needed to interleave real Giac results with edits to the next draft.
void submission_checks() {
    using openpicalc::Session;
    using Mode=Session::Evaluation;
    using Update=InputUpdate;
    auto& cas=Session::current();
    auto calculate=[&](const std::optional<std::string>& request,Mode mode=Mode::standard) {
        check(request.has_value(),"submission produced a request");
        return cas.evaluate(*request,mode,Session::Syntax::calculator);
    };
    const Workspace portrait{720,1280,false}, wide{1280,720,true};
    {
        Editor ed;
        Keyboard keys;
        Toolbar bar;
        InputRouter router{ed,keys,bar,true};
        auto press=[&](Bounds box) {
            return router.touch_down(portrait,box.x+box.w/2,box.y+box.h/2).update;
        };
        const auto enter=portrait.key(5,4,keys.columns());
        check(cas.evaluate("jobticks:=0").ok,"prepare one-shot assignment");
        type(ed,"jobticks:=jobticks+1");
        const auto angle=cas.angle();
        check(press(enter)==Update::submit_exact && ed.history.empty(),"defer touch Enter exactly once");
        const auto request=ed.begin_submission(false);
        check(ed.busy() && ed.staged() && ed.staged()->input=="jobticks:=jobticks+1" &&
              !ed.submission_message().empty() && ed.input.empty() && !ed.can_undo(),
              "pending expression has an independent empty draft");
        press(portrait.key(2,0,keys.columns())); // 7
        router.dispatch("/",true);
        router.dispatch("2",true);
        router.dispatch("Left",true);
        router.dispatch("Angle",true);
        check(press(enter)==Update::none && router.dispatch("Enter",true)==Update::none &&
              press(portrait.approximate_button())==Update::none && !ed.begin_submission(false) &&
              ed.input=="7/2" && ed.cursor==2 && ed.history.empty(),
              "busy Enter, Approx and angle changes leave the next draft alone");
        ed.finish_submission(calculate(request));
        ed.finish_submission({true,"stale"});
        check(!ed.busy() && !ed.staged() && ed.history.size()==1 && ed.history.back().answer=="1" &&
              !ed.history.back().approximate && ed.input=="7/2" && ed.cursor==2 && ed.can_undo() &&
              cas.angle()==angle && cas.evaluate("jobticks").text=="1","one assignment survives a duplicate completion");
        check(cas.evaluate("purge(jobticks)").ok,"remove assignment fixture");
        ed.press("Undo");
        check(ed.input=="7/","next draft has its own undo history");
        ed.press("Redo");
        check(press(portrait.approximate_button())==Update::submit_approx,"fresh Approx starts a new request");
        const auto approx=ed.begin_submission(true);
        ed.finish_submission(calculate(approx,Mode::approximate));
        check(ed.history.size()==2 && ed.history.back().approximate && ed.result=="3.5" &&
              ed.input.empty() && !ed.can_undo(),"approximate result commits only on explicit resubmission");
        router.dispatch("Up",true);
        check(press(enter)==Update::relayout && !ed.busy() && ed.input=="3.5" &&
              ed.history.size()==2,"history confirmation does not request evaluation");
    }
    {
        Editor ed;
        type(ed,"1/3+1/6");
        const auto first=ed.begin_submission(false);
        ed.press("7");
        ed.finish_submission(calculate(first));
        check(ed.input=="7" && ed.history.size()==1 && ed.history.back().answer=="1/2",
              "completion leaves the first key of the next draft intact");
        ed.press("Undo");
        check(ed.input.empty() && ed.latest_large && ed.result=="1/2" && ed.can_redo(),
              "undoing that key exposes the just-completed exact answer");
        type(ed,"+1");
        const auto next=ed.begin_submission(false);
        for (auto key:{"Frac","2","Next","5"}) ed.press(key);
        tap_digit_end(ed,'2');
        const int numerator=ed.cursor;
        ed.finish_submission(calculate(next));
        check(ed.history.size()==2 && ed.history.back().answer=="3/2" &&
              ed.input=="(2)/(5)" && ed.fraction_bars==std::vector<int>{3} &&
              ed.cursor==numerator && ed.draft_layout().caret(ed.cursor).y<0,
              "answer continuation commits without moving the next fraction's numerator caret");
        ed.press("Del"); ed.press("3"); ed.press("Enter");
        check(ed.history.size()==3 && ed.history.back().input=="(3)/(5)" && ed.result=="3/5",
              "the next edit still corrects only the numerator");
    }
    for (auto view:{portrait,wide}) {
        Editor ed;
        Keyboard keys;
        Toolbar bar;
        InputRouter router{ed,keys,bar,true};
        for (auto key:{"Frac","0","Next","0"}) router.dispatch(key,view.physical);
        const int cursor=ed.cursor;
        auto issue=ed.begin_submission(false);
        router.dispatch("8",view.physical);
        const auto pending=compose(ed,view.width,view.paper_height());
        auto tap=[&](const Worksheet& sheet,RowKind kind) {
            const auto& line=row(sheet,kind);
            return router.tap(sheet,line.x+2,line.axis);
        };
        check(tap(pending,RowKind::submitted)==Update::none && !ed.recall_failed() &&
              ed.input=="8" && !ed.selection,"a pending row cannot be recalled or selected");
        auto failure=calculate(issue);
        check(!failure.ok,"Giac rejects zero over zero");
        ed.finish_submission(std::move(failure));
        const auto failed=compose(ed,view.width,view.paper_height());
        check(!ed.busy() && ed.staged() && !ed.submission_message().empty() && ed.history.empty() &&
              ed.input=="8" && !ed.error && row(failed,RowKind::submitted).bottom<=row(failed,RowKind::progress).top &&
              row(failed,RowKind::progress).bottom<=row(failed,RowKind::draft).top &&
              tap(failed,RowKind::progress)==Update::none,"failure stays above the editable next draft");
        if (view.physical) {
            // Send an A164 Up packet through the same decoder as the dock.
            struct Bus {
                bool read(uint8_t reg,uint8_t& value) {
                    value=reg==0xff ? 0x6d : reg==0xfe || reg==2 ? 1 : reg==0x20 ? 0xbb : 0;
                    return true;
                }
                bool normal() { return true; }
            } bus;
            openpicalc::tab5::A164 dock;
            for (int tick:{0,80000,90000})
                dock.poll(tick,bus,[&](const std::string& key){router.dispatch(key,dock.attached);});
        } else tap(failed,RowKind::submitted);
        check(!ed.staged() && ed.error && ed.input=="(0)/(0)" && ed.fraction_bars==std::vector<int>{3} &&
              ed.cursor==cursor,"touch or keyboard restores the failed structured fraction");
        router.dispatch("Undo",view.physical);
        check(ed.input=="8" && ed.cursor==1 && !ed.error,"undo failed-row recall recovers the next draft");
    }
    Editor ed;
    ed.press("logBase");
    check(!ed.begin_submission(false) && !ed.busy() && !ed.staged() && ed.input=="log(,)" &&
          ed.error && ed.cursor==5,"missing slot keeps focus without launching a job");
    ed.press("Undo");
    for (size_t i=0;i<Editor::history_limit;++i) ed.history.emplace_back(std::to_string(i),"0");
    type(ed,"0/0");
    ed.press("Left");
    ed.finish_submission(calculate(ed.begin_submission(false)));
    check(!ed.busy() && !ed.staged() && ed.error && ed.input=="0/0" && ed.cursor==2 &&
          ed.history.size()==Editor::history_limit && ed.history.front().input=="0",
          "failure without new edits restores the old draft and keeps the oldest row");
    ed.press("Undo");
    check(ed.input=="0/","restored draft keeps its undo history");
    ed.press("2");
    const auto fixed=ed.begin_submission(false);
    ed.press("9");
    ed.finish_submission(calculate(fixed));
    check(ed.history.size()==Editor::history_limit && ed.history.front().input=="1" &&
          ed.history.back().answer=="0" && ed.input=="9","successful retry evicts one row and keeps the next draft");
}
