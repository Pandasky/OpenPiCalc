#pragma once
#include "editor.hpp"
#include "catalog.hpp"

namespace openpicalc::ui {
inline bool adjusts_history_edge(std::string_view action) {
    return action=="Shift+Left" || action=="Shift+Right" || action=="SwitchEdge";
}

struct Workspace {
    int width,height;
    bool physical;
    int bar() const { return physical ? 56 : 64; }
    int keys_top() const { return physical ? height : height-552; }
    int tabs_top() const { return keys_top()-(physical ? 0 : 72); }
    int paper_height() const { return tabs_top()-bar(); }
    Bounds paper() const { return {0,bar(),width,paper_height()}; }
    Bounds select_button() const {
        if (physical) return {};
        return {315,0,approximate_button().x-315,bar()};
    }
    // Zero restores the full item. Rendering and hit testing share this order.
    struct SelectionKey { Editor::Edge edge; int step; };
    static constexpr SelectionKey selection_strip[]={
        {Editor::Edge::start,-1}, {Editor::Edge::start,1}, {Editor::Edge::start,0},
        {Editor::Edge::end,-1}, {Editor::Edge::end,1}
    };
    static constexpr int selection_keys=sizeof(selection_strip)/sizeof(SelectionKey);
    Bounds selection_key(int index) const {
        if (physical || index<0 || index>=selection_keys) return {};
        const int left=index*width/selection_keys;
        return {left,tabs_top(),(index+1)*width/selection_keys-left,keys_top()-tabs_top()};
    }
    Bounds approximate_button() const { return {width-300,0,108,bar()}; }
    Bounds status_button() const { return {width-82,0,82,bar()}; }
    Bounds angle_button() const { return {status_button().x-100,0,100,bar()}; }
    Bounds tab(int index) const;
    Bounds key(int row,int col,int columns) const;
    std::string_view header_hit(int x,int y) const;
};

// Touch and physical arrows share the same menu and focus.
struct Toolbar {
    struct Item { const char* title; const char* action; };
    enum class Panel { closed, scratch, edit, status, math, algebra, calculus, catalog };
    Panel panel=Panel::closed;
    int focus=0;
    static constexpr int page_size=6;
    static constexpr Item groups[]={{"A-Z","All"},{"Algebra","Alg"},{"Number","Num"},
                                    {"Trig","Trig"},{"Powers","Powers"}};
    static constexpr Item footer[]={{"< Prev","Prev"},{"","Info"},{"Next >","More"},{"Close","Escape"}};
    Group group=Group::all;
    int page=0;
    int entries() const;
    int pages() const { return (entries()+page_size-1)/page_size; }
    Bounds cell(const Workspace& view,int row,int column) const;
    bool open() const { return panel!=Panel::closed; }
    int count() const;
    Item item(int row) const;
    Bounds row_bounds(const Workspace& view,int row) const;
    std::string_view hit(const Workspace& view,int x,int y) const;
    // Resolve confirmation without changing the active panel or its focus.
    std::string_view command(std::string_view action) const {
        return open() && action=="Enter" ? item(focus).action : action;
    }
    bool navigates_history(std::string_view action) const {
        return !open() && (action=="Up" || action=="Down");
    }
    // Returns only actions intended for the session or editor.
    std::string_view route(std::string_view action);
};

class Keyboard {
public:
    enum class Page { numbers, letters, catalog };
    Page page() const { return current; }
    static constexpr int rows=6, tab_count=5;
    int columns() const { return current==Page::letters ? 6 : 5; }
    static const char* tab_label(int index);
    static const char* tab_label(Page page) { return tab_label(int(page)); }
    const char* label(int row,int col) const;
    std::string_view hit(const Workspace& view,int x,int y) const;
    bool select(std::string_view action);
    bool apply(std::string_view action,Editor& editor);
    bool activate(int row,int col,Editor& editor) { return apply(label(row,col),editor); }
private:
    Page current=Page::numbers;
};
}
