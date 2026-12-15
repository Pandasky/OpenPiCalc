#pragma once

#include "../../../ui/editor.hpp"
#include <initializer_list>

namespace openpicalc::diagnostics {
// Run the same editor and Giac workload on the host and on Tab5. On the board
// each accepted key is followed by the normal worksheet layout and display.
template<class Redraw>
bool fill_history(ui::Editor& editor, Redraw redraw) {
    struct Example {
        std::initializer_list<const char*> keys;
        const char* answer;
    };
    const Example cases[]={
        {{"1","/","3","+","1","/","6"},"1/2"},
        {{"factor","x","Power","2","Next","-","1"},"(x-1)*(x+1)"},
        {{"diff","x","Power","2","Next","Next","x"},"2*x"},
        {{"Frac","2","Next","Frac","3","Next","4"},"8/3"}
    };
    for (unsigned i=0;i<ui::Editor::history_limit;++i) {
        const Example& example=cases[i%4];
        for (const char* key:example.keys) {
            editor.press(key);
            redraw();
        }
        editor.press("Enter");
        redraw();
        if (editor.error || editor.result!=example.answer || editor.history.size()!=i+1) return false;
    }
    return true;
}

template<class Redraw>
bool correct_fraction(ui::Editor& editor, Redraw redraw) {
    editor.recall(editor.history.size()-1,false);
    redraw();
    // Select the right edge of the digit 4 in the inner denominator.
    {
        auto view=editor.draft_layout();
        bool located=false;
        for (const auto& mark:view.marks) {
            if (mark.kind!=ui::Mark::letter || mark.character!='4') continue;
            editor.cursor=view.hit(mark.x+6*mark.font_px/8-2,mark.y+mark.font_px/2);
            located=true;
            break;
        }
        if (!located) return false;
    }
    for (const char* key:{"Del","5","Enter"}) {
        editor.press(key);
        redraw();
    }
    return !editor.error && editor.history.size()==ui::Editor::history_limit && editor.result=="10/3";
}
}
