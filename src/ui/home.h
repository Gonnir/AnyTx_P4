#pragma once
// Home screen: pages to swipe with widgets on them (sticks, trims, timers, link, channels,
// virtual buttons, model), and its editor (Model > Home screen).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"
#include "../app/home_layout.h"
#include "../app/home_store.h"

namespace ui {

void      home_set_store(HomeStore* s);
void      home_set_image_dir(const char* dir);
void      home_reload_images();                // reloading every picture (e.g. after a file was uploaded / replaced from the web)
   // folder of the model pictures (SD: <root>/images), see model_image.h   // before init(); per-profile layout on the storage (nullptr: only in RAM)
void      home_profile_deleted(uint16_t vid, uint16_t pid);   // called by the Profiles menu: the profile's layout is deleted too
void      home_profile_saved_new();                           // "Save as new": the new profile gets the current layout
void      home_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*openEditor)());
lv_obj_t* home_root();
const char* home_image_dir();      // folder of the model pictures on the SD card ("": no card)
void      home_update();          // live data (only if Home is visible)
void      home_tick();            // always: sending the virtual buttons, deferred rebuild
void      home_rebuild();         // the layout changed (rebuilt later)
uint16_t  home_virt_mask();       // the pressed / latched virtual buttons (bit i = Virt i+1, 16 of them)
const HomeLayout* home_layout();
const char* const* home_virt_opts();                     // "Virt 1 (name)" ... "Virt 8" - for a picker list (8 items)
const char* virt_label(int i, char* b, size_t n);
const char* const* home_vax_opts();                      // "VAxis 1 (name)" ... (8 items)
const char* vax_label(int i, char* b, size_t n);         // source label: "VAxis 2" or "VAxis 2 (Flap)"
int8_t      home_vax_value(int i);                       // position of the virtual axis, %        // source label: "Virt 3" or "Virt 3 (Gear)"

// editor
void homecfg_build(lv_obj_t* parent, void (*onBack)());
void homecfg_open();
void homecfg_close();
void homecfg_update();            // deferred list rebuild
bool homecfg_is_open();

// test switches
int       home_dbg_pages();
int       home_dbg_page();
void      home_dbg_goto(int p);
int       home_dbg_overflow(int p);
void      home_set_find_cb(void (*cb)());   // tapping the GPS widget: the Find model page
const char* home_dbg_telem_text(int p, int i, int k);   // text of the telemetry widget's k-th value ("": none)      // overflow of the page's column in px (0: fits without scrolling)
lv_obj_t* home_dbg_virt(int i);
lv_obj_t* home_dbg_virt_big(int i);
lv_obj_t* home_dbg_vax(int axis, int k);  // on the current page: k < 0 the slider, 0..5 the buttons of the switch  // the same in the big variant (Big virtual buttons)   // the i-th virtual button of the current page (nullptr if there is none)
lv_obj_t* home_dbg_widget(int page, int idx);
int       home_dbg_widget_type(int page, int idx);
bool      home_dbg_image(int* w, int* h, const char** err, int nth = 0);   // size of the n-th picture widget's picture / the reason of the error
int       home_dbg_image_loaded();                                       // how many pictures are loaded (cache)
lv_obj_t* home_dbg_image_hint();
bool        home_dbg_stick_dot(int p, int i, int which, int* x, int* y);   // the stick's dot relative to the centre of the pad (which: 0 left / only, 1 right)
int         home_dbg_stick_bar(int p, int i, int k);                       // value of the k-th bar of "Stick + channels" (-999: none)
const char* home_dbg_stick_cap(int p, int i, int k);
lv_obj_t*   home_dbg_image_sub();                                          // subtitle of the picture widget (the input)
lv_obj_t* home_dbg_stat(int i);   // the i-th value of the first Link stats widget
lv_obj_t* home_dbg_timer_btn();
int       home_dbg_timer();
bool      home_dbg_arc_visible();
bool      home_dbg_big_visible();
lv_obj_t* homecfg_dbg_list();
int       homecfg_add_index(uint8_t type);   // the widget's row in the "Add widget" list
lv_obj_t* homecfg_dbg_back();
lv_obj_t* homecfg_dbg_btn(const char* what, int i);   // "edit" (page i), "addpage", "addw", "up"/"down"/"del" (widget i), "delpage", "rename" (virt i)

} // namespace ui
