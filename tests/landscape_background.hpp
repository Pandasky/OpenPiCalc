#pragma once

#include "../ports/tab5/main/landscape_background.hpp"

void landscape_background_checks() {
    const Workspace wide{1280,720,true};
    openpicalc::tab5::LandscapeBackground renderer;
    constexpr uint16_t untouched=0xa55a, bg=0x10e4, divider=0x3229;
    constexpr int guard=720;
    std::vector<uint16_t> frame(guard+1280*720+guard,untouched), expected=frame;
    auto* pixels=frame.data()+guard;

    Editor ed;
    for (int i=0;i<50;++i) {
        ed.history.emplace_back("factor(x^2-1)","(x-1)*(x+1)");
        ed.history.emplace_back("1/3+1/6","1/2");
    }
    const auto sheet=vertical_sheet(ed,wide.width,wide.paper_height());
    const int top=wide.bar(), end=wide.tabs_top();
    auto skip=[&](Workspace view) {
        return !renderer.paint(pixels,view,sheet,top,bg,divider) && frame==expected;
    };
    check(skip({720,1280,false}) && skip({1280,720,false}) && skip({1279,720,true}) &&
          skip({1280,719,true}) && !renderer.paint(nullptr,wide,sheet,top,bg,divider),
          "unsupported framebuffers and touch mode leave all pixels intact");

    // Draw the reference in logical screen coordinates, including the clipped
    // divider at either edge. Compare the header and both guard rows too.
    auto compare=[&](const Worksheet& paper,int shift) {
        auto span=[&](int y,int inset,uint16_t color) {
            for (int x=inset;x<wide.width-inset;++x)
                expected[guard+(1279-x)*720+y]=color;
        };
        for (int y=top;y<end;++y) span(y,0,bg);
        for (const auto& line:paper.lines) {
            const int y=line.bottom+shift+2;
            if (line.kind==RowKind::answer && top<=y && y<end) span(y,18,divider);
        }
        return renderer.paint(pixels,wide,paper,shift,bg,divider) && frame==expected;
    };
    for (int scroll:{0,17,50*17,sheet.scroll_limit,sheet.scroll_limit-1,34,0})
        check(compare(sheet,top+scroll),"100-row landscape background matches forward and reverse scroll");

    bool same=true;
    for (int i=0;i<51 && same;++i)
        same=compare(sheet,top+(i*17)%std::max(1,sheet.scroll_limit));
    check(same,"landscape background matches three warm-up and 48 timed frames");

    Worksheet edges;
    for (int y:{top-1,top,top+80,top+160,top+240,top+320,end,end-1}) {
        int bottom=y-top-2;
        edges.lines.push_back({RowKind::answer,0,{},0,0,bottom-40,bottom});
    }
    check(compare(edges,top),"six visible dividers include the first and last paper pixels");
    edges.lines.back().kind=RowKind::expression;
    check(!renderer.paint(pixels,wide,edges,top,bg,divider) && frame==expected,
          "five visible answers, clipped lines and a non-answer preserve the previous page");
}
