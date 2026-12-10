#pragma once
#include "editor.hpp"

namespace openpicalc::ui {
class Keyboard {
public:
    static constexpr int rows = 4, columns = 8;
    enum class Page { numbers, letters, catalog };
    Page page() const { return current; }
    static constexpr int tab_count = 3;
    static constexpr Page tabs[tab_count] = {Page::numbers, Page::letters, Page::catalog};
    static const char* tab_label(Page page);
    void tap_tab(int x, int width);
    const char* label(int row, int col) const;
    // Returns true when the expression or its result needs redrawing.
    bool activate(int row, int col, Editor& editor);
private:
    Page current = Page::numbers;
};
}
