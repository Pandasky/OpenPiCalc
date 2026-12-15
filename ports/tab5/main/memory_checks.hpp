#pragma once

#include "../../../ui/worksheet.hpp"
#include "../../../core/session.hpp"

// This control is linked only to the pinned scanner. It never changes global
// new, task allocations or PSRAM and is disarmed before the next UI event.
extern "C" int openpicalc_scanner_budget(int count);

namespace openpicalc::diagnostics {
struct ScannerFailure {
    explicit ScannerFailure(int preceding) { openpicalc_scanner_budget(preceding); }
    ~ScannerFailure() { openpicalc_scanner_budget(-1); }
};

template<class Show>
const char* check_memory_recovery(ui::Editor& draft,Show show) {
    auto& session=Session::current();
    draft.press("17");
    draft.press("Enter");
    if (draft.result!="17") return "start";
    for (const char* k:{"Frac","1","Next","3","Next","+","1","/","6"}) draft.press(k);
    const auto input=draft.input;
    const auto bars=draft.fraction_bars;
    const int cursor=draft.cursor;
    if (bars.empty() || !draft.can_undo()) return "template";
    // Scanner, character data, buffer descriptor and buffer stack.
    for (int skip=0;skip<4;++skip) {
        {
            ScannerFailure fail(skip);
            draft.press("Enter");
        }
        if (!draft.error || draft.result!="out of memory" ||
            draft.history.size()!=1 || draft.history.front().answer!="17" ||
            draft.input!=input || draft.fraction_bars!=bars ||
            draft.cursor!=cursor || !draft.can_undo()) return "lost draft";
        if (!skip) show();
    }
    const auto last=session.evaluate("ans()");
    if (!last.ok || last.text!="17") return "lost answer";
    draft.press("Undo");
    if (draft.input==input) return "undo";
    draft.press("Redo");
    if (draft.input!=input || draft.cursor!=cursor || draft.fraction_bars!=bars)
        return "redo";
    draft.press("Enter");
    if (draft.error || draft.result!="1/2" || draft.history.size()!=2 ||
        !draft.input.empty()) return "retry";
    show();
    const auto check=session.evaluate("1/3 + 1/6");
    if (!check.ok || check.text!="1/2") return "next expression";
    return nullptr;
}
}
