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
    // Until the old orientation has retired, a press on landscape paper
    // can coincide with the portrait Enter key. Physical keys remain usable.
    {
        openpicalc::DisplayPages pages;
        openpicalc::BusyKeys horizontal{};
        horizontal.landscape=true;
        Toolbar bar;
        pages.submit(1,UINT32_MAX-2,horizontal);
        check(pages.orientation_changing(UINT32_MAX-1,true) &&
              !pages.blocks_command(UINT32_MAX-1,bar,"Up") &&
              !pages.blocks_command(UINT32_MAX-1,bar,"Enter"),
              "attaching the keyboard guards touch without suppressing physical keys");
        check(!pages.orientation_changing(UINT32_MAX,true) &&
              pages.orientation_changing(UINT32_MAX,false),
              "unplugging guards portrait touch even before its first frame is submitted");
        pages.submit(2,UINT32_MAX);
        check(pages.orientation_changing(0,false),"one refresh cannot retire the landscape touch targets");
        pages.submit(0,0);
        check(!pages.orientation_changing(1,false),
              "two refreshes release portrait touch across counter wrap with another page queued");
        pages.submit(1,1,horizontal);
        check(pages.orientation_changing(2,true) && pages.orientation_changing(2,false) &&
              !pages.orientation_changing(3,true),
              "a rapid orientation reversal waits for the last mismatched page");
    }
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
        check(pages.blocks_command(epoch,bar,"Angle"),"a busy frame locks the angle command");
        ed.finish_submission(calculate(request));
        pages.replace_worksheet(portrait.paper());
        check(pages.blocks_touch(epoch,0,portrait.bar()) && pages.blocks_command(epoch,bar,"Up") &&
              pages.blocks_command(epoch,bar,"Angle"),"the old paper and grey keys remain protected together");
        bar.route("Status");
        check(pages.blocks_command(epoch,bar,"Enter") && !pages.blocks_command(epoch,bar,"Down"),
              "the displayed lock blocks Angle confirmation but not panel navigation");
        openpicalc::KeyboardQueue queued;
        queued.observe(2,false,pages,epoch);
        check(queued.blocks(bar,"Enter"),"a queued confirmation cannot change the locked angle");
        bar.route("Down");
        check(!pages.blocks_command(epoch,bar,"Enter") && !queued.blocks(bar,"Enter"),
              "a focused Close command remains available");
        bar.route("Enter");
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
        check(pages.blocks_command(epoch,bar,"Angle") && tap(enter).wait_release && tap(approx).wait_release &&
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
              !pages.blocks_command(epoch,bar,"Angle") && ed.history.size()==1,
              "release on retirement across wrap even with a newer edit frame");
        openpicalc::SubmissionFeedback quick(0);
        quick.edited();
        ++epoch;
        show(quick.disabled(portrait,keys));
        check(tap(letters).update==Update::submit_exact && tap(approx).wait_release &&
              pages.blocks_command(epoch,bar,"Angle"),"early editing locks Approx and Angle without delaying Enter");
        keys.select("Functions");
        check(!job.disabled(portrait,keys).contains(enter.x,enter.y) &&
              job.disabled(wide,keys).contains(wide.approximate_button().x,0),
              "Functions has no hidden Enter target and landscape protects Approx");
    }
    for (const auto& view:{portrait,wide}) {
        Editor ed;
        Keyboard keys;
        Toolbar bar;
        InputRouter router{ed,keys,bar,true};
        auto header=[&](int offset) { return router.touch_down(view,view.width-offset,view.bar()/2); };
        auto pick=[&](int row) {
            const auto b=bar.row_bounds(view,row);
            return router.touch_down(view,b.x+b.w/2,b.y+b.h/2);
        };
        const auto original=cas.angle();
        cas.set_angle(Session::Angle::radians);
        type(ed,"sin(pi/6)");
        auto request=ed.begin_submission(false);
        type(ed,"sin(30)");
        const int cursor=ed.cursor;
        openpicalc::StatusPanelTrace trace;
        trace.submitted(bar,true);
        auto reported=[&](std::string_view state,unsigned visits) {
            return trace.state()==state && trace.busy_visits()==visits;
        };
        check(ed.busy() && header(40).update==Update::read_status &&
              bar.panel==Toolbar::Panel::status && bar.focus==0,
              "open Status while preparing the next trigonometry question");
        check(reported("closed",0),"an unsubmitted status panel does not count as visible");
        trace.submitted(bar,true);
        trace.submitted(bar,true);
        check(reported("busy",1),"consecutive busy panel frames count once");
        const auto pending=pick(0);
        check(pending.wait_release && bar.panel==Toolbar::Panel::status && bar.focus==0,
              "a locked Angle row must leave Status open");
        router.dispatch("Enter",true);
        check(bar.panel==Toolbar::Panel::status && bar.focus==0 && ed.input=="sin(30)" &&
              ed.cursor==cursor && ed.busy() && ed.history.empty(),
              "keyboard confirmation of locked Angle preserves focus and draft");
        router.dispatch("Down",true);
        header(140);
        check(bar.panel==Toolbar::Panel::status && bar.focus==3 && pick(0).wait_release && bar.focus==3,
              "touching a locked unit does not move focus away from Close");
        router.dispatch("Enter",true);
        trace.submitted(bar,true);
        check(!bar.open() && reported("closed",1) && header(140).wait_release &&
              header(40).update==Update::read_status,
              "Close and reopening Status remain available during evaluation");
        trace.submitted(bar,true);
        ed.finish_submission(calculate(request));
        check(reported("busy",2),"completion alone does not retire the submitted busy panel");
        trace.submitted(bar,false);
        check(reported("ready",2),"the ready frame keeps the busy count for a later query");
        check(cas.angle()==Session::Angle::radians && ed.history.size()==1 &&
              ed.history.back().answer=="1/2" && ed.input=="sin(30)" && ed.cursor==cursor &&
              bar.panel==Toolbar::Panel::status && bar.focus==0,
              "no deferred angle toggle after a radian result");
        const auto change=view.physical ? router.dispatch("Enter",true) : pick(0).update;
        check(change==Update::repaint && !bar.open() && cas.angle()==Session::Angle::degrees &&
              ed.input=="sin(30)" && ed.cursor==cursor,
              "a fresh Angle confirmation switches the existing draft to degrees");
        ed.finish_submission(calculate(ed.begin_submission(false)));
        check(ed.history.size()==2 && ed.history.back().answer=="1/2" &&
              header(140).update==Update::repaint && cas.angle()==Session::Angle::radians,
              "the next trigonometry question uses degrees and the idle header restores radians");
        cas.set_angle(original);
    }
    // A touch sampled on the last scrolled frame must not target a different
    // expression in the new layout, even when completion added no history.
    for (const auto& view:{portrait,wide}) {
        Editor ed;
        Keyboard keys;
        Toolbar bar;
        InputRouter router{ed,keys,bar,true};
        for (int i=0;i<20;++i) ed.history.emplace_back("1+1","2");
        type(ed,"0/0");
        auto request=ed.begin_submission(false);
        ed.press("7");
        const auto before=vertical_sheet(ed,view.width,view.paper_height());
        const auto& last=row(before,RowKind::expression,19);
        const auto& submitted=row(before,RowKind::submitted);
        const int scroll=submitted.axis-last.axis;
        check(scroll>0 && scroll<=before.scroll_limit && last.contains(submitted.x,submitted.axis-scroll),
              "scroll a history row over the pending expression's old position");
        check(router.dispatch("Up",true)==Update::none && router.dispatch("Down",true)==Update::none &&
              !ed.selection && ed.input=="7","ignored arrows leave the scrolled worksheet intact");
        const int x=last.x+1, y=last.axis+scroll;
        ed.finish_submission(calculate(request));
        const auto after=compose(ed,view.width,view.paper_height());
        check(ed.staged() && row(after,RowKind::submitted).contains(x,y) &&
              ed.input=="7" && ed.cursor==1,"the same point now targets the failed expression");
        openpicalc::DisplayPages pages;
        uint32_t now=UINT32_MAX-1;
        pages.submit(1,now);
        pages.replace_worksheet(view.paper());
        check(!pages.blocks_touch(now,x,view.bar()-1) &&
              !pages.blocks_touch(now,x,view.bar()+view.paper_height()) && !pages.blocks_command(now,bar,"Angle"),
              "a short result protects only the paper, leaving header and keyboard responsive");
        auto tap=[&] {
            if (pages.blocks_touch(now,x,y+view.bar())) return Update::none;
            return router.tap(after,x,y);
        };
        check(pages.blocks_command(now,bar,"Up") && pages.blocks_command(now,bar,"Down") &&
              !pages.blocks_command(now,bar,"7"),"stale history cannot replace a draft via keyboard arrows");
        for (auto confirm:{"Enter","Approx"}) {
            openpicalc::KeyboardQueue batch;
            batch.observe(13,false,pages,now);
            check(batch.blocks(bar,"Up") && batch.blocks(bar,"Up") &&
                  batch.blocks(bar,confirm) && !batch.blocks(bar,confirm),
                  "a missed history arrow blocks only the immediately queued confirmation");
            check(batch.blocks(bar,"Down") && batch.blocks(bar,"Shift+Left") &&
                  batch.blocks(bar,"SwitchEdge") &&
                  batch.blocks(bar,"Shift+Right") && batch.blocks(bar,confirm),
                  "queued adjustments cannot let confirmation hit the draft");
            check(batch.blocks(bar,"Down") && !batch.blocks(bar,"8") &&
                  !batch.blocks(bar,confirm),"an edit separates a stale arrow from submission");
            check(batch.blocks(bar,"Up"),"last arrow misses stale history");
            batch.observe(1,false,pages,now);
            check(!batch.blocks(bar,confirm),
                  "a new keyboard poll accepts a standalone submission");
        }
        check(tap()==Update::none && ed.input=="7" && !ed.error,
              "a tap on the old worksheet cannot recall the unseen failed expression");
        pages.submit(2,++now);
        ++now;
        check(pages.blocks_command(now,bar,"Up") && tap()==Update::none && ed.input=="7",
              "a single refresh is not enough to retarget a worksheet press");
        ++now;
        check(!pages.blocks_command(now,bar,"Up") && !pages.blocks_command(now,bar,"Down"),
              "arrows resume after the updated worksheet reaches the display");
        openpicalc::KeyboardQueue fresh;
        fresh.observe(2,false,pages,now);
        check(!fresh.blocks(bar,"Up") && !fresh.blocks(bar,"Enter"),
              "a visible history row accepts an arrow and Enter in the same poll");
        check(tap()==Update::relayout && ed.input=="0/0" && ed.error,
              "a fresh tap after scanout can recall the failed expression");
        ed.press("Undo");
        check(ed.input=="7" && ed.cursor==1 && ed.history.size()==20,
              "undo after a visible recall restores the next draft");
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
