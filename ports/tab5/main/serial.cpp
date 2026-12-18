#include "session.hpp"
#include "touch.hpp"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "freertos/task.h"
#include <cstdio>
#include <cstring>
#include <new>

namespace {
constexpr unsigned internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr unsigned external = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

openpicalc::Result evaluate(const char* line, size_t count) {
    try {
        return openpicalc::Session::current().evaluate(std::string(line, count));
    } catch (const std::bad_alloc&) {
        return openpicalc::Result::no_memory();
    } catch (const std::exception& error) {
        return {false, error.what()};
    }
}

void print_result(const openpicalc::Result& result) {
    printf("%s%s\n", result.ok ? "" : "ERROR ", result.text.c_str());
}

void measure(const char* line, size_t count) {
    if (heap_caps_monitor_local_minimum_free_size_start() != ESP_OK) {
        puts("ERROR memory monitor unavailable");
        return;
    }
    const size_t ib = heap_caps_get_free_size(internal);
    const size_t eb = heap_caps_get_free_size(external);
    const auto result = evaluate(line, count);
    const size_t ia = heap_caps_get_free_size(internal);
    const size_t ea = heap_caps_get_free_size(external);
    const size_t il = heap_caps_get_minimum_free_size(internal);
    const size_t el = heap_caps_get_minimum_free_size(external);
    ESP_ERROR_CHECK(heap_caps_monitor_local_minimum_free_size_stop());
    const size_t stack_free = uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t);
    print_result(result);
    printf("MEM %u %u %u %u %u %u %u %u %u %u\n",
           unsigned(ib), unsigned(il), unsigned(ia), unsigned(eb), unsigned(el),
           unsigned(ea), unsigned(stack_free), unsigned(CONFIG_ESP_MAIN_TASK_STACK_SIZE),
           unsigned(heap_caps_get_total_size(internal)), unsigned(heap_caps_get_total_size(external)));
}
}

extern "C" void app_main() {
    auto config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&config));
    usb_serial_jtag_vfs_use_driver();
    setvbuf(stdout, nullptr, _IONBF, 0);
    puts("OpenPiCalc ready");
    const bool touch_ready = touch_begin();
    if (!touch_ready) puts("ERROR M2 display initialization failed");

    constexpr size_t max_line = 1024;
    char line[max_line + 1];
    size_t count = 0;
    bool overflow = false;
    // A queued byte can be read immediately, even with a nonzero read timeout.
    // Bound continuous work across lines, including incomplete or oversized ones.
    constexpr TickType_t busy_budget = pdMS_TO_TICKS(100);
    static_assert(busy_budget > 0);
    TickType_t last_wait = xTaskGetTickCount();
    for (;;) {
        char ch;
        if (touch_ready) touch_poll();
        if (usb_serial_jtag_read_bytes(&ch, 1, 1) != 1) {
            // The receive timeout already let other tasks run.
            last_wait = xTaskGetTickCount();
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            if (overflow) {
                puts("ERROR input too long");
            } else if (count) {
                constexpr char prefix[] = ":mem ";
                constexpr size_t prefix_size = sizeof(prefix) - 1;
                if (count == 3 && std::memcmp(line, ":ui", 3) == 0)
                    touch_status(touch_ready);
                else if (touch_evaluating() &&
                         !(count==12 && std::memcmp(line,":timing read",12)==0))
                    puts("ERROR calculation busy");
                else if (count >= 7 && std::memcmp(line, ":digit ", 7) == 0) {
                    line[count]='\0';
                    touch_digit(touch_ready,line+7);
                } else if (line[0]==':' && touch_digit_timing()) {
                    puts("ERROR digit busy");
                } else if (count >= 8 && std::memcmp(line, ":sample ", 8) == 0) {
                    line[count]='\0';
                    touch_sample(touch_ready,line+8);
                } else if (line[0]==':' && touch_sampling()) {
                    puts("ERROR sample busy");
                } else if (count >= 8 && std::memcmp(line, ":timing ", 8) == 0) {
                    line[count]='\0';
                    touch_timing(touch_ready,line+8);
                } else if (count == 10 && std::memcmp(line, ":editcheck", 10) == 0)
                    touch_editor_test(touch_ready);
                else if (count == 8 && std::memcmp(line, ":oomtest", 8) == 0)
                    touch_oom_test(touch_ready);
                else if (count == 11 && std::memcmp(line, ":history100", 11) == 0)
                    touch_prepare_history(touch_ready);
                else if (count == 6 && std::memcmp(line, ":m2mem", 6) == 0)
                    touch_memory_test(touch_ready);
                else if (count == 11 && std::memcmp(line, ":scrolltest", 11) == 0)
                    touch_scroll_test(touch_ready);
                else if (count >= prefix_size && std::memcmp(line, prefix, prefix_size) == 0)
                    measure(line + prefix_size, count - prefix_size);
                else {
                    if (touch_ready) touch_serial_start();
                    const auto result=evaluate(line,count);
                    if (touch_ready) touch_serial_done(result.ok);
                    print_result(result);
                }
            }
            count = 0;
            overflow = false;
        } else if (ch == '\b' || ch == 127) {
            if (count && !overflow)
                --count;
        } else if (count < max_line) {
            line[count++] = ch;
        } else {
            overflow = true;
        }
        // Unsigned tick subtraction also works across a counter wrap. Blocking
        // for one tick lets IDLE0 run even if the RX queue never empties.
        if (xTaskGetTickCount() - last_wait >= busy_budget) {
            vTaskDelay(1);
            last_wait = xTaskGetTickCount();
        }
    }
}
