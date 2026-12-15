#pragma once
bool touch_begin();
void touch_poll();
void touch_status(bool ready);
void touch_scroll_test(bool ready);
void touch_memory_test(bool ready);
void touch_prepare_history(bool ready);
void touch_oom_test(bool ready);
void touch_editor_test(bool ready);
