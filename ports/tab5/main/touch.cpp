#include "touch.hpp"
#include "editor.hpp"
#include "keyboard.hpp"
#include "worksheet.hpp"
#include "display_pages.hpp"
#include "caret_blink.hpp"
#include "memory_workload.hpp"
#include "editor_checks.hpp"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include <M5GFX.h>
#include <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>
#include "esp_lcd_panel_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdexcept>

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
M5GFX screen;
lgfx::Panel_DSI* dpi=nullptr;
openpicalc::DisplayPages page_ring;
void* buffers[3]={};
uint32_t refresh_epoch=0;
bool IRAM_ATTR refresh_done(esp_lcd_panel_handle_t,esp_lcd_dpi_panel_event_data_t*,void*) {
    __atomic_fetch_add(&refresh_epoch,1,__ATOMIC_RELAXED);
    return false;
}
uint32_t epoch() { return __atomic_load_n(&refresh_epoch,__ATOMIC_RELAXED); }
struct Rect { int x,y,w,h; };
struct PageState {
    bool initialized=false;
    bool undo_available=false;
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
CaretBlink blink;
bool caret_in_view=false, submitted_caret_on=false;
unsigned frames=0, paints=0;
int64_t last_render_us=0;
int press_x=0, press_y=0, previous_x=0, previous_y=0;
enum class Drag { none, vertical, ignored, selection };
Drag drag=Drag::none;
Keyboard keys;
bool held=false;
unsigned taps=0;
constexpr int cols=Keyboard::columns, rows=Keyboard::rows;
constexpr uint32_t bg=0x101d27u, ink=0xedf3f1u, dim=0x9fb9beu, accent=0x73e5cfu;

int keyboard_top() { return screen.height()/2; }
int tabs_top() { return keyboard_top()-60; }
void label(lgfx::LGFXBase& target,const char* text,int x,int y,float size,uint32_t color) {
    target.setTextSize(size);
    target.setTextColor(color);
    target.drawString(text,x,y);
}
void draw_times(int cx,int cy,int radius,uint32_t color) {
    for (int offset=-1;offset<=1;++offset) {
        screen.drawLine(cx-radius,cy-radius+offset,cx+radius,cy+radius+offset,color);
        screen.drawLine(cx-radius,cy+radius+offset,cx+radius,cy-radius+offset,color);
    }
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
        else {
            char glyph[]={mark.character,0};
            label(screen,glyph,px,py,mark.font_px/8.0f,color);
        }
    }
}
void draw_plain(const SheetLine& line,int axis,uint32_t color) {
    std::string_view text=line.kind==RowKind::message ? std::string_view(editor.result)
                                                       : std::string_view(editor.history[line.index].answer);
    const int size=line.math.plain_size, step=(6*size+4)/8;
    for (const auto& row:line.math.rows) {
        if (axis+row.bottom<=0) continue;
        if (axis+row.top>=tabs_top()) break;
        int x=line.x+row.x, y=axis+row.top;
        for (int i=row.begin;i<row.end;++i,x+=step) {
            if (text[i]=='*') screen.fillCircle(x+step/2,y+size/2,std::max(2,size/10),color);
            else {
                char glyph[]={text[i],0};
                label(screen,glyph,x,y,size/8.0f,color);
            }
        }
    }
}

