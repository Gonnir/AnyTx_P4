#pragma once
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"
#include "../app/panel_prefs.h"
#include "../net/wifi_ctl.h"

namespace ui {

void init(Model* m, LinkClient* link);   // building the screens (after initialising LVGL)
void set_init_step(void (*fn)(const char* what));   // called by init() after building each page (timing, the other tasks get their turn)
void set_page_built(void (*fn)(int page, uint32_t ms));     // time of a page built later (log)
void set_restart(void (*fn)());                             // restart (after a theme change); called after saving the prefs
void set_wifi(WifiCtl* w);                                  // the Wi-Fi control (nullptr: no Wireless menu); to be called before init()
void set_prefs(PanelPrefs* p, void (*changed)());   // the panel's own settings (brightness, dimming); to be called before init()
// Start-up: boot_begin() (boot screen) -> init() -> boot_build() (all menu pages) -> boot_end() (the home screen). The theme is already set.
void boot_begin();
void boot_build();
void boot_end();
bool boot_active();
// Free memory (bytes) for the System > Device page: internal RAM and PSRAM now, and the smallest value measured since start-up.
struct MemInfo { uint32_t internal = 0, internal_min = 0, psram = 0, psram_min = 0; };
void set_memory(const MemInfo& m);
lv_obj_t* dbg_memory_hint();
void set_battery(bool present, uint32_t pack_mv, uint8_t level);   // battery monitor (hw/battery + app/battery.h); present=false: no measurement, nothing is visible
void update();                           // to be called at ~30 Hz: refreshes the live data from the model
void onEvent(uint8_t ev, uint16_t arg);  // engine -> UI events (toasts)
void set_storage_info(const char* text);  // the System > Device > Storage row (e.g. "SD card /anytx")

// The tab bar from left to right (480x800, portrait): Home, Channels, Model (model/profile settings), System
enum Tab { TAB_HOME = 0, TAB_CHANNELS, TAB_MODEL, TAB_SYSTEM, TAB_COUNT };
void goto_tab(int tab);
void open_channel(int ch);               // opening the channel editor

// test switches (the simulator finds elements with these)
lv_obj_t* dbg_tab(int i);
lv_obj_t* dbg_sub_btn(int id);            // submenu opener: 2 Safety, 3 USB options, 4 Device, 5 Display, 6 Battery, 9 Model settings, 10 Flight log, 11 Trims
lv_obj_t* dbg_sub_back();                 // Back button of the open submenu
bool      dbg_sub_open();
lv_obj_t* dbg_switch(int id);              // 0 Throttle check, 1 Inactivity alert, 2 Sounds
bool      dbg_visible(lv_obj_t* o);       // the row itself is not hidden
lv_obj_t* dbg_row_of(lv_obj_t* f);
bool dbg_thr_warn_visible();
lv_obj_t* dbg_thr_card();
lv_obj_t* dbg_channel_row(int i);
lv_obj_t* dbg_back_button();
lv_obj_t* dbg_save_button();
lv_obj_t* dbg_edit_list();
lv_obj_t* dbg_settings_list(int tab);
int       dbg_tab_of(lv_obj_t* o);
lv_obj_t* dbg_channel_hint(int i);
lv_obj_t* dbg_home_stat(int i);
lv_obj_t* dbg_home_cfg_button();
lv_obj_t* dbg_pio_button();     // System > Panel I/O
lv_obj_t* dbg_pio_use();        // System > Panel buttons and pots (switch, the radio's)
lv_obj_t* dbg_edit_btn(int id);          // the output editor: 4 capture, 5 reset, 6 mixes, 7 name, 8 reverse
lv_obj_t* dbg_inputs_button();
lv_obj_t* dbg_curves_button();
lv_obj_t* dbg_gvars_button();
lv_obj_t* dbg_controls_button();
lv_obj_t* dbg_trim_value(int t);         // Model › Trims: the Tn field
lv_obj_t* dbg_home_arrow(int dir);       // -1 previous, +1 next timer
int       dbg_home_timer();
bool      dbg_home_arc_visible();
bool      dbg_home_big_visible();
lv_obj_t* dbg_sound_button();
lv_obj_t* dbg_telem_button();
lv_obj_t* dbg_logic_button();
lv_obj_t* dbg_find_button();
lv_obj_t* dbg_mixes_button();
lv_obj_t* dbg_profiles_button();
lv_obj_t* dbg_devices_button();     // System › Input device › Input devices
lv_obj_t* dbg_profile_label();
lv_obj_t* dbg_elrs_button();
lv_obj_t* dbg_output_button();
lv_obj_t* dbg_status_pill();                      // text of the header's status pill
lv_obj_t* dbg_wifi_button();
lv_obj_t* dbg_wifi_hint();
lv_obj_t* dbg_diag_button();
lv_obj_t* dbg_restart_button();
lv_obj_t* dbg_usb_port_hint();
lv_obj_t* dbg_safe_button();
lv_obj_t* dbg_reset_button();
lv_obj_t* dbg_cal_button();
lv_obj_t* dbg_wizard_button();
lv_obj_t* dbg_model_set_hint();         // summary of the Model > Model settings row
lv_obj_t* dbg_timers_button();
lv_obj_t* dbg_sf_button();
lv_obj_t* dbg_capture_all_button();
int       dbg_current_tab();

} // namespace ui
