#include "tt_wm.h"
#include "tt_ide.h"
#include "tt_pen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace tt {

namespace {

static constexpr int16_t kBarH   = 18;
static constexpr int16_t kTitleH = 16;
static constexpr int16_t kMinW   = 110;
static constexpr int16_t kMinH   = 70;
static constexpr int16_t kResize = 14;

static bool confirmAction(WindowManager& wm, const char* what) {
  const LakatosApi* os = wm.os;
  if (!os) return true;
  wm.repaintAll();

  os->tft_fill_round_rect(44, 68, 232, 102, 8, 0x18E3);
  os->tft_draw_round_rect(44, 68, 232, 102, 8, LAKATOS_YELLOW);
  os->tft_set_text_datum(LAKATOS_MC_DATUM);
  os->tft_set_text_color(LAKATOS_CYAN, 0x18E3);
  os->tft_draw_string(what, 160, 86, 2);
  os->tft_set_text_color(LAKATOS_WHITE, 0x18E3);
  os->tft_draw_string("Are you sure?", 160, 108, 2);

  // [Cancel] (x=58..148, y=130..158) & [OKAY] (x=172..262, y=130..158)
  os->tft_fill_round_rect(58, 130, 90, 28, 5, 0x2945);
  os->tft_draw_round_rect(58, 130, 90, 28, 5, LAKATOS_WHITE);
  os->tft_set_text_color(LAKATOS_WHITE, 0x2945);
  os->tft_draw_string("Cancel", 103, 144, 2);

  os->tft_fill_round_rect(172, 130, 90, 28, 5, LAKATOS_MAROON);
  os->tft_draw_round_rect(172, 130, 90, 28, 5, LAKATOS_YELLOW);
  os->tft_set_text_color(LAKATOS_WHITE, LAKATOS_MAROON);
  os->tft_draw_string("OKAY", 217, 144, 2);

  while (os->read_touch().touched) os->delay_ms(12);
  bool ok = false;
  for (;;) {
    LakatosTouchSample ts = os->read_touch();
    if (ts.touched && ts.y >= 126 && ts.y <= 162) {
      if (ts.x >= 54 && ts.x <= 152) { ok = false; break; }
      if (ts.x >= 168 && ts.x <= 266) { ok = true; break; }
    }
    os->delay_ms(15);
  }
  while (os->read_touch().touched) os->delay_ms(12);
  wm.prevTouchDown = false;
  wm.needsRedraw = true;
  return ok;
}

static void actExit(WindowManager& wm, void*) {
  if (confirmAction(wm, "Exit")) wm.shouldExit = true;
}
static void actWorkspace(WindowManager& wm, void*) { openWorkspaceWindow(wm); }
static void actBrowser(WindowManager& wm, void*) { openBrowserWindow(wm); }
static void actFindClass(WindowManager& wm, void*) { openBrowserForClass(wm, nullptr); }
static void actTranscript(WindowManager& wm, void*) { openTranscriptWindow(wm); }
static void actToggleMax(WindowManager& wm, void*) {
  wm.maximized = !wm.maximized;
  wm.needsRedraw = true;
}
static void actReloadPrelude(WindowManager& wm, void*) {
  if (!confirmAction(wm, "Reload Prelude")) return;
  TtStr err;
  if (wm.vm.loadPreludeFromVfs(&err)) {
    wm.showBanner("Prelude reloaded");
  } else {
    wm.showBanner(err.size() ? err.c_str() : wm.vm.errMsg);
    wm.vm.clearErr();
  }
}
static void actWipeDefaultLog(WindowManager& wm, void*) {
  if (!confirmAction(wm, "Wipe default.log")) return;
  if (wm.vm.worldPath[0] && wm.vm.deleteVfsFile(wm.vm.worldPath)) {
    wm.showBanner("Wiped default.log");
  } else {
    wm.showBanner("No default.log to wipe");
  }
}
static void actOpenAppClass(WindowManager& wm, void* ctx) {
  const char* cname = (const char*)ctx;
  if (!cname) return;
  TtStr src(cname);
  src.append(" open");
  wm.vm.evalCode(kOopNil, src.c_str());
  if (wm.vm.hasErr) {
    wm.showBanner(wm.vm.errMsg);
    wm.vm.clearErr();
  }
  wm.needsRedraw = true;
}
static void actAppSelector(WindowManager& wm, void* ctx) {
  const char* sel = (const char*)ctx;
  Window* top = wm.topWindow();
  if (!top || !isObj(top->appObj) || !sel) return;
  wm.vm.send(top->appObj, wm.vm.internSym(sel), nullptr, 0);
  if (wm.vm.hasErr) {
    wm.showBanner(wm.vm.errMsg);
    wm.vm.clearErr();
  }
  wm.needsRedraw = true;
}

}  // namespace

