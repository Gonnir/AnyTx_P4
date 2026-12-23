#pragma once
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"
#include "../app/panel_prefs.h"
#include "../net/wifi_ctl.h"

namespace ui {

void init(Model* m, LinkClient* link);   // képernyők felépítése (az LVGL inicializálása után)
void set_init_step(void (*fn)(const char* what));   // az init() minden oldal felépítése után hívja (időmérés, a többi taszk szóhoz jut)
void set_page_built(void (*fn)(int page, uint32_t ms));     // egy később felépített oldal ideje (napló)
void set_restart(void (*fn)());                             // újraindítás (téma-váltás után); a prefs mentése után hívódik
void set_wifi(WifiCtl* w);                                  // a Wi-Fi vezérlése (nullptr: nincs Wireless menü); az init() előtt hívandó
void set_prefs(PanelPrefs* p, void (*changed)());   // a panel saját beállításai (fényerő, halványítás); az init() előtt hívandó
// Indulás: boot_begin() (indítóképernyő) -> init() -> boot_build() (az összes menüoldal) -> boot_end() (a kezdőképernyő). A téma már be van állítva.
void boot_begin();
void boot_build();
void boot_end();
bool boot_active();
// Szabad memória (bájt) a System > Device oldalra: a belső RAM és a PSRAM most, és az indulás óta mért legkisebb érték.
struct MemInfo { uint32_t internal = 0, internal_min = 0, psram = 0, psram_min = 0; };
void set_memory(const MemInfo& m);
lv_obj_t* dbg_memory_hint();
void set_battery(bool present, uint32_t pack_mv, uint8_t level);   // akkufigyelő (hw/battery + app/battery.h); present=false: nincs mérés, semmi sem látszik
void update();                           // ~30 Hz-en hívandó: az élő adatokat frissíti a modellből
void onEvent(uint8_t ev, uint16_t arg);  // motor -> UI események (toast-ok)
void set_storage_info(const char* text);  // System > Device > Storage sora (pl. "SD card /anytx")

// A fülsáv balról jobbra (480x800, álló): Home, Channels, Model (modell/profil-beállítások), System (rendszer)
enum Tab { TAB_HOME = 0, TAB_CHANNELS, TAB_MODEL, TAB_SYSTEM, TAB_COUNT };
void goto_tab(int tab);
void open_channel(int ch);               // csatornaszerkesztő megnyitása

// teszt-kapcsolók (a szimulátor ezekkel keres meg elemeket)
lv_obj_t* dbg_tab(int i);
lv_obj_t* dbg_sub_btn(int id);            // almenü-nyitó: 2 Safety, 3 USB options, 4 Device, 5 Display, 6 Battery, 9 Model settings, 10 Flight log, 11 Trims
lv_obj_t* dbg_sub_back();                 // a megnyitott almenü Back gombja
bool      dbg_sub_open();
lv_obj_t* dbg_switch(int id);              // 0 Throttle check, 1 Inactivity alert, 2 Sounds
bool      dbg_visible(lv_obj_t* o);       // maga a sor nincs elrejtve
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
lv_obj_t* dbg_pio_use();        // System > Panel buttons and pots (kapcsoló, a rádióé)
lv_obj_t* dbg_edit_btn(int id);          // a kimenet-szerkesztő: 4 capture, 5 reset, 6 mixes, 7 name, 8 reverse
lv_obj_t* dbg_inputs_button();
lv_obj_t* dbg_curves_button();
lv_obj_t* dbg_gvars_button();
lv_obj_t* dbg_controls_button();
lv_obj_t* dbg_trim_value(int t);         // Model › Trims: a Tn mező
lv_obj_t* dbg_home_arrow(int dir);       // -1 előző, +1 következő időzítő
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
lv_obj_t* dbg_status_pill();                      // a fejléc állapot-pirulájának szövege
lv_obj_t* dbg_wifi_button();
lv_obj_t* dbg_wifi_hint();
lv_obj_t* dbg_diag_button();
lv_obj_t* dbg_restart_button();
lv_obj_t* dbg_usb_port_hint();
lv_obj_t* dbg_safe_button();
lv_obj_t* dbg_reset_button();
lv_obj_t* dbg_cal_button();
lv_obj_t* dbg_wizard_button();
lv_obj_t* dbg_model_set_hint();         // Model > Model settings sor összegzése
lv_obj_t* dbg_timers_button();
lv_obj_t* dbg_sf_button();
lv_obj_t* dbg_capture_all_button();
int       dbg_current_tab();

} // namespace ui