void highlight_selection(const SheetLine& line,int axis) {
    constexpr uint32_t highlight=0x22685fu;
    const auto& range=*editor.selection;
    const auto& item=editor.history[range.index];
    const auto& text=range.answer ? item.answer : item.input;
    const bool whole=range.begin()==0 && range.end()==int(text.size());
    if (!line.math.rows.empty() && (whole || line.math.plain_size)) {
        for (const auto& row:line.math.rows) {
            if (axis+row.bottom<=0) continue;
            if (axis+row.top>=tabs_top()) break;
            int x=line.x+row.x, width=row.width;
            if (!whole) {
                int begin=std::max(row.begin,range.begin()), end=std::min(row.end,range.end());
                if (end<=begin) continue;
                int step=(6*line.math.plain_size+4)/8;
                x+=(begin-row.begin)*step;
                width=(end-begin)*step;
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
    for (const auto& mark:line.math.marks) {
        if (mark.source<range.begin() || mark.source>=range.end()) continue;
        if (mark.kind==Mark::letter || mark.kind==Mark::dot)
            screen.fillRect(line.x+mark.x,axis+mark.y,mark.w,mark.h,highlight);
        else if (mark.kind==Mark::line && mark.h==0)
            screen.fillRect(line.x+mark.x,axis+mark.y-1,mark.w,3,highlight);
    }
}

bool paint_worksheet(PageState& page,bool show_caret) {
    bool in_view=false;
    const int w=screen.width(), h=tabs_top(), shift=retained ? scroll : 0;
    screen.setClipRect(0,0,w,h);
    if (!page.initialized) screen.fillRect(0,0,w,h,bg);
    else for (const auto& r:page.ink_bounds) screen.fillRect(r.x,r.y,r.w,r.h,bg);
    page.ink_bounds.clear();
    for (const auto& line : sheet.lines) {
        if (line.bottom+shift+2<0 || line.top+shift>=h) continue;
        const int axis=line.axis+shift;
        bool latest=editor.latest_large && line.index+1==editor.history.size();
        uint32_t color=latest || line.kind==RowKind::draft ? ink : dim;
        if (line.kind==RowKind::answer) {
            color=latest ? accent : 0xa3cfc6u;
            int y=line.bottom+shift+2;
            page.ink_bounds.push_back({18,y,w-36,1});
            screen.drawFastHLine(18,y,w-36,0x31454du);
        }
        if (line.kind==RowKind::message) color=0xffaa88u;
        if (line.selected(editor)) {
            highlight_selection(line,axis);
            color=ink;
        }
        // Include the caret and rounding at the right edge of scaled glyphs.
        page.ink_bounds.push_back({line.x-3,line.top+shift,line.math.width+8,line.bottom-line.top});
        if (line.kind==RowKind::draft) {
            if (const auto* field=line.math.field_at(editor.cursor); field && field->width>0)
                screen.fillRoundRect(line.x+field->x-2,axis+field->axis-field->above-1,
                                     field->width+4,field->above+field->below+2,3,0x25453fu);
        }
        if (line.math.plain_size) draw_plain(line,axis,color);
        else if (line.kind!=RowKind::draft || !editor.input.empty())
            draw_layout(line.math,line.x,axis,color);
        if (line.kind==RowKind::draft && !editor.selection) {
            auto caret=line.math.caret(editor.cursor);
            int x=line.x+caret.x-2, y=axis+caret.y-caret.height/2;
            in_view=x>=0 && x<w && y<h && y+caret.height>0;
            if (show_caret && in_view) screen.drawFastVLine(x,y,caret.height,accent);
        }
    }
    screen.clearClipRect();
    return in_view;
}
void worksheet() {
    sheet=compose(editor,screen.width(),tabs_top());
    retained=false;
    scroll=sheet.scroll;
    dirty=true;
}
void slide(int dy) {
    if (!dy) return;
    if (!retained) {
        sheet=vertical_sheet(editor,screen.width(),tabs_top());
        retained=true;
    }
    int next=std::clamp(scroll+dy,0,sheet.scroll_limit);
    dirty |= next!=scroll;
    scroll=next;
}
void draw_key(int row,int col) {
    int top=keyboard_top(), w=screen.width(), h=screen.height()-top;
    const char* key=keys.label(row,col);
    if (!*key) return;
    int x=col*w/cols+3, y=top+row*h/rows+3;
    int kw=(col+1)*w/cols-x-3, kh=top+(row+1)*h/rows-y-3;
    bool enter=std::strcmp(key,"Enter")==0;
    screen.fillRoundRect(x,y,kw,kh,8,enter ? accent : 0x273d49u);
    int cx=x+kw/2, cy=y+kh/2;
    if (std::strcmp(key,"*")==0) {
        draw_times(cx,cy,9,ink);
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
    const bool disabled=std::strcmp(key,"Undo")==0 && !editor.can_undo();
    const uint32_t color=enter ? bg : (disabled ? 0x799198u : ink);
    label(screen,key,x+(kw-int(std::strlen(key))*6*size)/2,y+(kh-8*size)/2,size,color);
}
void keyboard() {
    int top=keyboard_top(), w=screen.width(), h=screen.height()-top;
    int tab_y=tabs_top();
    screen.fillRect(0,tab_y,w,top-tab_y,bg);
    for (int i=0;i<Keyboard::tab_count;++i) {
        int left=i*w/Keyboard::tab_count, right=(i+1)*w/Keyboard::tab_count;
        auto page=Keyboard::tabs[i];
        bool active=keys.page()==page;
        const char* name=Keyboard::tab_label(page);
        screen.fillRoundRect(left+3,tab_y+3,right-left-6,top-tab_y-6,8,active ? accent : 0x344f60u);
        label(screen,name,(left+right-int(std::strlen(name))*18)/2,tab_y+(top-tab_y-24)/2,3,active ? bg : ink);
    }
    screen.fillRect(0,top,w,h,bg);
    for (int row=0;row<rows;++row)
        for (int col=0;col<cols;++col) draw_key(row,col);
}
bool present() {
    const int64_t start=esp_timer_get_time();
    const bool show_caret=blink.visible(start);
    if (!dirty && (!caret_in_view || submitted_caret_on==show_caret)) return false;
    int preferred=-1;
    if (!dirty) {
        for (int i=0;i<3;++i)
            if (pages[i].current && pages[i].caret_on==show_caret) { preferred=i; break; }
    }
    int index=page_ring.writable(epoch(),preferred);
    if (index<0) return false;
    auto& page=pages[index];
    bool in_view=caret_in_view;
    if (dirty || !page.current || page.caret_on!=show_caret) {
        page.current=false;
        page.ink_bounds.reserve(sheet.lines.size()*2);
        dpi->setDrawBuffer(buffers[index]);
        in_view=paint_worksheet(page,show_caret);
        if (!page.initialized || page.keys!=keys.page()) keyboard();
        else if (keys.page()==Keyboard::Page::numbers && page.undo_available!=editor.can_undo())
            draw_key(3,6); // Undo, between Del and Enter.
        ++paints;
    }
    // draw_bitmap on an IDF-owned page writes back its cache and selects it
    // for the next display DMA frame. Rotation stays in M5GFX drawing code.
    const auto& cfg=dpi->config();
    auto error=esp_lcd_panel_draw_bitmap(dpi->dpiHandle(),0,0,cfg.panel_width,cfg.panel_height,buffers[index]);
    if (error!=ESP_OK) {
        page.initialized=false;
        page.current=false;
        printf("ERROR DPI page submit %s\n",esp_err_to_name(error));
        return false;
    }
    page_ring.submit(index,epoch());
    // Both blink phases belong to one scene. An edit or a slide invalidates the previous pair.
    if (dirty) for (auto& old:pages) old.current=false;
    page.current=true;
    page.caret_on=show_caret;
    submitted_caret_on=show_caret;
    caret_in_view=in_view;
    page.initialized=true;
    page.keys=keys.page();
    page.undo_available=editor.can_undo();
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
    if (screen.width()<screen.height()) screen.setRotation((screen.getRotation()+1)%4);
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
    printf("M2 %dx%d touch=%s taps=%u page=[%s] input=[%s] result=[%s] history=%u latest=%s pages=3 refresh=%u frames=%u scroll=%d pan=0 render_us=%lld caret=%s paints=%u\n",int(screen.width()),
           int(screen.height()),screen.touch() ? "attached" : "missing",taps,
           Keyboard::tab_label(keys.page()),
           editor.input.c_str(),editor.result.c_str(),unsigned(editor.history.size()),
           editor.latest_large ? "large" : "compact",unsigned(epoch()),frames,scroll,
           static_cast<long long>(last_render_us),caret_in_view ? (submitted_caret_on ? "on" : "off") : "hidden",paints);
}
static void poll_input() {
    int x=0,y=0;
    bool down=screen.getTouch(&x,&y)>0;
    bool pressed=down && !held, released=!down && held;
    held=down;
    if (pressed) {
        ++taps;
        previous_x=press_x=x;
        previous_y=press_y=y;
        drag=Drag::none;
    }
    if (press_y<tabs_top()) {
        if (down && !pressed) {
            int dx=x-press_x, dy=y-press_y;
            if (drag==Drag::none && std::max(std::abs(dx),std::abs(dy))>=8) {
                drag=Drag::vertical;
                if (std::abs(dx)>std::abs(dy)) {
                    auto origin=sheet.row_at(press_x,press_y-(retained ? scroll : 0));
                    drag=origin && origin->selected(editor) ? Drag::selection : Drag::ignored;
                }
                if (drag!=Drag::selection && editor.selection) {
                    editor.press("Escape");
                    dirty=true;
                }
            }
            if (drag!=Drag::none && (x!=previous_x || y!=previous_y)) {
                if (drag==Drag::selection) {
                    const int shift=retained ? scroll : 0;
                    if (auto origin=sheet.row_at(press_x,press_y-shift))
                        dirty |= origin->select_range(editor,press_x,press_y-shift,x,y-shift);
                } else if (drag==Drag::vertical) slide(y-previous_y);
                previous_x=x;
                previous_y=y;
            }
        } else if (released && drag==Drag::none && sheet.tap(editor,press_x,press_y-(retained?scroll:0))) {
            // Focus changes must not move a scrolled row away from the next tap.
            if (editor.selection) dirty=true;
            else worksheet();
        }
        return;
    }
    if (!pressed) return;
    if (y>=tabs_top() && y<keyboard_top()) {
        keys.tap_tab(x,screen.width());
        dirty=true;
    } else if (y>=keyboard_top() && y<screen.height() && x>=0 && x<screen.width()) {
        int row=(y-keyboard_top())*rows/(screen.height()-keyboard_top());
        auto previous=keys.page();
        if (keys.activate(row,x*cols/screen.width(),editor)) {
            worksheet();
        }
        if (previous!=keys.page()) dirty=true;
    }
}
void touch_poll() {
    try {
        bool was_held=held;
        poll_input();
        if (held || was_held) blink.restart(esp_timer_get_time());
        present();
    } catch (const std::bad_alloc&) {
        screen.clearClipRect();
        puts("ERROR worksheet out of memory");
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
        trial=vertical_sheet(fixture,screen.width(),tabs_top());
        layout_us=esp_timer_get_time()-start;
    } catch (const std::bad_alloc&) { puts("ERROR benchmark allocation"); return; }
    std::swap(editor,fixture);
    std::swap(sheet,trial);
    const int saved_scroll=scroll;
    const bool saved_retained=retained;
    retained=true;
    int count=0;
    int64_t sum=0, peak=0, started=0;
    const int64_t deadline=esp_timer_get_time()+5000000;
    try {
        while (count<51 && esp_timer_get_time()<deadline) {
            scroll=(count*17)%std::max(1,sheet.scroll_limit);
            dirty=true;
            if (present()) {
                ++count;
                if (count==3) started=esp_timer_get_time();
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
           "history=%u rows_psram=%u layout_psram=%d layout_us=%lld\n",
           (long long)elapsed,(long long)(sum/48),(long long)peak,
           unsigned(fixture.history.size()),unsigned(rows_external),int(layout_external),(long long)layout_us);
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
        if (auto issue=openpicalc::diagnostics::check_expand_recall(screen.width(),tabs_top())) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("M2EDIT expand=x^2-1");
        if (auto issue=openpicalc::diagnostics::check_fraction_undo()) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("M2EDIT fraction=4/115");
        if (auto issue=openpicalc::diagnostics::check_long_draft(screen.width(),tabs_top())) {
            printf("ERROR M2EDIT %s\n",issue);
            return;
        }
        puts("DRAFTWRAP result=1");
        if (auto issue=openpicalc::diagnostics::check_history_windows(screen.width(),tabs_top())) {
            printf("ERROR M2EDIT history %s\n",issue);
            return;
        }
        puts("HISTORY 100/32 PASS");
        puts("M2EDIT PASS");
    } catch (const std::exception& e) {
        printf("ERROR M2EDIT %s\n",e.what());
    }
}

void touch_memory_test(bool ready) {
    if (!ready) { puts("ERROR M2 display unavailable"); return; }
    if (held || !editor.history.empty() || !editor.input.empty() || editor.can_undo()) {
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