WindowManager::WindowManager(VM& v, const LakatosApi* api) : vm(v), os(api) {
  for (int i = 0; i < kMaxWindows; i++) {
    windows[i].id = -1;
    windows[i].alive = false;
    windows[i].title[0] = '\0';
    windows[i].appObj = kOopNil;
    windows[i].winObj = kOopNil;
    windows[i].native = nullptr;
    zOrder[i] = -1;
  }
  banner[0] = '\0';
}

WindowManager::~WindowManager() {
  for (int i = 0; i < kMaxWindows; i++) {
    if (windows[i].alive) closeWindow(i);
  }
}

int WindowManager::openWindow(const char* title, int16_t w, int16_t h,
                              Oop appObj, NativeWinController* native) {
  int slot = -1;
  for (int i = 0; i < kMaxWindows; i++) {
    if (!windows[i].alive) { slot = i; break; }
  }
  if (slot < 0) return -1;

  Window& win = windows[slot];
  win.id = (int16_t)slot;
  win.alive = true;
  if (w < kMinW) w = kMinW;
  if (h < kMinH) h = kMinH;
  if (w > LAKATOS_SCREEN_W - 8) w = LAKATOS_SCREEN_W - 8;
  if (h > LAKATOS_SCREEN_H - kBarH - 6) h = LAKATOS_SCREEN_H - kBarH - 6;

  int16_t casc = (int16_t)((zCount % 4) * 14);
  win.w = w;
  win.h = h;
  win.x = (int16_t)(4 + casc);
  win.y = (int16_t)(kBarH + 4 + casc);
  if (win.x + win.w > LAKATOS_SCREEN_W - 2) win.x = LAKATOS_SCREEN_W - win.w - 2;
  if (win.y + win.h > LAKATOS_SCREEN_H - 2) win.y = LAKATOS_SCREEN_H - win.h - 2;
  if (win.x < 2) win.x = 2;
  if (win.y < kBarH + 2) win.y = kBarH + 2;

  strncpy(win.title, title ? title : "Window", sizeof(win.title) - 1);
  win.title[sizeof(win.title) - 1] = '\0';
  win.appObj = appObj;
  win.native = native;
  win.animIntervalMs = 0;
  win.lastStepMs = os ? os->millis() : 0;
  win.dirty = true;

  auto* wo = reinterpret_cast<ObjWin*>(vm.allocObj(CLS_WIN, OBJ_WIN, 0, sizeof(ObjWin)));
  if (wo) {
    wo->winId = (int16_t)slot;
    win.winObj = oopFromObj(&wo->hdr);
  } else {
    win.winObj = kOopNil;
  }

  zOrder[zCount++] = slot;
  needsRedraw = true;
  return slot;
}

void WindowManager::closeWindow(int slot) {
  if (slot < 0 || slot >= kMaxWindows || !windows[slot].alive) return;
  Window& win = windows[slot];
  if (isObj(win.appObj)) {
    vm.send(win.appObj, vm.internSym("onClose"), nullptr, 0);
    vm.clearErr();
  }
  if (win.native) {
    if (win.native->destroy) win.native->destroy(win.native->ctx);
    free(win.native);
    win.native = nullptr;
  }
  win.alive = false;
  win.appObj = kOopNil;
  win.winObj = kOopNil;

  int dst = 0;
  for (int i = 0; i < zCount; i++) {
    if (zOrder[i] != slot) zOrder[dst++] = zOrder[i];
  }
  zCount = dst;
  needsRedraw = true;
}

void WindowManager::bringToFront(int slot) {
  int pos = -1;
  for (int i = 0; i < zCount; i++) {
    if (zOrder[i] == slot) { pos = i; break; }
  }
  if (pos < 0 || pos == zCount - 1) return;
  for (int i = pos; i < zCount - 1; i++) zOrder[i] = zOrder[i + 1];
  zOrder[zCount - 1] = slot;
  needsRedraw = true;
}

