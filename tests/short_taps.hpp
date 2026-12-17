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

void checks() {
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
