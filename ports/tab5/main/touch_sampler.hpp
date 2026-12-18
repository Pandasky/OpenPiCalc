#pragma once

#include "contact_probe.hpp"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <M5GFX.h>

namespace openpicalc::tab5 {

// The main task owns the controller except between start and finish.
// A sleeping worker keeps one stack across consecutive evaluations.
class TouchSampler {
public:
    using Report=diagnostics::ContactProbe::Report;
    using Batch=diagnostics::ContactProbe::Batch;
    bool active() const { return running; }
    bool observing() const { return running && deadline!=0; }
    bool expired() const { return observing() && esp_timer_get_time()>=deadline; }

    bool start(lgfx::ITouch* source,bool held,bool observe=false,bool measure=false) {
        if (running || !source) return false;
        if (!created) {
            start_signal=xSemaphoreCreateBinaryStatic(&storage[0]);
            cancel=xSemaphoreCreateBinaryStatic(&storage[1]);
            finished=xSemaphoreCreateBinaryStatic(&storage[2]);
            if (!start_signal || !cancel || !finished) return false;
            // Keep the touch driver on the same core as app_main.
            created=xTaskCreatePinnedToCore(worker,"touch_sampler",6144,this,
                                            uxTaskPriorityGet(nullptr)+1,nullptr,0)==pdPASS;
            if (!created) return false;
        }
        controller=source;
        contacts.reset(held);
        timestamp=measure;
        latest={};
        deadline=observe ? esp_timer_get_time()+30000000 : 0;
        running=true;
        xSemaphoreGive(start_signal);
        return true;
    }

    void stop() {
        if (!running) return;
        xSemaphoreGive(cancel);
        // Always wait for a pending I2C read before changing ownership.
        xSemaphoreTake(finished,portMAX_DELAY);
        xSemaphoreTake(cancel,0); // The observation deadline may have won.
        running=false;
        controller=nullptr;
    }

    Report snapshot() {
        portENTER_CRITICAL(&lock);
        const auto report=contacts.snapshot();
        portEXIT_CRITICAL(&lock);
        return report;
    }

    Report take(lgfx::touch_point_t& point,Batch& batch) {
        if (!observing()) stop();
        portENTER_CRITICAL(&lock);
        const auto report=contacts.drain(&batch);
        point=latest;
        portEXIT_CRITICAL(&lock);
        return report;
    }

private:
    static void worker(void* arg) {
        auto& self=*static_cast<TouchSampler*>(arg);
        constexpr TickType_t period=pdMS_TO_TICKS(10);
        for (;;) {
            xSemaphoreTake(self.start_signal,portMAX_DELAY);
            do {
                lgfx::touch_point_t point{};
                const auto now=esp_timer_get_time();
                const bool down=self.controller->getTouchRaw(&point,1)>0;
                // Preserve the original start-to-start scan gap. A digit's
                // timing begins only after the controller has returned it.
                const auto sampled=self.timestamp && down ? esp_timer_get_time() : 0;
                portENTER_CRITICAL(&self.lock);
                self.contacts.scan(now,down,point.x,point.y,sampled);
                self.latest=point;
                portEXIT_CRITICAL(&self.lock);
                if (xSemaphoreTake(self.cancel,period ? period : 1)==pdTRUE) break;
            } while (!self.deadline || esp_timer_get_time()<self.deadline);
            xSemaphoreGive(self.finished);
        }
    }

    portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
    StaticSemaphore_t storage[3]{};
    SemaphoreHandle_t start_signal=nullptr, cancel=nullptr, finished=nullptr;
    lgfx::ITouch* controller=nullptr;
    int64_t deadline=0;
    bool running=false, created=false, timestamp=false;
    diagnostics::ContactProbe contacts;
    lgfx::touch_point_t latest{};
};
}