Window* WindowManager::topWindow() {
  if (zCount <= 0) return nullptr;
  int slot = zOrder[zCount - 1];
  return (slot >= 0 && slot < kMaxWindows && windows[slot].alive) ? &windows[slot] : nullptr;
}

void WindowManager::clientRect(const Window& win, int16_t& cx, int16_t& cy,
                               int16_t& cw, int16_t& ch) const {
  if (maximized) {
    cx = 0;
    cy = kBarH;
    cw = LAKATOS_SCREEN_W;
    ch = LAKATOS_SCREEN_H - kBarH;
  } else {
    cx = (int16_t)(win.x + 1);
    cy = (int16_t)(win.y + kTitleH);
    cw = (int16_t)(win.w - 2);
    ch = (int16_t)(win.h - kTitleH - 1);
  }
  if (cw < 4) cw = 4;
  if (ch < 4) ch = 4;
}

void WindowManager::showBanner(const char* msg, uint32_t durationMs) {
  if (!msg) msg = "";
  strncpy(banner, msg, sizeof(banner) - 1);
  banner[sizeof(banner) - 1] = '\0';
  bannerExpireMs = (os ? os->millis() : 0) + durationMs;
  needsRedraw = true;
  if (os && os->serial_write) {
    Window* top = topWindow();
    char logBuf[224];
    int n = snprintf(logBuf, sizeof(logBuf),
                     "[TerseTalk Toast] %s (win='%s', arena=%u/%uB, ext=%uB, freeSys=%uB)\r\n",
                     msg,
                     top ? top->title : "-",
                     (unsigned)vm.heap.usedBytes,
                     (unsigned)vm.heap.totalBytes,
                     (unsigned)vm.heap.externalBytes,
                     (unsigned)(os->free_heap_bytes ? os->free_heap_bytes() : 0u));
    if (n > 0) {
      if (n >= (int)sizeof(logBuf)) n = (int)sizeof(logBuf) - 1;
      os->serial_write(logBuf, (size_t)n);
    }
  }
}

void WindowManager::addMenuItem(const char* label, const char* sel,
                                void (*fn)(WindowManager&, void*), void* ctx) {
  if (menuItemCount >= 16) return;
  MenuItem& mi = menuItems[menuItemCount++];
  strncpy(mi.label, label ? label : "", sizeof(mi.label) - 1);
  mi.label[sizeof(mi.label) - 1] = '\0';
  strncpy(mi.selector, sel ? sel : "", sizeof(mi.selector) - 1);
  mi.selector[sizeof(mi.selector) - 1] = '\0';
  mi.action = fn;
  mi.ctx = ctx ? ctx : (void*)mi.selector;
}

void WindowManager::openGlobalMenu() {
  menuItemCount = 0;
  addMenuItem("Workspace",      "", actWorkspace,     nullptr);
  addMenuItem("Class Browser",  "", actBrowser,       nullptr);
  addMenuItem("Find Class...",  "", actFindClass,     nullptr);
  addMenuItem("Transcript",     "", actTranscript,    nullptr);
  addMenuItem("Graph Plotter",  "", actOpenAppClass,  (void*)"GraphApp");
  addMenuItem("Spirograph",     "", actOpenAppClass,  (void*)"SpiroApp");
  addMenuItem(maximized ? "Restore Win" : "Maximize Win", "", actToggleMax, nullptr);
  addMenuItem("Reload Prelude", "", actReloadPrelude, nullptr);
  addMenuItem("Wipe default.log","", actWipeDefaultLog,nullptr);
  addMenuItem("Exit",           "", actExit,          nullptr);

  menuW = 132;
  menuH = (int16_t)(menuItemCount * 18 + 4);
  if (menuH > LAKATOS_SCREEN_H - kBarH - 4) menuH = LAKATOS_SCREEN_H - kBarH - 4;
  menuX = 2;
  menuY = (int16_t)(kBarH + 1);
  menuOpen = 1;
  needsRedraw = true;
}

