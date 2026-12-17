#pragma once

#include <initializer_list>

// Host experiment only. Assume an instantaneous, single-contact report, with
// no controller latch. InputRouter and the numeric keys are the production UI.
// No task, timer jitter or touch hardware is simulated here.
namespace short_taps {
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
    const Workspace screen{720,1280,false};
    Editor editor;
    Keyboard keys;
    Toolbar bar;
    InputRouter route{editor,keys,bar};
    if (contacts.size() && contacts.begin()->key=="Enter")
        editor.press("1/3+1/6");

    // Synthetic 250 ms pause after time zero, close to one long serial
    // evaluation. With an independent reader, retain both contact transitions
    // and deliver them in order once the single UI consumer can run again.
    std::vector<Bounds> transitions;
    bool sampled_down=false;
    int presses=0;
    for (int ms=0;ms<=400;ms+=10) {
        const bool busy=ms>0 && ms<250;
        if (busy && scan==Scan::paused) continue;
        std::string_view key;
        for (auto contact:contacts)
            if (contact.start_ms<=ms && ms<contact.end_ms) key=contact.key;
        const bool down=!key.empty();
        if (down!=sampled_down) {
            Bounds b{};
            if (down) {
                for (int r=0;r<Keyboard::rows;++r)
                    for (int c=0;c<keys.columns();++c)
                        if (key==keys.label(r,c)) b=screen.key(r,c,keys.columns());
                if (!b.w) check(false,"missing numeric page key");
            }
            transitions.push_back(b); // Empty bounds represent release.
            sampled_down=down;
        }
        if (busy) continue;
        for (auto b:transitions) {
            if (!b.w) continue;
            route.touch_down(screen,b.x+b.w/2,b.y+b.h/2);
            ++presses;
        }
        transitions.clear();
    }
    return {editor.input,presses,editor.history.size(),
            editor.history.empty() ? "" : editor.history.back().answer};
}

void checks() {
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
