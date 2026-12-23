#pragma once
// Mixes page (Model › Mixes), following EdgeTX: at most 64 lines for the 16 channels, in order per channel.
// One line: source -> curve -> weight -> offset, with a switch (and delay), slow, Add / Multiply / Replace.
// List (channels) -> the lines of one channel (new line) -> editor of one line.
#include <lvgl.h>
#include <stddef.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void mixes_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void mixes_open(int ch = -1);              // -1: list of the channels; otherwise the channel's lines (Back returns from there to the caller)
void mixes_close();
bool mixes_is_open();
void mixes_refresh();
void mixes_update();                       // live values: the channel's bar in the header, the dot of the curve preview
void mixes_set_curve_opener(void (*fn)(int idx));   // tapping the curve preview: the editor of CVn (idx 0..15)
void mixes_suspend();                      // hides it (while the curve editor is open), the state is kept
void mixes_resume();                       // back to the same place (the line's editor is rebuilt)

const char* mixl_text(const WireMixLine& l, char* b, size_t n);   // "+= I1 Ail  100%  Expo 30  (L2)"
int         mixl_count_to(const Model& m, int ch);                  // how many lines mix this channel
int         mixl_insert(Model& m, LinkClient& link, int ch, const WireMixLine& l);   // new line after the channel's lines; index or -1

lv_obj_t*   mixes_dbg_back();
lv_obj_t*   mixes_dbg_row(int ch);         // channel ch of the list
lv_obj_t*   mixes_dbg_line(int k);         // the k-th line on the channel's page
lv_obj_t*   mixes_dbg_add();
const char* mixes_dbg_hint(int ch);
int         mixes_dbg_level();             // 0 list, 1 channel, 2 line
int         mixes_dbg_sel_line();
bool        mixes_dbg_in_edit();
lv_obj_t*   mixes_dbg_mini();             // card of the curve preview (nullptr if there is no curve)
const char* mixes_dbg_bar_text();
bool        mixes_dbg_bar_visible();

} // namespace ui
