#pragma once

#include "../../../ui/keyboard.hpp"
#include <cstdint>
#include <string_view>

namespace openpicalc {
// Keep the hit areas of the frame sent to the display. On a page switch
// part of the previous Enter can already map to Del in the next layout.
struct BusyKeys {
    ui::Bounds enter{}, approx{}, stale_paper{};
    bool angle_locked=false;
    bool selection_strip=false;
    bool landscape=false;
    bool contains(int x,int y) const {
        return enter.contains(x,y) || approx.contains(x,y) || stale_paper.contains(x,y);
    }
};

// A grip during a possible unplug can clear a selection, or confirm a
// history item before the user presses Enter in portrait.
inline bool guard_worksheet_press(const ui::Workspace& view,const ui::Editor& editor,
                                  const ui::Toolbar& bar,int x,int y) {
    return (editor.draft_selection || editor.selection) && !bar.open() && view.paper().contains(x,y);
}

// A fresh submission can wait briefly for its answer. Let the first new
// edit through immediately without flashing the Enter key on a short job.
class SubmissionFeedback {
public:
    explicit SubmissionFeedback(int64_t started) : deadline(started+80000) {}
    void edited() { show_edits=true; }
    bool defer_frame() const { return deadline && !show_edits; }
    bool dim_enter() const { return deadline==0; }
    BusyKeys disabled(const ui::Workspace& view,const ui::Keyboard& keys) const {
        BusyKeys result;
        result.approx=view.approximate_button();
        result.angle_locked=true;
        if (dim_enter() && !view.physical && keys.page()!=ui::Keyboard::Page::catalog)
            result.enter=view.key(ui::Keyboard::rows-1,keys.columns()-1,keys.columns());
        return result;
    }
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

// Record driver handoffs only. Repainting an open panel is not another visit.
class StatusPanelTrace {
public:
    void submitted(const ui::Toolbar& bar,bool angle_locked) {
        const bool visible=bar.panel==ui::Toolbar::Panel::status;
        const bool next_busy=visible && angle_locked;
        if (next_busy && !busy) ++busy_count;
        busy=next_busy;
        open=visible;
    }
    const char* state() const { return !open ? "closed" : busy ? "busy" : "ready"; }
    unsigned busy_visits() const { return busy_count; }
private:
    unsigned busy_count=0;
    bool open=false, busy=false;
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
            if (!in_use(page,epoch)) {
                if (preferred<0 || page==preferred) return page;
                if (fallback<0) fallback=page;
            }
        }
        return fallback;
    }
    // A completed job can leave a disabled key on the panel while its
    // replacement waits for a free buffer or for the display to scan it.
    bool blocks_touch(uint32_t epoch,int x,int y) const {
        for (int page=0;page<3;++page)
            if (in_use(page,epoch) && disabled[page].contains(x,y)) return true;
        return false;
    }
    // Touch coordinates switch immediately, while a previous page may
    // still be scanning in the old orientation.
    bool orientation_changing(uint32_t epoch,bool landscape) const {
        for (int i=0;i<3;++i)
            if (in_use(i,epoch) && disabled[i].landscape!=landscape) return true;
        return false;
    }
    // An outgoing endpoint button must never turn into an Undo or a page switch.
    bool strip_changing(uint32_t epoch,bool open) const {
        for (int i=0;i<3;++i)
            if (in_use(i,epoch) && disabled[i].selection_strip!=open) return true;
        return false;
    }
    // The same key can confirm a unit change, close a panel or navigate
    // history. Block only commands whose displayed target is out of date.
    bool blocks_command(uint32_t epoch,const ui::Toolbar& bar,std::string_view key) const {
        const bool angle=bar.command(key)=="Angle";
        if (!angle && !bar.navigates_history(key)) return false;
        for (int page=0;page<3;++page) {
            const auto& controls=disabled[page];
            if (in_use(page,epoch) && (angle ? controls.angle_locked : controls.stale_paper.h>0))
                return true;
        }
        return false;
    }
    // A result replaces the rows under a finger even on a short job that
    // never displayed a busy frame. Only a successful submit clears a page.
    void replace_worksheet(ui::Bounds paper) {
        for (auto& controls:disabled) controls.stale_paper=paper;
    }
    void submit(int page,uint32_t epoch_after_request,BusyKeys keys={}) {
        disabled[page]=keys;
        retired[submitted]=true;
        retired_at[submitted]=epoch_after_request;
        submitted=page;
        started=true;
        submitted_at=epoch_after_request;
    }
private:
    bool in_use(int page,uint32_t epoch) const {
        return page==submitted || (retired[page] && epoch-retired_at[page]<2);
    }
    BusyKeys disabled[3];
    int submitted=0; // IDF starts scanning framebuffer 0.
    bool started=false;
    bool retired[3]={};
    uint32_t retired_at[3]={}, submitted_at=0;
};

// A164 reads at most eight packets per poll. Remember which part of the
// FIFO was already present while a command's target was unavailable.
// New arrivals behind that prefix must not inherit its restrictions.
class KeyboardQueue {
public:
    void observe(uint8_t count,bool busy,const DisplayPages& pages,uint32_t epoch) {
        pending=count;
        if (missed_left>count) missed_left=count;
        if (busy_left>count) busy_left=count;
        if (history_left>count || (count && pages.blocks_command(epoch,{},"Up")))
            history_left=count;
        if (angle_left>count || (count && pages.blocks_command(epoch,{},"Angle")))
            angle_left=count;
        if (busy) submitted();
    }

    // A key in the current poll can itself start a calculation.
    void submitted() { busy_left=history_left=angle_left=pending; }

    // Consume one packet even on release, modifier or filtered repeat.
    bool blocks(const ui::Toolbar& bar,std::string_view key) {
        const bool busy=busy_left, history=history_left, angle=angle_left, missed=missed_left;
        if (pending) --pending;
        if (busy_left) --busy_left;
        if (history_left) --history_left;
        if (angle_left) --angle_left;
        if (missed_left) --missed_left;
        if (key.empty() || (missed && ui::adjusts_history_edge(key))) return true;

        // A missed arrow protects its queued adjustments and one confirmation
        // or deletion. Editing the draft starts an independent command.
        const bool wrong_target=missed && (key=="Enter" || key=="Approx" || key=="Del");
        const bool blocked=history && bar.navigates_history(key);
        missed_left=blocked ? history_left : 0;
        const auto action=bar.command(key);
        return blocked || wrong_target || (angle && action=="Angle") ||
               (busy && (action=="Enter" || action=="Approx"));
    }
private:
    uint8_t pending=0, busy_left=0, history_left=0, angle_left=0, missed_left=0;
};
}
