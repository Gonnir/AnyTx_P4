#pragma once
// Kezdőképernyő: lapozható oldalak, rajtuk widgetek (botok, trimek, időzítők, link, csatornák,
// virtuális gombok, modell), valamint a szerkesztője (Model > Home screen).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"
#include "../app/home_layout.h"
#include "../app/home_store.h"

namespace ui {

void      home_set_store(HomeStore* s);
void      home_set_image_dir(const char* dir);
void      home_reload_images();                // minden kép újratöltése (pl. a webről feltöltött / cserélt fájl után)
   // a modellképek mappája (SD: <gyökér>/images), lásd model_image.h   // az init() előtt; profilonkénti elrendezés a tárolón (nullptr: csak a RAM-ban)
void      home_profile_deleted(uint16_t vid, uint16_t pid);   // a Profiles menü hívja: a profil elrendezése is törlődik
void      home_profile_saved_new();                           // "Save as new": az új profil a mostani elrendezést kapja
void      home_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*openEditor)());
lv_obj_t* home_root();
const char* home_image_dir();      // a modellképek mappája az SD-n ("": nincs kártya)
void      home_update();          // élő adatok (csak ha a Home látszik)
void      home_tick();            // mindig: virtuális gombok küldése, halasztott újraépítés
void      home_rebuild();         // az elrendezés megváltozott (halasztva épül újra)
uint16_t  home_virt_mask();       // a lenyomott / reteszelt virtuális gombok (bit i = Virt i+1, 16 db)
const HomeLayout* home_layout();
const char* const* home_virt_opts();                     // "Virt 1 (név)" ... "Virt 8" - választólistához (8 elem)
const char* virt_label(int i, char* b, size_t n);
const char* const* home_vax_opts();                      // "VAxis 1 (név)" ... (8 elem)
const char* vax_label(int i, char* b, size_t n);         // forrás-címke: "VAxis 2" vagy "VAxis 2 (Flap)"
int8_t      home_vax_value(int i);                       // a virtuális tengely állása, %        // forrás-címke: "Virt 3" vagy "Virt 3 (Gear)"

// szerkesztő
void homecfg_build(lv_obj_t* parent, void (*onBack)());
void homecfg_open();
void homecfg_close();
void homecfg_update();            // halasztott lista-újraépítés
bool homecfg_is_open();

// teszt-kapcsolók
int       home_dbg_pages();
int       home_dbg_page();
void      home_dbg_goto(int p);
int       home_dbg_overflow(int p);
void      home_set_find_cb(void (*cb)());   // a GPS-widget koppintása: a Find model oldal
const char* home_dbg_telem_text(int p, int i, int k);   // a telemetria-widget k. értékének szövege ("": nincs)      // az oldal oszlopának túlnyúlása px-ben (0: görgetés nélkül kifér)
lv_obj_t* home_dbg_virt(int i);
lv_obj_t* home_dbg_virt_big(int i);
lv_obj_t* home_dbg_vax(int axis, int k);  // az aktuális oldalon: k < 0 a csúszka, 0..5 a kapcsoló gombjai  // ugyanez a nagy változatban (Big virtual buttons)   // az aktuális oldal i. virtuális gombja (nullptr, ha nincs)
lv_obj_t* home_dbg_widget(int page, int idx);
int       home_dbg_widget_type(int page, int idx);
bool      home_dbg_image(int* w, int* h, const char** err, int nth = 0);   // az n-edik képes widget képének mérete / a hiba oka
int       home_dbg_image_loaded();                                       // hány kép van betöltve (gyorsítótár)
lv_obj_t* home_dbg_image_hint();
bool        home_dbg_stick_dot(int p, int i, int which, int* x, int* y);   // a bot pöttye a párna közepéhez képest (which: 0 bal / egyetlen, 1 jobb)
int         home_dbg_stick_bar(int p, int i, int k);                       // a "Stick + channels" k. sávjának értéke (-999: nincs)
const char* home_dbg_stick_cap(int p, int i, int k);
lv_obj_t*   home_dbg_image_sub();                                          // a képes widget alcíme (a bemenet)
lv_obj_t* home_dbg_stat(int i);   // az első Link stats widget i. értéke
lv_obj_t* home_dbg_timer_btn();
int       home_dbg_timer();
bool      home_dbg_arc_visible();
bool      home_dbg_big_visible();
lv_obj_t* homecfg_dbg_list();
int       homecfg_add_index(uint8_t type);   // a widget sora az "Add widget" listában
lv_obj_t* homecfg_dbg_back();
lv_obj_t* homecfg_dbg_btn(const char* what, int i);   // "edit" (oldal i), "addpage", "addw", "up"/"down"/"del" (widget i), "delpage", "rename" (virt i)

} // namespace ui
