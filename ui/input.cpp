#include "input.hpp"
#include "../core/session.hpp"

namespace openpicalc::ui {
static InputUpdate edge_update(const HistorySelection& before,const Editor& editor) {
    if (editor.selection && (before.anchor!=editor.selection->anchor ||
                             before.focus!=editor.selection->focus)) return InputUpdate::reveal_edge;
    return InputUpdate::repaint;
}

InputUpdate InputRouter::dispatch(std::string_view action,bool physical,bool layout_unavailable) {
    // The displayed warning hides the draft and focus. Consume the retry before
    // routing any action that could edit a selection or repeat a submission.
    if (layout_unavailable)
        return action.empty() || action=="Approx" ? InputUpdate::none : InputUpdate::relayout;
    if (action=="SwitchEdge" && (!physical || toolbar.open() || !editor.history_edge()))
        return InputUpdate::none;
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
            if (editor.selection && adjusts_history_edge(action)) {
                const auto before=*editor.selection;
                editor.press(std::string(action));
                return edge_update(before,editor);
            }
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

SelectionTools InputRouter::selection_tools(const Workspace& view) const {
    if (view.physical || toolbar.open() || !editor.selection || editor.busy())
        return SelectionTools::hidden;
    return adjusting ? SelectionTools::open : SelectionTools::available;
}

TouchResponse InputRouter::touch_down(const Workspace& view,int x,int y,bool layout_unavailable) {
    const auto tools=layout_unavailable ? SelectionTools::hidden : selection_tools(view);
    if (tools!=SelectionTools::hidden && view.select_button().contains(x,y)) {
        adjusting=!adjusting;
        return {InputUpdate::repaint,true};
    }
    if (tools==SelectionTools::open) {
        // The selection strip temporarily covers the tabs, never the worksheet.
        for (int i=0;i<Workspace::selection_keys;++i) if (view.selection_key(i).contains(x,y)) {
            const auto key=Workspace::selection_strip[i];
            if (key.step) {
                const auto before=*editor.selection;
                editor.move_history_edge(key.edge,key.step);
                return {edge_update(before,editor),true};
            }
            const auto selected=*editor.selection;
            editor.select_history(selected.index,selected.answer,selected.view_literal);
            return {InputUpdate::repaint,true};
        }
    }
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
    adjusting=false;
    // A selected row must stay under the finger for the confirmation tap.
    return editor.selection ? InputUpdate::repaint : InputUpdate::relayout;
}

InputUpdate InputRouter::drag_paper(const Workspace& view,const Worksheet& sheet,int x,int y,int scroll_delta) {
    // A grip can drift across empty space before the keyboard disconnects.
    // Keep the draft selection until the sheet moves or a row is targeted.
    if (view.physical && editor.draft_selection && !scroll_delta && !sheet.row_at(x,y))
        return InputUpdate::none;
    return cancel_selection();
}

InputUpdate InputRouter::cancel_selection() {
    if (!editor.selection && !editor.draft_selection) return InputUpdate::none;
    adjusting=false;
    editor.press("Escape");
    return InputUpdate::repaint;
}
}
