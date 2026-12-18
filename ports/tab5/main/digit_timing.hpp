#pragma once

#include <cstdint>

namespace openpicalc::diagnostics {

// Owned by the foreground. Only relative times and the input path are kept.
// An observation is complete when a page containing that edit is submitted.
class DigitTiming {
public:
    static constexpr unsigned capacity=32;
    static constexpr int64_t timeout_us=1200LL*1000000;
    using Clock=int64_t (*)();
    struct Row {
        uint32_t sampled, dispatched, edited, ready, submitted;
        bool queued;
    };

    bool active() const { return clock!=nullptr; }
    bool recording() const { return active() && !failed; }
    bool invalid() const { return failed; }
    unsigned count() const { return used; }
    unsigned pending() const { return used-complete; }
    const Row* get(unsigned i) const {
        return recording() && i<complete ? &rows[i] : nullptr;
    }
    // A digit seen between two serial replies may have been processed in
    // the gap. Count only edits measured entirely inside this evaluation.
    unsigned during(int64_t start,int64_t end) const {
        if (!recording()) return 0;
        unsigned n=0;
        for (unsigned i=0;i<complete;++i)
            if (start<origin+rows[i].sampled && origin+rows[i].submitted<end) ++n;
        return n;
    }
    void start(Clock timer) {
        stop();
        clock=timer;
        origin=clock();
    }
    void stop() {
        clock=nullptr;
        used=laid_out=complete=0;
        failed=false;
    }
    void expire() {
        if (active() && clock()-origin>=timeout_us) stop();
    }
    void invalidate() { if (active()) failed=true; }

    // Always run the original action, including when the trace fills up.
    template<class Action>
    auto dispatch(int64_t sampled,bool queued,Action action) {
        if (!recording()) return action();
        const auto start=clock();
        auto result=action();
        const auto end=clock();
        if (used==capacity || sampled<origin || start<sampled || end<start ||
            end-origin>=timeout_us) {
            invalidate();
        } else {
            rows[used++]={offset(sampled),offset(start),offset(end),0,0,queued};
        }
        return result;
    }

    // All digits delivered in one batch share the end of its layout.
    void layout_done() {
        if (!recording() || laid_out==used) return;
        const auto now=clock();
        if (now-origin>=timeout_us || now-origin<rows[used-1].edited) {
            invalidate();
            return;
        }
        while (laid_out<used) rows[laid_out++].ready=offset(now);
    }
    // No free display page means no call. Later edits may join the same frame.
    void submitted() {
        if (!recording() || complete==used) return;
        const auto now=clock();
        if (laid_out!=used || now-origin>=timeout_us || now-origin<rows[used-1].ready) {
            invalidate();
            return;
        }
        while (complete<used) rows[complete++].submitted=offset(now);
    }

private:
    uint32_t offset(int64_t time) const { return static_cast<uint32_t>(time-origin); }
    Clock clock=nullptr;
    int64_t origin=0;
    unsigned used=0, laid_out=0, complete=0;
    bool failed=false;
    Row rows[capacity]{};
};
}
