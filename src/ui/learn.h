#pragma once
// Learn: "mozgasd meg a tengelyt / nyomd meg a gombot" ablak. A FAST folyamból ismeri fel
// a bemenetet (app/teach.h), majd visszahívja a hívót. Bármely képernyőről indítható
// (mix-forrás, trim-gomb, később Special Function trigger és hang-trigger).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/teach.h"

namespace ui {

typedef void (*LearnCb)(bool ok, const TeachResult& r, void* user);

void learn_init(Model* m);
void learn_start(const char* title, TeachKind kind, LearnCb cb, void* user, bool panel = false);   // panel: a panel potjai / gombjai is
void learn_update();            // ~30 Hz, a UI update() hívja
bool learn_active();
void learn_cancel();
lv_obj_t* dbg_learn_cancel();

} // namespace ui
