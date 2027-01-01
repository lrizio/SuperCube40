// The caller map: a world map with the last caller marked, the path from your station to it, and a card with the callsign, country, distance and
// bearing. Uses only LVGL and callloc, so tools/maptest can draw it on a PC.
#pragma once
#include <lvgl.h>
#include <stdint.h>

namespace worldmap {
struct Fonts { const lv_font_t *big, *mid, *text, *small; };
struct View {                          // everything the map shows; strings are copied
  const char* state = "";              // the line under the map: Listening, RX VK3EI, NO MODEM ...
  lv_color_t  stateCol = {};
  const char* modem = "";              // right end of that line: is the modem connected
  lv_color_t  modemCol = {};
  const char* link = "";               // second line: the reflector or network
  lv_color_t  linkCol = {};
  const char* call = "";               // last caller, "" = nobody yet
  const char* heard = "";              // how and when it was heard, two lines
  bool  live = false;                  // on the air right now
  bool  zoom = false;                  // show the caller's region (the world if the place is not known)
  bool  homeSet = false;               // your own position is known
  const char* homeCall = "";
  float homeLat = 0, homeLon = 0;
};
void create(lv_obj_t* parent, int w, int h, const Fonts& f, bool tall = false);    // tall: the picture is half as high as wide (the whole world, pole to pole)
                                                                                       // fills the w x h inside of parent; nothing in it takes touches
void show(bool on);
void update(const View& v);            // display lock held; redraws only what changed
}