void WindowManager::openAppMenu() {
  menuItemCount = 0;
  Window* top = topWindow();
  if (top && top->native && top->native->populateMenu) {
    top->native->populateMenu(top->native->ctx, *this);
  } else if (top && isObj(top->appObj)) {
    Oop lst = vm.send(top->appObj, vm.internSym("appMenu"), nullptr, 0);
    if (!vm.hasErr && isObj(lst) && objFromOop(lst)->format == OBJ_LIST) {
      auto* l = reinterpret_cast<ObjList*>(objFromOop(lst));
      for (uint32_t i = 0; i < l->len && menuItemCount < 12; i++) {
        Oop pair = l->items[i];
        if (isObj(pair) && objFromOop(pair)->format == OBJ_LIST) {
          auto* p = reinterpret_cast<ObjList*>(objFromOop(pair));
          if (p->len >= 2) {
            TtStr lbl = vm.toStdString(p->items[0]);
            TtStr sel = vm.toStdString(p->items[1]);
            addMenuItem(lbl.c_str(), sel.c_str(), actAppSelector, nullptr);
          }
        }
      }
    }
    vm.clearErr();
  }
  if (menuItemCount == 0) {
    showBanner("No App menu for this window", 1800);
    return;
  }

  menuW = 136;
  menuH = (int16_t)(menuItemCount * 18 + 4);
  if (menuH > LAKATOS_SCREEN_H - kBarH - 4) menuH = LAKATOS_SCREEN_H - kBarH - 4;
  menuX = (int16_t)(LAKATOS_SCREEN_W - menuW - 2);
  menuY = (int16_t)(kBarH + 1);
  menuOpen = 2;
  needsRedraw = true;
}

void WindowManager::closeMenu() {
  if (menuOpen) {
    menuOpen = 0;
    needsRedraw = true;
  }
}

static void drawDownWedge(const LakatosApi* os, int x0, int sz, uint16_t fg) {
  int xL = x0 + 2;
  int xR = x0 + sz - 3;
  int xM = (xL + xR) / 2;
  int yT = sz / 4;
  int yB = yT + (sz - 1) / 2;
  os->tft_fill_rect(x0, 0, sz, sz, LAKATOS_BLACK);
  os->tft_draw_fast_h_line(xL, yT, xR - xL + 1, fg);
  os->tft_draw_line(xL, yT, xM, yB, fg);
  os->tft_draw_line(xR, yT, xM, yB, fg);
}

void WindowManager::drawDesktopHeader() {
  if (!os) return;
  os->tft_fill_rect(0, 0, LAKATOS_SCREEN_W, kBarH, LAKATOS_NAVY);
  os->tft_draw_fast_h_line(0, kBarH - 1, LAKATOS_SCREEN_W, LAKATOS_CYAN);

  int csz = lakatos_corner_size(os);
  if (csz > kBarH) csz = kBarH;
  os->tft_set_text_datum(LAKATOS_ML_DATUM);
  os->tft_set_text_color(LAKATOS_WHITE, LAKATOS_NAVY);
  Window* top = topWindow();
  char hdr[48];
  if (top) {
    snprintf(hdr, sizeof(hdr), "TerseTalk: %s", top->title);
  } else {
    snprintf(hdr, sizeof(hdr), "TerseTalk");
  }
  os->tft_draw_string(hdr, csz + 6, kBarH / 2, 1);

  // NW Global Menu Wedge (cyan) & NE App Menu Wedge (white if App/Native menu active, dim otherwise)
  drawDownWedge(os, 0, csz, LAKATOS_CYAN);
  bool hasAppMenu = (top && (isObj(top->appObj) || (top->native && top->native->populateMenu)));
  drawDownWedge(os, LAKATOS_SCREEN_W - csz, csz, hasAppMenu ? LAKATOS_WHITE : LAKATOS_DARKGREY);
}

