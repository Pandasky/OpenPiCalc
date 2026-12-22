#pragma once

#include "keyboard.hpp"
#include "worksheet.hpp"

namespace openpicalc::ui {
// Repaint keeps the sheet and scroll position. Reveal moves just enough to
// expose the active selection edge. Relayout rebuilds the worksheet.
// Entering the status panel also needs a fresh platform reading before repaint.
enum class InputUpdate { none, repaint, reveal_edge, relayout, read_status, submit_exact, submit_approx };

enum class SelectionTools { hidden, available, open };

struct TouchResponse {
    InputUpdate update;
    bool wait_release; // Consume this contact through release, including a dismissed overlay.
};

// Borrow the live controls. The toolbar and editor already own focus and selection.
struct InputRouter {
    Editor& editor;
    Keyboard& keys;
    Toolbar& toolbar;
    bool defer_submission=false;
    bool adjusting=false;
    SelectionTools selection_tools(const Workspace& view) const;

    InputUpdate dispatch(std::string_view action,bool physical,bool layout_unavailable=false);
    TouchResponse touch_down(const Workspace& view,int x,int y,bool layout_unavailable=false);
    // The platform distinguishes a tap from a drag and supplies sheet-local coordinates.
    InputUpdate tap(const Worksheet& sheet,int x,int y);
    // A non-selection drag reports the press point and the actual scroll delta.
    InputUpdate drag_paper(const Workspace& view,const Worksheet& sheet,int x,int y,int scroll_delta);
    InputUpdate cancel_selection();
};
}
