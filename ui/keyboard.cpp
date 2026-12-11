#include "keyboard.hpp"
#include <string_view>

namespace openpicalc::ui {
namespace {
using Keys = const char*[Keyboard::rows][Keyboard::columns];
constexpr Keys numbers = {
    {"7","8","9","/","Frac","sqrt","Next","Funcs"},
    {"4","5","6","*","(",")","x","ABC"},
    {"1","2","3","-","Power",",","Left","Right"},
    {"0",".","=","+","Clear","Del","Undo","Enter"}
};
constexpr Keys letters = {
    {"a","b","c","d","e","f","g","123"},
    {"h","i","j","k","l","m","n","("},
    {"o","p","q","r","s","t","u",")"},
    {"v","w","x","y","z","Del",",","Enter"}
};
constexpr Keys catalog = {
    {"factor","diff","sqrt","sin","cos","expand","","123"}, {}, {}, {}
};
}
const char* Keyboard::label(int row, int col) const {
    if (row<0 || row>=rows || col<0 || col>=columns) return "";
    const char* key = current==Page::numbers ? numbers[row][col] :
                      current==Page::letters ? letters[row][col] : catalog[row][col];
    return key ? key : "";
}
const char* Keyboard::tab_label(Page page) {
    if (page==Page::numbers) return "123  + -";
    if (page==Page::letters) return "ABC";
    return "Functions";
}
void Keyboard::tap_tab(int x, int width) {
    if (x>=0 && x<width) current=tabs[x*tab_count/width];
}
bool Keyboard::activate(int row, int col, Editor& editor) {
    std::string_view key(label(row,col));
    if (key.empty() || (key=="Undo" && !editor.can_undo())) return false;
    if (key=="ABC") current=Page::letters;
    else if (key=="123") current=Page::numbers;
    else if (key=="Funcs") current=Page::catalog;
    else {
        if (current==Page::catalog) current=Page::numbers;
        editor.press(std::string(key));
        return true;
    }
    return false;
}
}