void WindowManager::drawWindow(int slot, bool isTop) {
  if (!os) return;
  Window& win = windows[slot];
  int16_t cx, cy, cw, ch;
  clientRect(win, cx, cy, cw, ch);

  if (!maximized) {
    uint16_t barCol = isTop ? 0x0339 : LAKATOS_DARKGREY;
    uint16_t brdCol = isTop ? LAKATOS_CYAN : LAKATOS_DARKGREY;
    os->tft_fill_rect(win.x, win.y, win.w, kTitleH, barCol);
    os->tft_draw_rect(win.x, win.y, win.w, win.h, brdCol);
    os->tft_set_text_datum(LAKATOS_ML_DATUM);
    os->tft_set_text_color(LAKATOS_WHITE, barCol);
    os->tft_draw_string(win.title, win.x + 4, win.y + kTitleH / 2, 1);

    // Close box [x]
    int16_t bx = (int16_t)(win.x + win.w - kTitleH);
    os->tft_fill_rect(bx + 1, win.y + 1, kTitleH - 2, kTitleH - 2, LAKATOS_MAROON);
    os->tft_set_text_datum(LAKATOS_MC_DATUM);
    os->tft_set_text_color(LAKATOS_WHITE, LAKATOS_MAROON);
    os->tft_draw_string("x", bx + kTitleH / 2, win.y + kTitleH / 2, 1);
  }

  os->tft_fill_rect(cx, cy, cw, ch, LAKATOS_BLACK);

  if (win.native && win.native->onPaint) {
    win.native->onPaint(win.native->ctx, vm, os, win, cx, cy, cw, ch);
  } else if (isObj(win.appObj)) {
    Oop pen = makeScreenPen(vm, cx, cy, cw, ch);
    TempRootGuard rg(vm, pen);
    vm.send(win.appObj, vm.internSym("onPaint:"), &pen, 1);
    if (vm.hasErr) {
      showBanner(vm.errMsg);
      vm.clearErr();
    }
  }

  if (!maximized) {
    // Resize handle at SE corner
    int16_t rx = (int16_t)(win.x + win.w - 8);
    int16_t ry = (int16_t)(win.y + win.h - 8);
    os->tft_draw_line(rx, ry + 6, rx + 6, ry, LAKATOS_LIGHTGREY);
    os->tft_draw_line(rx + 3, ry + 6, rx + 6, ry + 3, LAKATOS_LIGHTGREY);
  }
  win.dirty = false;
}

void WindowManager::drawDropdownMenu() {
  if (!os || !menuOpen) return;
  os->tft_fill_rect(menuX, menuY, menuW, menuH, 0x18E3);
  os->tft_draw_rect(menuX, menuY, menuW, menuH, LAKATOS_CYAN);
  os->tft_set_text_datum(LAKATOS_ML_DATUM);
  for (int i = 0; i < menuItemCount; i++) {
    int16_t iy = (int16_t)(menuY + 2 + i * 18);
    os->tft_set_text_color(LAKATOS_WHITE, 0x18E3);
    os->tft_draw_string(menuItems[i].label, menuX + 6, iy + 9, 1);
    if (i + 1 < menuItemCount) {
      os->tft_draw_fast_h_line(menuX + 2, iy + 17, menuW - 4, LAKATOS_DARKGREY);
    }
  }
}

void WindowManager::repaintAll() {
  if (!os) return;
  os->tft_fill_rect(0, kBarH, LAKATOS_SCREEN_W, LAKATOS_SCREEN_H - kBarH, 0x0841);
  drawDesktopHeader();

  if (maximized) {
    if (zCount > 0) drawWindow(zOrder[zCount - 1], true);
  } else {
    for (int i = 0; i < zCount; i++) {
      drawWindow(zOrder[i], i == zCount - 1);
    }
  }

  if (menuOpen) drawDropdownMenu();

  if (banner[0] && os->millis() < bannerExpireMs) {
    os->tft_fill_rect(4, LAKATOS_SCREEN_H - 18, LAKATOS_SCREEN_W - 8, 16, LAKATOS_MAROON);
    os->tft_draw_rect(4, LAKATOS_SCREEN_H - 18, LAKATOS_SCREEN_W - 8, 16, LAKATOS_YELLOW);
    os->tft_set_text_datum(LAKATOS_ML_DATUM);
    os->tft_set_text_color(LAKATOS_WHITE, LAKATOS_MAROON);
    os->tft_draw_string(banner, 8, LAKATOS_SCREEN_H - 10, 1);
  } else if (banner[0]) {
    banner[0] = '\0';
  }
  needsRedraw = false;
}

