#pragma once

#include <cstdint>

namespace openpicalc {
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
