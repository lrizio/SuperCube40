#include "ui.h"
#include <lvgl.h>
#include "config.h"
#include "../hw/display.h"
#include "../modem/mmdvm.h"
#include "../dstar/echo.h"
#include "../net/wifi_mgr.h"
#include "../dmr/dmr_net.h"
#include "../dmr/dmr_voice.h"
#include "../dmr/dmr_db.h"
#include "../dstar/dextra.h"
#include "../net/health.h"
#include "../presets.h"
#include "../screen.h"
#include "../power/power.h"
#include "../hostdb.h"
#include "../profiles.h"
#include "../app.h"
#include "../common_refs.h"
#include "glass.h"
#include "worldmap.h"
#include "../calllog.h"
#include "../devname.h"
#include "../calib.h"
#include <Preferences.h>
#include "../ysf/ysf_net.h"
#include "../dv/dv_link.h"
#include "config.h"
#include "logtee.h"            // LAST include: from here on Serial is the logging tee (browser log viewer)

namespace ui {

// ── palette ──
#define COL_TXT    lv_color_hex(0xE6EDF3)
#define COL_DIM    lv_color_hex(0x9AA7B6)
#define COL_OK     lv_color_hex(0x3DDC84)
#define COL_BAD    lv_color_hex(0xFF5252)
#define COL_WARN   lv_color_hex(0xFFB300)
#define COL_CYAN   lv_color_hex(0x28C8E6)
#define COL_YEL    lv_color_hex(0xFFE000)
#define COL_HEAD   lv_color_hex(0x6FA8FF)      // headings: soft blue, small; the data next to them is bright
#define COL_VAL    lv_color_hex(0xF4F8FF)

// The layout was drawn on a 480x272 grid; X() / Y() scale it to this panel (800x480 or 1024x600), FONT() picks the matching font.
static inline int X(int v) { return v * LCD_W / 480; }
static inline int Y(int v) { return v * LCD_H / 272; }
static const lv_font_t* FONT(int base) {
  if (LCD_W < 640) {   // 480-wide panel: the design sizes as drawn
    switch (base) {
      case 14: return &lv_font_montserrat_14;
      case 16: return &lv_font_montserrat_16;
      case 20: return &lv_font_montserrat_20;
      default: return &lv_font_montserrat_28;
    }
  }
  const bool big = LCD_W >= 1024;
  switch (base) {
    case 14: return big ? &lv_font_montserrat_28 : &lv_font_montserrat_22;
    case 16: return big ? &lv_font_montserrat_30 : &lv_font_montserrat_24;
    case 20: return big ? &lv_font_montserrat_40 : &lv_font_montserrat_32;
    default: return big ? &lv_font_montserrat_48 : &lv_font_montserrat_48;
  }
}
static const int HOME_WELL_H = 164, HOME_BTN_Y = 172, HOME_BTN_H = 32;   // HOME: tall map panel, short buttons
static const int STATUS_H = 28, NAV_H = 36, PAGE_Y = 28, PAGE_H = 208, NPAGES = 5;

static QueueHandle_t cmdQ;
static void post(Cmd c, const char* a = "", const char* b = "") {
  Command m = {}; m.cmd = c; strlcpy(m.a, a, sizeof m.a); strlcpy(m.b, b, sizeof m.b);
  xQueueSend(cmdQ, &m, 0);
}
bool nextCommand(Command& c) { return xQueueReceive(cmdQ, &c, 0) == pdTRUE; }

// ── the "usual 3D look" (same recipe as the MagLoop remote): raised gradient buttons with a dark border and drop shadow that sink
//    when pressed, glass buttons (glass.cpp), recessed dark wells, a blue gradient header with a cyan underline, gradient background ──
enum Col : uint8_t { C_BLUE, C_GREEN, C_RED, C_YELLOW, C_PURPLE, C_ORANGE, NCOL };
static const uint32_t BASE[NCOL] = { 0x2A6FDB, 0x2E9E48, 0xD7231E, 0xF0CD19, 0x6A3FA0, 0xC8651B };
static lv_style_t stWell, stHeader, stGlass, stGlassPressed;

static void initStyles() {
  lv_style_init(&stGlass);               // glass buttons: the face is a picture (glass.cpp), so the style itself draws nothing
  lv_style_set_bg_opa(&stGlass, LV_OPA_TRANSP);
  lv_style_set_border_width(&stGlass, 0);
  lv_style_set_shadow_width(&stGlass, 0);
  lv_style_set_pad_all(&stGlass, 0);
  lv_style_init(&stGlassPressed);        // pushed in: moves down a little (the picture also gets darker)
  lv_style_set_translate_y(&stGlassPressed, Y(3));

  lv_style_init(&stWell);                // recessed panel
  lv_style_set_radius(&stWell, Y(6));
  lv_style_set_bg_opa(&stWell, LV_OPA_COVER);
  lv_style_set_bg_color(&stWell, lv_color_hex(0x02040A));
  lv_style_set_border_width(&stWell, Y(2));
  lv_style_set_border_color(&stWell, lv_color_hex(0x2A364B));
  lv_style_set_pad_all(&stWell, 0);

  lv_style_init(&stHeader);
  lv_style_set_radius(&stHeader, 0);
  lv_style_set_bg_opa(&stHeader, LV_OPA_COVER);
  lv_style_set_bg_color(&stHeader, lv_color_hex(0x2F6FC8));
  lv_style_set_bg_grad_color(&stHeader, lv_color_hex(0x0C2A55));
  lv_style_set_bg_grad_dir(&stHeader, LV_GRAD_DIR_VER);
  lv_style_set_border_width(&stHeader, Y(2));
  lv_style_set_border_side(&stHeader, LV_BORDER_SIDE_BOTTOM);
  lv_style_set_border_color(&stHeader, COL_CYAN);
  lv_style_set_pad_all(&stHeader, 0);
}

// ── widgets ──
static lv_obj_t *pages[NPAGES], *navBtn[NPAGES];
static lv_obj_t *lblTitle, *lblWifi, *chipTx;
static lv_obj_t *lockLayer, *holdProg;                                             // screen lock layer and the hold-progress line (from SuperSpotM)
static lv_obj_t *hBig, *hSub, *hModem, *hCount, *hEcho, *btnMode, *btnArm, *btnLink, *hHd[4], *hHint;   // btnArm is on RADIO, btnLink on HOME
static uint8_t homeView = 0;                                                      // HOME panel: 0 = the caller's region, 1 = the world, 2 = the modem details; a tap steps on
static Col linkCol = C_BLUE;
static Col modeCol = C_BLUE, armCol = C_BLUE, chipCol = C_BLUE, netCol = C_BLUE;
static lv_obj_t* btnNet;
static lv_obj_t *heardAge[5], *heardCall[5], *heardInfo[5], *heardNone;
static lv_obj_t *rVer, *rStat, *rCfg, *rFreq, *rBoot, *rHd[3];
static char bootText[96] = "";
void setBootInfo(const char* reason, uint32_t boots) {
  snprintf(bootText, sizeof bootText, "boot #%lu   last restart: %s", (unsigned long)boots, reason);
  if (rBoot) { displayLock(); lv_label_set_text(rBoot, bootText); displayUnlock(); }
}
static lv_obj_t *wStatus, *wList, *wApBtn;
static lv_obj_t *qrPanel, *qrTitle, *qrJoin, *qrOpen, *qrJoinCap, *qrOpenCap;
static char qrSig[200] = "";
static lv_obj_t *prPanel, *prCur, *prList, *prPwrVal, *prLists;
static int prSel = -1; static char prSig[360] = "";   // prSel -1 = no preset picked: USE then just closes the panel (the typed frequency is already applied)
static lv_obj_t *hRssi;
static lv_obj_t *pfPanel, *pfList, *pfInfo, *pfAutoBtn;
static int pfSel = 0; static char pfSig[400] = "";
static lv_obj_t *scPanel, *scVal, *scNightBtn, *scIdleBtn, *scAlertBtn;
static lv_obj_t *pwPanel, *pwBig, *pwState, *pwBar, *pwArc[3], *pwVal[3], *pwUnit[3], *pwBasis, *pwCal, *pwSrcBtn, *pwCalBtn, *lblBat;   // POWER (INA219 battery monitor)
static lv_obj_t *kbPanel, *kbTitle, *kbTa, *kbKb, *kbShow;
static int kbMode = 0;                                           // 0 = Wi-Fi password, 1 = reflector number, 2 = frequency in MHz, 3 = preset name, 4 = profile name, 5 = D-STAR module letter
static lv_obj_t *lStatus, *lTarget, *lList, *btnRefLink, *btnRefMod, *btnRefProto;
static char rowRef[8][48];
static int  nRef = 0;
static char refSig[160] = "";
static Col  refCol = C_GREEN;
static int curPage = 0;

// Wi-Fi list cache (the callbacks must not touch wifimgr, which belongs to the main task)
static const int MAXROWS = 12;
static char rowSsid[MAXROWS][33];
static bool rowOpen[MAXROWS], rowSaved[MAXROWS];
static int  nRows = 0;
static char wSel[33] = "";
static char kbSsid[33] = "";
static char listSig[600] = "";

static void setText(lv_obj_t* l, const char* t) { if (strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t); }
static lv_obj_t* mkLabel(lv_obj_t* p, const lv_font_t* f, lv_color_t c, int x, int y, int w) {
  lv_obj_t* l = lv_label_create(p);
  lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, c, 0);
  lv_obj_set_pos(l, x, y); if (w) lv_obj_set_width(l, w);
  lv_label_set_text(l, "");
  return l;
}
static lv_obj_t* mkHead(lv_obj_t* p, const char* t, int x, int y) {
  lv_obj_t* l = lv_label_create(p);
  lv_obj_set_style_text_font(l, FONT(14), 0); lv_obj_set_style_text_color(l, COL_HEAD, 0);
  lv_obj_set_pos(l, x, y); lv_label_set_text(l, t);
  return l;
}
static lv_obj_t* mkWell(lv_obj_t* parent, int x, int y, int w, int h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_add_style(o, &stWell, 0);
  lv_obj_set_pos(o, x, y); lv_obj_set_size(o, w, h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}
// Glass button (glass.cpp paints the face). The colour lives in the object's user data. The text is plain white over a soft shadow:
// children 0 and 1 are the shadow copies, child 2 the text itself.
static void paintGlass(lv_layer_t* layer, const lv_area_t* a, Col col, bool pressed) {
  const int w = lv_area_get_width(a), h = lv_area_get_height(a);
  const lv_image_dsc_t* img = glass::face(w, h, BASE[col]);
  if (img) { lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d); d.src = img; lv_draw_image(layer, &d, a); }
  else { lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = glass::radius(w, h); r.bg_color = lv_color_hex(BASE[col]); lv_draw_rect(layer, &r, a); }   // no memory: plain
  if (pressed) { lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = glass::radius(w, h); r.bg_color = lv_color_black(); r.bg_opa = LV_OPA_40; lv_draw_rect(layer, &r, a); }
}
static void cbGlassDraw(lv_event_t* e) {
  lv_obj_t* b = (lv_obj_t*)lv_event_get_current_target(e);
  Col col = (Col)(intptr_t)lv_obj_get_user_data(b);
  if (lv_obj_has_state(b, LV_STATE_CHECKED)) col = C_RED;                       // the active tab (only tabs are ever checked)
  lv_area_t a; lv_obj_get_coords(b, &a);
  paintGlass(lv_event_get_layer(e), &a, col, lv_obj_has_state(b, LV_STATE_PRESSED));
}
static lv_obj_t* mkBtn(lv_obj_t* parent, const char* text, int x, int y, int w, int h, lv_event_cb_t cb, intptr_t ud,
                       Col col = C_BLUE, const lv_font_t* font = nullptr) {
  if (!font) font = FONT(16);
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_add_style(b, &stGlass, 0);
  lv_obj_add_style(b, &stGlassPressed, LV_STATE_PRESSED);
  lv_obj_set_pos(b, x, y); lv_obj_set_size(b, w, h);
  lv_obj_set_user_data(b, (void*)(intptr_t)col);
  for (int i = 0; i < 3; i++) {
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(l, i == 2 ? lv_color_white() : lv_color_black(), 0);
    lv_obj_set_style_text_opa(l, i == 2 ? LV_OPA_COVER : i == 1 ? LV_OPA_70 : LV_OPA_TRANSP, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, i == 1 ? 2 : 0, i == 1 ? 2 : 0);
  }
  lv_obj_add_event_cb(b, cbGlassDraw, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)ud);
  return b;
}
static void btnText(lv_obj_t* b, const char* t) {
  for (int i = 0; i < 3; i++) { lv_obj_t* l = lv_obj_get_child(b, i); if (strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t); }
}
static void btnColor(lv_obj_t* b, Col* cur, Col nw) {
  if (*cur == nw) return;
  lv_obj_set_user_data(b, (void*)(intptr_t)nw); lv_obj_invalidate(b);
  *cur = nw;
}
static lv_obj_t* mkPage(int i) {
  lv_obj_t* p = lv_obj_create(lv_screen_active());
  lv_obj_remove_style_all(p);
  lv_obj_set_pos(p, 0, Y(PAGE_Y)); lv_obj_set_size(p, X(480), Y(PAGE_H));
  lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
  if (i != 0) lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
  pages[i] = p;
  return p;
}

void showPage(int i) {
  curPage = i;
  for (int k = 0; k < NPAGES; k++) {
    if (k == i) { lv_obj_remove_flag(pages[k], LV_OBJ_FLAG_HIDDEN); lv_obj_add_state(navBtn[k], LV_STATE_CHECKED); }
    else        { lv_obj_add_flag(pages[k], LV_OBJ_FLAG_HIDDEN);    lv_obj_remove_state(navBtn[k], LV_STATE_CHECKED); }
    lv_obj_invalidate(navBtn[k]);                                // a glass button has no style that changes with the state
  }
  if (i == 3) post(Cmd::WIFI_SCAN);                              // opening the WiFi page refreshes the list
  if (lockLayer) lv_obj_move_foreground(lockLayer);              // a page opened by command while locked stays locked
}
int currentPage() { return curPage; }