void WindowManager::handleTouchDown(int16_t tx, int16_t ty) {
  int csz = lakatos_corner_size(os);
  int hitSz = (csz < 20) ? 20 : csz;
  if (ty < hitSz && tx < hitSz) {
    if (menuOpen == 1) closeMenu();
    else openGlobalMenu();
    return;
  }
  if (ty < hitSz && tx >= LAKATOS_SCREEN_W - hitSz) {
    if (menuOpen == 2) closeMenu();
    else openAppMenu();
    return;
  }
  if (menuOpen) {
    if (tx >= menuX && tx < menuX + menuW && ty >= menuY && ty < menuY + menuH) {
      int idx = (ty - (menuY + 2)) / 18;
      closeMenu();
      if (idx >= 0 && idx < menuItemCount && menuItems[idx].action) {
        menuItems[idx].action(*this, menuItems[idx].ctx);
      }
      return;
    }
    closeMenu();
    return;
  }

  // Hit-test windows top to bottom
  int hitSlot = -1;
  if (maximized) {
    if (zCount > 0 && ty >= kBarH) hitSlot = zOrder[zCount - 1];
  } else {
    for (int i = zCount - 1; i >= 0; i--) {
      int s = zOrder[i];
      Window& w = windows[s];
      if (tx >= w.x && tx < w.x + w.w && ty >= w.y && ty < w.y + w.h) {
        hitSlot = s;
        break;
      }
    }
  }
  if (hitSlot < 0) return;

  bringToFront(hitSlot);
  Window& win = windows[hitSlot];

  if (!maximized) {
    // Close button
    if (ty < win.y + kTitleH && tx >= win.x + win.w - kTitleH) {
      closeWindow(hitSlot);
      return;
    }
    // Title bar drag
    if (ty < win.y + kTitleH) {
      dragMode = DragMode::MOVE_WIN;
      dragSlot = hitSlot;
      dragStartX = tx; dragStartY = ty;
      dragOrigX = win.x; dragOrigY = win.y;
      return;
    }
    // SE resize handle
    if (tx >= win.x + win.w - kResize && ty >= win.y + win.h - kResize) {
      dragMode = DragMode::RESIZE_WIN;
      dragSlot = hitSlot;
      dragStartX = tx; dragStartY = ty;
      dragOrigW = win.w; dragOrigH = win.h;
      return;
    }
  }

  // Client touch
  int16_t cx, cy, cw, ch;
  clientRect(win, cx, cy, cw, ch);
  int16_t lx = (int16_t)(tx - cx);
  int16_t ly = (int16_t)(ty - cy);
  dragMode = DragMode::CLIENT_TOUCH;
  dragSlot = hitSlot;
  if (win.native && win.native->onTouch) {
    win.native->onTouch(win.native->ctx, vm, *this, win, "down", lx, ly);
  } else if (isObj(win.appObj)) {
    Oop kind = vm.newStr("down", 4);
    TempRootGuard rg(vm, kind);
    Oop pt = vm.newList(2);
    rg.push(pt);
    vm.listAppend(pt, makeInt30(lx));
    vm.listAppend(pt, makeInt30(ly));
    Oop args[2] = {kind, pt};
    vm.send(win.appObj, vm.internSym("onTouch:at:"), args, 2);
    if (vm.hasErr) { showBanner(vm.errMsg); vm.clearErr(); }
  }
}

void WindowManager::handleTouchMove(int16_t tx, int16_t ty) {
  if (dragSlot < 0 || !windows[dragSlot].alive) return;
  Window& win = windows[dragSlot];
  if (dragMode == DragMode::MOVE_WIN) {
    int16_t nx = (int16_t)(dragOrigX + (tx - dragStartX));
    int16_t ny = (int16_t)(dragOrigY + (ty - dragStartY));
    if (nx < 0) nx = 0;
    if (ny < kBarH) ny = kBarH;
    if (nx > LAKATOS_SCREEN_W - 24) nx = LAKATOS_SCREEN_W - 24;
    if (ny > LAKATOS_SCREEN_H - 24) ny = LAKATOS_SCREEN_H - 24;
    if (nx != win.x || ny != win.y) { win.x = nx; win.y = ny; needsRedraw = true; }
  } else if (dragMode == DragMode::RESIZE_WIN) {
    int16_t nw = (int16_t)(dragOrigW + (tx - dragStartX));
    int16_t nh = (int16_t)(dragOrigH + (ty - dragStartY));
    if (nw < kMinW) nw = kMinW;
    if (nh < kMinH) nh = kMinH;
    if (win.x + nw > LAKATOS_SCREEN_W) nw = (int16_t)(LAKATOS_SCREEN_W - win.x);
    if (win.y + nh > LAKATOS_SCREEN_H) nh = (int16_t)(LAKATOS_SCREEN_H - win.y);
    if (nw != win.w || nh != win.h) { win.w = nw; win.h = nh; needsRedraw = true; }
  } else if (dragMode == DragMode::CLIENT_TOUCH) {
    int16_t cx, cy, cw, ch;
    clientRect(win, cx, cy, cw, ch);
    int16_t lx = (int16_t)(tx - cx);
    int16_t ly = (int16_t)(ty - cy);
    if (win.native && win.native->onTouch) {
      win.native->onTouch(win.native->ctx, vm, *this, win, "move", lx, ly);
    } else if (isObj(win.appObj)) {
      Oop kind = vm.newStr("move", 4);
      TempRootGuard rg(vm, kind);
      Oop pt = vm.newList(2);
      rg.push(pt);
      vm.listAppend(pt, makeInt30(lx));
      vm.listAppend(pt, makeInt30(ly));
      Oop args[2] = {kind, pt};
      vm.send(win.appObj, vm.internSym("onTouch:at:"), args, 2);
      vm.clearErr();
    }
  }
}

