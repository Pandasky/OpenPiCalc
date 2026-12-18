#pragma once

#include "session.hpp"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <cstring>

namespace openpicalc::diagnostics {

// Single foreground caller, one fixed diagnostic job. No serial, editor or
// display objects are shared. The semaphore and mailbox live for the app's
// lifetime, including while the retiring task releases its own stack.
class WorkerProbe {
public:
    bool start() {
        if (!done) done=xSemaphoreCreateBinaryStatic(&storage);
        if (!done || busy || configNUMBER_OF_CORES<2) return false;
        busy=true;
        if (xTaskCreatePinnedToCore(run,"giac_probe",65536,this,1,nullptr,1)!=pdPASS) {
            busy=false;
            return false;
        }
        return true;
    }

    // The foreground must not access Session (even angle()) until this
    // succeeds. A failed UI operation still waits for the original job.
    bool finished(TickType_t wait) {
        if (xSemaphoreTake(done,wait)!=pdTRUE) return false;
        busy=false;
        return true;
    }

    int64_t started=0, ended=0;
    unsigned stack_free=0;
    char answer[79]={};

private:
    static void run(void* arg) {
        auto& job=*static_cast<WorkerProbe*>(arg);
        job.answer[0]=0;
        try {
            const std::string expression="subst(expand((x+1)^256),x,1)";
            auto& session=Session::current();
            job.started=esp_timer_get_time();
            const auto result=session.evaluate(expression);
            job.ended=esp_timer_get_time();
            // Return the actual decimal for independent host verification.
            if (result.ok && result.text.size()==sizeof(job.answer)-1 &&
                result.text.find_first_not_of("0123456789")==std::string::npos)
                std::memcpy(job.answer,result.text.c_str(),sizeof(job.answer));
        } catch (...) {
            job.answer[0]=0;
        }
        job.stack_free=uxTaskGetStackHighWaterMark(nullptr)*sizeof(StackType_t);
        // No automatic C++ objects needing destruction remain at self-delete.
        xSemaphoreGive(job.done);
        vTaskDelete(nullptr);
    }

    bool busy=false;
    StaticSemaphore_t storage{};
    SemaphoreHandle_t done=nullptr;
};

}
