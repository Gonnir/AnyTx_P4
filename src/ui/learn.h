#pragma once
// Learn: the "move the axis / press the button" window. Recognises the input from the FAST stream
// (app/teach.h), then calls back the caller. Can be started from any screen
// (mix source, trim button, later Special Function trigger and sound trigger).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/teach.h"

namespace ui {

typedef void (*LearnCb)(bool ok, const TeachResult& r, void* user);

void learn_init(Model* m);
void learn_start(const char* title, TeachKind kind, LearnCb cb, void* user, bool panel = false);   // panel: the panel's pots / buttons too
void learn_update();            // ~30 Hz, called by the UI's update()
bool learn_active();
void learn_cancel();
lv_obj_t* dbg_learn_cancel();

} // namespace ui
