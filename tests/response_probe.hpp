#pragma once

#include "../ports/tab5/main/contact_probe.hpp"

void contact_probe_checks() {
    using openpicalc::diagnostics::ContactProbe;
    ContactProbe reader;
    auto empty=reader.drain();
    check(!empty.scans && !empty.gap_us && !empty.down,"sampler starts empty");
    // Nine 70 ms presses between 300 ms foreground reads. The foreground
    // would see an idle controller at each of these instants.
    int foreground_down=0;
    for (int ms=0;ms<=2700;ms+=10) {
        reader.scan(int64_t(ms)*1000,ms%300>=60 && ms%300<130);
        if (ms%300==0) foreground_down+=reader.drain().down;
    }
    auto all=reader.drain();
    check(!foreground_down && all.downs==9 && all.ups==9 && all.scans==271 &&
          all.peak==2 && all.gap_us==10000 && !all.overflow,
          "nine sampled pairs survive nine foreground pauses without replay");
    reader.scan(2823000,true);
    reader.scan(2833000,true);
    const auto held=reader.drain();
    reader.scan(2843000,true);
    reader.scan(2853000,false);
    auto released=reader.drain();
    check(held.down && held.downs==10 && held.ups==9 && !released.down &&
          released.downs==10 && released.ups==10 && released.gap_us==123000,
          "holding across reads counts once and retains the longest scan gap");

    reader={};
    for (int i=0;i<35;++i) reader.scan(10000LL*i,i%2==0);
    const auto over=reader.drain();
    check(over.down && over.peak==32 && over.overflow==3 && over.downs==16 && over.ups==16,
          "bounded sampler reports loss but preserves the latest state");
    reader.scan(350000,true);
    reader.scan(360000,false);
    const auto next=reader.drain();
    check(!next.down && next.overflow==3 && next.ups==17 && next.downs==16 &&
          reader.drain().ups==17,"drain frees capacity without repeating edges");
    reader={};
    reader.scan(5000000,false);
    const auto reset=reader.drain();
    check(reset.scans==1 && !reset.down && !reset.downs && !reset.ups && !reset.overflow &&
          !reset.peak && !reset.gap_us,"new observation cannot inherit old edges or gaps");
}

void response_probe_checks() {
    contact_probe_checks();
    using namespace openpicalc::diagnostics;
    using Source=ResponseProbe::Source;
    ResponseProbe probe;
    probe.arm();
    probe.scan(10);
    probe.scan(20);
    probe.begin(Source::touch,22,0xfffffffeu);
    probe.dispatched(30,true);
    probe.laid_out(35);
    probe.submitted(44,1,6);
    check(probe.active && !probe.needs_frame() && probe.gap_us<0,
          "touch submission still waits for the following scan");
    probe.scan(50);
    check(!probe.active && probe.ok && probe.action_us==8 && probe.layout_us==5 &&
          probe.render_us==6 && probe.submit_us==22 && probe.refresh==3 && probe.gap_us==30,
          "touch intervals use the last scan and tolerate refresh counter wrap");

    probe.arm();
    check(probe.waiting() && !probe.ok && probe.scan_start<0 && probe.gap_us<0 &&
          probe.submit_us<0 && !probe.refresh,"rearming clears previous timings");
    probe.scan(60);
    probe.begin(Source::sim,61,4);
    probe.dispatched(65,true);
    probe.laid_out(67);
    probe.scan(70);
    probe.scan(80);
    check(probe.needs_frame() && probe.gap_us==10,"busy display preserves the first scan gap");
    probe.submitted(87,6,4);
    check(!probe.active && probe.submit_us==26 && probe.refresh==2,
          "delayed frame submission completes the simulated measurement");

    probe.arm();
    probe.scan(90);
    probe.begin(Source::serial,92,7);
    probe.serial_done(103,8,false);
    probe.scan(105);
    check(!probe.active && !probe.ok && probe.action_us==11 && probe.refresh==1 &&
          probe.gap_us==15 && !probe.submit_us && !probe.layout_us && !probe.render_us,
          "serial errors complete without a display frame");

    const Workspace portrait{720,1280,false};
    for (const auto& sample:timing_cases) {
        Editor ed;
        Keyboard keys;
        Toolbar bar;
        InputRouter route{ed,keys,bar};
        ed.press(sample.input);
        const auto enter=portrait.key(5,4,keys.columns());
        const auto tap=route.touch_down(portrait,enter.x+enter.w/2,enter.y+enter.h/2);
        const auto sheet=compose(ed,portrait.width,portrait.paper_height());
        const std::string expected=sample.answer ? sample.answer : "1"+std::string(150,'0');
        check(tap.update==InputUpdate::relayout && !ed.error && ed.input.empty() &&
              ed.history.size()==1 && ed.history.front().input==sample.input &&
              ed.result==expected && row(sheet,RowKind::answer).math.width>0,sample.input);
    }
}
