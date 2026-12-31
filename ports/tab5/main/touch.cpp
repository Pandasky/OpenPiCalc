#include "touch.hpp"
#include "math_raster.hpp"
#include "a164.hpp"
#include "editor.hpp"
#include "input.hpp"
#include "plain_text.hpp"
#include "display_pages.hpp"
#include "landscape_background.hpp"
#include "response_probe.hpp"
#include "touch_sampler.hpp"
#include "digit_delivery.hpp"
#include "worker_probe.hpp"
#include "evaluation_task.hpp"
#include "caret_blink.hpp"
#include "memory_workload.hpp"
#include "memory_checks.hpp"
#include "editor_checks.hpp"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include <M5GFX.h>
#include <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>
#include "esp_lcd_panel_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <new>
#include <optional>
#include <stdexcept>
#include <utility>

namespace openpicalc::ui {
void* allocate_storage(std::size_t bytes) {
    if (void* p=heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return p;
    if (void* p=heap_caps_malloc(bytes,MALLOC_CAP_8BIT)) return p;
    throw std::bad_alloc();
}
void free_storage(void* p) noexcept { heap_caps_free(p); }
}

namespace {
using namespace openpicalc::ui;
using openpicalc::Session;
using openpicalc::tab5::A164;
M5GFX screen;
A164 dock;
struct KeyboardBus {
    bool ready=false;
    bool read(uint8_t reg,uint8_t& data) {
        return lgfx::i2c::transactionWriteRead(0,A164::address,&reg,1,&data,1,100000).has_value();
    }
    bool normal() {
        return lgfx::i2c::writeRegister8(0,A164::address,A164::mode_reg,0,0,100000).has_value();
    }
} keyboard_bus;
Workspace view() { return {screen.width(),screen.height(),dock.attached}; }
Toolbar toolbar;
char voltage[16]="N/A";
void read_voltage() {
    // INA226 bus voltage, not an estimated charge percentage.
    uint8_t reg=2, data[2]={};
    if (lgfx::i2c::transactionWriteRead(1,0x41,&reg,1,data,2,100000).has_value() && !(data[0]&0x80)) {
        int mv=((data[0]<<8)+data[1])*5/4;
        std::snprintf(voltage,sizeof(voltage),"%d.%02d V",mv/1000,(mv%1000)/10);
    } else std::strcpy(voltage,"N/A");
}
lgfx::Panel_DSI* dpi=nullptr;
openpicalc::DisplayPages page_ring;
openpicalc::StatusPanelTrace status_panel;
void* buffers[3]={};
uint32_t refresh_epoch=0;
bool IRAM_ATTR refresh_done(esp_lcd_panel_handle_t,esp_lcd_dpi_panel_event_data_t*,void*) {
    __atomic_fetch_add(&refresh_epoch,1,__ATOMIC_RELAXED);
    return false;
}
uint32_t epoch() { return __atomic_load_n(&refresh_epoch,__ATOMIC_RELAXED); }
struct Rect { int x,y,w,h; };
struct PageState {
    SelectionTools tools=SelectionTools::hidden;
    std::optional<Editor::Edge> history_edge;
    bool initialized=false, enter_dimmed=false, angle_locked=false;
    bool undo_available=false, redo_available=false, approx_available=false;
    uint8_t modifiers=0;
    Session::Angle angle=Session::Angle::radians;
    bool current=false; // Same worksheet and keyboard as the last submitted frame.
    bool caret_on=false;
    Keyboard::Page keys=Keyboard::Page::numbers;
    std::vector<Rect> ink_bounds;
};
PageState pages[3];
Editor editor;
Worksheet sheet;
int scroll=0;
bool retained=false, dirty=true;
openpicalc::WorksheetRecovery recovery;
CaretBlink blink;
bool caret_in_view=false, submitted_caret_on=false;
unsigned frames=0, paints=0;
int64_t last_render_us=0;
int press_x=0, press_y=0, previous_x=0, previous_y=0;
enum class Drag { none, vertical, ignored, selection };
Drag drag=Drag::none;
Keyboard keys;
InputRouter router{editor,keys,toolbar,true};
openpicalc::tab5::EvaluationTask calculation;
Session::Angle saved_angle=Session::Angle::radians;
std::optional<openpicalc::SubmissionFeedback> progress;
int64_t digit_baseline=0;
Session::Angle display_angle() {
    return calculation.busy() ? saved_angle : Session::current().angle();
}
bool held=false, wait_release=false;
unsigned taps=0, draft_guards=0, history_guards=0;
openpicalc::tab5::TouchSampler sampler;
openpicalc::diagnostics::DigitTiming digits;
bool capturing=false, capture_ok=false;
void stop_sampling() {
    capturing=false;
    if (!sampler.active()) return;
    sampler.stop();
    // A contact spanning the reader handoff must not be dispatched twice.
    held=false;
    wait_release=true;
    drag=Drag::none;
}
constexpr uint32_t bg=0x101d27u, ink=0xedf3f1u, dim=0x9fb9beu, accent=0x73e5cfu;

void label(lgfx::LGFXBase& target,const char* text,int x,int y,float size,uint32_t color) {
    target.setTextSize(size);
    target.setTextColor(color);
    target.drawString(text,x,y);
}
// Two waves drawn directly, independent of font support for U+2248.
void draw_approx(int cx,int cy,int radius,uint32_t color) {
    const int wave=std::max(2,radius/4), half=radius/2;
    for (int offset:{-half,half}) {
        for (int stroke=0;stroke<(radius>=14 ? 3 : 2);++stroke) {
            int y=cy+offset+stroke-1;
            screen.drawLine(cx-radius,y,cx-half,y-wave,color);
            screen.drawLine(cx-half,y-wave,cx+half,y+wave,color);
            screen.drawLine(cx+half,y+wave,cx+radius,y,color);
        }
    }
}
void draw_times(int cx,int cy,int radius,uint32_t color) {
    for (int offset=-1;offset<=1;++offset) {
        screen.drawLine(cx-radius,cy-radius+offset,cx+radius,cy+radius+offset,color);
        screen.drawLine(cx-radius,cy+radius+offset,cx+radius,cy-radius+offset,color);
    }
}
// Keep the worksheet's hit boxes and caret advances independent of font bearings.
// GFX scans the whole face for its metrics, so do this just once per font.
struct MathFace {
    const lgfx::GFXfont& font;
    lgfx::FontMetrics metrics{};
    explicit MathFace(const lgfx::GFXfont& f) : font(f) { font.getDefaultMetric(&metrics); }
};
void draw_math_char(char ch,bool italic,int x,int y,int w,int h,uint32_t color) {
    if (ch=='+' || ch=='-' || ch=='=') {
        const int radius=h/4, thick=std::max(2,h/12);
        const int cx=x+w/2, cy=y+h/2, gap=ch=='=' ? h/8 : 0;
        screen.fillRect(cx-radius,cy-gap-thick/2,2*radius,thick,color);
        if (ch=='=') screen.fillRect(cx-radius,cy+gap-thick/2,2*radius,thick,color);
        if (ch=='+') screen.fillRect(cx-thick/2,cy-radius,thick,2*radius,color);
        return;
    }
    static MathFace upright(lgfx::fonts::FreeSerif24pt7b);
    static MathFace slanted(lgfx::fonts::FreeSerifItalic24pt7b);
    auto& face=italic ? slanted : upright;
    const auto code=static_cast<unsigned char>(ch);
    if (code<face.font.first || code>face.font.last) {
        char glyph[]={ch,0};
        label(screen,glyph,x,y,h/8.0f,color);
        return;
    }
    const auto& glyph=face.font.glyph[code-face.font.first];
    if (!glyph.width) return;
    lgfx::TextStyle style;
    style.fore_rgb888=style.back_rgb888=color; // transparent over selection or field fill
    // Both faces fit a common 46-pixel line with a baseline at three quarters.
    // Reserve a one-pixel gap before the caret at the penultimate column.
    const auto raster=openpicalc::tab5::math_raster(h,-face.metrics.y_offset,glyph.yOffset+glyph.height);
    style.size_y=raster.size_y();
    style.size_x=std::min(h/40.0f,float(w-3)/glyph.width);
    const int sx=int(style.size_x*65536);
    const int left=x+(w-((glyph.width*sx)>>16))/2-1-((glyph.xOffset*sx)>>16);
    int32_t filled=0;
    face.font.drawChar(&screen,left,y+raster.baseline,code,&style,&face.metrics,filled);
}
void draw_layout(const Layout& view,int x,int y,uint32_t color) {
    for (const auto& mark:view.marks) {
        int px=x+mark.x, py=y+mark.y;
        if (mark.kind==Mark::times)
            draw_times(px+mark.w/2,py+mark.h/2,mark.font_px/5,color);
        else if (mark.kind==Mark::dot)
            screen.fillCircle(px+mark.w/2,py+mark.h/2,std::max(2,mark.font_px/10),color);
        else if (mark.kind==Mark::line) screen.drawLine(px,py,px+mark.w,py+mark.h,color);
        else if (mark.kind==Mark::slot) screen.drawRect(px,py,mark.w,mark.h,dim);
        else draw_math_char(mark.character,mark.italic,px,py,mark.w,mark.h,color);
    }
}
void draw_plain(const SheetLine& line,int axis,uint32_t color) {
    std::string_view text=line.kind==RowKind::message ? std::string_view(editor.result)
        : line.kind==RowKind::progress ? editor.submission_message()
        : std::string_view(editor.history[line.index].answer);
    MathLetters letters(text);
    const int size=line.math.plain_size;
    for (const auto& row:line.math.rows) {
        if (axis+row.bottom<=view().bar()) continue;
        if (axis+row.top>=view().tabs_top()) break;
        int x=line.x+row.x, y=axis+row.top;
        for (int i=row.begin;i<row.end;) {
            const int end=plain_text::next(text,i);
            const int step=plain_text::advance(text,i,end,size,line.kind==RowKind::answer);
            if (end-i>1) {
                const int cy=y+size/2;
                screen.drawLine(x,cy,x+4,cy,color);
                screen.drawLine(x+4,cy,x+8,y+size-2,color);
                screen.drawLine(x+8,y+size-2,x+14,y+1,color);
                screen.drawFastHLine(x+14,y+1,step-14,color);
            } else if (text[i]=='*') screen.fillCircle(x+step/2,y+size/2,std::max(2,size/10),color);
            else if (line.kind==RowKind::answer)
                draw_math_char(text[i],letters.italic_at(i),x,y,step,size,color);
            else {
                char glyph[]={text[i],0};
                label(screen,glyph,x,y,size/8.0f,color);
            }
            x+=step;
            i=end;
        }
    }
}

constexpr uint32_t highlight=0x22685fu;
void highlight_marks(const SheetLine& line,int axis,int begin,int end) {
    for (const auto& mark:line.math.marks) {
        if (!mark.highlightable()) continue;
        if (line.kind==RowKind::draft ? mark.source<begin || mark.source>=end
                                      : !editor.history_selected(mark.source)) continue;
        const auto box=mark.highlight_bounds();
        screen.fillRect(line.x+box.x,axis+box.y,box.w,box.h,highlight);
    }
}

void highlight_history(const SheetLine& line,int axis) {
    const auto& range=*editor.selection;
    const auto& item=editor.history[range.index];
    const auto& text=range.answer ? item.answer : item.input;
    const bool whole=range.begin()==0 && range.end()==int(text.size());
    if (!line.math.rows.empty() && (whole || line.math.plain_size)) {
        for (const auto& row:line.math.rows) {
            if (axis+row.bottom<=view().bar()) continue;
            if (axis+row.top>=view().tabs_top()) break;
            int x=line.x+row.x, width=row.width;
            if (!whole) {
                int begin=std::max(row.begin,range.begin()), end=std::min(row.end,range.end());
                if (end<=begin) continue;
                const int left=plain_text::offset(text,row,begin,line.math.plain_size);
                x+=left;
                width=plain_text::offset(text,row,end,line.math.plain_size)-left;
            }
            screen.fillRoundRect(x-3,axis+row.top-2,width+6,row.bottom-row.top+4,4,highlight);
        }
        return;
    }
    if (whole) {
        screen.fillRoundRect(line.x-3,axis-line.math.above-2,line.math.width+6,
                             line.math.above+line.math.below+4,4,highlight);
        return;
    }
    highlight_marks(line,axis,range.begin(),range.end());
}

using openpicalc::tab5::LandscapeBackground;
constexpr uint32_t divider=0x31454du;
unsigned native_backgrounds=0;

bool paint_background(void* writable,int shift) {
    if (!retained || !dock.attached || recovery.missing() || editor.error) return false;
    const auto& cfg=dpi->config();
    if (screen.getRotation()!=3 || cfg.offset_rotation!=0 ||
        cfg.panel_width!=LandscapeBackground::stride || cfg.panel_height!=LandscapeBackground::rows ||
        screen.getColorDepth()!=lgfx::color_depth_t::rgb565_nonswapped) return false;
    static LandscapeBackground background;
    auto* colors=screen.getColorConverter();
    return background.paint(static_cast<uint16_t*>(writable),view(),sheet,shift,
                            colors->convert(bg),colors->convert(divider));
}

bool paint_worksheet(PageState& page,bool show_caret,void* writable) {
    bool in_view=false;
    const int w=screen.width(), h=view().paper_height(), top=view().bar();
    const int shift=top+(retained ? scroll : 0);
    screen.setClipRect(0,top,w,h);
    const bool native=paint_background(writable,shift);
    if (native) ++native_backgrounds;
    else if (!page.initialized) screen.fillRect(0,top,w,h,bg);
    else for (const auto& r:page.ink_bounds) screen.fillRect(r.x,r.y,r.w,r.h,bg);
    page.ink_bounds.clear();
    if (recovery.missing()) {
        // Keep the save warning even if laying out the draft also failed.
        const char* warning=editor.error && editor.result==Editor::unsaved_notice
                            ? Editor::unsaved_notice : "Out of memory";
        label(screen,warning,24,top+30,3,0xffaa88u);
        label(screen,"Tap here to redraw",24,top+78,3,ink);
        screen.clearClipRect();
        return false;
    }
    for (const auto& line : sheet.lines) {
        if (line.bottom+shift+2<top || line.top+shift>=top+h) continue;
        const int axis=line.axis+shift;
        bool latest=editor.latest_large && line.index+1==editor.history.size();
        uint32_t color=latest || line.kind==RowKind::draft ? ink : dim;
        if (line.kind==RowKind::answer) {
            color=latest ? accent : 0xa3cfc6u;
            int y=line.bottom+shift+2;
            constexpr int inset=LandscapeBackground::inset;
            // A later ordinary repaint of this same page must erase these too.
            page.ink_bounds.push_back({inset,y,w-2*inset,1});
            if (!native) screen.drawFastHLine(inset,y,w-2*inset,divider);
        }
        if (line.kind==RowKind::message) color=0xffaa88u;
        if (line.kind==RowKind::progress) color=editor.busy() ? accent : 0xffaa88u;
        if (line.selected(editor)) {
            highlight_history(line,axis);
            color=ink;
        }
        if (line.approx_width) {
            const int half=line.approx_width/2;
            draw_approx(line.approx_left()+half,axis,half-4,color);
        }
        // Clear the marker as well when reusing a page for a different answer.
        page.ink_bounds.push_back({line.x-3-line.approx_width,line.top+shift,
                                   line.math.width+8+line.approx_width,line.bottom-line.top});
        if (line.kind==RowKind::draft) {
            if (const auto& range=editor.draft_selection)
                highlight_marks(line,axis,range->begin(),range->end());
            else if (const auto* field=line.math.field_at(editor.cursor); field && field->width>0)
                screen.fillRoundRect(line.x+field->x-2,axis+field->axis-field->above-1,
                                     field->width+4,field->above+field->below+2,3,0x25453fu);
        }
        if (line.math.plain_size) {
            draw_plain(line,axis,color);
            if (line.kind==RowKind::message) {
                // The message is drawn first. A tall draft can scroll down to show its caret.
                const int remaining=line.top+shift-top;
                if (remaining<=0) break;
                screen.setClipRect(0,top,w,remaining);
            }
        } else if (line.kind!=RowKind::draft || !editor.input.empty())
            draw_layout(line.math,line.x,axis,color);
        if (line.kind==RowKind::draft && !editor.selection && !editor.draft_selection) {
            auto caret=line.math.caret(editor.cursor);
            int x=line.x+caret.x-2, y=axis+caret.y-caret.height/2;
            in_view=x>=0 && x<w && y<top+h && y+caret.height>top;
            if (show_caret && in_view) screen.drawFastVLine(x,y,caret.height,accent);
        }
    }
    screen.clearClipRect();
    return in_view;
}
void worksheet() {
    const int h=view().paper_height();
    if (editor.selection) {
        sheet=vertical_sheet(editor,screen.width(),h);
        retained=true;
        scroll=sheet.reveal_selection(editor,h,scroll);
    } else {
        sheet=compose(editor,screen.width(),h);
        retained=false;
        scroll=sheet.scroll;
    }
    if (recovery.missing()) {
        // Clear the fixed warning on all three pages on their next use.
        for (auto& page:pages) page.initialized=false;
    }
    recovery.rebuilt();
    dirty=true;
}
void slide(int dy) {
    if (!dy) return;
    if (!retained) {
        sheet=vertical_sheet(editor,screen.width(),view().paper_height());
        retained=true;
    }
    int next=std::clamp(scroll+dy,0,sheet.scroll_limit);
    dirty |= next!=scroll;
    scroll=next;
}
constexpr uint32_t disabled_fill=0x304856u, disabled_ink=0x859da8u;
// Both keyboard pages and the catalog use a radical independent of font support.
void draw_root_sign(int x,int cy,uint32_t color) {
    screen.fillRect(x,cy-1,6,3,color);
    for (int dx=-1;dx<=1;++dx) {
        screen.drawLine(x+5+dx,cy,x+10+dx,cy+13,color);
        screen.drawLine(x+10+dx,cy+13,x+17+dx,cy-14,color);
    }
    screen.fillRect(x+17,cy-15,24,3,color);
}
void draw_key(int row,int col,bool dim_enter) {
    const char* key=keys.label(row,col);
    if (!*key) return;
    auto box=view().key(row,col,keys.columns());
    int x=box.x+3, y=box.y+3, kw=box.w-6, kh=box.h-6;
    const bool enter=std::strcmp(key,"Enter")==0;
    const uint32_t fill=enter ? (dim_enter ? disabled_fill : accent) : 0x273d49u;
    screen.fillRoundRect(x,y,kw,kh,8,fill);
    int cx=x+kw/2, cy=y+kh/2;
    if (keys.page()==Keyboard::Page::numbers && std::strcmp(key,"x")==0) {
        // Keep the shortcut distinct from multiplication. ABC uses its regular x.
        static constexpr uint8_t glyph[]={
            0xf0,0x01,0x00, 0xf8,0x03,0x7c,
            0xfc,0x07,0xfe, 0x3e,0x07,0xff,
            0x1e,0x8f,0x07, 0x0f,0xcf,0x03,
            0x0f,0xee,0x01, 0x06,0xfe,0x00,
            0x00,0x7e,0x00, 0x00,0x3c,0x00,
            0x00,0x3c,0x00, 0x00,0x3e,0x00,
            0x00,0x3e,0x00, 0x00,0x7f,0x00,
            0x80,0x7f,0x60, 0xc0,0x73,0xf0,
            0xe0,0xf1,0xf0, 0xf0,0xf0,0x78,
            0x7f,0xe0,0x3f, 0x3f,0xe0,0x3f,
            0x1e,0xc0,0x1f, 0x00,0x80,0x07
        };
        screen.drawXBitmap(cx-12,cy-11,glyph,24,22,ink);
        return;
    }
    if (std::strcmp(key,"*")==0) {
        draw_times(cx,cy,9,ink);
        return;
    }
    if (std::strcmp(key,"sqrt")==0) {
        draw_root_sign(cx-20,cy,ink);
        return;
    }
    if (std::strcmp(key,"Power")==0) {
        label(screen,"x",cx-15,cy-8,3,ink);
        screen.drawRect(cx+3,cy-15,13,13,ink);
        return;
    }
    if (std::strcmp(key,"Left")==0 || std::strcmp(key,"Right")==0) {
        int direction=key[0]=='R' ? 1 : -1;
        screen.drawFastHLine(cx-14,cy,29,ink);
        for (int dy : {-8,8}) screen.drawLine(cx+direction*14,cy,cx+direction*6,cy+dy,ink);
        return;
    }
    int size=std::strlen(key)>4 ? 2 : 3;
    const uint32_t color=enter ? (dim_enter ? disabled_ink : bg) : ink;
    label(screen,key,x+(kw-int(std::strlen(key))*6*size)/2,y+(kh-8*size)/2,size,color);
}
void draw_tabs(bool adjusting) {
    const auto layout=view();
    screen.fillRect(0,layout.tabs_top(),layout.width,layout.keys_top()-layout.tabs_top(),bg);
    if (adjusting) {
        for (int i=0;i<Workspace::selection_keys;++i) {
            const auto b=layout.selection_key(i);
            const int cx=b.x+b.w/2, cy=b.y+b.h/2;
            const auto key=Workspace::selection_strip[i];
            screen.fillRoundRect(b.x+3,b.y+3,b.w-6,b.h-6,8,key.step ? 0x22534fu : 0x344f60u);
            if (!key.step) {
                label(screen,"All",cx-27,cy-12,3,ink);
                continue;
            }
            const bool start=key.edge==Editor::Edge::start;
            const int dir=key.step, arrow=cx+dir*42, text=cx-dir*18;
            label(screen,start ? "Start" : "End",text-(start ? 30 : 18),cy-8,2,ink);
            for (int dy=-1;dy<=1;++dy) {
                screen.drawFastHLine(arrow-13,cy+dy,27,accent);
                for (int h:{-8,8})
                    screen.drawLine(arrow+dir*13,cy+dy,arrow+dir*5,cy+h+dy,accent);
            }
        }
        return;
    }
    for (int i=0;i<Keyboard::tab_count;++i) {
        const auto b=layout.tab(i);
        const bool active=int(keys.page())==i;
        screen.fillRoundRect(b.x+3,b.y+3,b.w-6,b.h-6,8,active ? accent : 0x344f60u);
        const int cx=b.x+b.w/2, cy=b.y+b.h/2;
        if (i<3) {
            const char* name=Keyboard::tab_label(i);
            label(screen,name,cx-int(std::strlen(name))*9,cy-12,3,active ? bg : ink);
        } else {
            const int dir=i==3 ? 1 : -1;
            const auto color=(i==3 ? editor.can_undo() : editor.can_redo()) ? ink : 0x758990u;
            for (int dy=-1;dy<=1;++dy) {
                int y=cy-7+dy;
                screen.drawLine(cx-dir*12,y,cx+dir*8,y,color);
                screen.drawLine(cx-dir*12,y,cx-dir*4,y-8,color);
                screen.drawLine(cx-dir*12,y,cx-dir*4,y+8,color);
                screen.drawLine(cx+dir*8,y,cx+dir*14,y+6,color);
                screen.drawLine(cx+dir*14,y+6,cx+dir*14,y+12,color);
                screen.drawLine(cx+dir*14,y+12,cx+dir*8,y+18,color);
                screen.drawLine(cx+dir*8,y+18,cx-dir*3,y+18,color);
            }
        }
    }
}
const char* unit_name(Session::Angle angle) {
    return angle==Session::Angle::radians ? "RAD" : angle==Session::Angle::degrees ? "DEG" : "GRD";
}
void draw_bar(Session::Angle unit,bool approx_available,bool angle_locked,SelectionTools tools,
              std::optional<Editor::Edge> edge) {
    int h=view().bar(), cy=h/2, w=screen.width();
    screen.fillRect(0,0,w,h,0x243b48u);
    screen.fillRect(0,0,72,h,0x12232du);
    screen.fillRect(0,h-3,72,3,accent);
    screen.drawRoundRect(24,cy-15,24,30,4,accent);
    screen.drawRect(28,cy-11,16,7,accent);
    for (int x:{29,35,41}) for (int y:{cy,cy+6}) screen.fillRect(x,y,3,3,accent);
    label(screen,"Scratchpad",86,cy-12,3,ink);
    screen.fillTriangle(281,cy-4,297,cy-4,289,cy+4,dim);
    int x=328;
    const char* names[]={"Sym","Aa","Ctrl","Alt"};
    for (int i=0;i<4;++i) if (dock.modifiers & (1u<<i)) {
        label(screen,names[i],x,cy-8,2,accent);
        x+=int(std::strlen(names[i]))*12+12;
    }
    if (edge) {
        const bool start=*edge==Editor::Edge::start;
        label(screen,start ? "Moving Start" : "Moving End",560,cy-8,2,accent);
        label(screen,start ? "Ctrl+Tab > End" : "Ctrl+Tab > Start",736,cy-8,2,dim);
    }
    if (tools!=SelectionTools::hidden) {
        const auto b=view().select_button();
        const bool active=tools==SelectionTools::open;
        screen.fillRoundRect(b.x+3,b.y+5,b.w-6,b.h-10,8,active ? accent : 0x22534fu);
        label(screen,active ? "Close" : "Select",b.x+b.w/2-(active ? 30 : 36),cy-8,2,active ? bg : accent);
    }
    const auto button=view().approximate_button();
    screen.fillRoundRect(button.x+3,button.y+5,button.w-6,button.h-10,8,
                         approx_available ? accent : disabled_fill);
    draw_approx(button.x+button.w/2,cy,17,approx_available ? bg : disabled_ink);
    const auto angle=view().angle_button();
    const auto status=view().status_button();
    label(screen,unit_name(unit),angle.x+(angle.w-54)/2,cy-12,3,angle_locked ? disabled_ink : ink);
    const int cx=status.x+status.w/2;
    // Keep the status shortcut distinct from the angle toggle, even during evaluation.
    screen.fillRect(status.x,cy-16,2,32,0x466572u);
    screen.fillCircle(cx,cy,19,accent);
    screen.fillCircle(cx,cy-9,3,bg);
    screen.fillRect(cx-2,cy-2,5,13,bg);
}
void draw_panel(Session::Angle unit,bool angle_locked) {
    for (int i=0;i<toolbar.count();++i) {
        const auto box=toolbar.row_bounds(view(),i);
        if (toolbar.panel==Toolbar::Panel::catalog && (i==0 || i==toolbar.count()-1)) {
            const auto* cells=i==0 ? Toolbar::groups : Toolbar::footer;
            const int count=i==0 ? std::size(Toolbar::groups) : std::size(Toolbar::footer);
            for (int col=0;col<count;++col) {
                const auto cell=toolbar.cell(view(),i,col);
                const bool current=i==0 && col==int(toolbar.group);
                const char* caption=cells[col].title;
                char number[32];
                if (!*caption) {
                    std::snprintf(number,sizeof(number),"%d / %d",toolbar.page+1,toolbar.pages());
                    caption=number;
                }
                screen.fillRect(cell.x,cell.y,cell.w,cell.h,current ? accent : 0x172f3bu);
                label(screen,caption,cell.x+(cell.w-int(std::strlen(caption))*18)/2,
                      cell.y+23,3,current ? bg : ink);
            }
            continue;
        }
        const auto entry=toolbar.item(i);
        std::string_view action=entry.action;
        const bool locked=action=="Angle" && angle_locked;
        bool disabled=locked || (action=="Undo" && !editor.can_undo()) ||
                      (action=="Redo" && !editor.can_redo());
        screen.fillRect(box.x,box.y,box.w,box.h,i==toolbar.focus ? 0x325764u : 0x243b48u);
        screen.drawFastHLine(box.x,box.y+box.h-1,box.w,0x466572u);
        if (action=="sqrt") {
            draw_root_sign(box.x+18,box.y+box.h/2,ink);
            label(screen,"x",box.x+39,box.y+22,3,ink);
            continue;
        }
        label(screen,locked ? "Angle (busy)" : entry.title,box.x+18,box.y+22,3,disabled ? dim : ink);
        if (toolbar.panel==Toolbar::Panel::status && i<3) {
            const char* detail=i==0 ? unit_name(unit) : i==1 ? (dock.attached ? "A164" : "Touch") : voltage;
            label(screen,detail,box.x+box.w-int(std::strlen(detail))*18-18,box.y+22,3,locked ? dim : accent);
        }
    }
}
bool present(const Session::Angle* snapshot=nullptr) {
    const int64_t start=esp_timer_get_time();
    const bool show_caret=!toolbar.open() && blink.visible(start);
    if (!dirty && (!caret_in_view || submitted_caret_on==show_caret)) return false;
    int preferred=-1;
    if (!dirty) {
        for (int i=0;i<3;++i)
            if (pages[i].current && pages[i].caret_on==show_caret) { preferred=i; break; }
    }
    int index=page_ring.writable(epoch(),preferred);
    if (index<0) return false;
    auto& page=pages[index];
    auto blocked=progress ? progress->disabled(view(),keys) : openpicalc::BusyKeys{};
    const auto tools=recovery.missing() ? SelectionTools::hidden : router.selection_tools(view());
    blocked.selection_strip=tools==SelectionTools::open;
    blocked.landscape=dock.attached;
    bool in_view=caret_in_view;
    if (dirty || !page.current || page.caret_on!=show_caret) {
        page.current=false;
        page.ink_bounds.reserve(sheet.lines.size()*2);
        dpi->setDrawBuffer(buffers[index]);
        in_view=paint_worksheet(page,show_caret,buffers[index]);
        // Reading the live angle also enters Giac. The worker owns Session
        // exclusively from job launch until the completion signal.
        const auto unit=snapshot ? *snapshot : display_angle();
        const bool enabled=!toolbar.open() && !recovery.missing() && editor.can_approximate();
        const auto edge=dock.attached && !toolbar.open() && !recovery.missing()
                        ? editor.history_edge() : std::nullopt;
        if (!page.initialized || page.modifiers!=dock.modifiers || page.angle!=unit ||
            page.approx_available!=enabled || page.angle_locked!=blocked.angle_locked ||
            page.tools!=tools || page.history_edge!=edge)
            draw_bar(unit,enabled,blocked.angle_locked,tools,edge);
        page.history_edge=edge;
        page.angle_locked=blocked.angle_locked;
        page.approx_available=enabled;
        page.angle=unit;
        page.modifiers=dock.modifiers;
        if (!dock.attached) {
            bool refresh=!page.initialized || page.keys!=keys.page();
            if (refresh || (page.tools==SelectionTools::open)!=blocked.selection_strip ||
                page.undo_available!=editor.can_undo() || page.redo_available!=editor.can_redo())
                draw_tabs(blocked.selection_strip);
            const bool dim_enter=progress && progress->dim_enter();
            if (refresh)
                screen.fillRect(0,view().keys_top(),screen.width(),screen.height()-view().keys_top(),bg);
            if (refresh || page.enter_dimmed!=dim_enter) {
                for (int r=0;r<Keyboard::rows;++r)
                    for (int c=0;c<keys.columns();++c)
                        if (refresh || std::strcmp(keys.label(r,c),"Enter")==0)
                            draw_key(r,c,dim_enter);
                page.enter_dimmed=dim_enter;
            }
        }
        if (toolbar.open()) {
            draw_panel(unit,blocked.angle_locked);
            in_view=false;
            const auto b=toolbar.row_bounds(view(),0);
            page.ink_bounds.push_back({b.x,b.y,b.w,b.h*toolbar.count()});
        }
        ++paints;
    }
    // draw_bitmap on an IDF-owned page writes back its cache and selects it
    // for the next display DMA frame. Rotation stays in M5GFX drawing code.
    const auto& cfg=dpi->config();
    auto error=esp_lcd_panel_draw_bitmap(dpi->dpiHandle(),0,0,cfg.panel_width,cfg.panel_height,buffers[index]);
    if (error!=ESP_OK) {
        page.initialized=false;
        page.current=false;
        digits.invalidate();
        // The worker trial sends one error after the session handoff.
        if (!snapshot) printf("ERROR DPI page submit %s\n",esp_err_to_name(error));
        return false;
    }
    // Timestamp the successful driver handoff, not a physical scanout.
    if (dirty) digits.submitted();
    const uint32_t submitted_at=epoch();
    page_ring.submit(index,submitted_at,blocked);
    status_panel.submitted(toolbar,blocked.angle_locked);
    recovery.submitted(submitted_at);
    // Both blink phases belong to one scene. An edit or a slide invalidates the previous pair.
    if (dirty) for (auto& old:pages) old.current=false;
    page.current=true;
    page.caret_on=show_caret;
    submitted_caret_on=show_caret;
    caret_in_view=in_view;
    page.initialized=true;
    page.keys=keys.page();
    page.tools=tools;
    page.undo_available=editor.can_undo();
    page.redo_available=editor.can_redo();
    last_render_us=esp_timer_get_time()-start;
    ++frames;
    dirty=false;
    return true;
}
}
bool touch_begin() {
    m5gfx::detect_config_t cfg;
    cfg.fixed_board=lgfx::board_M5Tab5;
    screen.setDetectConfig(cfg);
    if (!screen.init()) return false;
    screen.setRotation(0);
    // A164 uses the external bus. Touch and power keep their internal I2C port.
    keyboard_bus.ready=lgfx::i2c::init(0,0,1).has_value();
    if (!keyboard_bus.ready) puts("A164 bus unavailable, continuing in touch mode");
    screen.setBrightness(160);
    screen.setFont(&lgfx::fonts::Font0);
    screen.setTextDatum(lgfx::textdatum_t::top_left);
    dpi=dynamic_cast<lgfx::Panel_DSI*>(screen.panel());
    if (!dpi || esp_lcd_dpi_panel_get_frame_buffer(dpi->dpiHandle(),3,&buffers[0],&buffers[1],&buffers[2])!=ESP_OK) {
        puts("ERROR DPI framebuffers unavailable");
        return false;
    }
    esp_lcd_dpi_panel_event_callbacks_t callbacks{};
    callbacks.on_refresh_done=refresh_done;
    if (esp_lcd_dpi_panel_register_event_callbacks(dpi->dpiHandle(),&callbacks,nullptr)!=ESP_OK) return false;
    screen.setAutoDisplay(false);
    worksheet();
    blink.restart(esp_timer_get_time());
    if (!present()) return false;
    printf("OpenPiCalc M2 display %dx%d\n",int(screen.width()),int(screen.height()));
    return true;
}
void touch_status(bool ready) {
    if (!ready) { puts("M2 display unavailable"); return; }
    // A transient marker for this run, independent of the board's identity.
    static const unsigned boot_tag=esp_random();
    printf("M2 %dx%d touch=%s taps=%u page=[%s] input=[%s] result=[%s] history=%u latest=%s pages=3 refresh=%u frames=%u scroll=%d pan=0 "
           "cursor=%d draft_anchor=%d dock_pending=%d draft_guards=%u history_guards=%u "
           "boot_tag=%08x uptime_ms=%lld reset_reason=%d render_us=%lld caret=%s paints=%u "
           "calc_busy=%d status_panel=%s status_busy_count=%u keyboard=%s angle=%s digit_timing=1 delivery=1 sampling=1 history_setup=1 timing=1\n",int(screen.width()),
           int(screen.height()),screen.touch() ? "attached" : "missing",taps,
           Keyboard::tab_label(keys.page()),
           editor.input.c_str(),editor.result.c_str(),unsigned(editor.history.size()),
           editor.latest_large ? "large" : "compact",unsigned(epoch()),frames,scroll,
           editor.cursor,editor.draft_selection ? editor.draft_selection->anchor : -1,
           int(dock.disconnect_pending()),draft_guards,history_guards,
           boot_tag,static_cast<long long>(esp_timer_get_time()/1000),int(esp_reset_reason()),
           static_cast<long long>(last_render_us),
           caret_in_view ? (submitted_caret_on ? "on" : "off") : "hidden",paints,
           int(calculation.busy()),status_panel.state(),status_panel.busy_visits(),
           dock.attached ? "A164" : "touch",unit_name(display_angle()));
}
bool touch_evaluating() { return calculation.busy(); }

static void apply_update(InputUpdate update) {
    if (update==InputUpdate::submit_exact || update==InputUpdate::submit_approx) {
        if (calculation.busy()) return;
        saved_angle=Session::current().angle();
        const bool approximate=update==InputUpdate::submit_approx;
        if (auto expression=editor.begin_submission(approximate)) {
            if (!calculation.start(std::move(*expression),approximate)) {
                // Task creation failed before any evaluation took place.
                editor.finish_submission(openpicalc::Result::no_memory());
            } else {
                // Suppress a brief status flash on short requests. The first
                // edit of the new draft can still be painted immediately.
                progress.emplace(esp_timer_get_time());
            }
        }
        update=InputUpdate::relayout;
    } else if (progress && update!=InputUpdate::none) progress->edited();
    if (update==InputUpdate::read_status) {
        stop_sampling(); // Voltage and the touch controller share I2C1.
        read_voltage();
    }
    if (update==InputUpdate::reveal_edge) {
        // slide(0) keeps the visible-only layout. Build the retained sheet
        // only when a clipped endpoint actually needs a scroll.
        slide(sheet.history_focus_delta(editor,view().paper_height(),retained ? scroll : 0));
    }
    if (update==InputUpdate::relayout) worksheet();
    else if (update!=InputUpdate::none) dirty=true;
}
namespace {
using openpicalc::diagnostics::ResponseProbe;
using openpicalc::diagnostics::timing_cases;
using Source=ResponseProbe::Source;
ResponseProbe probe;
int timing_index=-1;
Worksheet saved_sheet;

void end_trial() {
    if (timing_index<0 || calculation.busy()) return;
    timing_index=-1;
    // Only an empty, idle worksheet can accept a fixture.
    editor.history.clear();
    editor.reset_draft();
    sheet=std::move(saved_sheet);
    retained=false;
    scroll=0;
    dirty=true;
    wait_release=true;
}

// Arm only around a blocking evaluation. In particular a paper drag or a
// hidden selection must never turn into edits when the foreground resumes.
void begin_capture() {
    if (capturing || timing_index>=0 || wait_release || recovery.pending() ||
        recovery.missing() || !openpicalc::tab5::numeric_draft(router,view()) ||
        (held && view().paper().contains(press_x,press_y))) return;
    capturing=sampler.observing() || sampler.start(screen.touch(),held,false,digits.recording());
    capture_ok=capturing;
    if (!capturing) digits.invalidate();
}

void handle_press(int x,int y,bool simulate,uint32_t sampled_frame,int64_t sampled=0) {
    const auto key=toolbar.open() || y<view().bar() ? toolbar.hit(view(),x,y) : keys.hit(view(),x,y);
    const bool submit=!simulate && ((!editor.input.empty() && key=="Enter") ||
        (key=="Approx" && editor.can_approximate()));
    const bool measure=digits.recording() && !simulate &&
        openpicalc::tab5::numeric_draft(router,view()) &&
        openpicalc::tab5::digit_key(key);
    // Submission may start a second draft, but cannot replace an unshown edit.
    if (digits.recording() && !measure && (!submit || digits.pending())) digits.invalidate();
    if (!simulate && !recovery.missing() &&
        (page_ring.blocks_command(sampled_frame,toolbar,key) ||
         (!toolbar.open() && page_ring.blocks_touch(sampled_frame,x,y)) ||
         (y>=view().tabs_top() && y<view().keys_top() &&
          page_ring.strip_changing(sampled_frame,router.selection_tools(view())==SelectionTools::open)))) {
        // Consume the entire contact, even if a ready frame arrives mid-press.
        wait_release=true;
        return;
    }
    const bool timed=probe.waiting() && !toolbar.open() && !recovery.missing() &&
                     !editor.input.empty() && !editor.selection && key=="Enter";
    if (timed) probe.begin(simulate ? Source::sim : Source::touch,esp_timer_get_time(),epoch());
    auto press=[&] { return router.touch_down(view(),x,y,recovery.missing()); };
    const auto response=measure ? digits.dispatch(sampled,false,press) : press();
    wait_release=response.wait_release;
    apply_update(response.update);
    if (editor.error) digits.invalidate();
    if (measure) digits.layout_done();
    if (timed && !calculation.busy()) {
        probe.dispatched(esp_timer_get_time(),!editor.error && editor.input.empty());
        probe.laid_out(esp_timer_get_time());
    }
}
}

void touch_serial_start() {
    if (probe.waiting() && timing_index<0)
        probe.begin(Source::serial,esp_timer_get_time(),epoch());
    begin_capture();
}
void touch_serial_done(bool ok) {
    if (capturing && !ok) capture_ok=false;
    if (!ok) digits.invalidate();
    if (probe.active && probe.source==Source::serial)
        probe.serial_done(esp_timer_get_time(),epoch(),ok);
}

static void poll_keyboard() {
    if (!keyboard_bus.ready) return;
    const auto now=esp_timer_get_time();
    const uint32_t sampled_frame=epoch();
    const bool attached=dock.attached;
    const uint8_t mods=dock.modifiers;
    static openpicalc::KeyboardQueue queue;
    auto depth=[&](uint8_t count) { queue.observe(count,editor.busy(),page_ring,sampled_frame); };
    dock.poll_packets(now,keyboard_bus,depth,[&](const std::string& key) {
        const bool blocked=queue.blocks(toolbar,key);
        if (key.empty()) return;
        digits.invalidate();
        if (held) wait_release=true;
        if (recovery.pending() || (!recovery.missing() && blocked)) return;
        apply_update(router.dispatch(key,dock.attached,recovery.missing()));
        if (editor.busy()) queue.submitted();
        blink.restart(esp_timer_get_time());
    });
    dirty|=mods!=dock.modifiers;
    if (attached==dock.attached) return;
    if (!dock.attached) queue={};
    digits.invalidate();
    stop_sampling();
    if (probe.active) probe={};

    // Keep the DMA retirement schedule. Only invalidate the contents of each page.
    screen.setRotation(dock.attached ? 3 : 0);
    screen.clearClipRect();
    for (auto& page:pages) page=PageState{};
    toolbar={};
    router.adjusting=false;
    dirty=true;
    wait_release=true;
    held=false;
    drag=Drag::none;
    worksheet();
    blink.restart(now);
    printf("INPUT keyboard=%s screen=%dx%d\n",dock.attached ? "A164" : "touch",
           int(screen.width()),int(screen.height()));
}
static void finish_capture(const openpicalc::tab5::TouchSampler::Batch& batch,bool down) {
    capturing=false;
    // A contact still held at handoff must not be pressed again. Invalidate
    // the whole batch on a failed calculation, overflow or changed context.
    if (!down) { held=false; wait_release=false; }
    if (!batch.size && !batch.lost) return;
    held=false;
    wait_release=down;
    drag=Drag::none;
    if (!capture_ok || recovery.pending() || recovery.missing()) {
        digits.invalidate();
        return;
    }
    auto convert=[](auto raw) {
        lgfx::touch_point_t point{};
        point.x=raw.x;
        point.y=raw.y;
        screen.convertRawXY(&point,1);
        return point;
    };
    if (!openpicalc::tab5::deliver_digits(router,view(),batch,convert,
                                          digits.recording() ? &digits : nullptr)) {
        digits.invalidate();
        return;
    }
    taps+=batch.size;
    if (down) {
        // Keep the last digit held across consecutive serial evaluations.
        const auto last=convert(batch.presses[batch.size-1]);
        previous_x=press_x=last.x;
        previous_y=press_y=last.y;
        held=true;
        wait_release=false;
    }
    if (probe.needs_frame()) probe={};
    apply_update(InputUpdate::relayout);
    digits.layout_done();
}

static void poll_input() {
    // A refresh interrupt can retire the grey frame during the touch read.
    const uint32_t sampled_frame=epoch();
    int x=0,y=0;
    if (probe.active) probe.scan(esp_timer_get_time());
    bool down;
    int64_t sampled=0;
    if (sampler.active()) {
        lgfx::touch_point_t point{};
        openpicalc::tab5::TouchSampler::Batch batch;
        down=sampler.take(point,batch).down;
        if (capturing) {
            finish_capture(batch,down);
            return;
        }
        if (down) {
            screen.convertRawXY(&point,1);
            x=point.x;
            y=point.y;
        }
    } else {
        down=screen.getTouch(&x,&y)>0;
        if (down && digits.recording()) sampled=esp_timer_get_time();
    }
    if (timing_index>=0) {
        if (down) { probe={}; end_trial(); return; }
        if (probe.waiting()) {
            const auto target=view().key(5,4,keys.columns());
            handle_press(target.x+target.w/2,target.y+target.h/2,true,sampled_frame);
        }
        return;
    }
    // A grip can look like a tap or a drag before the third failed dock
    // poll changes the layout. Guard the release of an existing press too.
    const bool protect_selection=dock.disconnect_pending() && (held || down) &&
        openpicalc::guard_worksheet_press(view(),editor,toolbar,held ? press_x : x,held ? press_y : y);
    if (protect_selection && !wait_release) {
        if (editor.selection) ++history_guards;
        else ++draft_guards;
    }
    if (protect_selection || recovery.pending() ||
        (down && page_ring.orientation_changing(sampled_frame,dock.attached)))
        wait_release=true;
    if (wait_release) {
        if (!down) { wait_release=false; held=false; }
        return;
    }
    bool pressed=down && !held, released=!down && held;
    held=down;
    if (pressed) {
        ++taps;
        previous_x=press_x=x;
        previous_y=press_y=y;
        drag=Drag::none;
        // A different input before a queued frame invalidates the measurement.
        if (probe.needs_frame()) probe={};
        handle_press(x,y,false,sampled_frame,sampled);
        return;
    }
    if (recovery.missing() || !view().paper().contains(press_x,press_y)) return;
    const int shift=view().bar()+(retained ? scroll : 0);
    if (down) {
        int dx=x-press_x, dy=y-press_y;
        if (drag==Drag::none && std::max(std::abs(dx),std::abs(dy))>=8) {
            drag=Drag::vertical;
            if (std::abs(dx)>std::abs(dy)) {
                auto origin=sheet.row_at(press_x,press_y-shift);
                const bool draft=origin && origin->kind==RowKind::draft && !editor.selection;
                drag=draft || (origin && origin->selected(editor)) ? Drag::selection : Drag::ignored;
            }
        }
        if (drag!=Drag::none && (x!=previous_x || y!=previous_y)) {
            if (drag==Drag::selection) {
                if (auto origin=sheet.row_at(press_x,press_y-shift))
                    dirty |= origin->select_range(editor,press_x,press_y-shift,x,y-shift);
            } else {
                const int before=scroll;
                if (drag==Drag::vertical) slide(y-previous_y);
                if (editor.selection || editor.draft_selection) {
                    // slide() may replace the visible rows with the full worksheet.
                    const int origin_y=press_y-view().bar()-(retained ? scroll : 0);
                    apply_update(router.drag_paper(view(),sheet,press_x,origin_y,scroll-before));
                }
            }
            previous_x=x;
            previous_y=y;
        }
    } else if (released && drag==Drag::none) {
        apply_update(router.tap(sheet,press_x,press_y-shift));
    }
}
static void finish_evaluation() {
    openpicalc::Result value{};
    if (!calculation.take(value,0)) return;
    // Never repeat a completed expression, even if layout needs a retry.
    const bool ok=value.ok;
    editor.finish_submission(std::move(value));
    progress.reset();
    page_ring.replace_worksheet(view().paper());
    if (!ok || editor.error) digits.invalidate();
    if (probe.needs_frame()) probe.dispatched(esp_timer_get_time(),ok && !editor.error);
    if (held && view().paper().contains(press_x,press_y)) wait_release=true;
    worksheet();
    if (probe.needs_frame()) probe.laid_out(esp_timer_get_time());
    blink.restart(esp_timer_get_time());
}

void touch_poll() {
    try {
        digits.expire();
        if (sampler.expired()) stop_sampling();
        if (recovery.pending()) recovery.refresh(epoch());
        if (timing_index<0) poll_keyboard();
        const bool was_held=held;
        const auto before=taps;
        poll_input();
        if (held || was_held || before!=taps) blink.restart(esp_timer_get_time());
        finish_evaluation();
        if (progress && progress->reveal(esp_timer_get_time())) dirty=true;
        if ((!progress || !progress->defer_frame()) &&
            present() && !calculation.busy() && probe.needs_frame())
            probe.submitted(esp_timer_get_time(),epoch(),last_render_us);
        if (timing_index>=0 && !probe.active && !calculation.busy()) {
            const auto answer=timing_cases[timing_index].answer;
            probe.ok=probe.ok && editor.history.size()==1 &&
                     (answer ? editor.result==answer :
                      editor.result.size()==151 && editor.result[0]=='1' &&
                      editor.result.find_first_not_of('0',1)==std::string::npos);
            end_trial();
        }
    } catch (const std::bad_alloc&) {
        digits.invalidate();
        stop_sampling();
        probe={};
        end_trial();
        screen.clearClipRect();
        // Old line indices may no longer refer to the same history rows.
        // Release disposable layout data, keeping the editor and DMA schedule.
        sheet=Worksheet{};
        for (auto& page:pages) page=PageState{};
        retained=false;
        scroll=0;
        toolbar={};
        drag=Drag::none;
        wait_release=wait_release || held;
        dirty=true;
        if (!recovery.missing()) puts("ERROR worksheet out of memory");
        recovery.fail();
    }
}

void touch_scroll_test(bool ready) {
    if (!ready) { puts("ERROR display unavailable"); return; }
    // Display-only fixture: exercise the normal rendering path and preserve the user's session.
    Editor fixture;
    Worksheet trial;
    int64_t layout_us=0;
    try {
        for (size_t i=0;i<Editor::history_limit/2;++i) {
            fixture.history.push_back({"factor(x^2-1)","(x-1)*(x+1)"});
            fixture.history.push_back({"1/3+1/6","1/2"});
        }
        const auto start=esp_timer_get_time();
        trial=vertical_sheet(fixture,screen.width(),view().paper_height());
        layout_us=esp_timer_get_time()-start;
    } catch (const std::bad_alloc&) { puts("ERROR benchmark allocation"); return; }
    std::swap(editor,fixture);
    std::swap(sheet,trial);
    const int saved_scroll=scroll;
    const bool saved_retained=retained;
    retained=true;
    int count=0;
    int64_t sum=0, peak=0, started=0;
    unsigned baseline=0;
    const int64_t deadline=esp_timer_get_time()+5000000;
    try {
        while (count<51 && esp_timer_get_time()<deadline) {
            scroll=(count*17)%std::max(1,sheet.scroll_limit);
            dirty=true;
            if (present()) {
                ++count;
                if (count==3) {
                    baseline=native_backgrounds;
                    started=esp_timer_get_time();
                }
                if (count>3) { sum+=last_render_us; peak=std::max(peak,last_render_us); }
            }
            if (count<51) vTaskDelay(1);
        }
    } catch (const std::bad_alloc&) { puts("ERROR benchmark rendering"); }
    const int64_t elapsed=esp_timer_get_time()-started;
    std::swap(editor,fixture);
    std::swap(sheet,trial);
    scroll=saved_scroll;
    retained=saved_retained;
    dirty=true;
    if (count!=51) { printf("ERROR scroll benchmark completed %d/51\n",count); return; }
    // The temporary sheet is back in trial. Inspect actual addresses, even
    // when the platform allocator fell back to regular RAM.
    const auto rows_external=std::count_if(fixture.history.begin(),fixture.history.end(),
        [](const Calculation& row) { return esp_ptr_external_ram(&row); });
    const bool layout_external=esp_ptr_external_ram(trial.lines.data()) &&
        esp_ptr_external_ram(trial.lines.back().math.marks.data());
    printf("SCROLL frames=48 elapsed_us=%lld mean_render_us=%lld max_render_us=%lld "
           "history=%u rows_psram=%u layout_psram=%d layout_us=%lld native_frames=%u\n",
           (long long)elapsed,(long long)(sum/48),(long long)peak,
           unsigned(fixture.history.size()),unsigned(rows_external),int(layout_external),(long long)layout_us,native_backgrounds-baseline);
}

namespace {
void submit_test_frame() {
    const int64_t deadline=esp_timer_get_time()+1000000;
    while (!present()) {
        if (esp_timer_get_time()>=deadline) throw std::runtime_error("display submit timed out");
        vTaskDelay(1);
    }
}
void redraw_test_draft() {
    worksheet();
    submit_test_frame();
}

template<class Operation>
bool measure_ui_stage(const char* name,Operation operation) {
    if (heap_caps_monitor_local_minimum_free_size_start()!=ESP_OK)
        throw std::runtime_error("heap monitor unavailable");
    struct Monitor {
        ~Monitor() { heap_caps_monitor_local_minimum_free_size_stop(); }
    } monitor;

    if (!operation()) {
        printf("ERROR M2MEM stage=%s\n",name);
        return false;
    }
    multi_heap_info_t internal{}, external{};
    heap_caps_get_info(&internal,MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    heap_caps_get_info(&external,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    printf("M2MEM stage=%s history=%u internal_free=%u internal_largest=%u internal_low=%u "
           "psram_free=%u psram_largest=%u psram_low=%u\n",
           name,unsigned(editor.history.size()),unsigned(internal.total_free_bytes),
           unsigned(internal.largest_free_block),unsigned(internal.minimum_free_bytes),
           unsigned(external.total_free_bytes),unsigned(external.largest_free_block),
           unsigned(external.minimum_free_bytes));
    return true;
}
}

namespace {
// Only a digit may enter the router while the worker owns Session. In
// particular, do not poll the dock, submit, open menus or toggle the angle.
void worker_digit(std::string_view key,int64_t sampled) {
    if (!openpicalc::tab5::digit_key(key)) {
        wait_release=true;
        digits.invalidate();
        return;
    }
    blink.restart(sampled);
    const auto edit=[&] { return router.dispatch(key,false); };
    apply_update(digits.dispatch(sampled,false,edit));
    if (editor.error) digits.invalidate();
    digits.layout_done();
}

void worker_trial(bool simulate) {
    static openpicalc::diagnostics::WorkerProbe job;
    if (!screen.touch() || sampler.active() || probe.active || timing_index>=0 ||
        wait_release || recovery.missing() || recovery.pending() ||
        !openpicalc::tab5::numeric_draft(router,view()) ||
        editor.input.find_first_not_of("0123456789")!=std::string::npos ||
        (simulate ? (digits.active() || held || !editor.input.empty() ||
                     !editor.history.empty() || !editor.result.empty() ||
                     editor.can_undo() || editor.can_redo()) : !digits.recording())) {
        puts("ERROR worker needs idle numeric test mode");
        return;
    }
    const auto angle=Session::current().angle();
    if (!job.start()) {
        puts("ERROR worker unavailable");
        return;
    }

    const auto inject_at=esp_timer_get_time()+40000;
    if (simulate) {
        saved_sheet=std::move(sheet);
        digits.start(esp_timer_get_time);
    }
    // A single serial command owns the whole transaction. No further command
    // can run until the worker has released the session, even on a UI fault.
    while (!job.finished(1)) {
        if (!digits.recording()) continue;
        try {
            int x=0,y=0;
            const bool down=screen.getTouch(&x,&y)>0;
            const auto now=esp_timer_get_time();
            if (simulate) {
                if (down) digits.invalidate();
                else if (!digits.count() && now>=inject_at) worker_digit("7",now);
            } else {
                if (down && !held) {
                    ++taps;
                    previous_x=press_x=x;
                    previous_y=press_y=y;
                    drag=Drag::none;
                    worker_digit(keys.hit(view(),x,y),now);
                }
                held=down;
            }
            if (digits.pending() && digits.recording()) present(&angle);
        } catch (...) {
            digits.invalidate();
            screen.clearClipRect();
            for (auto& page:pages) page=PageState{};
            dirty=true;
            if (!simulate) {
                sheet=Worksheet{};
                recovery.fail();
                wait_release=true;
            }
        }
    }

    const auto overlap=digits.during(job.started,job.ended);
    bool ok=digits.recording() && job.answer[0] && job.ended>job.started;
    if (simulate) {
        const auto* row=digits.get(0);
        ok=ok && overlap==1 && editor.input=="7" && row;
        const unsigned input_us=row ? row->submitted-row->sampled : 0;
        digits.stop();
        editor.reset_draft();
        sheet=std::move(saved_sheet);
        scroll=0;
        retained=false;
        dirty=true;
        wait_release=true;
        if (ok) printf("SIM input_us=%u ",input_us);
    }
    if (!ok) {
        digits.invalidate();
        puts("ERROR worker trial failed");
        return;
    }
    printf("WORKER elapsed_us=%lld overlap=%u stack_free=%u result=%s\n",
           static_cast<long long>(job.ended-job.started),overlap,job.stack_free,job.answer);
}
}

bool touch_digit_timing() { return digits.active(); }

void touch_digit(bool ready,const char* command) {
    const std::string_view cmd=command;
    if (cmd=="worker" || cmd=="simulate") {
        if (!ready) { puts("ERROR digit unavailable"); return; }
        worker_trial(cmd=="simulate");
    } else if (cmd=="prepare" || cmd=="prepare long" || cmd=="prepare error") {
        // Prepare an editable long question only. The user submits it via
        // the regular keyboard, with no simulation or special dispatch.
        if (!ready || digits.active() || sampler.active() || probe.active ||
            held || wait_release || recovery.missing() || recovery.pending() ||
            !openpicalc::tab5::numeric_draft(router,view()) || editor.staged() ||
            !editor.input.empty() || editor.can_undo() || editor.can_redo()) {
            puts("ERROR need empty numeric draft");
            return;
        }
        try {
            if (cmd=="prepare") editor.press("subst(expand((x+1)^256),x,1)");
            else editor.press(openpicalc::diagnostics::long_submission(cmd=="prepare error"));
            redraw_test_draft();
            puts("DIGIT prepared");
        } catch (const std::exception&) {
            recovery.fail();
            dirty=true;
            puts("ERROR digit preparation");
        }
    } else if (cmd=="start") {
        if (!ready || !screen.touch()) { puts("ERROR digit unavailable"); return; }
        if (digits.active() || sampler.active() || probe.active || timing_index>=0 ||
            held || wait_release || recovery.missing() || recovery.pending() ||
            !openpicalc::tab5::numeric_draft(router,view())) {
            puts("ERROR digit busy");
            return;
        }
        digit_baseline=calculation.ended();
        digits.start(esp_timer_get_time);
        puts("DIGIT ready");
    } else if (cmd=="stop") {
        digits.stop();
        puts("DIGIT off");
    } else if (!digits.active()) {
        puts("DIGIT off");
    } else if (cmd=="read") {
        printf("DIGIT count=%u pending=%u invalid=%d\n",
               digits.count(),digits.pending(),int(digits.invalid()));
    } else if (cmd=="job" && digits.recording() && calculation.ended()>digit_baseline) {
        const auto start=calculation.started(), end=calculation.ended();
        printf("DIGIT job_us=%lld overlap=%u stack_free=%u\n",
               static_cast<long long>(end-start),digits.during(start,end),calculation.stack_free());
    } else if (cmd.substr(0,4)=="get ") {
        const auto number=cmd.substr(4);
        unsigned index=0;
        if (number.empty() || number.size()>2) { puts("ERROR digit index"); return; }
        for (char ch:number) {
            if (ch<'0' || ch>'9') { puts("ERROR digit index"); return; }
            index=10*index+unsigned(ch-'0');
        }
        const auto* row=digits.get(index);
        if (!row) { puts("ERROR digit unavailable"); return; }
        printf("DIGIT i=%u path=%s wait_us=%u edit_us=%u layout_us=%u frame_us=%u total_us=%u\n",
               index,row->queued ? "queued" : "direct",
               unsigned(row->dispatched-row->sampled),unsigned(row->edited-row->dispatched),
               unsigned(row->ready-row->edited),unsigned(row->submitted-row->ready),
               unsigned(row->submitted-row->sampled));
    } else puts("ERROR digit unknown command");
}

bool touch_sampling() { return sampler.observing(); }

void touch_sample(bool ready,const char* command) {
    const std::string_view cmd=command;
    if (cmd=="stop") {
        stop_sampling();
        puts("SAMPLE off");
    } else if (cmd=="read") {
        if (!sampler.observing()) { puts("SAMPLE off"); return; }
        const auto count=sampler.snapshot();
        printf("SAMPLE scans=%u downs=%u ups=%u peak=%u overflow=%u gap_us=%lld down=%d\n",
               count.scans,count.downs,count.ups,count.peak,count.overflow,
               static_cast<long long>(count.gap_us),int(count.down));
    } else if (cmd=="start") {
        if (!ready) { puts("ERROR sample unavailable"); return; }
        if (sampler.active() || probe.active || timing_index>=0 || held || wait_release ||
            dock.attached || toolbar.open() || keys.page()!=Keyboard::Page::numbers ||
            editor.selection || editor.draft_selection || editor.error ||
            recovery.missing() || recovery.pending()) {
            puts("ERROR sample busy");
            return;
        }
        puts(sampler.start(screen.touch(),false,true) ? "SAMPLE ready" : "ERROR sample unavailable");
    } else puts("ERROR sample unknown command");
}

void touch_timing(bool ready,const char* command) {
    if (!ready) { puts("ERROR timing display unavailable"); return; }
    const std::string_view cmd=command;
    if (cmd=="stop") {
        end_trial();
        probe={};
        puts("TIMING off");
        return;
    }
    if (cmd=="read") {
        if (probe.active) { puts("TIMING pending"); return; }
        if (probe.source==Source::none) { puts("TIMING off"); return; }
        const char* source=probe.source==Source::serial ? "serial" : probe.source==Source::sim ? "sim" : "touch";
        printf("TIMING source=%s action_us=%lld layout_us=%lld submit_us=%lld render_us=%lld gap_us=%lld refresh=%u ok=%d\n",
               source,(long long)probe.action_us,(long long)probe.layout_us,(long long)probe.submit_us,
               (long long)probe.render_us,(long long)probe.gap_us,unsigned(probe.refresh),int(probe.ok));
        return;
    }
    if (probe.active || held || toolbar.open() || recovery.missing() || recovery.pending() || dock.attached) {
        puts("ERROR timing needs idle portrait mode");
        return;
    }
    if (cmd=="arm") {
        probe.arm();
        puts("TIMING armed");
        return;
    }
    if (cmd!="serial" && (cmd.size()!=5 || cmd.substr(0,4)!="run " ||
                          unsigned(cmd[4]-'0')>=std::size(timing_cases))) {
        puts("ERROR timing unknown case");
        return;
    }
    if (wait_release || keys.page()!=Keyboard::Page::numbers || !editor.history.empty() ||
        !editor.input.empty() || !editor.result.empty() || editor.error || editor.selection ||
        editor.draft_selection || editor.can_undo() || editor.can_redo()) {
        puts("ERROR timing requires empty worksheet");
        return;
    }
    if (cmd=="serial") {
        probe.arm();
        puts("TIMING armed");
        return;
    }
    timing_index=cmd[4]-'0';
    saved_sheet=std::move(sheet);
    try {
        editor.press(timing_cases[timing_index].input);
        redraw_test_draft();
        // Keep fixture setup outside the measured interval.
        vTaskDelay(2);
        probe.arm();
        puts("TIMING armed");
    } catch (const std::exception&) {
        end_trial();
        probe={};
        puts("ERROR timing preparation");
    }
}

void touch_editor_test(bool ready) {
    if (!ready) { puts("ERROR M2 display unavailable"); return; }
    try {
        if (auto issue=openpicalc::diagnostics::check_draft_operators()) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("OPERATORS PASS");
        if (auto issue=openpicalc::diagnostics::check_product_recall()) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("PRODUCT RECALL PASS");
        if (auto issue=openpicalc::diagnostics::check_polynomials()) {
            printf("ERROR M2EDIT polynomial %s\n",issue);
            return;
        }
        puts("POLYNOMIAL PASS");
        if (auto issue=openpicalc::diagnostics::check_expand_recall(screen.width(),view().paper_height())) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("M2EDIT expand=x^2-1");
        if (auto issue=openpicalc::diagnostics::check_fraction_undo()) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("M2EDIT fraction=4/115");
        if (auto issue=openpicalc::diagnostics::check_submission_undo()) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("M2EDIT undo=8");
        if (auto issue=openpicalc::diagnostics::check_long_draft(screen.width(),view().paper_height())) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("DRAFTWRAP result=1");
        if (auto issue=openpicalc::diagnostics::check_radical_recall(screen.width(),view().paper_height())) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("RADICAL RECALL PASS");
        if (auto issue=openpicalc::diagnostics::check_selection_edges()) {
            printf("ERROR M2EDIT selection %s\n",issue);
            return;
        }
        puts("SELECTION EDGES PASS");
        if (auto issue=openpicalc::diagnostics::check_history_windows(screen.width(),view().paper_height())) {
            printf("ERROR M2EDIT history %s\n",issue);
            return;
        }
        puts("HISTORY 100/32 PASS");
        if (auto issue=openpicalc::diagnostics::check_input_modes()) {
            printf("ERROR M2EDIT modes %s\n",issue);
            return;
        }
        puts("MODES SIM PASS");
        if (auto issue=openpicalc::diagnostics::check_approximation()) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("APPROX PASS");
        if (auto issue=openpicalc::diagnostics::check_catalog()) {
            printf("ERROR M2EDIT catalog %s\n",issue);
            return;
        }
        puts("CATALOG PASS");
        puts("M2EDIT PASS");
    } catch (const std::exception& e) {
        printf("ERROR M2EDIT %s\n",e.what());
    }
}

void touch_oom_test(bool ready) {
    if (!ready || held || toolbar.open() || recovery.missing() || recovery.pending() || editor.error ||
        !editor.history.empty() || !editor.input.empty() || editor.can_undo() || editor.can_redo()) {
        puts("ERROR OOM requires an empty, idle worksheet");
        return;
    }
    // Only the test's own rows can exist here. The fault is disarmed before
    // rendering, sleeping or reading another command. No global heap pressure.
    const char* issue=nullptr;
    try {
        issue=openpicalc::diagnostics::check_memory_recovery(editor,[] {
            redraw_test_draft();
            printf("OOM %s [%s]\n",editor.error ? "error" : "retry",editor.result.c_str());
            vTaskDelay(pdMS_TO_TICKS(1200));
        });
    } catch (const std::exception&) {
        issue="diagnostic exception";
    }
    editor.history.clear();
    editor.reset_draft();
    sheet=Worksheet{};
    retained=false;
    scroll=0;
    dirty=true;
    wait_release=true;
    try {
        redraw_test_draft();
    } catch (const std::exception&) {
        issue="redraw";
    }
    if (issue) printf("ERROR OOM %s\n",issue);
    else puts("OOM PASS");
}

void touch_prepare_history(bool ready) {
    if (!ready || held || toolbar.open() || recovery.missing() || recovery.pending()) {
        puts("ERROR HISTORY requires an idle worksheet");
        return;
    }
    try {
        if (auto issue=openpicalc::diagnostics::prepare_recall_history(editor)) {
            printf("ERROR HISTORY %s\n",issue);
            return;
        }
        // Keep all rows in the live editor for ordinary scrolling and taps.
        wait_release=true;
        redraw_test_draft();
        puts("HISTORY READY rows=100 first=3/4 last=100");
    } catch (const std::exception&) {
        puts("ERROR HISTORY setup or display failed");
    }
}

void touch_memory_test(bool ready) {
    if (!ready) { puts("ERROR M2 display unavailable"); return; }
    if (held || toolbar.open() || !editor.history.empty() || !editor.input.empty() || editor.can_undo() || editor.can_redo()) {
        puts("ERROR M2MEM requires empty worksheet, no pending undo and no active touch");
        return;
    }
    const auto saved_drag=drag;
    bool ok=false;
    try {
        ok=measure_ui_stage("empty",[] { return true; }) &&
           measure_ui_stage("full",[] { return openpicalc::diagnostics::fill_history(editor,redraw_test_draft); }) &&
           measure_ui_stage("scroll",[] {
               drag=Drag::vertical;
               slide(screen.height());
               if (!retained || scroll<=0) return false;
               submit_test_frame();
               slide(-scroll);
               submit_test_frame();
               return retained && scroll==0;
           }) &&
           measure_ui_stage("edited",[] { return openpicalc::diagnostics::correct_fraction(editor,redraw_test_draft); });
    } catch (const std::exception& e) {
        printf("ERROR M2MEM %s\n",e.what());
    }
    drag=saved_drag;
    // Only test-generated UI rows exist here. Giac keeps its own session history.
    editor.history.clear();
    editor.reset_draft();
    try {
        if (measure_ui_stage("cleared",[] { redraw_test_draft(); return true; }) && ok)
            puts("M2MEM PASS");
    } catch (const std::exception& e) {
        dirty=true;
        printf("ERROR M2MEM cleanup %s\n",e.what());
    }
}
