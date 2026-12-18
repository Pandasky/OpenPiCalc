#pragma once

#include "session.hpp"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <exception>
#include <new>
#include <string>
#include <utility>

namespace openpicalc::tab5 {

// One application-lifetime instance, one foreground caller. From successful
// start through successful take the worker owns Session, including angle().
class EvaluationTask {
public:
    EvaluationTask()=default;
    EvaluationTask(const EvaluationTask&)=delete;
    EvaluationTask& operator=(const EvaluationTask&)=delete;

    bool start(std::string&& expression,bool approximate) {
        if (active || configNUMBER_OF_CORES<2) return false;
        if (!created) {
            if (!ready) ready=xSemaphoreCreateBinaryStatic(&storage[0]);
            if (!done) done=xSemaphoreCreateBinaryStatic(&storage[1]);
            if (!ready || !done) return false;
            // IDF takes stack bytes. Share CPU1 with its watched idle task
            // by time slicing even during a long, uninterrupted evaluation.
            if (xTaskCreatePinnedToCore(run,"giac_eval",65536,this,
                                        tskIDLE_PRIORITY,nullptr,1)!=pdPASS) return false;
            created=true;
        }
        slot.mode=approximate ? Session::Evaluation::approximate : Session::Evaluation::standard;
        slot.input.swap(expression);
        active=true;
        if (xSemaphoreGive(ready)!=pdTRUE) {
            slot.input.swap(expression);
            active=false;
            return false;
        }
        return true;
    }

    bool busy() const { return active; }
    unsigned stack_free() const { return last_free; }
    int64_t started() const { return last_start; }
    int64_t ended() const { return last_end; }

    bool take(Result& out,TickType_t wait) {
        if (!active || xSemaphoreTake(done,wait)!=pdTRUE) return false;
        out=std::move(slot.result);
        last_free=slot.stack_free;
        last_start=slot.started;
        last_end=slot.ended;
        active=false;
        return true;
    }

private:
    // Ownership of this entire slot passes with the two semaphore signals.
    struct Slot {
        std::string input;
        Session::Evaluation mode=Session::Evaluation::standard;
        Result result{};
        unsigned stack_free=0;
        int64_t started=0, ended=0;
    } slot;

    static Result evaluate(const Slot& job) {
        try {
            return Session::current().evaluate(job.input,job.mode,Session::Syntax::calculator);
        } catch (const std::bad_alloc&) {
            return Result::no_memory();
        } catch (const std::exception& error) {
            return {false,error.what()};
        } catch (...) {
            return {false,"Giac error"};
        }
    }

    static void run(void* arg) {
        auto& self=*static_cast<EvaluationTask*>(arg);
        for (;;) {
            if (xSemaphoreTake(self.ready,portMAX_DELAY)!=pdTRUE) continue;
            auto& job=self.slot;
            job.started=esp_timer_get_time();
            try {
                job.result=evaluate(job);
            } catch (...) {
                // Copying an exception message can itself fail. The recovery
                // text fits inline. Never replay a possibly committed input.
                job.result=Result::no_memory();
            }
            job.ended=esp_timer_get_time();
            std::string{}.swap(job.input);
            job.stack_free=uxTaskGetStackHighWaterMark(nullptr)*sizeof(StackType_t);
            xSemaphoreGive(self.done);
        }
    }

    StaticSemaphore_t storage[2]{};
    SemaphoreHandle_t ready=nullptr,done=nullptr;
    // Only the foreground reads or changes these, even while a job runs.
    bool created=false,active=false;
    unsigned last_free=0;
    int64_t last_start=0, last_end=0;
};

}