void WindowManager::handleTouchUp(int16_t tx, int16_t ty) {
  if (dragMode == DragMode::CLIENT_TOUCH && dragSlot >= 0 && windows[dragSlot].alive) {
    Window& win = windows[dragSlot];
    int16_t cx, cy, cw, ch;
    clientRect(win, cx, cy, cw, ch);
    int16_t lx = (int16_t)(tx - cx);
    int16_t ly = (int16_t)(ty - cy);
    if (win.native && win.native->onTouch) {
      win.native->onTouch(win.native->ctx, vm, *this, win, "up", lx, ly);
    } else if (isObj(win.appObj)) {
      Oop kind = vm.newStr("up", 2);
      TempRootGuard rg(vm, kind);
      Oop pt = vm.newList(2);
      rg.push(pt);
      vm.listAppend(pt, makeInt30(lx));
      vm.listAppend(pt, makeInt30(ly));
      Oop args[2] = {kind, pt};
      vm.send(win.appObj, vm.internSym("onTouch:at:"), args, 2);
      vm.clearErr();
    }
  }
  dragMode = DragMode::NONE;
  dragSlot = -1;
}

void WindowManager::step() {
  if (!os) return;
  uint32_t now = os->millis();

  // Check serial 'q' to quit
  while (os->serial_available && os->serial_available() > 0) {
    int c = os->serial_read();
    if (c == 'q' || c == 'Q' || c == 3) {
      shouldExit = true;
      return;
    }
  }

  // Touch polling
  LakatosTouchSample ts = os->read_touch();
  if (ts.touched) {
    if (!prevTouchDown) {
      handleTouchDown((int16_t)ts.x, (int16_t)ts.y);
    } else if (tt_abs(ts.x - lastTouchX) > 1 || tt_abs(ts.y - lastTouchY) > 1) {
      handleTouchMove((int16_t)ts.x, (int16_t)ts.y);
    }
    lastTouchX = (int16_t)ts.x;
    lastTouchY = (int16_t)ts.y;
    prevTouchDown = true;
  } else if (prevTouchDown) {
    handleTouchUp(lastTouchX, lastTouchY);
    prevTouchDown = false;
  }

  // Periodic animations
  for (int i = 0; i < zCount; i++) {
    int s = zOrder[i];
    Window& w = windows[s];
    if (w.alive && w.animIntervalMs > 0 && isObj(w.appObj) &&
        (now - w.lastStepMs) >= w.animIntervalMs) {
      w.lastStepMs = now;
      vm.send(w.appObj, vm.internSym("onTick"), nullptr, 0);
      if (vm.hasErr) { showBanner(vm.errMsg); vm.clearErr(); }
    }
  }

  // Banner expiration
  if (banner[0] && now >= bannerExpireMs) {
    banner[0] = '\0';
    needsRedraw = true;
  }

  if (needsRedraw) {
    repaintAll();
  } else {
    for (int i = 0; i < zCount; i++) {
      int s = zOrder[i];
      if (windows[s].dirty) {
        drawWindow(s, i == zCount - 1);
      }
    }
  }
}

void WindowManager::markGcRoots() {
  for (int i = 0; i < kMaxWindows; i++) {
    if (!windows[i].alive) continue;
    vm.markOop(windows[i].appObj);
    vm.markOop(windows[i].winObj);
    if (windows[i].native && windows[i].native->markGcRoots) {
      windows[i].native->markGcRoots(windows[i].native->ctx, vm);
    }
  }
}

}  // namespace tt
