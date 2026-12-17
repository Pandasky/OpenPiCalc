#pragma once

#include <cstdint>

namespace openpicalc::diagnostics {

// Diagnostic reader and main loop share this state under the platform lock.
// The FIFO stores transitions only. Draining it never dispatches a UI action.
struct ContactProbe {
    static constexpr unsigned capacity=16;
    struct Report {
        unsigned scans=0, downs=0, ups=0, peak=0, overflow=0;
        int64_t gap_us=0;
        bool down=false;
    };

    void scan(int64_t now,bool down) {
        if (report.scans && now-last_scan>report.gap_us)
            report.gap_us=now-last_scan;
        last_scan=now;
        ++report.scans;
        if (report.down==down) return;
        report.down=down;
        if (pending==capacity) {
            ++report.overflow;
            return;
        }
        edges[pending++]=down;
        if (pending>report.peak) report.peak=pending;
    }

    Report drain() {
        for (unsigned i=0;i<pending;++i) {
            if (edges[i]) ++report.downs;
            else ++report.ups;
        }
        pending=0;
        return report;
    }

private:
    Report report;
    int64_t last_scan=0;
    unsigned pending=0;
    bool edges[capacity]={};
};
}
