#pragma once

#include <cstdint>

namespace openpicalc::diagnostics {

// One producer and one consumer under the platform lock. A held contact
// contributes only its first point, even when it moves to another key.
struct ContactProbe {
    static constexpr unsigned capacity=32; // Transitions, including releases.
    struct Report {
        unsigned scans=0, downs=0, ups=0, peak=0, overflow=0;
        int64_t gap_us=0;
        bool down=false;
    };
    struct Point { int16_t x,y; };
    struct Batch {
        Point presses[capacity/2]={};
        int64_t sampled_us[capacity/2]={};
        unsigned size=0;
        bool lost=false;
    };

    void reset(bool held) {
        *this={};
        report.down=held; // Enter may still be down when the worker takes over.
    }
    void scan(int64_t now,bool down,int16_t x=0,int16_t y=0,int64_t sampled=0) {
        if (report.scans && now-last_scan>report.gap_us)
            report.gap_us=now-last_scan;
        last_scan=now;
        ++report.scans;
        if (report.down==down) return;
        report.down=down;
        if (pending==capacity) {
            ++report.overflow;
            batch.lost=true;
            return;
        }
        if (down) {
            ++report.downs;
            batch.sampled_us[batch.size]=sampled;
            batch.presses[batch.size++]={x,y};
        } else ++report.ups;
        if (++pending>report.peak) report.peak=pending;
    }

    Report snapshot() const { return report; }
    Report drain(Batch* out=nullptr) {
        if (out) *out=batch;
        batch={};
        pending=0;
        return report;
    }

private:
    Report report;
    int64_t last_scan=0;
    unsigned pending=0;
    Batch batch;
};
}
