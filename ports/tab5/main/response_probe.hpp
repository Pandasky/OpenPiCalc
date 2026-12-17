#pragma once

#include <cstdint>

namespace openpicalc::diagnostics {
// One measurement on the main task. No worksheet text, input coordinates or
// per-frame allocations. The next scan and a successful submit can occur in
// either order when all display pages are busy.
struct ResponseProbe {
    enum class Source { none, serial, sim, touch };
    Source source=Source::none;
    bool active=false, ok=false;
    int64_t scan_start=-1, start=0, action_us=0, layout_us=0;
    int64_t gap_us=-1, submit_us=-1, render_us=0;
    uint32_t refresh=0;

    void arm() { *this={}; active=true; }
    bool waiting() const { return active && source==Source::none; }
    bool needs_frame() const {
        return active && (source==Source::sim || source==Source::touch) && submit_us<0;
    }
    void scan(int64_t now) {
        if (waiting()) scan_start=now;
        else if (active && gap_us<0) {
            gap_us=now-scan_start;
            if (!needs_frame()) active=false;
        }
    }
    void begin(Source kind,int64_t now,uint32_t epoch) {
        source=kind;
        start=now;
        refresh=epoch;
    }
    void dispatched(int64_t now,bool success) {
        action_us=now-start;
        ok=success;
    }
    void serial_done(int64_t now,uint32_t epoch,bool success) {
        dispatched(now,success);
        submit_us=0;
        refresh=epoch-refresh;
    }
    void laid_out(int64_t now) { layout_us=now-start-action_us; }
    void submitted(int64_t now,uint32_t epoch,int64_t render) {
        submit_us=now-start;
        render_us=render;
        refresh=epoch-refresh;
        if (gap_us>=0) active=false;
    }
};

struct TimingCase {
    const char* input;
    const char* answer;
};
inline constexpr TimingCase timing_cases[]={
    {"1/3+1/6","1/2"},
    {"factor(x^2-1)","(x-1)*(x+1)"},
    {"diff(x*sin(x),x)","sin(x)+x*cos(x)"},
    {"10^150",nullptr}, // Check the 151 digits without storing a second copy.
    {"subst(expand((x+1)^8),x,1)","256"},
    {"subst(expand((x+1)^16),x,1)","65536"},
    {"subst(expand((x+1)^32),x,1)","4294967296"},
    {"subst(expand((x+1)^64),x,1)","18446744073709551616"}
};
}
