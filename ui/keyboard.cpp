#include "keyboard.hpp"

namespace openpicalc::ui {
namespace {
constexpr const char* numbers[6][5]={
    {"Menu","Frac","sqrt","Power","Next"},
    {"x","(",")","Left","Right"},
    {"7","8","9","/","Del"},
    {"4","5","6","*","Clear"},
    {"1","2","3","-",","},
    {"0",".","=","+","Enter"}
};
constexpr const char* letters[6][6]={
    {"a","b","c","d","e","f"},
    {"g","h","i","j","k","l"},
    {"m","n","o","p","q","r"},
    {"s","t","u","v","w","x"},
    {"y","z","(",")",",","Next"},
    {"Menu","Left","Right","Clear","Del","Enter"}
};
constexpr const char* catalog[6][5]={
    {"factor","diff","sqrt","sin","cos"},
    {"expand"}, {}, {}, {}, {}
};
}
Bounds Workspace::tab(int index) const {
    if (physical || index<0 || index>=Keyboard::tab_count) return {};
    constexpr int edges[]={0,186,320,552,636,720};
    const int left=edges[index]*width/720;
    return {left,tabs_top(),edges[index+1]*width/720-left,keys_top()-tabs_top()};
}
Bounds Workspace::key(int row,int col,int columns) const {
    if (physical || row<0 || row>=Keyboard::rows || col<0 || col>=columns) return {};
    int left=col*width/columns;
    int h=(height-keys_top())/Keyboard::rows;
    return {left,keys_top()+row*h,(col+1)*width/columns-left,h};
}
std::string_view Workspace::header_hit(int x,int y) const {
    if (y<0 || y>=bar() || x<0 || x>=width) return {};
    if (x<72) return "Menu";
    if (x<315) return "Scratchpad";
    if (approximate_button().contains(x,y)) return "Approx";
    if (x>=width-82) return "Status";
    if (x>=width-182) return "Angle";
    return {};
}
int Toolbar::count() const {
    switch (panel) {
    case Panel::closed: return 0;
    case Panel::status: return 4;
    case Panel::algebra: case Panel::edit: return 3;
    default: return 2;
    }
}
Toolbar::Item Toolbar::item(int row) const {
    static constexpr Item scratch[]={{"Edit  >","Edit"},{"Settings & Status","Status"}};
    static constexpr Item edit[]={{"Undo  Ctrl+Z","Undo"},{"Redo  Ctrl+Y","Redo"},{"< Back","Scratchpad"}};
    static constexpr Item status[]={{"Angle","Angle"},{"Input","Info"},{"Bus","Info"},{"Close","Escape"}};
    static constexpr Item math[]={{"Algebra  >","Algebra"},{"Calculus  >","Calculus"}};
    static constexpr Item algebra[]={{"Factor","factor"},{"Expand","expand"},{"< Back","Menu"}};
    static constexpr Item calculus[]={{"Derivative","diff"},{"< Back","Menu"}};
    if (row>=0 && row<count()) switch (panel) {
    case Panel::scratch: return scratch[row];
    case Panel::edit: return edit[row];
    case Panel::status: return status[row];
    case Panel::math: return math[row];
    case Panel::algebra: return algebra[row];
    case Panel::calculus: return calculus[row];
    default: break;
    }
    return {"",""};
}
Bounds Toolbar::row_bounds(const Workspace& view,int row) const {
    const bool left=panel==Panel::scratch || panel==Panel::edit;
    return {panel==Panel::status ? view.width-384 : left ? 72 : 0,view.bar()+row*68,384,68};
}
std::string_view Toolbar::hit(const Workspace& view,int x,int y) const {
    if (y<view.bar()) return view.header_hit(x,y);
    for (int i=0;i<count();++i)
        if (row_bounds(view,i).contains(x,y)) return item(i).action;
    return "Escape"; // Dismissal must not activate the key or row behind the panel.
}
std::string_view Toolbar::route(std::string_view action) {
    if (open()) {
        if (action=="Up" || action=="Down") {
            do { focus=(focus+(action=="Up" ? -1 : 1)+count())%count(); }
            while (std::string_view(item(focus).action)=="Info");
            return {};
        }
        if (action=="Enter") action=item(focus).action;
        if (action=="Info" || action=="Approx") return {};
        if (action=="Escape" || action.empty()) { *this={}; return {}; }
    }
    Panel dest=Panel::closed;
    if (action=="Scratchpad") dest=Panel::scratch;
    else if (action=="Edit") dest=Panel::edit;
    else if (action=="Status") dest=Panel::status;
    else if (action=="Menu") dest=Panel::math;
    else if (action=="Algebra") dest=Panel::algebra;
    else if (action=="Calculus") dest=Panel::calculus;
    panel=dest==panel ? Panel::closed : dest;
    focus=0;
    return dest==Panel::closed ? action : std::string_view{};
}
const char* Keyboard::label(int row,int col) const {
    if (row<0 || row>=rows || col<0 || col>=columns()) return "";
    const auto* label=current==Page::numbers ? numbers[row][col] :
                      current==Page::letters ? letters[row][col] : catalog[row][col];
    return label ? label : "";
}
const char* Keyboard::tab_label(int index) {
    constexpr const char* names[]={"123 + -","ABC","Functions","Undo","Redo"};
    return index>=0 && index<tab_count ? names[index] : "";
}
std::string_view Keyboard::hit(const Workspace& view,int x,int y) const {
    if (view.physical || y<view.tabs_top()) return {};
    for (int i=0;i<tab_count;++i)
        if (view.tab(i).contains(x,y)) return tab_label(i);
    for (int r=0;r<rows;++r)
        for (int c=0;c<columns();++c)
            if (view.key(r,c,columns()).contains(x,y)) return label(r,c);
    return {};
}
bool Keyboard::select(std::string_view action) {
    for (int i=0;i<3;++i) if (action==tab_label(i)) {
        current=Page(i);
        return true;
    }
    return false;
}
bool Keyboard::apply(std::string_view action,Editor& editor) {
    if (action.empty() || select(action) || action=="Menu") return false;
    if (action=="Approx" && !editor.can_approximate()) return false;
    if ((action=="Undo" && !editor.can_undo()) || (action=="Redo" && !editor.can_redo())) return false;
    if (current==Page::catalog && action!="Undo" && action!="Redo") current=Page::numbers;
    editor.press(std::string(action));
    return true;
}
}
