#pragma once

#include "contact_probe.hpp"
#include "digit_timing.hpp"
#include "../../../ui/input.hpp"

namespace openpicalc::tab5 {

inline bool digit_key(std::string_view action) {
    return action.size()==1 && action[0]>='0' && action[0]<='9';
}

inline bool numeric_draft(const ui::InputRouter& router,const ui::Workspace& view) {
    return !view.physical && !router.toolbar.open() &&
           router.keys.page()==ui::Keyboard::Page::numbers &&
           !router.editor.selection && !router.editor.draft_selection && !router.editor.error;
}

// Only the foreground resolves raw points or edits the draft. Validate the
// entire batch first so a tab, command or lost edge cannot change its meaning.
template<class Convert>
bool deliver_digits(ui::InputRouter& router,const ui::Workspace& view,
                    const diagnostics::ContactProbe::Batch& batch,Convert convert,
                    diagnostics::DigitTiming* timing=nullptr) {
    if (batch.lost || !numeric_draft(router,view)) return false;
    std::string_view actions[diagnostics::ContactProbe::capacity/2];
    for (unsigned i=0;i<batch.size;++i) {
        const auto point=convert(batch.presses[i]);
        const auto action=router.keys.hit(view,point.x,point.y);
        if (!digit_key(action)) return false;
        actions[i]=action;
    }
    for (unsigned i=0;i<batch.size;++i) {
        auto edit=[&] { return router.dispatch(actions[i],false); };
        if (timing) timing->dispatch(batch.sampled_us[i],true,edit);
        else edit();
        if (router.editor.error) {
            if (timing) timing->invalidate();
            break;
        }
    }
    return true;
}
}
