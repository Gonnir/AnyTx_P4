#pragma once
// Panel I/O: setup of the free pins of JP1 (one pin = one button or one potentiometer), with live values,
// and calibration for the axes. The function of the pins is global; whether the loaded model (profile) uses
// them can be switched per profile (here and on the Model tab too).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void pio_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void pio_open();
void pio_close();
bool pio_is_open();
void pio_update();                       // live values + deferred list rebuild
void pio_refresh();                      // the configuration changed

const char* pio_pin_name(int slot);      // "IO49"
const char* pio_src_label(int slot, bool axis, char* b, size_t n);   // "IO49 pot" / "IO28 button"
// The pickers contain only the sources existing on the board: position in the list <-> index of the source (axis: SRC_PAXIS, otherwise SRC_PBTN)
bool pio_src_here(bool axis, int idx);
int  pio_src_at(bool axis, int pos);     // -1: no more
int  pio_src_pos(bool axis, int idx);    // -1: not present on this board
const char* const* pio_opts(int* n);     // the buttons: "IO28  (button)", "Exp GP2  (button)"...

lv_obj_t* pio_dbg_list();
lv_obj_t* pio_dbg_back();
lv_obj_t* pio_dbg_btn(const char* what, int i);   // "edit" (pin i), "use", "calstart", "calnext", "calreset"
lv_obj_t* pio_dbg_live(int i);                    // label of the pin's live value (main view)
lv_obj_t* pio_dbg_ads_state();
lv_obj_t* pio_dbg_iox_state();
lv_obj_t* pio_dbg_iox_btns();
lv_obj_t* pio_dbg_title();                    // status row of the ADS1115

} // namespace ui
