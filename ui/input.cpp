#include "input.hpp"
#include "../core/session.hpp"

namespace openpicalc::ui {
InputUpdate InputRouter::dispatch(std::string_view action,bool physical,bool layout_unavailable) {
    // The displayed warning hides the draft and focus. Consume the retry before
    // routing any action that could edit a selection or repeat a submission.
    if (layout_unavailable)
        return action.empty() || action=="Approx" ? InputUpdate::none : InputUpdate::relayout;
    if (action=="Approx" && !editor.can_approximate()) return InputUpdate::none;
    if (editor.busy()) {
        // Do not close a panel or reset its focus for a locked setting.
        if (toolbar.command(action)=="Angle") return InputUpdate::none;
        // Ignored history navigation must not rebuild a scrolled worksheet.
        if (toolbar.navigates_history(action)) return InputUpdate::none;
    }

    // A panel may consume Enter or translate it to a template. Only forward
    // the returned action, never the original key again.
    const auto previous=toolbar.panel;
    action=toolbar.route(action);
    if (toolbar.panel==Toolbar::Panel::status && previous!=toolbar.panel)
        return InputUpdate::read_status;
    const bool repaint_panel=previous!=Toolbar::Panel::closed || toolbar.open();
    if (action=="Enter" || action=="Approx") {
        if (editor.busy()) return repaint_panel ? InputUpdate::repaint : InputUpdate::none;
        if (defer_submission && !editor.selection && !editor.input.empty())
            return action=="Enter" ? InputUpdate::submit_exact : InputUpdate::submit_approx;
    }
    if (action=="Angle") {
        if (editor.busy()) return repaint_panel ? InputUpdate::repaint : InputUpdate::none;
        auto& session=Session::current();
        session.set_angle(session.angle()==Session::Angle::radians
                          ? Session::Angle::degrees : Session::Angle::radians);
        return InputUpdate::repaint;
    }
    if (!action.empty()) {
        if (physical) {
            // Physical keys do not change the hidden touch keyboard's page.
            editor.press(std::string(action));
            return InputUpdate::relayout;
        }
        const auto page=keys.page();
        if (keys.apply(action,editor)) return InputUpdate::relayout;
        if (page!=keys.page()) return InputUpdate::repaint;
    }
    return repaint_panel ? InputUpdate::repaint : InputUpdate::none;
}

TouchResponse InputRouter::touch_down(const Workspace& view,int x,int y,bool layout_unavailable) {
    if (toolbar.open() || y<view.bar())
        return {dispatch(toolbar.hit(view,x,y),view.physical,layout_unavailable),true};
    if (view.paper().contains(x,y)) {
        // Recover the layout on contact without submitting or placing the cursor.
        if (layout_unavailable) return {InputUpdate::relayout,true};
        return {InputUpdate::none,false};
    }
    return {dispatch(keys.hit(view,x,y),view.physical,layout_unavailable),layout_unavailable};
}

InputUpdate InputRouter::tap(const Worksheet& sheet,int x,int y) {
    if (toolbar.open() || !sheet.tap(editor,x,y)) return InputUpdate::none;
    // A selected row must stay under the finger for the confirmation tap.
    return editor.selection ? InputUpdate::repaint : InputUpdate::relayout;
}

InputUpdate InputRouter::cancel_selection() {
    if (!editor.selection && !editor.draft_selection) return InputUpdate::none;
    editor.press("Escape");
    return InputUpdate::repaint;
}
}
