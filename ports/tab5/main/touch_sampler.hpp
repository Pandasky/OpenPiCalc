#pragma once

#include "contact_probe.hpp"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <M5GFX.h>

namespace openpicalc::tab5 {

// Opt-in experiment only. While active, the task is the sole controller
// reader. The main loop still uses only the latest point, never queued taps.
class TouchSampler {
public:
    using Report=diagnostics::ContactProbe::Report;
    bool active() const { return running; }
    bool expired() const { return running && esp_timer_get_time()>=deadline; }

    bool start(lgfx::ITouch* source) {
        if (running || !source) return false;
        if (!finished) finished=xSemaphoreCreateBinaryStatic(&storage);
        if (!finished) return false;
        controller=source;
        closing=false;
        deadline=esp_timer_get_time()+30000000;
        // Like app_main, run on CPU0 so the driver stays on its original core.
        running=xTaskCreatePinnedToCore(worker,"contact_probe",6144,this,
                                        uxTaskPriorityGet(nullptr)+1,nullptr,0)==pdPASS;
        return running;
    }

    void stop() {
        if (!running) return;
        portENTER_CRITICAL(&lock);
        closing=true;
        portEXIT_CRITICAL(&lock);
        // Never hand the controller back while an I2C read is in progress.
        xSemaphoreTake(finished,portMAX_DELAY);
        running=false;
        controller=nullptr;
        latest={};
        contacts={};
    }

    Report take(lgfx::touch_point_t& point) {
        portENTER_CRITICAL(&lock);
        const auto report=contacts.drain();
        point=latest;
        portEXIT_CRITICAL(&lock);
        return report;
    }

private:
    static void worker(void* arg) {
        auto& self=*static_cast<TouchSampler*>(arg);
        for (;;) {
            portENTER_CRITICAL(&self.lock);
            const bool done=self.closing;
            portEXIT_CRITICAL(&self.lock);
            if (done || esp_timer_get_time()>=self.deadline) break;
            lgfx::touch_point_t point{};
            const auto now=esp_timer_get_time();
            const bool down=self.controller->getTouchRaw(&point,1)>0;
            portENTER_CRITICAL(&self.lock);
            self.contacts.scan(now,down);
            self.latest=point;
            portEXIT_CRITICAL(&self.lock);
            constexpr TickType_t period=pdMS_TO_TICKS(10);
            vTaskDelay(period ? period : 1);
        }
        xSemaphoreGive(self.finished);
        vTaskDelete(nullptr);
    }

    portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
    StaticSemaphore_t storage{};
    SemaphoreHandle_t finished=nullptr;
    lgfx::ITouch* controller=nullptr;
    int64_t deadline=0;
    bool running=false, closing=false;
    diagnostics::ContactProbe contacts;
    lgfx::touch_point_t latest{};
};
}
