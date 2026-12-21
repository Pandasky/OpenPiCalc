#include "keyboard.hpp"
#include <algorithm>
#include <iterator>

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
    {"expand","simplify","tan","ln","log"},
    {"gcd","lcm","abs","exp","logBase"},
    {"acos","asin","atan","floor","ceil"},
    {"exact","numer","denom","round","Catalog"},
    {}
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
    if (status_button().contains(x,y)) return "Status";
    if (angle_button().contains(x,y)) return "Angle";
    return {};
}
int Toolbar::entries() const {
    int n=0;
    for (const auto& fn:functions) if (group==Group::all || group==fn.group) ++n;
    return n;
}
int Toolbar::count() const {
    switch (panel) {
    case Panel::closed: return 0;
    case Panel::status: return 4;
    case Panel::catalog: return page_size+2;
    case Panel::math:
    case Panel::algebra: case Panel::edit: return 3;
    default: return 2;
    }
}
Toolbar::Item Toolbar::item(int row) const {
    static constexpr Item scratch[]={{"Edit  >","Edit"},{"Settings & Status","Status"}};
    static constexpr Item edit[]={{"Undo  Ctrl+Z","Undo"},{"Redo  Ctrl+Y","Redo"},{"< Back","Scratchpad"}};
    static constexpr Item status[]={{"Angle","Angle"},{"Input","Info"},{"Bus","Info"},{"Close","Escape"}};
    static constexpr Item math[]={{"Algebra  >","Algebra"},{"Calculus  >","Calculus"},{"Catalog  Ctrl+K","Catalog"}};
    static constexpr Item algebra[]={{"Factor","factor"},{"Expand","expand"},{"< Back","Menu"}};
    static constexpr Item calculus[]={{"Derivative","diff"},{"< Back","Menu"}};
    if (row>=0 && row<count()) switch (panel) {
    case Panel::scratch: return scratch[row];
    case Panel::edit: return edit[row];
    case Panel::status: return status[row];
    case Panel::math: return math[row];
    case Panel::algebra: return algebra[row];
    case Panel::calculus: return calculus[row];
    case Panel::catalog: {
        if (row==0 || row>page_size) break;
        int index=page*page_size+row-1;
        for (const auto& fn:functions)
            if ((group==Group::all || group==fn.group) && index--==0)
                return {fn.signature,fn.action};
        break;
    }
    default: break;
    }
    return {"",""};
}
Bounds Toolbar::row_bounds(const Workspace& view,int row) const {
    if (panel==Panel::catalog) return {0,view.bar()+row*70,std::min(720,view.width),70};
    const bool left=panel==Panel::scratch || panel==Panel::edit;
    return {panel==Panel::status ? view.width-384 : left ? 72 : 0,view.bar()+row*68,384,68};
}
Bounds Toolbar::cell(const Workspace& view,int row,int column) const {
    const auto box=row_bounds(view,row);
    const int columns=row==0 ? std::size(groups) : std::size(footer);
    const int left=column*box.w/columns;
    return {box.x+left,box.y,(column+1)*box.w/columns-left,box.h};
}
std::string_view Toolbar::hit(const Workspace& view,int x,int y) const {
    if (y<view.bar()) return view.header_hit(x,y);
    if (panel==Panel::catalog) {
        for (int i=0;i<int(std::size(groups));++i)
            if (cell(view,0,i).contains(x,y)) return groups[i].action;
        for (int i=0;i<int(std::size(footer));++i)
            if (cell(view,page_size+1,i).contains(x,y)) return footer[i].action;
    }
    for (int i=0;i<count();++i)
        if (row_bounds(view,i).contains(x,y)) {
            auto name=item(i).action;
            return *name ? name : "Info";
        }
    return "Escape"; // Dismissal must not activate the key or row behind the panel.
}
std::string_view Toolbar::route(std::string_view action) {
    if (panel==Panel::catalog) {
        auto show=[&](Group g) { group=g; page=0; focus=1; };
        for (int i=0;i<int(std::size(groups));++i) if (action==groups[i].action) {
            show(Group(i));
            return {};
        }
        if (action=="Next") {
            show(Group((int(group)+1)%std::size(groups)));
            return {};
        }
        if (action=="Right" || action=="Left" || action=="Prev" || action=="More") {
            const int direction=(action=="Left" || action=="Prev") ? -1 : 1;
            page=(page+direction+pages())%pages();
            focus=1;
            return {};
        }
        if (action=="Up" || action=="Down") {
            int n=entries();
            int pos=(page*page_size+focus-1+(action=="Up" ? -1 : 1)+n)%n;
            page=pos/page_size;
            focus=pos%page_size+1;
            return {};
        }
        if (action.size()==1) {
            char letter=action[0];
            if (letter>='A' && letter<='Z') letter+=('a'-'A');
            if (letter<'a' || letter>'z') return {};
            show(Group::all);
            int pos=0;
            while (pos+1<int(std::size(functions)) && functions[pos].action[0]<letter) ++pos;
            page=pos/page_size;
            focus=pos%page_size+1;
            return {};
        }
        // Ignore unrelated shortcuts while browsing. No editing behind the menu.
        if (action!="Escape" && action!="Catalog" && action!="Enter" &&
            action!="logBase" && !function_named(action)) return {};
    }
    if (open()) {
        if (action=="Up" || action=="Down") {
            do { focus=(focus+(action=="Up" ? -1 : 1)+count())%count(); }
            while (std::string_view(item(focus).action)=="Info");
            return {};
        }
        action=command(action);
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
    else if (action=="Catalog") dest=Panel::catalog;
    panel=dest==panel ? Panel::closed : dest;
    focus=panel==Panel::catalog ? 1 : 0;
    page=0;
    group=Group::all;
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
    if (action.empty() || select(action) || action=="Menu" || action=="Catalog") return false;
    if (action=="Approx" && !editor.can_approximate()) return false;
    if ((action=="Undo" && !editor.can_undo()) || (action=="Redo" && !editor.can_redo())) return false;
    if (current==Page::catalog && action!="Undo" && action!="Redo") current=Page::numbers;
    editor.press(std::string(action));
    return true;
}
}
