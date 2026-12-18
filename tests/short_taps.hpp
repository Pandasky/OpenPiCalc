#pragma once

#include <initializer_list>
#include "../ports/tab5/main/digit_delivery.hpp"

// Host experiment only. Assume an instantaneous, single-contact report, with
// no controller latch. InputRouter and the numeric keys are the production UI.
// No task, timer jitter or touch hardware is simulated here.
namespace short_taps {
using openpicalc::diagnostics::ContactProbe;
using openpicalc::tab5::deliver_digits;
constexpr Workspace screen{720,1280,false};
constexpr auto identity=[](auto point) { return point; };
ContactProbe::Point center(Bounds b) {
    return {int16_t(b.x+b.w/2),int16_t(b.y+b.h/2)};
}
ContactProbe::Point locate(std::string_view key) {
    Keyboard keys;
    for (int r=0;r<Keyboard::rows;++r)
        for (int c=0;c<keys.columns();++c)
            if (key==keys.label(r,c)) return center(screen.key(r,c,keys.columns()));
    for (int i=0;i<Keyboard::tab_count;++i)
        if (key==keys.tab_label(i)) return center(screen.tab(i));
    check(false,"missing numeric page key");
    return {};
}
struct Contact {
    int start_ms, end_ms;
    std::string_view key;
};

struct Outcome {
    std::string draft;
    int presses;
    size_t rows;
    Calculation::Text answer;
};

enum class Scan { paused, independent };

Outcome replay(Scan scan, std::initializer_list<Contact> contacts) {
    Editor editor;
    Keyboard keys;
    Toolbar bar;
    InputRouter route{editor,keys,bar};
    if (contacts.size() && contacts.begin()->key=="Enter")
        editor.press("1/3+1/6");

    // The first press goes directly to the editor. Seed the same contact
    // level in the production sampler when a synchronous evaluation starts.
    ContactProbe reader;
    bool held=false;
    int presses=0;
    for (int ms=0;ms<=400;ms+=10) {
        const bool busy=ms>0 && ms<250;
        if (busy && scan==Scan::paused) continue;
        std::string_view key;
        for (auto contact:contacts)
            if (contact.start_ms<=ms && ms<contact.end_ms) key=contact.key;
        const bool down=!key.empty();
        const auto point=down ? locate(key) : ContactProbe::Point{};
        if (scan==Scan::independent && ms>0 && ms<=250) {
            reader.scan(ms*1000,down,point.x,point.y);
            if (busy) continue;
            ContactProbe::Batch batch;
            held=reader.drain(&batch).down;
            if (deliver_digits(route,screen,batch,identity)) presses+=batch.size;
        } else {
            if (!held && down) {
                route.touch_down(screen,point.x,point.y);
                ++presses;
            }
            held=down;
            if (!ms) reader.reset(held);
        }
    }
    return {editor.input,presses,editor.history.size(),
            editor.history.empty() ? "" : editor.history.back().answer};
}

void batch_checks() {
    Editor editor;
    Keyboard keys;
    Toolbar bar;
    InputRouter route{editor,keys,bar};
    ContactProbe reader;
    ContactProbe::Batch batch;
    int64_t clock=0;
    auto type_keys=[&](std::string_view digits) {
        for (char d:digits) {
            const auto p=locate(std::string_view(&d,1));
            reader.scan(clock+=10000,true,p.x,p.y);
            reader.scan(clock+=10000,false);
        }
    };
    type_keys("123456789");
    const auto snapshot=reader.snapshot();
    const auto first=reader.drain(&batch);
    check(snapshot.downs==9 && first.ups==9 && batch.size==9 &&
          deliver_digits(route,screen,batch,identity) && editor.input=="123456789",
          "digit queue - status reads preserve nine complete taps in one pause");
    reader.drain(&batch);
    check(!batch.size && deliver_digits(route,screen,batch,identity) &&
          editor.input=="123456789","digit queue - consumed contacts are never redelivered");
    type_keys("177234568");
    reader.drain(&batch);
    check(deliver_digits(route,screen,batch,identity) &&
          editor.input=="123456789177234568" && editor.history.empty(),
          "digit queue - repeated seven survives the full workload sequence");
    editor.press("Undo");
    check(editor.input=="12345678917723456","digit queue - undo removes one digit");

    editor.reset_draft();
    for (auto key:{"ABC","123 + -","Enter","Clear","Del","/","Menu"}) {
        type_keys("1");
        const auto other=locate(key);
        reader.scan(clock+=10000,true,other.x,other.y);
        reader.scan(clock+=10000,false);
        type_keys("9");
        reader.drain(&batch);
        check(!deliver_digits(route,screen,batch,identity) && editor.input.empty() &&
              editor.history.empty() && keys.page()==Keyboard::Page::numbers && !bar.open(),
              "digit queue - a stale command or tab invalidates the batch");
    }
    type_keys("7");
    reader.drain(&batch);
    keys.select("ABC");
    check(!deliver_digits(route,screen,batch,identity) && editor.input.empty(),
          "digit queue - page change invalidates old coordinates");
    keys.select("123 + -");
    bar.panel=Toolbar::Panel::math;
    check(!deliver_digits(route,screen,batch,identity) && editor.input.empty(),
          "digit queue - overlay blocks stale edits");
    bar={};
    check(!deliver_digits(route,Workspace{1280,720,true},batch,identity) && editor.input.empty(),
          "digit queue - rotation to physical keyboard drops pending edits");
    editor.press("42");
    editor.select_draft(0,2,editor.draft_layout());
    check(editor.draft_selection && !deliver_digits(route,screen,batch,identity) &&
          editor.input=="42" && editor.draft_selection,
          "digit queue - leave the draft selection intact");
    editor.press("Escape");
    editor.press("Enter");
    editor.select_history(0,true);
    check(editor.selection && !deliver_digits(route,screen,batch,identity) &&
          editor.selection && editor.input.empty(),
          "digit queue - keep history focus and avoid inserting an answer");
    editor.reset_draft();
    editor.press("Frac");
    editor.press("Enter");
    check(editor.error && !deliver_digits(route,screen,batch,identity) && editor.input=="()/()",
          "digit queue - keep the draft on an unsuccessful submission");
    editor.reset_draft();
    type_keys("12345678901234567");
    const auto over=reader.drain(&batch);
    check(over.overflow==2 && batch.lost && !deliver_digits(route,screen,batch,identity) &&
          editor.input.empty(),"digit queue - reject truncated batches on overflow");
    type_keys("42");
    reader.drain(&batch);
    check(!batch.lost && deliver_digits(route,screen,batch,identity) && editor.input=="42",
          "digit queue - recover on the next batch");
    reader.reset(true);
    const auto seven=locate("7");
    reader.scan(clock+=10000,true,seven.x,seven.y);
    reader.scan(clock+=10000,false);
    reader.scan(clock+=10000,true,seven.x,seven.y);
    const auto next=reader.drain(&batch);
    check(next.down && batch.size==1 && deliver_digits(route,screen,batch,identity) &&
          editor.input=="427","digit queue - held across two evaluations then tapped again");
    reader.reset(false);
    editor.reset_draft();
    type_keys("702");
    reader.drain(&batch);
    editor.press(std::string(Editor::limit-1,'8'));
    check(deliver_digits(route,screen,batch,identity) && editor.error &&
          editor.input.size()==Editor::limit && editor.input.back()=='7',
          "digit queue - stop at the editor limit without clearing its warning");
}

// Keep time well past a 32-bit timer wrap. The device clock is monotonic.
int64_t trace_now=0;
int64_t trace_time() { return trace_now++; }

void timing_checks() {
    using openpicalc::diagnostics::DigitTiming;
    DigitTiming timing;
    ContactProbe reader;
    ContactProbe::Batch batch;
    Editor editor;
    Keyboard keys;
    Toolbar bar;
    InputRouter route{editor,keys,bar};
    const auto seven=locate("7"), eight=locate("8");
    const int64_t base=1LL<<36;
    trace_now=base;
    timing.start(trace_time);
    auto press=[&] { return route.touch_down(screen,seven.x,seven.y); };
    trace_now=base+16;
    const auto response=timing.dispatch(base+10,false,press);
    check(response.update==InputUpdate::relayout && editor.input=="7" &&
          timing.count()==1 && timing.pending()==1 && !timing.get(0),
          "digit timing - direct edit waits for a submitted page");
    trace_now=base+80;
    timing.layout_done();
    check(!timing.get(0) && timing.pending()==1,
          "digit timing - reading while display pages are busy never consumes a sample");

    // Two real presses. Movement while held cannot change the first time or key.
    reader.scan(base+100,true,seven.x,seven.y,base+115);
    reader.scan(base+130,true,eight.x,eight.y,base+145);
    reader.scan(base+160,false);
    reader.scan(base+200,true,eight.x,eight.y,base+218);
    reader.drain(&batch);
    trace_now=base+300000;
    check(batch.size==2 && batch.sampled_us[0]==base+115 && batch.sampled_us[1]==base+218 &&
          deliver_digits(route,screen,batch,identity,&timing) && editor.input=="778",
          "digit timing - queued digits use the first completed read for each press");
    trace_now=base+301000;
    timing.layout_done();
    check(timing.count()==3 && timing.pending()==3 && !timing.get(1),
          "digit timing - one direct and two queued edits can await a shared page");
    trace_now=base+307000;
    check(!timing.during(base,base+400000),"digit overlap - exclude pending rows");
    timing.submitted();
    check(timing.during(base,base+307001)==3 &&
          timing.during(base+115,base+307001)==1 &&
          !timing.during(base,base+307000) &&
          !timing.during(base+307001,base+400000),
          "digit overlap - require both sample and frame strictly inside evaluation");
    const auto* a=timing.get(0);
    const auto* b=timing.get(1);
    const auto* c=timing.get(2);
    check(a && b && c && !timing.get(3) && !timing.pending() &&
          !a->queued && b->queued && c->queued && a->sampled==10 &&
          a->dispatched==16 && a->edited==17 && a->ready==80 &&
          b->dispatched==300000 && b->edited==300001 &&
          c->dispatched==300002 && c->edited==300003 &&
          b->ready==301000 && b->ready==c->ready && a->submitted==307000 &&
          a->submitted==b->submitted && b->submitted==c->submitted &&
          b->submitted-b->sampled==306885 && c->submitted-c->sampled==306782,
          "digit timing - independent wait and edit times with a shared layout and frame");
    timing.submitted();
    check(timing.get(0)->submitted==307000,"digit timing - a later frame cannot overwrite timings");

    timing.dispatch(trace_now,false,press);
    timing.invalidate();
    timing.submitted();
    check(timing.invalid() && !timing.get(0) && !timing.get(3) &&
          !timing.during(base,base+400000),
          "digit timing - failed layout or a superseding command invalidates the trace");
    timing.stop();
    check(!timing.active() && !timing.count() && !timing.pending() && !timing.get(0),
          "digit timing - stop discards the entire previous session");
    timing.start(trace_time);
    timing.dispatch(trace_now,false,press);
    timing.submitted();
    check(timing.invalid() && !timing.get(0),
          "digit timing - no submission without successful layout");

    timing.start(trace_time);
    editor.reset_draft();
    editor.press(std::string(Editor::limit-1,'1'));
    batch.sampled_us[0]=trace_now++;
    batch.sampled_us[1]=trace_now++;
    check(deliver_digits(route,screen,batch,identity,&timing) && editor.error &&
          editor.input.size()==Editor::limit && timing.count()==2 && timing.invalid(),
          "digit timing - partial edit at the input limit cannot yield a valid trace");
    editor.reset_draft();
    timing.start(trace_time);
    for (unsigned i=0;i<DigitTiming::capacity+1;++i)
        timing.dispatch(trace_now,false,press);
    check(timing.invalid() && timing.count()==DigitTiming::capacity &&
          editor.input==std::string(DigitTiming::capacity+1,'7'),
          "digit timing - full trace never blocks or duplicates an edit");
    timing.start(trace_time);
    timing.dispatch(trace_now+100,false,press);
    check(timing.invalid() && !timing.get(0),
          "digit timing - a future sample cannot produce an unsigned duration");
    timing.start(trace_time);
    timing.dispatch(base,false,press);
    check(timing.invalid() && timing.count()==0,
          "digit timing - never attribute an old contact to a new session");
    const auto armed=trace_now;
    timing.start(trace_time);
    trace_now=armed+DigitTiming::timeout_us-1;
    timing.expire();
    check(timing.recording(),"digit timing - valid up to the deadline");
    timing.expire();
    check(!timing.active() && !timing.count(),"digit timing - expiry releases diagnostics");
    timing.start(trace_time);
    timing.dispatch(trace_now,false,press);
    timing.layout_done();
    timing.submitted();
    check(timing.get(0) && !timing.pending() && timing.count()==1,
          "digit timing - restart after expiry has no stale frames");
}

void checks() {
    timing_checks();
    batch_checks();
    const std::initializer_list<Contact> short_press={{60,130,"7"}};
    const auto missed=replay(Scan::paused,short_press);
    const auto caught=replay(Scan::independent,short_press);
    check(missed.presses==0 && missed.draft.empty() &&
          caught.presses==1 && caught.draft=="7",
          "polling model - a complete press can fall between blocked reads");

    const std::initializer_list<Contact> next_digit={{0,60,"Enter"},{130,300,"7"}};
    const auto merged=replay(Scan::paused,next_digit);
    const auto separate=replay(Scan::independent,next_digit);
    check(merged.presses==1 && merged.draft.empty() && merged.rows==1 && merged.answer=="1/2",
          "polling model - missing release merges Enter and the next contact");
    check(separate.presses==2 && separate.draft=="7" && separate.rows==1 && separate.answer=="1/2",
          "polling model - captured release separates a new draft from a single submission");

    const auto two=replay(Scan::independent,{{0,40,"Enter"},{60,100,"7"},{120,180,"7"}});
    check(two.presses==3 && two.draft=="77" && two.rows==1,
          "polling model - two intentional touches on the same key stay distinct");
    const auto ordered=replay(Scan::independent,{{20,70,"8"},{100,170,"7"},{190,240,"9"}});
    check(ordered.presses==3 && ordered.draft=="879",
          "polling model - delivery preserves order across multiple contacts");
    const auto slide=replay(Scan::independent,{{30,70,"8"},{70,150,"9"}});
    check(slide.presses==1 && slide.draft=="8",
          "polling model - moving to an adjacent key without release does not type it");
    const auto hold=replay(Scan::independent,{{0,350,"Enter"}});
    check(hold.presses==1 && hold.rows==1 && hold.answer=="1/2",
          "polling model - holding Enter across resume never resubmits");
    check(replay(Scan::independent,{{51,59,"7"}}).presses==0,
          "polling model - even an independent reader can miss a sub-period contact");
}
}
