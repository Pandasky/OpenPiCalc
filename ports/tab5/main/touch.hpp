#pragma once
bool touch_begin();
void touch_poll();
bool touch_evaluating();
void touch_status(bool ready);
bool touch_digit_timing();
void touch_digit(bool ready,const char* command);
bool touch_sampling();
void touch_sample(bool ready,const char* command);
void touch_timing(bool ready,const char* command);
void touch_serial_start();
void touch_serial_done(bool ok);
void touch_scroll_test(bool ready);
void touch_memory_test(bool ready);
void touch_prepare_history(bool ready);
void touch_oom_test(bool ready);
void touch_editor_test(bool ready);
