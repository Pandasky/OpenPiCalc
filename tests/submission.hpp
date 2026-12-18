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
        openpicalc::DisplayPages pages;
        openpicalc::SubmissionFeedback job(0);
        const auto enter=portrait.key(5,4,keys.columns());
        const auto approx=portrait.approximate_button();
        uint32_t epoch=UINT32_MAX-1;
        auto tap=[&](Bounds box) {
            const int x=box.x+box.w/2, y=box.y+box.h/2;
            if (pages.blocks_touch(epoch,x,y)) return TouchResponse{Update::none,true};
            return router.touch_down(portrait,x,y);
        };
        type(ed,"1/3+1/6");
        auto request=ed.begin_submission(false);
        check(job.reveal(80000),"show the busy keyboard before completing the request");
        auto show=[&](openpicalc::BusyKeys blocked={}) {
            const int index=pages.writable(epoch);
            check(index>=0,"a free display buffer is available");
            pages.submit(index,epoch,blocked);
        };
        show(job.disabled(portrait,keys));
        ed.finish_submission(calculate(request));
        check(pages.writable(epoch)<0 && !ed.busy() && ed.result=="1/2",
              "the result can be ready before another frame is writable");
        tap(portrait.key(2,0,keys.columns()));
        const auto exact=tap(enter), decimal=tap(approx);
        check(exact.update==Update::none && exact.wait_release &&
              decimal.update==Update::none && decimal.wait_release && ed.input=="7",
              "touches on still-dimmed keys never submit the next draft");
        ++epoch;
        show();
        ++epoch;
        check(tap(enter).wait_release && tap(approx).wait_release &&
              tap(portrait.tab(1)).update==Update::repaint,
              "one racing refresh keeps the guard while keyboard tabs work");
        const auto letters=portrait.key(5,5,keys.columns());
        const Bounds edge{enter.x,enter.y,letters.x-enter.x,enter.h};
        check(keys.hit(portrait,edge.x,edge.y)=="Del" && tap(edge).wait_release && ed.input=="7",
              "the left edge of the previous Enter cannot delete the new draft");
        check(keys.hit(portrait,letters.x,letters.y)=="Enter" && tap(letters).wait_release &&
              tap(portrait.key(0,0,keys.columns())).update==Update::relayout && ed.input=="7a",
              "letters can be typed without activating a still-disabled Enter");
        show();
        ++epoch;
        check(tap(letters).update==Update::submit_exact && tap(approx).update==Update::submit_approx &&
              ed.history.size()==1,"release on retirement across wrap even with a newer edit frame");
        openpicalc::SubmissionFeedback quick(0);
        quick.edited();
        ++epoch;
        show(quick.disabled(portrait,keys));
        check(tap(letters).update==Update::submit_exact && tap(approx).wait_release,
              "early edit shows disabled Approx without delaying an undimmed Enter");
        keys.select("Functions");
        check(!job.disabled(portrait,keys).contains(enter.x,enter.y) &&
              job.disabled(wide,keys).contains(wide.approximate_button().x,0),
              "Functions has no hidden Enter target and landscape protects Approx");
    }
    {
        openpicalc::SubmissionFeedback normal(500);
        check(normal.defer_frame() && !normal.reveal(80499) && !normal.dim_enter(),
              "short submissions keep the last frame and green Enter");
        check(normal.reveal(80500) && !normal.defer_frame() && normal.dim_enter() &&
              !normal.reveal(90000),"long submission reveals Enter's busy color once");
        openpicalc::SubmissionFeedback early(500);
        early.edited();
        check(!early.defer_frame() && !early.reveal(20000) && !early.dim_enter(),
              "typing before the deadline does not delay the next draft or flash Enter");
        check(early.reveal(80501) && early.dim_enter(),
              "an early edit still gets a repaint at the busy deadline");
    }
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
    // Replay the long worksheet entry with a new draft, then edit the
    // recalled first term to get a real Giac error near the input limit.
    {
        Editor ed;
        Keyboard keys;
        Toolbar bar;
        InputRouter router{ed,keys,bar,true};
        auto press=[&](Bounds box) {
            return router.touch_down(portrait,box.x+box.w/2,box.y+box.h/2).update;
        };
        const auto enter=portrait.key(5,4,keys.columns());
        const auto seven=portrait.key(2,0,keys.columns());
        auto sheet=[&] { return compose(ed,portrait.width,portrait.paper_height()); };
        const auto original=openpicalc::diagnostics::long_submission(false);
        const auto invalid=openpicalc::diagnostics::long_submission(true);
        check(original.size()==125 && invalid.size()==127,"long touch trials fit the editor limit");
        // 7 + 4 * 2^256, calculated independently of Giac.
        const char* expected="463168356949264781694283940034751631413079938662562256157830336031652518559751";
        ed.press(original);
        check(press(enter)==Update::submit_exact,"long worksheet entry routes to exact submission");
        auto first=ed.begin_submission(false);
        check(first && *first==original && press(seven)==Update::relayout &&
              press(enter)==Update::none && ed.busy() && ed.input=="7" && ed.cursor==1 &&
              ed.history.empty(),"second Enter during a long submission leaves 7 unsubmitted");
        ed.finish_submission(calculate(first));
        check(!ed.busy() && ed.history.size()==1 && std::string_view(ed.history.back().input)==original &&
              ed.history.back().answer==expected && ed.input=="7" && ed.cursor==1 &&
              cas.evaluate("ans()").text==expected,"only the long answer commits while 7 stays editable");
        check(press(enter)==Update::submit_exact,"only a fresh Enter submits the retained 7");
        ed.finish_submission(calculate(ed.begin_submission(false)));
        check(ed.history.size()==2 && ed.history.back().input=="7" && ed.result=="7" &&
              ed.input.empty(),"fresh Enter adds exactly the second row");

        const auto history=sheet();
        const auto& expr=row(history,RowKind::expression);
        check(router.tap(history,expr.x+2,expr.axis)==Update::repaint &&
              router.tap(history,expr.x+2,expr.axis)==Update::relayout &&
              ed.input==original,"two taps recall the long original without submitting it");
        tap_digit_end(ed,'7');
        ed.press("Del");
        type(ed,"0/0");
        check(ed.input==invalid && ed.cursor==3 && press(enter)==Update::submit_exact,
              "replace the leading 7 with inline 0/0 and submit the edited long entry");
        auto second=ed.begin_submission(false);
        check(second && *second==invalid && press(seven)==Update::relayout && ed.busy(),
              "start another draft before the long error is delivered");
        ed.finish_submission(calculate(second));
        const auto failed=sheet();
        const auto& source=row(failed,RowKind::submitted);
        const auto& warning=row(failed,RowKind::progress);
        check(!ed.busy() && ed.staged() && std::string_view(ed.staged()->input)==invalid &&
              ed.submission_message()=="undef" && !ed.error && ed.input=="7" && ed.cursor==1 &&
              ed.history.size()==2 && cas.evaluate("ans()").text=="7" &&
              source.math.rows.size()>1 && source.bottom<=warning.top &&
              warning.bottom<=row(failed,RowKind::draft).top,
              "wrapped failure stays above 7 without replacing the last good answer");
        const auto& last=source.math.rows.back();
        const int y=source.axis+(last.top+last.bottom)/2;
        check(y>=0 && y<portrait.paper_height() &&
              router.tap(failed,source.x+last.x+2,y)==Update::relayout &&
              !ed.staged() && ed.input==invalid && ed.cursor==3 && ed.error && ed.result=="undef",
              "tap the last wrapped line to recover the entire failed edit and its caret");
        check(press(portrait.tab(3))==Update::relayout && ed.input=="7" && ed.cursor==1 &&
              !ed.error && ed.history.size()==2,"touch Undo recovers the pending 7 without a new row");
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
