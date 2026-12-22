#pragma once

#include "../../../ui/keyboard.hpp"
#include "../../../ui/worksheet.hpp"
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace openpicalc::tab5 {
// Tab5, RGB565, rotation 3: (x,y) is physical row 1279-x, column y.
// The paper and dividers are symmetric about x, so all interior rows share
// one pattern. Stream it in native order instead of striding through PSRAM
// once per divider. No extra framebuffer or allocations during a gesture.
class LandscapeBackground {
public:
    static constexpr int stride=720, rows=1280, inset=18;
    bool paint(uint16_t* pixels,const ui::Workspace& view,const ui::Worksheet& sheet,
               int shift,uint16_t bg,uint16_t separator) {
        if (!pixels || !view.physical || view.width!=rows || view.height!=stride) return false;
        const int top=view.bar(), end=view.tabs_top();
        std::fill(pattern+top,pattern+end,bg);
        int count=0;
        for (const auto& line:sheet.lines) {
            if (line.kind!=ui::RowKind::answer) continue;
            const int y=line.bottom+shift+2;
            if (y<top || y>=end) continue;
            pattern[y]=separator;
            ++count;
        }
        // Sparse sheets are cheaper to clear with the original ink bounds.
        if (count<6) return false;
        const auto bytes=(end-top)*sizeof(uint16_t);
        auto copy_rows=[&](int from,int to) {
            for (int row=from;row<to;++row)
                std::memcpy(pixels+row*stride+top,pattern+top,bytes);
        };
        copy_rows(inset,rows-inset);
        std::fill(pattern+top,pattern+end,bg);
        copy_rows(0,inset);
        copy_rows(rows-inset,rows);
        return true;
    }
private:
    alignas(32) uint16_t pattern[stride];
};
}