// ── callbacks (LVGL task: only post commands / touch UI state) ──
static void cbNav(lv_event_t* e)    { showPage((int)(intptr_t)lv_event_get_user_data(e)); }
static void cbMode(lv_event_t*);                                 // opens the mode list (defined with the other pop-ups below)
static void cbArm(lv_event_t*)      { post(Cmd::ARM_TOGGLE); }
static void cbReplay(lv_event_t*)   { post(Cmd::REPLAY); }
static void cbCfg(lv_event_t*)      { post(Cmd::MODEM_CONFIG); }
static void cbReset(lv_event_t*)    { post(Cmd::MODEM_RESET); }
static void cbClear(lv_event_t*)    { post(Cmd::CLEAR_COUNTERS); }
static void cbNet(lv_event_t*)      { post(Cmd::NET_TOGGLE); }
static bool ysfMode(); static dv::Link* dvl();                 // defined further down
static void cbHomeLink(lv_event_t*) {                       // HOME LINK / UNLINK: as NET, but with no D-STAR reflector chosen yet it opens the REFLECT page
  const mmdvm::RfConfig& c = mmdvm::config();
  if (!c.dmr && !dvl() && !ysfMode() && !dextra::wanted() && !dextra::name()[0]) { showPage(4); return; }
  post(Cmd::NET_TOGGLE);
}
static void cbScan(lv_event_t*)     { post(Cmd::WIFI_SCAN); }
static void cbAp(lv_event_t*)       { post(Cmd::WIFI_AP); }
static void cbQr(lv_event_t*)       { qrSig[0] = 0; lv_obj_remove_flag(qrPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbQrClose(lv_event_t*)  { lv_obj_add_flag(qrPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbHeardRow(lv_event_t* e) { char a[8]; snprintf(a, sizeof a, "%d", (int)(intptr_t)lv_event_get_user_data(e)); post(Cmd::HEARD_LINK, a); }
// profiles panel (PROFILES button on the HOME page)
static void cbPfOpen(lv_event_t*)   { pfSig[0] = 0; lv_obj_remove_flag(pfPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbPfClose(lv_event_t*)  { lv_obj_add_flag(pfPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbPfRow(lv_event_t* e)  { pfSel = (int)(intptr_t)lv_event_get_user_data(e); pfSig[0] = 0; }
static void cbPfUse(lv_event_t*)    { char a[8]; snprintf(a, sizeof a, "%d", pfSel); post(Cmd::PROFILE_USE, a); lv_obj_add_flag(pfPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbPfDel(lv_event_t*)    { char a[8]; snprintf(a, sizeof a, "%d", pfSel); post(Cmd::PROFILE_DEL, a); pfSel = 0; }
static void cbPfAuto(lv_event_t*)   { char a[8]; snprintf(a, sizeof a, "%d", pfSel); post(Cmd::PROFILE_BIND, a); }
static void cbPfSave(lv_event_t*) {
  kbMode = 4;
  lv_label_set_text(kbTitle, "Name for this profile");
  lv_textarea_set_text(kbTa, "");
  lv_textarea_set_password_mode(kbTa, false);
  lv_obj_add_flag(kbShow, LV_OBJ_FLAG_HIDDEN);
  lv_keyboard_set_mode(kbKb, LV_KEYBOARD_MODE_TEXT_LOWER);
  lv_obj_remove_flag(kbPanel, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(kbPanel);
}
// screen panel (opened by tapping the title in the header)
static void cbScOpen(lv_event_t*)   { lv_obj_remove_flag(scPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbScClose(lv_event_t*)  { lv_obj_add_flag(scPanel, LV_OBJ_FLAG_HIDDEN); }
// power panel (opened from the SCREEN panel or by tapping the battery figure in the header)
static void cbPwOpen(lv_event_t*)   { lv_obj_remove_flag(pwPanel, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(pwPanel); }
static void cbPwClose(lv_event_t*)  { lv_obj_add_flag(pwPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbPwSrc(lv_event_t*)    { power::requestNextForce(); }
// A tap starts a calibration run. Cancelling takes a long press: one stray touch must not throw away hours of a run.
static void cbPwCal(lv_event_t*)    { if (power::calState() == power::Cal::OFF) power::requestCal(); }
static void cbPwCalHold(lv_event_t* e) {
  static uint32_t startMs = 0;
  static bool armed = false;                                  // pressed while there was a run to cancel
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) { startMs = millis(); armed = power::calState() != power::Cal::OFF; }
  else if (code == LV_EVENT_PRESSING && armed && millis() - startMs >= 1500) {
    armed = false;
    lv_indev_wait_release(lv_indev_active());                 // lifting the finger must not start a new run
    power::requestCal();
  }
}
// A 270 degree dial with the value in the middle and the unit under it. 100 px across.
static void mkGauge(lv_obj_t* p, int i, int x, int y, int lo, int hi) {
  lv_obj_t* a = lv_arc_create(p);
  lv_obj_set_pos(a, x, y); lv_obj_set_size(a, 100, 100);
  lv_arc_set_bg_angles(a, 135, 45);
  lv_arc_set_range(a, lo, hi); lv_arc_set_value(a, lo);
  lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_pad_all(a, 0, LV_PART_MAIN);
  lv_obj_set_style_opa(a, LV_OPA_TRANSP, LV_PART_KNOB);
  lv_obj_set_style_arc_width(a, 10, LV_PART_MAIN); lv_obj_set_style_arc_width(a, 10, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(a, lv_color_hex(0x1C2C44), LV_PART_MAIN);
  pwArc[i] = a;
  pwVal[i]  = mkLabel(p, FONT(16), COL_TXT, x, y + 34, 100);
  pwUnit[i] = mkLabel(p, FONT(14), COL_DIM, x, y + 58, 100);
  lv_obj_set_style_text_align(pwVal[i], LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_align(pwUnit[i], LV_TEXT_ALIGN_CENTER, 0);
}
static void setGauge(int i, int v, uint32_t color, const char* val, const char* unit) {
  lv_arc_set_value(pwArc[i], v);                              // LVGL clamps it to the dial's range
  lv_obj_set_style_arc_color(pwArc[i], lv_color_hex(color), LV_PART_INDICATOR);
  setText(pwVal[i], val); setText(pwUnit[i], unit);
}
static void cbScPlus(lv_event_t*)   { post(Cmd::SCREEN_DAY_DELTA, "10"); }
static void cbScMinus(lv_event_t*)  { post(Cmd::SCREEN_DAY_DELTA, "-10"); }
static void cbScNight(lv_event_t*)  { post(Cmd::SCREEN_NIGHT); }
static void cbScIdle(lv_event_t*)   { post(Cmd::SCREEN_IDLE); }
static void cbScAlert(lv_event_t*)  { post(Cmd::SCREEN_ALERT); }
// frequency / power / presets panel (opened by a long press on the RADIO button)
static void cbPrOpen(lv_event_t*)   { prSel = -1; prSig[0] = 0; lv_obj_remove_flag(prPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbRadioHold(lv_event_t* e) {                         // long press on the RADIO button: frequency, power and presets
  lv_indev_wait_release(lv_indev_active());                      // the finger is still down: its release must not click anything
  showPage(2); cbPrOpen(e);
}
static void cbPrClose(lv_event_t*)  { lv_obj_add_flag(prPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbPrRow(lv_event_t* e)  { prSel = (int)(intptr_t)lv_event_get_user_data(e); prSig[0] = 0; }
static void cbPrUse(lv_event_t*)    { if (prSel < 0) { lv_obj_add_flag(prPanel, LV_OBJ_FLAG_HIDDEN); return; } char a[8]; snprintf(a, sizeof a, "%d", prSel); post(Cmd::PRESET_USE, a); lv_obj_add_flag(prPanel, LV_OBJ_FLAG_HIDDEN); }
static void cbPrDel(lv_event_t*)    { if (prSel < 0) return; char a[8]; snprintf(a, sizeof a, "%d", prSel); post(Cmd::PRESET_DEL, a); prSel = -1; }
static void cbPrLists(lv_event_t*)  { post(Cmd::HOSTS_UPDATE); }
static void cbPrPlus(lv_event_t*)   { post(Cmd::POWER_DELTA, "10"); }
static void cbPrMinus(lv_event_t*)  { post(Cmd::POWER_DELTA, "-10"); }
static void cbPrSave(lv_event_t*) {
  kbMode = 3;
  lv_label_set_text(kbTitle, "Name for this preset");
  lv_textarea_set_text(kbTa, "");
  lv_textarea_set_password_mode(kbTa, false);
  lv_obj_add_flag(kbShow, LV_OBJ_FLAG_HIDDEN);
  lv_keyboard_set_mode(kbKb, LV_KEYBOARD_MODE_TEXT_LOWER);
  lv_obj_remove_flag(kbPanel, LV_OBJ_FLAG_HIDDEN);
}
static void cbForget(lv_event_t*)   { if (wSel[0]) post(Cmd::WIFI_FORGET, wSel); }

static void markSelected() {
  for (uint32_t i = 0; i < lv_obj_get_child_count(wList); i++) {
    lv_obj_t* b = lv_obj_get_child(wList, i);
    const bool sel = (int)i < nRows && strcmp(rowSsid[i], wSel) == 0;
    lv_color_t base = lv_color_hex(BASE[C_BLUE]);
    lv_obj_set_style_bg_opa(b, sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(b, lv_color_lighten(base, 70), 0);
    lv_obj_set_style_bg_grad_color(b, lv_color_darken(base, 40), 0);
    lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_text_color(b, lv_color_white(), 0);
  }
}
static void cbRow(lv_event_t* e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i >= 0 && i < nRows) { strlcpy(wSel, rowSsid[i], sizeof wSel); markSelected(); }
}
static void cbConnect(lv_event_t*) {
  if (!wSel[0]) return;
  int idx = -1;
  for (int i = 0; i < nRows; i++) if (strcmp(rowSsid[i], wSel) == 0) idx = i;
  if (idx >= 0 && rowSaved[idx]) { post(Cmd::WIFI_CONNECT_SAVED, wSel); return; }
  if (idx >= 0 && rowOpen[idx])  { post(Cmd::WIFI_CONNECT_NEW, wSel, ""); return; }
  strlcpy(kbSsid, wSel, sizeof kbSsid);                          // secured, not saved: ask for the password
  char t[64]; snprintf(t, sizeof t, "Password for %s", kbSsid);
  lv_label_set_text(kbTitle, t);
  lv_textarea_set_text(kbTa, "");
  lv_textarea_set_password_mode(kbTa, true);
  kbMode = 0; lv_obj_remove_flag(kbShow, LV_OBJ_FLAG_HIDDEN); lv_keyboard_set_mode(kbKb, LV_KEYBOARD_MODE_TEXT_LOWER);
  lv_obj_remove_flag(kbPanel, LV_OBJ_FLAG_HIDDEN);
}
static void cbRefType(lv_event_t*) {                             // LINK page: type a reflector number with the on-screen keyboard
  kbMode = 1;
  { const mmdvm::RfConfig& c = mmdvm::config();
    lv_label_set_text(kbTitle, c.m17 ? "M17 reflector and module, e.g. VK7 C" : (c.p25 || c.nxdn) ? "Talkgroup, or TG@host:port" : c.dmr ? "Talkgroup number, e.g. 505" : "Reflector number, e.g. 757"); }
  lv_textarea_set_text(kbTa, "");
  lv_textarea_set_password_mode(kbTa, false);
  lv_obj_add_flag(kbShow, LV_OBJ_FLAG_HIDDEN);
  lv_keyboard_set_mode(kbKb, mmdvm::config().m17 ? LV_KEYBOARD_MODE_TEXT_UPPER : LV_KEYBOARD_MODE_SPECIAL);   // digits first; "abc" switches to letters
  lv_obj_remove_flag(kbPanel, LV_OBJ_FLAG_HIDDEN);
}
static void cbFreq(lv_event_t*) {                                // RADIO page: tap the frequency to type a new one
  kbMode = 2;
  lv_label_set_text(kbTitle, "Frequency in MHz (VHF or UHF), e.g. 145.500");
  lv_textarea_set_text(kbTa, "");
  lv_textarea_set_password_mode(kbTa, false);
  lv_obj_add_flag(kbShow, LV_OBJ_FLAG_HIDDEN);
  lv_keyboard_set_mode(kbKb, LV_KEYBOARD_MODE_NUMBER);
  lv_obj_remove_flag(kbPanel, LV_OBJ_FLAG_HIDDEN);
}
static void cbRefModule(lv_event_t*) {
  const mmdvm::RfConfig& c = mmdvm::config();
  if (c.m17 || (c.ysf && !c.dstar && !c.dmr)) { post(Cmd::REF_MODULE); return; }      // YSF: the button still steps through the rooms
  kbMode = 5;                                                              // D-STAR: type the module letter
  lv_label_set_text(kbTitle, "Module letter (A-Z)");
  lv_textarea_set_text(kbTa, "");
  lv_textarea_set_password_mode(kbTa, false);
  lv_obj_add_flag(kbShow, LV_OBJ_FLAG_HIDDEN);
  lv_keyboard_set_mode(kbKb, LV_KEYBOARD_MODE_TEXT_UPPER);
  lv_obj_remove_flag(kbPanel, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(kbPanel);
}
static void cbRefLink(lv_event_t*)   { post(Cmd::REF_LINK); }
static void cbRefProto(lv_event_t*)  { post(Cmd::REF_PROTO); }
static void cbRefRow(lv_event_t* e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i >= 0 && i < nRef) post(Cmd::REF_PICK, rowRef[i]);
}
// ── pop-ups: the mode list and the common reflectors. They are built when opened and deleted when closed, because widgets that
//    only sit hidden still cost internal RAM (about 18 KB for these two), which the web server needs ──
static lv_obj_t* popup = nullptr;
static int popupMode = 0;                                        // the mode in use when it was opened
static int modeNum(const mmdvm::RfConfig& c) {                  // 1 D-STAR, 2 YSF, 3 DMR, 4 P25, 5 NXDN, 6 M17
  return c.p25 ? 4 : c.nxdn ? 5 : c.m17 ? 6 : c.dmr ? 3 : (c.ysf && !c.dstar) ? 2 : 1;
}
static void closePopup() { if (popup) { lv_obj_delete_async(popup); popup = nullptr; } }   // async: called from its own buttons
static void cbPopupClose(lv_event_t*) { closePopup(); }
static bool openPopup(const char* title) {
  if (popup) return false;
  popupMode = modeNum(mmdvm::config());
  popup = lv_obj_create(lv_screen_active());
  lv_obj_remove_style_all(popup);
  lv_obj_set_pos(popup, 0, 0); lv_obj_set_size(popup, LCD_W, LCD_H);
  lv_obj_set_style_bg_opa(popup, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(popup, lv_color_hex(0x03060D), 0);
  lv_obj_remove_flag(popup, LV_OBJ_FLAG_SCROLLABLE);
  lv_label_set_text(mkLabel(popup, FONT(16), COL_CYAN, X(8), Y(6), X(464)), title);
  mkBtn(popup, "CLOSE", X(166), Y(224), X(148), Y(42), cbPopupClose, 0, C_RED);
  return true;
}
// CALIBRATE (button on the RADIO page): find the receive offset with the radio transmitting (calib.cpp does the work)
static lv_obj_t *calMsg, *calBig, *calBar, *calInfo, *calGoBtn;
static void cbCalGo(lv_event_t*) { if (calib::state() == calib::State::DONE) calib::requestSave(); else if (!calib::active()) calib::requestStart(); }
static void cbCalGone(lv_event_t*) { calib::requestCancel(); calMsg = calBig = calBar = calInfo = calGoBtn = nullptr; }   // closing drops an unsaved result
static void cbCalOpen(lv_event_t*) {
  if (!openPopup("CALIBRATE")) return;
  lv_obj_add_event_cb(popup, cbCalGone, LV_EVENT_DELETE, nullptr);
  calMsg = mkLabel(popup, FONT(20), COL_TXT, X(10), Y(34), X(460));
  lv_label_set_long_mode(calMsg, LV_LABEL_LONG_WRAP);
  calBig = mkLabel(popup, FONT(28), COL_YEL, X(10), Y(104), X(460));
  lv_obj_t* track = mkWell(popup, X(10), Y(150), X(460), Y(16));
  calBar = lv_obj_create(track); lv_obj_remove_style_all(calBar);
  lv_obj_set_pos(calBar, 0, 0); lv_obj_set_size(calBar, 0, Y(16));
  lv_obj_set_style_bg_color(calBar, COL_CYAN, 0); lv_obj_set_style_bg_opa(calBar, LV_OPA_COVER, 0);
  calInfo = mkLabel(popup, FONT(16), COL_CYAN, X(10), Y(178), X(460));
  calGoBtn = mkBtn(popup, "START", X(10), Y(224), X(148), Y(42), cbCalGo, 0, C_GREEN);
}
static void updateCal() {
  if (!calMsg) return;
  const calib::State cs = calib::state();
  const mmdvm::RfConfig& c = mmdvm::config();
  char b[80];
  const char* go = "START";
  if (!calib::supported()) {
    setText(calMsg, "Select a mode first."); setText(calBig, ""); setText(calInfo, "");
  } else if (calib::active()) {
    setText(calMsg, "Hold the PTT on your radio. If it times out, press it again at once.");
    snprintf(b, sizeof b, "%+ld Hz", calib::offsetNow()); setText(calBig, b);
    snprintf(b, sizeof b, "%s pass   good frames %d of %d", cs == calib::State::COARSE ? "first" : "second", calib::stepGood(), calib::stepAll()); setText(calInfo, b);
    go = "...";
  } else if (cs == calib::State::DONE) {
    setText(calMsg, "Done, you can release the PTT. SAVE keeps this offset.");
    snprintf(b, sizeof b, "%+ld Hz", calib::result()); setText(calBig, b);
    snprintf(b, sizeof b, "it was %+ld Hz", calib::previous()); setText(calInfo, b);
    go = "SAVE";
  } else if (cs == calib::State::FAILED) {
    setText(calMsg, calib::failure()); setText(calBig, ""); setText(calInfo, "the offset was not changed");
  } else {
    setText(calMsg, "Finds the best receive offset. Press and hold the PTT, then START. It takes one to two minutes.");
    snprintf(b, sizeof b, "%+ld Hz", (long)c.rxOffsetHz); setText(calBig, b); setText(calInfo, "offset in use now");
  }
  btnText(calGoBtn, go);
  lv_obj_set_width(calBar, X(460) * calib::progress() / 100);
}
static void cbMdPick(lv_event_t* e) {
  char a[4]; snprintf(a, sizeof a, "%d", (int)(intptr_t)lv_event_get_user_data(e)); post(Cmd::MODE_SET, a);
  closePopup();
}
static void cbMode(lv_event_t*) {                               // the MODE button: the list of modes, two columns of three
  if (!openPopup("SELECT MODE")) return;
  static const char* const MD[6] = { "D-STAR", "YSF", "DMR", "P25", "NXDN", "M17" };
  static const Col MC[6] = { C_GREEN, C_PURPLE, C_ORANGE, C_RED, C_BLUE, C_YELLOW };   // the colours the MODE button takes
  for (int i = 0; i < 6; i++) {
    lv_obj_t* b = mkBtn(popup, MD[i], X(10 + (i % 2) * 238), Y(34 + (i / 2) * 60), X(222), Y(48), cbMdPick, i + 1, MC[i], FONT(20));
    if (i + 1 == popupMode) { lv_obj_set_style_outline_color(b, COL_YEL, 0); lv_obj_set_style_outline_pad(b, Y(2), 0); lv_obj_set_style_outline_width(b, Y(3), 0); }   // yellow ring: the mode in use
  }
}
static void cbCmPick(lv_event_t* e) {                            // same command as a tap on a recent entry
  const int i = (int)(intptr_t)lv_event_get_user_data(e);
  int n = 0; const refs::Common* l = refs::list(popupMode, n);
  if (i < n && popupMode == modeNum(mmdvm::config())) post(Cmd::REF_PICK, l[i].code);   // not if the mode changed under the pop-up
  closePopup();
}
static void cbCmOpen(lv_event_t*) {                              // COMMON on the LINK page: two columns of four
  static const char* const MN[] = { "", "D-STAR", "YSF", "DMR", "P25", "NXDN", "M17" };
  const int m = modeNum(mmdvm::config());
  char t[64]; snprintf(t, sizeof t, "COMMON %s %s - tap one", MN[m], (m >= 3 && m <= 5) ? "TALKGROUPS" : "REFLECTORS");
  if (!openPopup(t)) return;
  int n = 0; const refs::Common* l = refs::list(m, n);
  for (int i = 0; i < n && i < 8; i++)
    mkBtn(popup, l[i].label, X(6 + (i % 2) * 238), Y(34 + (i / 2) * 46), X(230), Y(38), cbCmPick, i, C_BLUE, FONT(14));
}
static void cbKb(lv_event_t* e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_READY) {
    if (kbMode == 5) { const char* t = lv_textarea_get_text(kbTa); if (t[0]) { char a[2] = { t[0], 0 }; post(Cmd::REF_MODULE, a); } }
    else if (kbMode == 4) post(Cmd::PROFILE_SAVE, lv_textarea_get_text(kbTa));
    else if (kbMode == 3) post(Cmd::PRESET_SAVE, lv_textarea_get_text(kbTa));
    else if (kbMode == 2) post(Cmd::SET_FREQ, lv_textarea_get_text(kbTa));
    else if (kbMode == 1) post(Cmd::REF_SELECT_TEXT, lv_textarea_get_text(kbTa));
    else post(Cmd::WIFI_CONNECT_NEW, kbSsid, lv_textarea_get_text(kbTa));
    lv_textarea_set_text(kbTa, ""); lv_obj_add_flag(kbPanel, LV_OBJ_FLAG_HIDDEN);
  }
  else if (code == LV_EVENT_CANCEL) { lv_textarea_set_text(kbTa, ""); lv_obj_add_flag(kbPanel, LV_OBJ_FLAG_HIDDEN); }
}
static void cbShowPw(lv_event_t*) { lv_textarea_set_password_mode(kbTa, !lv_textarea_get_password_mode(kbTa)); }

// Glass keys for the on-screen keyboard: a button matrix draws its keys itself, so each key's fill task is replaced by a glass face
// (the key's label is drawn after it). Letter keys are blue-grey, mode keys that are active are green.
static void cbKeyDraw(lv_event_t* e) {
  lv_obj_t* kb = (lv_obj_t*)lv_event_get_current_target(e);
  lv_draw_task_t* task = lv_event_get_draw_task(e);
  lv_draw_dsc_base_t* base = (lv_draw_dsc_base_t*)lv_draw_task_get_draw_dsc(task);
  if (base->part != LV_PART_ITEMS || lv_draw_task_get_type(task) != LV_DRAW_TASK_TYPE_FILL) return;
  lv_draw_fill_dsc_t* fill = (lv_draw_fill_dsc_t*)lv_draw_task_get_draw_dsc(task);
  fill->opa = LV_OPA_TRANSP;
  const uint32_t id = base->id1;
  const bool checked = lv_buttonmatrix_has_button_ctrl(kb, id, LV_BUTTONMATRIX_CTRL_CHECKED);
  const bool pressed = lv_obj_has_state(kb, LV_STATE_PRESSED) && lv_buttonmatrix_get_selected_button(kb) == id;
  lv_area_t a; lv_draw_task_get_area(task, &a);
  const int w = lv_area_get_width(&a), h = lv_area_get_height(&a);
  const lv_image_dsc_t* img = glass::face(w, h, checked ? BASE[C_GREEN] : 0x3A4A66);
  if (img) { lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d); d.src = img; lv_draw_image(base->layer, &d, &a); }
  else     { lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = Y(6); r.bg_color = lv_color_hex(checked ? BASE[C_GREEN] : 0x3A4A66); lv_draw_rect(base->layer, &r, &a); }
  if (pressed) { lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r); r.radius = glass::radius(w, h); r.bg_color = lv_color_white(); r.bg_opa = LV_OPA_30; lv_draw_rect(base->layer, &r, &a); }
}
static void styleKeyboard(lv_obj_t* kb) {
  lv_obj_add_style(kb, &stWell, 0);
  lv_obj_set_style_pad_all(kb, Y(3), 0);
  lv_obj_set_style_pad_gap(kb, Y(3), 0);
  lv_obj_set_style_radius(kb, Y(6), LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_ITEMS);          // there must be a fill task for cbKeyDraw to replace
  lv_obj_set_style_border_width(kb, 0, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
  lv_obj_set_style_text_color(kb, lv_color_white(), LV_PART_ITEMS);
  lv_obj_add_flag(kb, LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);
  lv_obj_add_event_cb(kb, cbKeyDraw, LV_EVENT_DRAW_TASK_ADDED, nullptr);
}

// ── build ──
// Screen lock: a long press anywhere on the home page locks the screen, another long press anywhere unlocks it. While locked a see-through
// layer above everything swallows all touches; the home page stays live underneath. Saved: a restart comes back locked.
static const uint32_t LOCK_HOLD_MS = 1500;
static uint32_t holdStartMs = 0;
static bool holdDone = false;
static void cbHold(lv_event_t* e);
static void saveLock(bool on) { Preferences p; if (p.begin("uilock", false)) { if (p.getBool("on", false) != on) p.putBool("on", on); p.end(); } }
static bool savedLock() { Preferences p; bool on = false; if (p.begin("uilock", false)) { on = p.getBool("on", false); p.end(); } return on; }
static void setLocked(bool on) {
  if (on == (lockLayer != nullptr)) return;
  saveLock(on);
  if (!on) { lv_obj_delete_async(lockLayer); lockLayer = nullptr; Serial.println("[ui] screen unlocked"); return; }
  lockLayer = lv_obj_create(lv_screen_active());          // on the screen itself, so screenshots show it
  lv_obj_remove_style_all(lockLayer);
  lv_obj_set_pos(lockLayer, 0, 0); lv_obj_set_size(lockLayer, LCD_W, LCD_H);
  lv_obj_add_flag(lockLayer, LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(lockLayer, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(lockLayer, cbHold, LV_EVENT_ALL, nullptr);
  const int top = Y(PAGE_Y + HOME_BTN_Y - 2);                          // in place of the home buttons and the page bar: says that the screen is locked
  lv_obj_t* bar = mkWell(lockLayer, 0, top, LCD_W, LCD_H - top);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0x0A1428), 0); lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* t = mkLabel(bar, FONT(28), COL_WARN, 0, Y(HOME_BTN_H < 40 ? 5 : 14), LCD_W - 4); lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_text(t, "SCREEN LOCKED");
  t = mkLabel(bar, FONT(16), COL_DIM, 0, Y(HOME_BTN_H < 40 ? 32 : 48), LCD_W - 4); lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_text(t, "long press to unlock");
  Serial.println("[ui] screen locked");
}
static void cbHold(lv_event_t* e) {
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) { holdStartMs = millis(); holdDone = false; }
  else if (code == LV_EVENT_PRESSING && !holdDone) {
    const uint32_t held = millis() - holdStartMs;
    if (held >= LOCK_HOLD_MS) {
      holdDone = true;
      lv_indev_wait_release(lv_indev_active());          // lifting the finger must not also count as a tap
      lv_obj_add_flag(holdProg, LV_OBJ_FLAG_HIDDEN);
      setLocked(!lockLayer);
    } else if (held > 350) {                             // not for an ordinary tap: a line grows along the bottom while held
      lv_obj_remove_flag(holdProg, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(holdProg);
      lv_obj_set_width(holdProg, LCD_W * held / LOCK_HOLD_MS);
    }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) lv_obj_add_flag(holdProg, LV_OBJ_FLAG_HIDDEN);
}
static void holdWatch(lv_obj_t* o) {                         // every touchable part of the home page
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) lv_obj_add_event_cb(o, cbHold, LV_EVENT_ALL, nullptr);
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) holdWatch(lv_obj_get_child(o, i));
}

static void applyHomeView() {
  lv_obj_t* det[] = { hBig, hRssi, hHd[0], hHd[1], hHd[2], hHd[3], hSub, hModem, hCount, hEcho, hHint };
  const bool homeMap = homeView != 2;
  for (lv_obj_t* o : det) if (homeMap) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
  worldmap::show(homeMap);
}
static void cbHomeView(lv_event_t*) {                         // a short tap on the HOME panel: caller's region -> world -> modem details (a long press is the screen lock)
  homeView = (homeView + 1) % 3; applyHomeView();
  Preferences p; if (p.begin("uihome", false)) { p.putUChar("view", homeView); p.end(); }
}

void init() {
  cmdQ = xQueueCreate(8, sizeof(Command));
  displayLock();
  initStyles();
  lv_display_t* disp = lv_display_get_default();
  lv_display_set_theme(disp, lv_theme_default_init(disp, lv_palette_main(LV_PALETTE_BLUE), lv_palette_main(LV_PALETTE_RED), true, FONT(16)));
  lv_obj_t* scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x03060D), 0);               // gradient background
  lv_obj_set_style_bg_grad_color(scr, lv_color_hex(0x0A1428), 0);
  lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_pad_all(scr, 0, 0);
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

  // header
  lv_obj_t* bar = lv_obj_create(scr);
  lv_obj_remove_style_all(bar);
  lv_obj_add_style(bar, &stHeader, 0);
  lv_obj_set_pos(bar, 0, 0); lv_obj_set_size(bar, X(480), Y(STATUS_H));
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
  lblTitle = mkLabel(bar, FONT(14), lv_color_white(), X(8), Y(5), X(172));
  char t[48]; snprintf(t, sizeof t, "SuperCube40 v%s", FW_VERSION); lv_label_set_text(lblTitle, t);
  chipTx = mkBtn(bar, "RX only", X(184), Y(1), X(138), Y(22), cbArm, 0, C_BLUE, FONT(14));
  lblWifi = mkLabel(bar, FONT(16), COL_WARN, X(330), Y(3), X(146));
  lblBat = mkLabel(bar, FONT(14), lv_color_white(), X(436), Y(5), X(40));          // battery level, only with the INA219; tap for the power panel
  lv_obj_set_style_text_align(lblBat, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_add_flag(lblBat, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(lblBat, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_ext_click_area(lblBat, 10); lv_obj_add_event_cb(lblBat, cbPwOpen, LV_EVENT_CLICKED, nullptr);

  // pages
  lv_obj_t* p = mkPage(0);                                                       // HOME
  lv_obj_t* well = mkWell(p, X(6), Y(2), X(468), Y(HOME_WELL_H));
  hBig   = mkLabel(well, FONT(28), COL_TXT, X(8), Y(2), X(340));
  hRssi  = mkLabel(well, FONT(20), COL_OK, X(340), Y(8), X(120)); lv_obj_set_style_text_align(hRssi, LV_TEXT_ALIGN_RIGHT, 0);
  hHd[0] = mkHead(well, "RF", X(8), Y(43));    hSub   = mkLabel(well, FONT(16), COL_VAL, X(76), Y(41), X(388));
  hHd[1] = mkHead(well, "MODEM", X(8), Y(65)); hModem = mkLabel(well, FONT(16), COL_VAL, X(76), Y(63), X(388));
  hHd[2] = mkHead(well, "FRAMES", X(8), Y(87)); hCount = mkLabel(well, FONT(16), COL_VAL, X(76), Y(85), X(388));
  hHd[3] = mkHead(well, "LINK", X(8), Y(109)); hEcho  = mkLabel(well, FONT(16), COL_DIM, X(76), Y(107), X(388));
  lv_label_set_long_mode(hSub, LV_LABEL_LONG_CLIP); lv_label_set_long_mode(hModem, LV_LABEL_LONG_CLIP); lv_label_set_long_mode(hCount, LV_LABEL_LONG_CLIP);
  lv_label_set_long_mode(hEcho, LV_LABEL_LONG_SCROLL_CIRCULAR);          // a long message scrolls along its own line
  hHint  = mkLabel(well, FONT(14), COL_DIM, X(340), Y(27), X(120)); lv_obj_set_style_text_align(hHint, LV_TEXT_ALIGN_RIGHT, 0); lv_label_set_text(hHint, "tap: map");
  worldmap::create(well, X(468) - Y(2) * 2, Y(HOME_WELL_H) - Y(2) * 2, { FONT(28), FONT(20), FONT(16), FONT(14) }, HOME_WELL_H > 150);   // the caller map (SuperSpotM); tall panel: pole to pole
  { Preferences pv; if (pv.begin("uihome", false)) { homeView = pv.getUChar("view", 0) % 3; pv.end(); } }
  applyHomeView();
  lv_obj_add_flag(well, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(well, cbHomeView, LV_EVENT_SHORT_CLICKED, nullptr);
  btnMode = mkBtn(p, "MODE", X(8), Y(HOME_BTN_Y), X(148), Y(HOME_BTN_H), cbMode, 0);
  btnLink = mkBtn(p, "LINK", X(166), Y(HOME_BTN_Y), X(148), Y(HOME_BTN_H), cbHomeLink, 0);   // link / unlink the reflector (DMR: the network), as RADIO > NET
  mkBtn(p, "PROFILES", X(324), Y(HOME_BTN_Y), X(148), Y(HOME_BTN_H), cbPfOpen, 0, C_PURPLE);
  if (!holdProg) {
    holdProg = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(holdProg);
    lv_obj_set_pos(holdProg, 0, LCD_H - 8); lv_obj_set_size(holdProg, 0, 8);
    lv_obj_set_style_bg_color(holdProg, COL_CYAN, 0); lv_obj_set_style_bg_opa(holdProg, LV_OPA_COVER, 0);
    lv_obj_remove_flag(holdProg, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(holdProg, LV_OBJ_FLAG_HIDDEN);
  }
  holdWatch(p);

  p = mkPage(1);                                                                 // HEARD
  well = mkWell(p, X(6), Y(2), X(468), Y(192));
  for (int i = 0; i < 5; i++) {                                                  // a tap on a reflector call links that reflector
    lv_obj_t* r = lv_obj_create(well); lv_obj_remove_style_all(r);
    lv_obj_set_pos(r, 0, Y(4 + i * 36)); lv_obj_set_size(r, X(456), Y(36)); lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r, cbHeardRow, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  }
  for (int i = 0; i < 5; i++) {
    heardAge[i]  = mkLabel(well, FONT(14), COL_HEAD, X(8), Y(12 + i * 36), X(70));
    heardCall[i] = mkLabel(well, FONT(20), COL_YEL, X(82), Y(8 + i * 36), X(160));
    heardInfo[i] = mkLabel(well, FONT(16), COL_VAL, X(246), Y(4 + i * 36), X(216));       // two lines
    lv_label_set_long_mode(heardCall[i], LV_LABEL_LONG_CLIP); lv_label_set_long_mode(heardInfo[i], LV_LABEL_LONG_CLIP);
  }
  heardNone = mkLabel(well, FONT(20), COL_DIM, X(82), Y(8), X(380));   // its own full-width label: the callsign column is too narrow for it

  p = mkPage(2);                                                                 // RADIO
  well = mkWell(p, X(6), Y(2), X(468), Y(138));
  rFreq = mkLabel(well, FONT(20), COL_YEL, X(8), Y(4), X(340));
  lv_label_set_long_mode(rFreq, LV_LABEL_LONG_CLIP);             // frequency, power, presets: FREQ button here, or hold the RADIO button
  mkBtn(well, "FREQ", X(352), Y(0), X(108), Y(32), cbPrOpen, 0, C_PURPLE, FONT(14));
  rVer  = mkLabel(well, FONT(14), COL_DIM, X(8), Y(34), X(450));
  rHd[0] = mkHead(well, "STATE", X(8), Y(75));  rStat = mkLabel(well, FONT(16), COL_VAL, X(76), Y(73), X(388));
  rHd[1] = mkHead(well, "CONFIG", X(8), Y(97)); rCfg  = mkLabel(well, FONT(16), COL_VAL, X(76), Y(95), X(388));
  rHd[2] = mkHead(well, "BOOT", X(8), Y(119));  rBoot = mkLabel(well, FONT(14), COL_DIM, X(76), Y(119), X(388));
  lv_label_set_long_mode(rStat, LV_LABEL_LONG_CLIP); lv_label_set_long_mode(rCfg, LV_LABEL_LONG_CLIP); lv_label_set_long_mode(rBoot, LV_LABEL_LONG_CLIP);
  lv_label_set_text(rBoot, bootText);
  // six buttons, each as wide as its longest text needs (DISARM TX, LINK: OFF), as on SuperSpotM
  mkBtn(p, "CONFIG", X(6), Y(146), X(66), Y(46), cbCfg, 0, C_BLUE, FONT(14));
  mkBtn(p, "RESET", X(77), Y(146), X(56), Y(46), cbReset, 0, C_BLUE, FONT(14));
  btnArm = mkBtn(p, "ARM TX", X(138), Y(146), X(88), Y(46), cbArm, 0, C_BLUE, FONT(14));   // arms the D-STAR echo test / replay (10 min)
  mkBtn(p, "REPLAY", X(231), Y(146), X(66), Y(46), cbReplay, 0, C_BLUE, FONT(14));
  btnNet = mkBtn(p, "NET: OFF", X(302), Y(146), X(78), Y(46), cbNet, 0, C_BLUE, FONT(14));
  mkBtn(p, "CALIBRATE", X(385), Y(146), X(89), Y(46), cbCalOpen, 0, C_ORANGE, FONT(14));

  p = mkPage(3);                                                                 // WIFI
  wStatus = mkLabel(p, FONT(16), COL_CYAN, X(8), Y(2), X(464));
  wList = lv_list_create(p);
  lv_obj_add_style(wList, &stWell, 0);
  lv_obj_set_pos(wList, X(6), Y(26)); lv_obj_set_size(wList, X(468), Y(118));
  mkBtn(p, "SCAN", X(6), Y(150), X(112), Y(44), cbScan, 0);
  mkBtn(p, "CONNECT", X(124), Y(150), X(112), Y(44), cbConnect, 0, C_GREEN);
  mkBtn(p, "FORGET", X(242), Y(150), X(112), Y(44), cbForget, 0, C_RED);
  mkBtn(p, "QR", X(360), Y(150), X(114), Y(44), cbQr, 0, C_PURPLE);
  wApBtn = mkBtn(p, "SETUP AP", X(366), 0, X(108), Y(24), cbAp, 0, C_ORANGE, FONT(14));
  lv_obj_set_width(wStatus, X(356));

  p = mkPage(4);                                                                 // LINK (D-STAR reflectors)
  lStatus = mkLabel(p, FONT(14), COL_CYAN, X(8), Y(2), X(464));
  lv_label_set_long_mode(lStatus, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lTarget = mkLabel(p, FONT(28), COL_YEL, X(8), Y(20), X(346));
  lv_label_set_long_mode(lTarget, LV_LABEL_LONG_CLIP);
  lList = lv_list_create(p);
  lv_obj_add_style(lList, &stWell, 0);
  lv_obj_set_pos(lList, X(6), Y(58)); lv_obj_set_size(lList, X(468), Y(86));
  mkBtn(p, "TYPE", X(6), Y(150), X(108), Y(44), cbRefType, 0);
  btnRefProto = mkBtn(p, "PROTO: XRF", X(120), Y(150), X(116), Y(44), cbRefProto, 0, C_ORANGE, FONT(14));
  btnRefMod = mkBtn(p, "MODULE: D", X(242), Y(150), X(116), Y(44), cbRefModule, 0, C_PURPLE, FONT(14));
  btnRefLink = mkBtn(p, "LINK", X(364), Y(150), X(110), Y(44), cbRefLink, 0, C_GREEN);
  mkBtn(p, "COMMON", X(364), Y(20), X(110), Y(32), cbCmOpen, 0, C_BLUE, FONT(14));

  // bottom navigation: the active tab is red
  static const char* NAMES[NPAGES] = { "HOME", "HEARD", "RADIO", "WIFI", "REFLECT" };
  for (int i = 0; i < NPAGES; i++) {
    navBtn[i] = mkBtn(scr, NAMES[i], X(i * 96 + 3), Y(PAGE_Y + PAGE_H + 2), X(90), Y(NAV_H - 3), cbNav, i, C_BLUE, FONT(16));
  }
  lv_obj_add_event_cb(navBtn[2], cbRadioHold, LV_EVENT_LONG_PRESSED, nullptr);

  // password keyboard overlay (hidden)
  kbPanel = lv_obj_create(scr);
  lv_obj_remove_style_all(kbPanel);
  lv_obj_set_pos(kbPanel, 0, 0); lv_obj_set_size(kbPanel, LCD_W, LCD_H);
  lv_obj_set_style_bg_opa(kbPanel, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(kbPanel, lv_color_hex(0x03060D), 0);
  lv_obj_set_style_bg_grad_color(kbPanel, lv_color_hex(0x0A1428), 0);
  lv_obj_set_style_bg_grad_dir(kbPanel, LV_GRAD_DIR_VER, 0);
  lv_obj_remove_flag(kbPanel, LV_OBJ_FLAG_SCROLLABLE);
  kbTitle = mkLabel(kbPanel, FONT(16), COL_CYAN, X(8), Y(4), X(464));
  kbTa = lv_textarea_create(kbPanel);
  lv_obj_set_pos(kbTa, X(6), Y(26)); lv_obj_set_size(kbTa, X(388), Y(38));
  lv_obj_add_style(kbTa, &stWell, 0);
  lv_obj_set_style_text_color(kbTa, COL_YEL, 0);
  lv_textarea_set_one_line(kbTa, true); lv_textarea_set_max_length(kbTa, 63); lv_textarea_set_password_mode(kbTa, true);
  kbShow = mkBtn(kbPanel, "show", X(402), Y(26), X(72), Y(38), cbShowPw, 0);
  kbKb = lv_keyboard_create(kbPanel);
  lv_obj_set_size(kbKb, LCD_W, LCD_H - Y(70));
  lv_obj_align(kbKb, LV_ALIGN_BOTTOM_MID, 0, 0);                   // the keyboard keeps its bottom alignment: do not offset it with set_pos
  lv_keyboard_set_textarea(kbKb, kbTa);
  styleKeyboard(kbKb);
  lv_obj_add_event_cb(kbKb, cbKb, LV_EVENT_READY, nullptr);
  lv_obj_add_event_cb(kbKb, cbKb, LV_EVENT_CANCEL, nullptr);
  lv_obj_add_flag(kbPanel, LV_OBJ_FLAG_HIDDEN);

  // frequency / power / presets panel (hidden)
  prPanel = lv_obj_create(scr);
  lv_obj_remove_style_all(prPanel);
  lv_obj_set_pos(prPanel, 0, 0); lv_obj_set_size(prPanel, LCD_W, LCD_H);
  lv_obj_set_style_bg_opa(prPanel, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(prPanel, lv_color_hex(0x03060D), 0);
  lv_obj_remove_flag(prPanel, LV_OBJ_FLAG_SCROLLABLE);
  mkHead(prPanel, "FREQUENCY, POWER AND PRESETS", X(8), Y(4));
  prCur = mkLabel(prPanel, FONT(20), COL_YEL, X(8), Y(22), X(464));
  prList = lv_list_create(prPanel);
  lv_obj_add_style(prList, &stWell, 0);
  lv_obj_set_pos(prList, X(6), Y(52)); lv_obj_set_size(prList, X(292), Y(138));
  mkHead(prPanel, "POWER", X(312), Y(54));
  prPwrVal = mkLabel(prPanel, FONT(28), COL_VAL, X(312), Y(70), X(160));
  mkBtn(prPanel, "-", X(306), Y(108), X(78), Y(40), cbPrMinus, 0, C_BLUE, FONT(20));
  mkBtn(prPanel, "+", X(392), Y(108), X(78), Y(40), cbPrPlus, 0, C_BLUE, FONT(20));
  mkBtn(prPanel, "TYPE FREQ", X(306), Y(152), X(164), Y(38), cbFreq, 0, C_PURPLE);
  mkBtn(prPanel, "USE", X(6), Y(194), X(112), Y(40), cbPrUse, 0, C_GREEN);
  mkBtn(prPanel, "SAVE", X(124), Y(194), X(112), Y(40), cbPrSave, 0, C_BLUE);
  mkBtn(prPanel, "DELETE", X(242), Y(194), X(112), Y(40), cbPrDel, 0, C_RED);
  mkBtn(prPanel, "BACK", X(360), Y(194), X(114), Y(40), cbPrClose, 0, C_ORANGE);
  prLists = mkLabel(prPanel, FONT(14), COL_CYAN, X(8), Y(248), X(280));            // reflector lists: when they were last updated, and a button to update now
  mkBtn(prPanel, "UPDATE LISTS", X(300), Y(238), X(174), Y(32), cbPrLists, 0, C_PURPLE, FONT(14));
  lv_obj_add_flag(prPanel, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(kbPanel);                                 // the keyboard must stay above this panel

  // profiles panel (hidden)
  pfPanel = lv_obj_create(scr);
  lv_obj_remove_style_all(pfPanel);
  lv_obj_set_pos(pfPanel, 0, 0); lv_obj_set_size(pfPanel, LCD_W, LCD_H);
  lv_obj_set_style_bg_opa(pfPanel, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(pfPanel, lv_color_hex(0x03060D), 0);
  lv_obj_remove_flag(pfPanel, LV_OBJ_FLAG_SCROLLABLE);
  mkHead(pfPanel, "PROFILES", X(8), Y(4));
  pfInfo = mkLabel(pfPanel, FONT(14), COL_YEL, X(8), Y(22), X(464));
  lv_label_set_long_mode(pfInfo, LV_LABEL_LONG_CLIP);
  pfList = lv_list_create(pfPanel);
  lv_obj_add_style(pfList, &stWell, 0);
  lv_obj_set_pos(pfList, X(6), Y(44)); lv_obj_set_size(pfList, X(468), Y(146));
  mkBtn(pfPanel, "USE", X(6), Y(198), X(84), Y(46), cbPfUse, 0, C_GREEN);
  mkBtn(pfPanel, "SAVE", X(96), Y(198), X(84), Y(46), cbPfSave, 0, C_BLUE);
  pfAutoBtn = mkBtn(pfPanel, "AUTO", X(186), Y(198), X(112), Y(46), cbPfAuto, 0, C_PURPLE);
  mkBtn(pfPanel, "DELETE", X(304), Y(198), X(84), Y(46), cbPfDel, 0, C_RED);
  mkBtn(pfPanel, "BACK", X(394), Y(198), X(80), Y(46), cbPfClose, 0, C_ORANGE);
  lv_obj_add_flag(pfPanel, LV_OBJ_FLAG_HIDDEN);

  // screen panel: brightness, night mode, auto dim (hidden)
  scPanel = lv_obj_create(scr);
  lv_obj_remove_style_all(scPanel);
  lv_obj_set_pos(scPanel, 0, 0); lv_obj_set_size(scPanel, LCD_W, LCD_H);
  lv_obj_set_style_bg_opa(scPanel, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(scPanel, lv_color_hex(0x03060D), 0);
  lv_obj_remove_flag(scPanel, LV_OBJ_FLAG_SCROLLABLE);
  mkHead(scPanel, "SCREEN", X(8), Y(4));
  mkHead(scPanel, "BRIGHTNESS", X(12), Y(40));
  scVal = mkLabel(scPanel, FONT(28), COL_VAL, X(12), Y(58), X(200));
  mkBtn(scPanel, "-", X(8), Y(104), X(100), Y(56), cbScMinus, 0, C_BLUE, FONT(28));
  mkBtn(scPanel, "+", X(116), Y(104), X(100), Y(56), cbScPlus, 0, C_BLUE, FONT(28));
  scNightBtn = mkBtn(scPanel, "NIGHT: OFF", X(240), Y(36), X(232), Y(62), cbScNight, 0, C_PURPLE, FONT(20));
  scIdleBtn  = mkBtn(scPanel, "AUTO DIM: OFF", X(240), Y(108), X(232), Y(52), cbScIdle, 0, C_BLUE, FONT(20));
  mkBtn(scPanel, "POWER", X(8), Y(198), X(108), Y(46), cbPwOpen, 0, C_BLUE, FONT(16));
  scAlertBtn = mkBtn(scPanel, "WAKE ON CALL: ON", X(122), Y(198), X(232), Y(46), cbScAlert, 0, C_GREEN, FONT(16));
  mkBtn(scPanel, "BACK", X(360), Y(198), X(114), Y(46), cbScClose, 0, C_ORANGE);
  lv_obj_add_flag(scPanel, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(lblTitle, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(lblTitle, cbScOpen, LV_EVENT_CLICKED, nullptr);        // tap the title

  // power panel: battery level, V / mA / W dials, source and calibration (hidden)
  pwPanel = lv_obj_create(scr);
  lv_obj_remove_style_all(pwPanel);
  lv_obj_set_pos(pwPanel, 0, 0); lv_obj_set_size(pwPanel, LCD_W, LCD_H);
  lv_obj_set_style_bg_opa(pwPanel, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(pwPanel, lv_color_hex(0x03060D), 0);
  lv_obj_remove_flag(pwPanel, LV_OBJ_FLAG_SCROLLABLE);
  mkHead(pwPanel, "POWER", X(8), Y(4));
  pwBig   = mkLabel(pwPanel, FONT(28), COL_YEL, X(8), Y(22), X(130));
  pwState = mkLabel(pwPanel, FONT(14), COL_TXT, X(150), Y(22), X(322));
  lv_label_set_long_mode(pwState, LV_LABEL_LONG_WRAP);
  lv_obj_t* track = mkWell(pwPanel, X(8), Y(60), X(464), Y(12));
  pwBar = lv_obj_create(track); lv_obj_remove_style_all(pwBar);
  lv_obj_set_pos(pwBar, 0, 0); lv_obj_set_size(pwBar, 0, Y(12));
  lv_obj_set_style_bg_opa(pwBar, LV_OPA_COVER, 0);
  mkGauge(pwPanel, 0, 30, Y(80), 3000, 4300);                 // volts (mV)
  mkGauge(pwPanel, 1, 190, Y(80), 0, 1000);                   // mA, either direction
  mkGauge(pwPanel, 2, 350, Y(80), 0, 4000);                   // W (mW)
  pwBasis = mkLabel(pwPanel, FONT(14), COL_DIM, X(8), Y(172), X(464));
  pwCal   = mkLabel(pwPanel, FONT(14), COL_CYAN, X(8), Y(172), X(464));      // takes the basis line's place while there is something to say
  pwSrcBtn = mkBtn(pwPanel, "SOURCE: AUTO", X(8), Y(198), X(200), Y(46), cbPwSrc, 0, C_BLUE, FONT(16));
  pwCalBtn = mkBtn(pwPanel, "CALIBRATE", X(214), Y(198), X(150), Y(46), cbPwCal, 0, C_ORANGE, FONT(16));
  lv_obj_add_event_cb(pwCalBtn, cbPwCalHold, LV_EVENT_ALL, nullptr);
  mkBtn(pwPanel, "BACK", X(370), Y(198), X(102), Y(46), cbPwClose, 0, C_PURPLE);
  lv_obj_add_flag(pwPanel, LV_OBJ_FLAG_HIDDEN);

  // QR overlay: join the unit's setup network / open its browser page (hidden until needed)
  qrPanel = lv_obj_create(scr);
  lv_obj_remove_style_all(qrPanel);
  lv_obj_set_pos(qrPanel, 0, 0); lv_obj_set_size(qrPanel, LCD_W, LCD_H);
  lv_obj_set_style_bg_opa(qrPanel, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(qrPanel, lv_color_hex(0x03060D), 0);
  lv_obj_remove_flag(qrPanel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(qrPanel, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(qrPanel, cbQrClose, LV_EVENT_CLICKED, nullptr);
  qrTitle = mkLabel(qrPanel, FONT(16), COL_CYAN, X(8), Y(4), X(464));
  lv_obj_t** qrs[2] = { &qrJoin, &qrOpen }; const int qx[2] = { 40, 290 };
  const int qrPx = Y(148);
  for (int i = 0; i < 2; i++) {
    lv_obj_t* q = lv_qrcode_create(qrPanel); *qrs[i] = q;
    lv_qrcode_set_size(q, qrPx); lv_qrcode_set_dark_color(q, lv_color_black()); lv_qrcode_set_light_color(q, lv_color_white());
    lv_obj_set_pos(q, X(qx[i] + 74) - qrPx / 2, Y(34)); lv_obj_set_style_border_color(q, lv_color_white(), 0); lv_obj_set_style_border_width(q, Y(6), 0);
    lv_obj_remove_flag(q, LV_OBJ_FLAG_CLICKABLE);
  }
  qrJoinCap = mkLabel(qrPanel, FONT(14), COL_VAL, X(6), Y(198), X(230)); qrOpenCap = mkLabel(qrPanel, FONT(14), COL_VAL, X(246), Y(198), X(230));
  lv_obj_set_style_text_align(qrJoinCap, LV_TEXT_ALIGN_CENTER, 0); lv_obj_set_style_text_align(qrOpenCap, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_add_flag(qrPanel, LV_OBJ_FLAG_HIDDEN);

  showPage(0);
  displayUnlock();
  if (savedLock()) setLocked(true);                  // locked before the restart
}

// ── dynamic content ──
static void rebuildWifiList() {
  lv_obj_clean(wList);
  nRows = wifimgr::scanCount(); if (nRows > MAXROWS) nRows = MAXROWS;
  for (int i = 0; i < nRows; i++) {
    const wifimgr::ScanItem& it = wifimgr::scanItem(i);
    strlcpy(rowSsid[i], it.ssid, sizeof rowSsid[i]); rowOpen[i] = it.open; rowSaved[i] = it.saved;
    char t[96]; snprintf(t, sizeof t, "%.24s%s   %d dBm%s", it.ssid, it.open ? "" : " *", it.rssi, it.saved ? "   saved" : "");
    lv_obj_t* b = lv_list_add_button(wList, nullptr, t);
    lv_obj_add_event_cb(b, cbRow, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  }
  markSelected();
}

static bool ysfMode() { const mmdvm::RfConfig& c = mmdvm::config(); return c.ysf && !c.dstar && !c.dmr; }
static dv::Link* dvl() { const mmdvm::RfConfig& c = mmdvm::config(); return c.p25 ? &dv::p25() : c.nxdn ? &dv::nxdn() : c.m17 ? &dv::m17() : nullptr; }
static const char* modeName(const mmdvm::RfConfig& c) { return c.p25 ? "P25" : c.nxdn ? "NXDN" : c.m17 ? "M17" : c.dmr ? "DMR" : (c.dstar && c.ysf) ? "D-STAR + YSF" : c.ysf ? "YSF" : "D-STAR"; }

// The caller map on HOME (from SuperSpotM): the newest call since the start, or else the last one in the history kept in flash.
// Your own position is the station set on the web page (devname::station(), config.h until saved); callsign devname::ownCall().
static void updateMap(uint32_t now, const mmdvm::Info& m, bool alive, const char* state, lv_color_t stateCol, const char* link, lv_color_t linkCol) {
  static const char* const MN[] = { "", "D-STAR", "DMR", "YSF", "P25", "NXDN", "", "M17" };
  static uint32_t seenMs = 0, moveMs = 0; static uint16_t seenFr = 0;
  static calllog::Rec old; static bool haveOld = false; static uint32_t oldRev = 0;
  worldmap::View v; char call[16] = "", heard[80] = "", ago[24];
  long age = -1; uint8_t mode = 0;
  if (m.heardCount) {
    const mmdvm::Heard& h = m.heard[0];
    if (h.ms != seenMs || h.frames != seenFr) { seenMs = h.ms; seenFr = h.frames; moveMs = now; }     // frames still arriving: on the air
    v.live = now - moveMs < 2500;
    strlcpy(call, h.my, sizeof call); mode = h.mode; age = (long)((now - h.ms) / 1000);
    if (!h.isRf()) strlcpy(heard, h.via, sizeof heard);
    else if (h.rssi) snprintf(heard, sizeof heard, "local RF  %d dBm", mmdvm::rssiDbm(h.rssi)); else strlcpy(heard, "local RF", sizeof heard);
  } else {
    if (oldRev != calllog::revision()) { oldRev = calllog::revision(); haveOld = false; calllog::each(1, [](const calllog::Rec& r, void*) { old = r; haveOld = true; }, nullptr); }
    if (haveOld) {
      strlcpy(call, old.call, sizeof call); mode = old.mode; strlcpy(heard, (old.src & 0x0F) ? old.via : "local RF", sizeof heard);
      const time_t t = time(nullptr); if (old.epoch && t > 1700000000 && (uint32_t)t >= old.epoch) age = (long)((uint32_t)t - old.epoch);
    }
  }
  if (call[0]) {
    if (v.live) strlcpy(ago, "now", sizeof ago); else if (age < 0) strlcpy(ago, "earlier", sizeof ago);
    else if (age < 100) snprintf(ago, sizeof ago, "%ld s ago", age); else if (age < 6000) snprintf(ago, sizeof ago, "%ld min ago", age / 60);
    else if (age < 360000L) snprintf(ago, sizeof ago, "%ld h ago", age / 3600); else snprintf(ago, sizeof ago, "%ld days ago", age / 86400);
    const size_t n = strlen(heard); snprintf(heard + n, sizeof heard - n, "\n%s  %s", mode < 8 ? MN[mode] : "", ago);
  } else strlcpy(heard, "\ntap for details", sizeof heard);
  if (!alive) { v.modem = LV_SYMBOL_CLOSE " No modem"; v.modemCol = COL_BAD; }
  else if (m.cfg == mmdvm::CfgState::DONE) { v.modem = LV_SYMBOL_OK " Modem OK"; v.modemCol = COL_OK; }
  else if (m.cfg == mmdvm::CfgState::FAILED) { v.modem = LV_SYMBOL_CLOSE " Config failed"; v.modemCol = COL_BAD; }
  else { v.modem = "Modem setup"; v.modemCol = COL_WARN; }
  v.state = state; v.stateCol = stateCol; v.link = link; v.linkCol = linkCol; v.call = call; v.heard = heard;
  v.zoom = homeView == 0;
  v.homeSet = true; v.homeCall = devname::ownCall(); v.homeLat = (float)devname::station().lat; v.homeLon = (float)devname::station().lon;
  worldmap::update(v);
}

void update(uint32_t now) {
  updateCal();
  static uint32_t last = 0;
  if (now - last < 150) return;
  last = now;
  // The caller read its clock BEFORE the modem bytes of this loop pass were handled, so a timestamp such as lastRxMs can be 1 ms newer
  // than that value. "now - lastRxMs" then wraps to about 49 days: the screen showed NO MODEM every few seconds. Read the clock again.
  now = millis();

  const mmdvm::Info& m = mmdvm::info();
  const mmdvm::RfConfig& c = mmdvm::config();
  char b[200];

  // WiFi list signature (rebuild only when the structure changes, not on every RSSI wobble)
  char sig[600]; int n = snprintf(sig, sizeof sig, "%d|", wifimgr::scanCount());
  for (int i = 0; i < wifimgr::scanCount() && i < MAXROWS && n < (int)sizeof sig - 50; i++) {
    const wifimgr::ScanItem& it = wifimgr::scanItem(i);
    n += snprintf(sig + n, sizeof sig - n, "%s,%d,%d,%d;", it.ssid, it.open, it.saved, it.rssi / 10);
  }

  displayLock();

  // header
  if (echo::armed()) { snprintf(b, sizeof b, "TX ARMED %um", (unsigned)(echo::armRemainingS() / 60 + 1)); btnColor(chipTx, &chipCol, C_RED); }
  else if ((dextra::linked() && c.dstar && !c.dmr) || (ysfnet::linked() && ysfMode()) || (c.dmr && dmrnet::connected()) || (dvl() && dvl()->linked())) { snprintf(b, sizeof b, "TX live: linked"); btnColor(chipTx, &chipCol, C_GREEN); }
  else               { snprintf(b, sizeof b, "RX only");                                                 btnColor(chipTx, &chipCol, C_BLUE); }
  btnText(chipTx, b);
  if (wifimgr::connected()) {
    const health::Net hn = health::internet(); const int hq = health::quality();
    if (health::anchor().rttMs >= 0) snprintf(b, sizeof b, "%.8s %dms", wifimgr::ssid().c_str(), health::anchor().rttMs);
    else snprintf(b, sizeof b, "%.10s %d", wifimgr::ssid().c_str(), wifimgr::rssi());
    lv_obj_set_style_text_color(lblWifi, (hn == health::Net::CAPTIVE || hn == health::Net::NONE) ? lv_color_hex(0xFF7A74) : hq == 3 ? lv_color_hex(0xFFB300) : hq == 2 ? lv_color_hex(0xE6F58A) : lv_color_hex(0x9CFFC0), 0);
  }
  else                      { snprintf(b, sizeof b, "wifi %s", wifimgr::stateName());                      lv_obj_set_style_text_color(lblWifi, lv_color_hex(0xFFD27A), 0); }
  setText(lblWifi, b);
  {                                                            // battery level next to the Wi-Fi text (only with a current sensor)
    const power::Estimator& pe = power::est();
    const int chg = pe.chargePct();
    const bool show = pe.hasMeter();
    if (show) lv_obj_remove_flag(lblBat, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(lblBat, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(lblWifi, show ? X(104) : X(146));
    lv_label_set_long_mode(lblWifi, LV_LABEL_LONG_CLIP);
    if (chg >= 0) snprintf(b, sizeof b, "%s%d%%", pe.synced() ? "" : "~", chg);
    else if (pe.source() == power::Src::USB) strlcpy(b, "USB", sizeof b);
    else if (pe.early() >= 0) snprintf(b, sizeof b, "~%d%%", pe.early());
    else if (pe.pct() >= 0) snprintf(b, sizeof b, "%d%%", pe.pct());
    else strlcpy(b, "--", sizeof b);
    setText(lblBat, b);
    const int lv = chg >= 0 ? chg : pe.pct();
    const bool in = pe.currentOk() && pe.ma() < -20;
    lv_obj_set_style_text_color(lblBat, in ? lv_color_hex(0x4ADE80) : (lv >= 0 && lv <= 15) ? lv_color_hex(0xFF7A74) : (lv >= 0 && lv <= 30) ? lv_color_hex(0xFFB300) : lv_color_hex(0xFFFFFF), 0);
  }

  const bool alive = m.lastRxMs && (now - m.lastRxMs) < 3000;
  { static bool was = true; static uint32_t drops = 0;           // log every change of what the screen says about the modem
    if (m.gotVersion && alive != was) {
      if (!alive) Serial.printf("[modem] screen shows NO MODEM (#%lu): no frame for %lu ms\n", (unsigned long)++drops, (unsigned long)(now - m.lastRxMs));
      else Serial.println("[modem] answering again");
      was = alive;
    } }
  const bool live = m.activityMs && (now - m.activityMs) < 2500;

  if (curPage == 0) {
    lv_color_t col = COL_TXT;
    if (echo::busy())                                   { snprintf(b, sizeof b, "ECHO TX  %d/%d", echo::txSent(), echo::txTotal()); col = COL_BAD; }
    else if (live && m.heardCount && m.activityMode == mmdvm::MODE_DSTAR && m.heard[0].isRf() && m.heard[0].mode == mmdvm::MODE_DSTAR) {
      const mmdvm::Heard& h = m.heard[0]; snprintf(b, sizeof b, "RX  %s%s%s", h.my, h.sfx[0] ? "/" : "", h.sfx); col = COL_OK;
    }
    else if (live && m.activityMode == mmdvm::MODE_YSF) { snprintf(b, sizeof b, "RX  YSF"); col = COL_OK; }
    else if (live && m.activityMode == mmdvm::MODE_DMR) {
      if (m.heardCount && m.heard[0].isRf() && m.heard[0].mode == mmdvm::MODE_DMR) snprintf(b, sizeof b, "RX  %s", m.heard[0].my); else snprintf(b, sizeof b, "RX  DMR");
      col = COL_OK;
    }
    else if (ysfMode() && ysfnet::linked() && ysfnet::lastCall().lastMs && now - ysfnet::lastCall().lastMs < 2500) {
      snprintf(b, sizeof b, "REF  %s", ysfnet::lastCall().src); col = COL_CYAN;
    }
    else if (dvl() && dvl()->linked() && dvl()->lastCall().lastMs && now - dvl()->lastCall().lastMs < 2500) {
      snprintf(b, sizeof b, "REF  %s", dvl()->lastCall().src); col = COL_CYAN;
    }
    else if (live && dvl() && m.heardCount && m.heard[0].isRf()) { snprintf(b, sizeof b, "RX  %s", m.heard[0].my); col = COL_OK; }
    else if (!c.dmr && !dvl() && dextra::linked() && dextra::lastCall().lastMs && now - dextra::lastCall().lastMs < 2500) {
      snprintf(b, sizeof b, "REF  %s%s%s", dextra::lastCall().my, dextra::lastCall().sfx[0] ? "/" : "", dextra::lastCall().sfx); col = COL_CYAN;
    }
    else if (c.dmr && dmrnet::connected() && dmrnet::lastCall().lastMs && now - dmrnet::lastCall().lastMs < 2500) {
      char nc[12]; if (dmrdb::lookup(dmrnet::lastCall().src, nc, sizeof nc)) snprintf(b, sizeof b, "NET  %s", nc); else snprintf(b, sizeof b, "NET  %lu", (unsigned long)dmrnet::lastCall().src); col = COL_CYAN;
    }
    else if (!alive)                                    { snprintf(b, sizeof b, "NO MODEM"); col = COL_BAD; }
    else                                                { snprintf(b, sizeof b, "Listening"); }
    setText(hBig, b); lv_obj_set_style_text_color(hBig, col, 0);
    char hBigText[64]; strlcpy(hBigText, b, sizeof hBigText);                 // b is reused below; the map's state line needs this
    if (m.rssiRaw && m.rssiMs && now - m.rssiMs < 4000) { const int d = mmdvm::rssiDbm(m.rssiRaw); snprintf(b, sizeof b, "%d dBm", d); setText(hRssi, b); lv_obj_set_style_text_color(hRssi, d >= -80 ? COL_OK : d >= -100 ? COL_WARN : COL_BAD, 0); }
    else setText(hRssi, "");
    if (c.dstar && !c.ysf && m.heardCount && m.heard[0].isRf() && m.heard[0].mode == mmdvm::MODE_DSTAR) {
      const mmdvm::Heard& h = m.heard[0];
      snprintf(b, sizeof b, "%s  to %s  via %s  %u frames  %lus ago", live ? "now" : "last", h.ur, h.rpt1, h.frames, (unsigned long)((now - h.ms) / 1000));
    } else if (c.dmr && m.heardCount && m.heard[0].isRf() && m.heard[0].mode == mmdvm::MODE_DMR) {
      const mmdvm::Heard& h = m.heard[0];
      snprintf(b, sizeof b, "%s  to %s  %s  %u frames  %lus ago", live ? "now" : "last", h.ur, h.rpt1, h.frames, (unsigned long)((now - h.ms) / 1000));
    } else if (dvl()) {
      snprintf(b, sizeof b, "%.4f MHz   %s   simplex", (double)(c.rxHz + c.rxOffsetHz) / 1e6, modeName(c));
    } else if (c.dmr) {
      snprintf(b, sizeof b, "%.4f MHz   DMR   colour code %u   simplex", (double)(c.rxHz + c.rxOffsetHz) / 1e6, c.dmrColorCode);
    } else if (c.ysf && !c.dstar) {
      snprintf(b, sizeof b, "%.4f MHz   YSF   simplex", (double)(c.rxHz + c.rxOffsetHz) / 1e6);
    } else snprintf(b, sizeof b, "%.4f MHz   module %c   simplex", (double)(c.rxHz + c.rxOffsetHz) / 1e6, DSTAR_MODULE);
    setText(hSub, b); lv_obj_set_style_text_color(hSub, live ? COL_OK : COL_VAL, 0);
    const char* cfgTxt = m.cfg == mmdvm::CfgState::DONE ? "config OK" : m.cfg == mmdvm::CfgState::FAILED ? "CONFIG FAILED" : "configuring";
    snprintf(b, sizeof b, "Modem %s  %s  %s", alive ? "answering" : "silent", m.gotStatus ? mmdvm::stateName(mmdvm::statusState()) : "-", cfgTxt);
    setText(hModem, b); lv_obj_set_style_text_color(hModem, (alive && m.cfg == mmdvm::CfgState::DONE) ? COL_OK : (!alive || m.cfg == mmdvm::CfgState::FAILED) ? COL_BAD : COL_WARN, 0);
    if (dvl())
      snprintf(b, sizeof b, "%s frames %lu   lost %lu", modeName(c), (unsigned long)(c.p25 ? m.p25Data : c.nxdn ? m.nxdnData : m.m17Data),
               (unsigned long)(c.p25 ? m.p25Lost : c.nxdn ? m.nxdnLost : m.m17Lost));
    else if (c.dmr)
      snprintf(b, sizeof b, "DMR frames %lu   slot 2: %lu   lost %lu", (unsigned long)m.dmrData, (unsigned long)m.dmrSlot2, (unsigned long)m.dmrLost);
    else if (c.ysf && !c.dstar)
      snprintf(b, sizeof b, "YSF frames %lu   sync %lu   lost %lu", (unsigned long)m.ysfData, (unsigned long)m.ysfSync, (unsigned long)m.ysfLost);
    else
      snprintf(b, sizeof b, "hdr %lu voice %lu eot %lu lost %lu noise %lu", (unsigned long)m.dstarHdr, (unsigned long)m.dstarData,
               (unsigned long)m.dstarEot, (unsigned long)m.dstarLost, (unsigned long)m.dstarNoise);
    setText(hCount, b);
    if (c.m17 && m.gotVersion && !mmdvm::modeSupported(dv::SEL_M17)) strlcpy(b, "M17 needs modem firmware 1.6 or newer", sizeof b);
    else if (dvl()) snprintf(b, sizeof b, "reflector: %s%s%s", dvl()->message(), dvl()->lastTxNote()[0] ? "  | " : "", dvl()->lastTxNote());
    else if (c.dmr) {                                               // the selected talkgroup first, so a long server name is what gets cut
      char tg[24]; if (dmrnet::talkgroup()) snprintf(tg, sizeof tg, "TG %lu", (unsigned long)dmrnet::talkgroup()); else strlcpy(tg, "default TGs", sizeof tg);
      snprintf(b, sizeof b, "%s %s %s%s%s", tg, dmrnet::connected() ? "on" : "-", dmrnet::connected() ? dmrnet::targetName() : dmrnet::message(),
               dmrvoice::lastTxNote()[0] ? "  | " : "", dmrvoice::lastTxNote());
    }
    else if (ysfMode()) snprintf(b, sizeof b, "reflector: %s%s%s", ysfnet::message(), ysfnet::lastTxNote()[0] ? "  | last call not sent: " : "", ysfnet::lastTxNote());
    else if (c.dstar && !c.ysf) snprintf(b, sizeof b, "reflector: %s%s%s", dextra::message(), dextra::lastTxNote()[0] ? "  | last call not sent: " : "", dextra::lastTxNote());
    else snprintf(b, sizeof b, "echo %s   recorded %d   header crc %s", echo::stateName(), echo::recorded(), echo::crcState() == 1 ? "ok" : echo::crcState() == -1 ? "BAD" : "?");
    bool netBad = false;
    {                                                          // internet trouble beats the link text; otherwise show the latency to the linked host
      const health::Net hn = health::internet();
      if (wifimgr::connected() && (hn == health::Net::CAPTIVE || hn == health::Net::NONE)) {
        snprintf(b, sizeof b, "%s", hn == health::Net::CAPTIVE ? "CAPTIVE PORTAL: sign in on a phone, or use another network" : "NO INTERNET behind this Wi-Fi");
        netBad = true;
      } else if (health::hostName()[0] && health::host().rttMs >= 0) {
        const size_t n = strlen(b);
        if (health::host().lossPct > 0) snprintf(b + n, sizeof b - n, "   %d ms, %d%% lost", health::host().rttMs, health::host().lossPct);
        else snprintf(b + n, sizeof b - n, "   %d ms", health::host().rttMs);
      }
    }
    setText(hEcho, b);
    {
      const bool lk = dvl() ? dvl()->linked() : c.dmr ? dmrnet::connected() : ysfMode() ? ysfnet::linked() : dextra::linked();
      const bool wn = dvl() ? dvl()->wanted() : c.dmr ? dmrnet::enabled() : ysfMode() ? ysfnet::wanted() : dextra::wanted();
      const lv_color_t lc = netBad ? COL_BAD : lk ? COL_OK : wn ? COL_WARN : COL_DIM;
      lv_obj_set_style_text_color(hEcho, lc, 0);
      if (homeView != 2) updateMap(now, m, alive, hBigText, col, b, lc);
      const bool reflectorMode = dvl() || c.dmr || ysfMode() || (c.dstar && !c.ysf);
      setText(hHd[3], c.dmr ? "NET" : reflectorMode ? "LINK" : "ECHO");
    }
    snprintf(b, sizeof b, "MODE: %s", (c.dstar && c.ysf) ? "BOTH" : modeName(c));
    btnText(btnMode, b);
    btnColor(btnMode, &modeCol, c.p25 ? C_RED : c.nxdn ? C_BLUE : c.m17 ? C_YELLOW : c.dmr ? C_ORANGE : c.ysf && !c.dstar ? C_PURPLE : (c.dstar && c.ysf) ? C_BLUE : C_GREEN);
    {                                                          // LINK / UNLINK: the reflector, or in DMR the network
      const bool w = c.dmr ? dmrnet::enabled() : dvl() ? dvl()->wanted() : ysfMode() ? ysfnet::wanted() : dextra::wanted();
      const bool l = c.dmr ? dmrnet::connected() : dvl() ? dvl()->linked() : ysfMode() ? ysfnet::linked() : dextra::linked();
      btnText(btnLink, l ? "UNLINK" : w ? "LINKING..." : "LINK");
      btnColor(btnLink, &linkCol, l ? C_GREEN : w ? C_YELLOW : C_BLUE);
    }
  }

  if (curPage == 1) {
    for (int i = 0; i < 5; i++) {
      if (i < m.heardCount) {
        const mmdvm::Heard& h = m.heard[i];
        const unsigned long age = (now - h.ms) / 1000;           // s, m, h, d: "REF 86405s" did not fit and wrapped
        if (age < 100) snprintf(b, sizeof b, "%s %lus", h.src, age); else if (age < 6000) snprintf(b, sizeof b, "%s %lum", h.src, age / 60);
        else if (age < 360000UL) snprintf(b, sizeof b, "%s %luh", h.src, age / 3600); else snprintf(b, sizeof b, "%s %lud", h.src, age / 86400);
        setText(heardAge[i], b);
        lv_obj_set_style_text_color(heardAge[i], h.isRf() ? COL_HEAD : COL_CYAN, 0);
        snprintf(b, sizeof b, "%s%s%s", h.my, h.sfx[0] ? "/" : "", h.sfx); setText(heardCall[i], b);
        {                                                        // a long callsign with suffix: the smaller font instead of cutting it off
          lv_point_t sz; lv_text_get_size(&sz, b, FONT(20), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
          const lv_font_t* f = sz.x > X(160) ? FONT(16) : FONT(20);
          if (lv_obj_get_style_text_font(heardCall[i], LV_PART_MAIN) != f) lv_obj_set_style_text_font(heardCall[i], f, 0);
        }
        lv_obj_set_style_text_color(heardCall[i], h.mode == mmdvm::MODE_DMR ? lv_color_hex(0xFF9A3C) : h.mode == mmdvm::MODE_YSF ? lv_color_hex(0xC9A0FF) : h.mode == mmdvm::MODE_P25 ? lv_color_hex(0xFF8A80) : h.mode == mmdvm::MODE_NXDN ? lv_color_hex(0x80D8FF) : h.mode == mmdvm::MODE_M17 ? lv_color_hex(0xB9F6CA) : COL_YEL, 0);
        // two lines, so that a long reflector / network name does not push the rest off the screen
        if (!h.isRf() && h.mode == mmdvm::MODE_DMR) snprintf(b, sizeof b, "%s\n%s  %u fr", h.via, h.ur, h.frames);
        else if (!h.isRf()) snprintf(b, sizeof b, "%s\n%u fr", h.via, h.frames);
        else if (h.mode == mmdvm::MODE_DMR) snprintf(b, sizeof b, "%s  %s\n%u fr", h.ur, h.rpt1, h.frames);
        else if (h.rssi) snprintf(b, sizeof b, "> %s\n%u fr  %d dBm", h.ur, h.frames, mmdvm::rssiDbm(h.rssi));
        else snprintf(b, sizeof b, "> %s\n%u fr", h.ur, h.frames);
        setText(heardInfo[i], b); lv_obj_set_style_text_color(heardInfo[i], h.isRf() ? COL_VAL : COL_CYAN, 0);
      } else {
        setText(heardAge[i], ""); setText(heardInfo[i], "");
        setText(heardCall[i], "");
      }
    }
    setText(heardNone, m.heardCount ? "" : "nothing heard yet");
  }

  if (curPage == 2) {
    snprintf(b, sizeof b, "%.4f MHz  %s", (double)(c.rxHz + c.rxOffsetHz) / 1e6, modeName(c));
    setText(rFreq, b);
    setText(rVer, m.gotVersion ? m.desc : "no version reply yet");
    snprintf(b, sizeof b, "modes %02X    state %s    flags %02X", mmdvm::statusModes(), mmdvm::stateName(mmdvm::statusState()), mmdvm::statusFlags());
    setText(rStat, m.gotStatus ? b : "no status reply yet");
    snprintf(b, sizeof b, "config %s   NAKs %lu   restarts %lu   buffers %u/%u/%u", m.cfg == mmdvm::CfgState::DONE ? "OK" : "not done", (unsigned long)m.naks,
             (unsigned long)m.reconfigs, m.status[3], m.status[8], m.status[6]);          // D-STAR / DMR slot 2 / YSF free buffer space
    setText(rCfg, b); lv_obj_set_style_text_color(rCfg, (m.cfg == mmdvm::CfgState::DONE && m.naks == 0) ? COL_OK : m.cfg == mmdvm::CfgState::DONE ? COL_WARN : COL_BAD, 0);
    btnText(btnArm, echo::armed() ? "DISARM TX" : "ARM TX");
    btnColor(btnArm, &armCol, echo::armed() ? C_RED : C_BLUE);
    if (c.dmr) {
      btnText(btnNet, dmrnet::enabled() ? (dmrnet::connected() ? "NET: UP" : "NET: ...") : "NET: OFF");
      btnColor(btnNet, &netCol, dmrnet::connected() ? C_GREEN : dmrnet::enabled() ? C_YELLOW : C_BLUE);
    } else {
      const bool w = dvl() ? dvl()->wanted() : ysfMode() ? ysfnet::wanted() : dextra::wanted(), l = dvl() ? dvl()->linked() : ysfMode() ? ysfnet::linked() : dextra::linked();
      btnText(btnNet, w ? (l ? "LINK: UP" : "LINK: ...") : "LINK: OFF");
      btnColor(btnNet, &netCol, l ? C_GREEN : w ? C_YELLOW : C_BLUE);
    }
  }

  if (curPage == 4) {
    static int linkLaid = -1;                                    // 1 = laid out for DMR talkgroups, 0 = for reflectors
    const int wantDmr = c.dmr ? 1 : 0;
    const int layout = dvl() ? 10 + dvl()->modeSel() : wantDmr;
    if (linkLaid != layout) {
      linkLaid = layout; refSig[0] = 0;
      lv_obj_set_width(btnRefProto, X(wantDmr ? 238 : 116));
      if (wantDmr) lv_obj_add_flag(btnRefMod, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(btnRefMod, LV_OBJ_FLAG_HIDDEN);
      if (dvl() && dvl()->modeSel() != dv::SEL_M17) lv_obj_add_flag(btnRefMod, LV_OBJ_FLAG_HIDDEN);
      if (dvl()) lv_obj_add_flag(btnRefProto, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(btnRefProto, LV_OBJ_FLAG_HIDDEN);
    }
    if (dvl()) {                                                            // P25 / NXDN / M17 reflectors
      dv::Link& l = *dvl();
      setText(lStatus, l.message());
      lv_obj_set_style_text_color(lStatus, l.linked() ? COL_OK : l.wanted() ? COL_WARN : COL_CYAN, 0);
      setText(lTarget, l.target()[0] ? l.target() : "no reflector selected");
      if (l.modeSel() == dv::SEL_M17) btnText(btnRefMod, l.moduleLabel());
      btnText(btnRefLink, l.wanted() ? "UNLINK" : "LINK");
      btnColor(btnRefLink, &refCol, l.wanted() ? C_RED : C_GREEN);
      const int rc = min(l.recentCount(), 8);
      char sig[200]; snprintf(sig, sizeof sig, "V%d:%s:", l.modeSel(), l.target());
      for (int i = 0; i < rc; i++) { strlcat(sig, l.recentCode(i), sizeof sig); strlcat(sig, ",", sizeof sig); }
      if (strcmp(sig, refSig) != 0) {
        strlcpy(refSig, sig, sizeof refSig);
        lv_obj_clean(lList);
        nRef = rc;
        for (int i = 0; i < nRef; i++) {
          strlcpy(rowRef[i], l.recentCode(i), sizeof rowRef[i]);
          lv_obj_t* row = lv_list_add_button(lList, nullptr, l.recentLabel(i));
          lv_obj_add_event_cb(row, cbRefRow, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        }
      }
    } else if (c.dmr) {                                                     // talkgroup page
      const char* nt = dmrvoice::lastTxNote();
      snprintf(b, sizeof b, "network: %s%s%s", dmrnet::message(), nt[0] ? "  | " : "", nt);
      setText(lStatus, b);
      lv_obj_set_style_text_color(lStatus, dmrnet::connected() ? COL_OK : dmrnet::enabled() ? COL_WARN : COL_CYAN, 0);
      const uint32_t tg = dmrnet::talkgroup();
      if (tg) snprintf(b, sizeof b, "TG %lu", (unsigned long)tg); else strlcpy(b, "default talkgroups", sizeof b);
      setText(lTarget, b);
      btnText(btnRefProto, "DEFAULT TALKGROUPS");
      btnText(btnRefLink, dmrnet::enabled() ? "DISCONNECT" : "CONNECT");
      btnColor(btnRefLink, &refCol, dmrnet::enabled() ? C_RED : C_GREEN);
      const int rc = min(dmrnet::recentCount(), 8);
      char sig[200]; int o = snprintf(sig, sizeof sig, "T:%lu", (unsigned long)tg);
      for (int i = 0; i < rc && o < (int)sizeof sig - 12; i++) o += snprintf(sig + o, sizeof sig - o, ",%lu", (unsigned long)dmrnet::recentTg(i));
      if (strcmp(sig, refSig) != 0) {
        strlcpy(refSig, sig, sizeof refSig);
        lv_obj_clean(lList);
        nRef = rc;
        for (int i = 0; i < nRef; i++) {
          snprintf(rowRef[i], sizeof rowRef[i], "%lu", (unsigned long)dmrnet::recentTg(i));
          char label[20]; snprintf(label, sizeof label, "TG %s", rowRef[i]);
          lv_obj_t* row = lv_list_add_button(lList, nullptr, label);
          lv_obj_add_event_cb(row, cbRefRow, LV_EVENT_CLICKED, (void*)(intptr_t)i);
          if (dmrnet::recentTg(i) == tg) {
            lv_color_t base = lv_color_hex(BASE[C_BLUE]);
            lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(row, lv_color_lighten(base, 70), 0);
            lv_obj_set_style_bg_grad_color(row, lv_color_darken(base, 40), 0);
            lv_obj_set_style_bg_grad_dir(row, LV_GRAD_DIR_VER, 0);
            lv_obj_set_style_text_color(row, lv_color_white(), 0);
          }
        }
      }
    } else {                                                                // reflector page
      const bool ym = ysfMode();
      setText(lStatus, ym ? ysfnet::message() : dextra::message());
      lv_obj_set_style_text_color(lStatus, (ym ? ysfnet::linked() : dextra::linked()) ? COL_OK : (ym ? ysfnet::wanted() : dextra::wanted()) ? COL_WARN : COL_CYAN, 0);
      const char* tg = ym ? ysfnet::target() : dextra::target();
      setText(lTarget, tg[0] ? tg : "no reflector selected");
      char mb[16]; if (ym) snprintf(mb, sizeof mb, "%s", ysfnet::roomLabel()); else snprintf(mb, sizeof mb, "MODULE: %c", dextra::module()); btnText(btnRefMod, mb);
      { char pb[16]; snprintf(pb, sizeof pb, "PROTO: %s", ym ? ysfnet::protoName() : dextra::protoPrefix()); btnText(btnRefProto, pb); }
      const bool w = ym ? ysfnet::wanted() : dextra::wanted();
      btnText(btnRefLink, w ? "UNLINK" : "LINK");
      btnColor(btnRefLink, &refCol, w ? C_RED : C_GREEN);
      char sig[200] = ""; strlcat(sig, ym ? "Y:" : "D:", sizeof sig);
      const int rc = ym ? ysfnet::recentCount() : dextra::recentCount();
      for (int i = 0; i < rc; i++) { strlcat(sig, ym ? ysfnet::recentCode(i) : dextra::recent(i), sizeof sig); strlcat(sig, ",", sizeof sig); }
      strlcat(sig, tg, sizeof sig);
      if (strcmp(sig, refSig) != 0) {
        strlcpy(refSig, sig, sizeof refSig);
        lv_obj_clean(lList);
        nRef = rc;
        for (int i = 0; i < nRef; i++) {
          strlcpy(rowRef[i], ym ? ysfnet::recentCode(i) : dextra::recent(i), sizeof rowRef[i]);
          lv_obj_t* b = lv_list_add_button(lList, nullptr, ym ? ysfnet::recentLabel(i) : rowRef[i]);
          lv_obj_add_event_cb(b, cbRefRow, LV_EVENT_CLICKED, (void*)(intptr_t)i);
          if (strcmp(ym ? ysfnet::recentLabel(i) : rowRef[i], tg) == 0) {
            lv_color_t base = lv_color_hex(BASE[C_BLUE]);
            lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(b, lv_color_lighten(base, 70), 0);
            lv_obj_set_style_bg_grad_color(b, lv_color_darken(base, 40), 0);
            lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_VER, 0);
            lv_obj_set_style_text_color(b, lv_color_white(), 0);
          }
        }
      }
    }
  }

  if (curPage == 3) {
    if (wifimgr::connected()) snprintf(b, sizeof b, "connected: %s   ip %s", wifimgr::ssid().c_str(), wifimgr::ip().toString().c_str());
    else snprintf(b, sizeof b, "%s", wifimgr::lastMessage());
    setText(wStatus, b);
    // Rebuild the list only when its structure changed AND nobody is touching the screen: rebuilding destroys the rows, which
    // would swallow a tap that is in progress.
    if (strcmp(sig, listSig) != 0 && lv_display_get_inactive_time(nullptr) > 500) { strlcpy(listSig, sig, sizeof listSig); rebuildWifiList(); }
  }
  if (!lv_obj_has_flag(pfPanel, LV_OBJ_FLAG_HIDDEN)) {              // profiles panel
    const int cnt = profiles::count();
    if (pfSel >= cnt) pfSel = 0;
    char sig[400]; int o = snprintf(sig, sizeof sig, "%d|%d|%d", cnt, pfSel, wifimgr::connected());
    for (int i = 0; i < cnt && o < (int)sizeof sig - 80; i++) o += snprintf(sig + o, sizeof sig - o, "|%s,%u,%lu,%s,%s", profiles::get(i).name, profiles::get(i).mode, (unsigned long)profiles::get(i).hz, profiles::get(i).link, profiles::get(i).ssid);
    if (strcmp(sig, pfSig) != 0) {
      strlcpy(pfSig, sig, sizeof pfSig);
      if (cnt == 0) snprintf(b, sizeof b, "None yet: set the unit up, then SAVE");
      else snprintf(b, sizeof b, "Network: %s", wifimgr::connected() ? wifimgr::ssid().c_str() : "(none)");
      setText(pfInfo, b);
      btnText(pfAutoBtn, cnt && profiles::get(pfSel).ssid[0] ? "AUTO: ON" : "AUTO");
      lv_obj_clean(pfList);
      static const char* mn[] = {"?", "D-STAR", "YSF", "DMR", "P25", "NXDN", "M17", "?"};
      for (int i = 0; i < cnt; i++) {
        const profiles::Profile& p = profiles::get(i);
        snprintf(b, sizeof b, "%.12s  %s %.3f %s%s%.12s", p.name, mn[p.mode & 7], p.hz / 1e6, p.link[0] ? p.link : "-", p.ssid[0] ? "  @" : "", p.ssid);
        lv_obj_t* r = lv_list_add_button(pfList, nullptr, b);
        lv_obj_add_event_cb(r, cbPfRow, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        if (i == pfSel) {
          lv_color_t base = lv_color_hex(BASE[C_BLUE]);
          lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(r, lv_color_lighten(base, 70), 0);
          lv_obj_set_style_bg_grad_color(r, lv_color_darken(base, 40), 0); lv_obj_set_style_bg_grad_dir(r, LV_GRAD_DIR_VER, 0);
          lv_obj_set_style_text_color(r, lv_color_white(), 0);
        }
      }
    }
  }
  if (!lv_obj_has_flag(scPanel, LV_OBJ_FLAG_HIDDEN)) {              // screen panel
    snprintf(b, sizeof b, "%d %%", screen::day()); setText(scVal, b);
    btnText(scNightBtn, screen::nightOn() ? "NIGHT: ON" : "NIGHT: OFF");
    const int is = screen::idleS();
    if (is == 0) snprintf(b, sizeof b, "AUTO DIM: OFF"); else if (is < 60) snprintf(b, sizeof b, "AUTO DIM: %d s", is); else snprintf(b, sizeof b, "AUTO DIM: %d min", is / 60);
    btnText(scIdleBtn, b);
    btnText(scAlertBtn, screen::alertOn() ? "WAKE ON CALL: ON" : "WAKE ON CALL: OFF");
  }
  if (!lv_obj_has_flag(pwPanel, LV_OBJ_FLAG_HIDDEN)) {              // power panel
    const power::Estimator& e = power::est();
    const bool usb = e.source() == power::Src::USB;
    const int early = e.early(), pct = early >= 0 ? early : e.pct();          // early: a rough figure while the battery settles
    const int chg = e.chargePct(), shown = chg >= 0 ? chg : pct;              // with a sensor: the counted charge, on USB too
    if (!e.hasMeter()) snprintf(b, sizeof b, "--");
    else if (chg >= 0) snprintf(b, sizeof b, "%s%d%%", e.synced() ? "" : "~", chg); else if (usb) snprintf(b, sizeof b, "USB"); else if (pct < 0) snprintf(b, sizeof b, "--"); else snprintf(b, sizeof b, "%s%d%%", early >= 0 ? "~" : "", pct);
    setText(pwBig, b);
    if (!e.hasMeter() && power::sensorMv() >= 0) snprintf(b, sizeof b, "Sensor found, but it reads only %d mV.%cThe battery must reach it via VIN- and share GND.", power::sensorMv(), 10);
    else if (!e.hasMeter()) snprintf(b, sizeof b, "No current sensor found.%cWire an INA219 to the I2C connector.", 10);
    else if (usb && e.currentOk() && e.ma() < -20) snprintf(b, sizeof b, "On USB.%cCharging at %.0f mA", 10, -e.ma());
    else if (usb && e.full()) snprintf(b, sizeof b, "On USB.%cFully charged.", 10);
    else if (usb) snprintf(b, sizeof b, "On USB. Not charging%c(full, or switch off).", 10);
    else if (pct < 0) snprintf(b, sizeof b, "On battery. Reading it in %d s", e.settleS());
    else if (early >= 0) snprintf(b, sizeof b, "About %d h %02d m left%cSettling, %d s to go", e.earlyMinutes() / 60, e.earlyMinutes() % 60, 10, e.settleS());
    else snprintf(b, sizeof b, "On battery for %lu h %02lu m%cAbout %d h %02d m left", (unsigned long)(e.onBatteryS() / 3600), (unsigned long)(e.onBatteryS() / 60 % 60), 10, e.minutesLeft() / 60, e.minutesLeft() % 60);
    setText(pwState, b);
    lv_obj_set_width(pwBar, shown < 0 ? 0 : X(460) * shown / 100);
    lv_obj_set_style_bg_color(pwBar, shown <= 15 ? lv_color_hex(0xFF7A74) : shown <= 30 ? lv_color_hex(0xFFB300) : lv_color_hex(0x4ADE80), 0);
    {                                                           // green = charging, amber = drawn from the battery
      const float ma = e.ma(), w = e.mv() * ma / 1e6f;
      const uint32_t flow = ma < 0 ? 0x4ADE80 : 0xFFB300;
      if (e.hasMeter()) {
        snprintf(b, sizeof b, "%.2f", e.mv() / 1000.0);
        setGauge(0, e.mv(), e.mv() < 3500 ? 0xFF7A74 : e.mv() < 3700 ? 0xFFB300 : 0x38BDF8, b, "V");
      } else setGauge(0, 3000, 0x38BDF8, "--", "V");
      if (e.currentOk()) {
        snprintf(b, sizeof b, "%.0f", ma); setGauge(1, (int)fabsf(ma), flow, b, "mA");
        snprintf(b, sizeof b, "%.2f", w);  setGauge(2, (int)(fabsf(w) * 1000), flow, b, "W");
      } else { setGauge(1, 0, flow, "--", "mA"); setGauge(2, 0, flow, "--", "W"); }
    }
    if (e.counted()) snprintf(b, sizeof b, "%.0f of %.0f mAh. %s", e.chargeMah(), e.capacityMah(), e.calibrated ? "Calibrated" : "Not calibrated");
    else if (e.hasMeter()) snprintf(b, sizeof b, "INA219. %s %.0f mAh", e.calibrated ? "Calibrated:" : "Not calibrated:", e.capacityMah());
    else b[0] = 0;
    setText(pwBasis, b);
    const power::Cal cs = power::calState();
    char cb2[80];
    if (cs == power::Cal::ARMED) snprintf(cb2, sizeof cb2, "Waiting: unplug a fully charged unit.");
    else if (cs == power::Cal::RUNNING) snprintf(cb2, sizeof cb2, "Calibrating: %d h %02d m so far", power::calMinutes() / 60, power::calMinutes() % 60);
    else if (power::calNote()[0]) snprintf(cb2, sizeof cb2, "Calibration %s", power::calNote());
    else cb2[0] = 0;
    setText(pwCal, cb2);
    if (cb2[0]) lv_obj_add_flag(pwBasis, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(pwBasis, LV_OBJ_FLAG_HIDDEN);
    btnText(pwSrcBtn, e.force() == power::Force::AUTO ? "SOURCE: AUTO" : e.force() == power::Force::USB ? "SOURCE: USB" : "SOURCE: BATTERY");
    btnText(pwCalBtn, cs == power::Cal::OFF ? "CALIBRATE" : "HOLD TO CANCEL");
  }
  if (!lv_obj_has_flag(prPanel, LV_OBJ_FLAG_HIDDEN)) {              // frequency / power / presets panel
    { char lb[48]; hostdb::shortStatus(lb, sizeof lb); setText(prLists, lb); }
    const int cnt = presets::count();
    if (prSel >= cnt) prSel = -1;
    char sig[360]; int o = snprintf(sig, sizeof sig, "%d|%lu|%d|%d", cnt, (unsigned long)c.rxHz, c.powerPct, prSel);
    for (int i = 0; i < cnt && o < (int)sizeof sig - 40; i++) o += snprintf(sig + o, sizeof sig - o, "|%s,%lu,%u", presets::get(i).name, (unsigned long)presets::get(i).hz, presets::get(i).pwr);
    if (strcmp(sig, prSig) != 0) {
      strlcpy(prSig, sig, sizeof prSig);
      snprintf(b, sizeof b, "%.4f MHz   %d %%", c.rxHz / 1e6, c.powerPct); setText(prCur, b);
      snprintf(b, sizeof b, "%d %%", c.powerPct); setText(prPwrVal, b);
      lv_obj_clean(prList);
      for (int i = 0; i < cnt; i++) {
        const presets::Preset& p = presets::get(i);
        snprintf(b, sizeof b, "%.12s  %.4f  %u%%", p.name, p.hz / 1e6, p.pwr);
        lv_obj_t* r = lv_list_add_button(prList, nullptr, b);
        lv_obj_add_event_cb(r, cbPrRow, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        if (i == prSel) {
          lv_color_t base = lv_color_hex(BASE[C_BLUE]);
          lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(r, lv_color_lighten(base, 70), 0);
          lv_obj_set_style_bg_grad_color(r, lv_color_darken(base, 40), 0); lv_obj_set_style_bg_grad_dir(r, LV_GRAD_DIR_VER, 0);
          lv_obj_set_style_text_color(r, lv_color_white(), 0);
        }
      }
    }
  }
  {                                                            // setup network button and the QR overlay (every page)
    const bool ap = wifimgr::apActive();
    static bool apSeen = false;
    if (ap && !apSeen) { qrSig[0] = 0; lv_obj_remove_flag(qrPanel, LV_OBJ_FLAG_HIDDEN); }      // it just came up: show how to join it
    apSeen = ap;
    btnText(wApBtn, ap ? "AP: ON" : "SETUP AP");
    if (!lv_obj_has_flag(qrPanel, LV_OBJ_FLAG_HIDDEN)) {
      char sig[200]; snprintf(sig, sizeof sig, "%d|%s|%s|%d", ap, wifimgr::ip().toString().c_str(), wifimgr::apSsid(), wifimgr::connected());
      if (strcmp(sig, qrSig) != 0) {
        strlcpy(qrSig, sig, sizeof qrSig);
        char data[120], cap[160];
        if (ap) {
          snprintf(data, sizeof data, "WIFI:T:WPA;S:%s;P:%s;;", wifimgr::apSsid(), wifimgr::apPass());
          lv_qrcode_update(qrJoin, data, strlen(data)); lv_obj_remove_flag(qrJoin, LV_OBJ_FLAG_HIDDEN);
          snprintf(cap, sizeof cap, "1  Join this Wi-Fi%c%s%cpassword: %s", 10, wifimgr::apSsid(), 10, wifimgr::apPass());
        } else { lv_obj_add_flag(qrJoin, LV_OBJ_FLAG_HIDDEN); snprintf(cap, sizeof cap, "Setup network is off%cSETUP AP on the WIFI tab%cswitches it on", 10, 10); }
        setText(qrJoinCap, cap);
        if (ap) snprintf(data, sizeof data, "http://%s/", wifimgr::apIp().toString().c_str());
        else if (wifimgr::connected()) snprintf(data, sizeof data, "http://%s/", wifimgr::ip().toString().c_str());
        else data[0] = 0;
        if (data[0]) { lv_qrcode_update(qrOpen, data, strlen(data)); lv_obj_remove_flag(qrOpen, LV_OBJ_FLAG_HIDDEN); snprintf(cap, sizeof cap, "%s  Open the page%c%s", ap ? "2" : "", 10, data); }
        else { lv_obj_add_flag(qrOpen, LV_OBJ_FLAG_HIDDEN); snprintf(cap, sizeof cap, "Not connected to a network"); }
        setText(qrOpenCap, cap);
        setText(qrTitle, ap ? "Scan with the phone camera, in order. Tap to close." : "Scan to open the browser page. Tap to close.");
      }
    }
  }
  displayUnlock();
}

}  // namespace ui
