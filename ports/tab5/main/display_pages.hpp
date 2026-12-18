#pragma once

#include <cstdint>

namespace openpicalc {
// A fresh submission can wait briefly for its answer. Let the first new
// edit through immediately without flashing the Enter key on a short job.
class SubmissionFeedback {
public:
    explicit SubmissionFeedback(int64_t started) : deadline(started+80000) {}
    void edited() { show_edits=true; }
    bool defer_frame() const { return deadline && !show_edits; }
    bool dim_enter() const { return deadline==0; }
    // An early edit may already have consumed the dirty frame. Request
    // exactly one more paint when the busy indicator becomes visible.
    bool reveal(int64_t now) {
        if (!deadline || now<deadline) return false;
        deadline=0;
        return true;
    }
private:
    int64_t deadline;
    bool show_edits=false;
};

// A rebuilt worksheet may still be waiting for a writable page or for DMA.
// Ignore queued input until the first restored frame has reached the screen.
class WorksheetRecovery {
public:
    void fail() { phase=Phase::missing; }
    bool missing() const { return phase==Phase::missing; }
    bool pending() const { return phase==Phase::rebuilt || phase==Phase::submitted; }
    void rebuilt() {
        if (missing() || pending()) phase=Phase::rebuilt;
    }
    void submitted(uint32_t epoch) {
        if (phase!=Phase::rebuilt) return;
        first_frame=epoch;
        phase=Phase::submitted;
    }
    void refresh(uint32_t epoch) {
        if (phase==Phase::submitted && epoch-first_frame>=2) phase=Phase::ready;
    }
private:
    enum class Phase { ready, missing, rebuilt, submitted } phase=Phase::ready;
    uint32_t first_frame=0;
};

// IDF 5.4.2 selects the requested page in the DMA completion ISR, before
// calling on_refresh_done. Allow two subsequent callbacks before reusing a
// retired page, including when submission races a callback on another core.
class DisplayPages {
public:
    int writable(uint32_t epoch,int preferred=-1) const {
        if (started && epoch==submitted_at) return -1;
        int fallback=-1;
        for (int offset=1; offset<3; ++offset) {
            const int page=(submitted+offset)%3;
            if (!retired[page] || epoch-retired_at[page]>=2) {
                if (preferred<0 || page==preferred) return page;
                if (fallback<0) fallback=page;
            }
        }
        return fallback;
    }
    void submit(int page,uint32_t epoch_after_request) {
        retired[submitted]=true;
        retired_at[submitted]=epoch_after_request;
        submitted=page;
        started=true;
        submitted_at=epoch_after_request;
    }
private:
    int submitted=0; // IDF starts scanning framebuffer 0.
    bool started=false;
    bool retired[3]={};
    uint32_t retired_at[3]={}, submitted_at=0;
};
}
