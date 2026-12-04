#include "tt_ide.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace tt {

namespace {

static constexpr int16_t kSbW = 10;

static void drawScrollbar(const LakatosApi* os, int16_t x, int16_t y, int16_t h,
                          int scrollPos, int visibleRows, int totalRows) {
  if (!os || h < 12) return;
  os->tft_fill_rect(x, y, kSbW, h, 0x10A2);
  os->tft_draw_rect(x, y, kSbW, h, LAKATOS_DARKGREY);
  int maxScroll = totalRows - visibleRows;
  if (maxScroll <= 0) {
    os->tft_fill_rect(x + 2, y + 2, kSbW - 4, h - 4, LAKATOS_DARKGREY);
    return;
  }
  if (scrollPos < 0) scrollPos = 0;
  if (scrollPos > maxScroll) scrollPos = maxScroll;
  int16_t trackH = (int16_t)(h - 4);
  int16_t thumbH = (int16_t)((trackH * visibleRows) / totalRows);
  if (thumbH < 10) thumbH = 10;
  if (thumbH > trackH) thumbH = trackH;
  int16_t thumbY = (int16_t)(y + 2 + ((trackH - thumbH) * scrollPos) / maxScroll);
  os->tft_fill_rect(x + 2, thumbY, kSbW - 4, thumbH, LAKATOS_CYAN);
}

static int scrollPosFromTouch(int16_t ty, int16_t y, int16_t h,
                              int visibleRows, int totalRows) {
  int maxScroll = totalRows - visibleRows;
  if (maxScroll <= 0 || h <= 4) return 0;
  int rel = ty - (y + 2);
  if (rel < 0) rel = 0;
  if (rel > h - 4) rel = h - 4;
  return (rel * maxScroll + (h - 4) / 2) / (h - 4);
}

static int countWrappedLines(const char* text, int cols) {
  if (!text || !*text || cols < 4) return 0;
  int lines = 0;
  const char* p = text;
  while (*p) {
    int n = 0;
    while (p[n] && p[n] != '\n' && n < cols) n++;
    p += n;
    if (*p == '\n') p++;
    lines++;
  }
  return lines;
}

static int drawWrappedTextScrolled(const LakatosApi* os, const char* text,
                                   int16_t x, int16_t y, int16_t w, int16_t h,
                                   int& scrollRow, uint16_t fg, uint16_t bg) {
  if (!os || !text) return 0;
  int rows = h / 10;
  if (rows < 1) return 0;
  int colsFull = w / 6;
  if (colsFull < 4) return 0;
  int totalLines = countWrappedLines(text, colsFull);
  bool showSb = (totalLines > 1 && w > kSbW + 24);
  int16_t textW = showSb ? (int16_t)(w - kSbW - 2) : w;
  int cols = textW / 6;
  if (cols < 4) cols = 4;
  if (showSb) totalLines = countWrappedLines(text, cols);

  int maxScroll = totalLines - rows;
  if (maxScroll < 0) maxScroll = 0;
  if (scrollRow < 0) scrollRow = 0;
  if (scrollRow > maxScroll) scrollRow = maxScroll;

  char line[64];
  if (cols >= (int)sizeof(line)) cols = (int)sizeof(line) - 1;
  os->tft_set_text_datum(LAKATOS_TL_DATUM);
  os->tft_set_text_color(fg, bg);
  int lineIdx = 0;
  int drawn = 0;
  const char* p = text;
  while (*p && drawn < rows) {
    int n = 0;
    while (p[n] && p[n] != '\n' && n < cols) n++;
    if (lineIdx >= scrollRow) {
      memcpy(line, p, (size_t)n);
      line[n] = '\0';
      os->tft_draw_string(line, x, y + drawn * 10, 1);
      drawn++;
    }
    p += n;
    if (*p == '\n') p++;
    lineIdx++;
  }
  if (showSb) {
    drawScrollbar(os, (int16_t)(x + w - kSbW), y, h, scrollRow, rows, totalLines);
  }
  return totalLines;
}

static void drawBtn(const LakatosApi* os, int16_t x, int16_t y, int16_t w, int16_t h,
                    const char* lbl, uint16_t bg) {
  os->tft_fill_rect(x, y, w, h, bg);
  os->tft_draw_rect(x, y, w, h, LAKATOS_WHITE);
  os->tft_set_text_datum(LAKATOS_MC_DATUM);
  os->tft_set_text_color(LAKATOS_WHITE, bg);
  os->tft_draw_string(lbl, x + w / 2, y + h / 2, 1);
}

// ===========================================================================
// 1. Workspace
// ===========================================================================
struct WorkspaceState {
  char   code[256];
  char   result[192];
  int    codeScroll;
  int    resScroll;
  int8_t activeSb;  // 0=none, 1=code, 2=res
  bool   isError;
};

static const char* wsName(void*) { return "Workspace"; }

static void wsPaint(void* ctx, VM&, const LakatosApi* os, Window&,
                    int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
  auto* st = (WorkspaceState*)ctx;
  int16_t bh = 18;
  int16_t bw = (int16_t)(cw / 4);
  drawBtn(os, cx,          cy, bw - 1, bh, "EDIT",  0x0339);
  drawBtn(os, cx + bw,     cy, bw - 1, bh, "DO IT", LAKATOS_DARKGREEN);
  drawBtn(os, cx + bw * 2, cy, bw - 1, bh, "PRINT", 0x5280);
  drawBtn(os, cx + bw * 3, cy, cw - bw * 3, bh, "CLEAR", LAKATOS_MAROON);

  int16_t codeY = (int16_t)(cy + bh + 3);
  int16_t codeH = (int16_t)((ch - bh - 6) * 3 / 5);
  os->tft_draw_rect(cx + 1, codeY, cw - 2, codeH, LAKATOS_DARKGREY);
  drawWrappedTextScrolled(os, st->code, cx + 4, codeY + 2, cw - 6, codeH - 4,
                          st->codeScroll, LAKATOS_YELLOW, LAKATOS_BLACK);

  int16_t resY = (int16_t)(codeY + codeH + 3);
  int16_t resH = (int16_t)(cy + ch - resY - 1);
  if (resH > 12) {
    os->tft_draw_fast_h_line(cx, resY - 2, cw, LAKATOS_CYAN);
    drawWrappedTextScrolled(os, st->result, cx + 4, resY + 2, cw - 6, resH - 3,
                            st->resScroll,
                            st->isError ? LAKATOS_RED : LAKATOS_GREEN, LAKATOS_BLACK);
  }
}

static void wsTouch(void* ctx, VM& vm, WindowManager& wm, Window& win,
                    const char* kind, int16_t lx, int16_t ly) {
  auto* st = (WorkspaceState*)ctx;
  if (strcmp(kind, "up") == 0) {
    st->activeSb = 0;
    return;
  }
  bool isDown = (strcmp(kind, "down") == 0);
  bool isMove = (strcmp(kind, "move") == 0);
  if (!isDown && !isMove) return;

  int16_t cx, cy, cw, ch;
  wm.clientRect(win, cx, cy, cw, ch);
  int16_t bh = 18;
  int16_t bw = (int16_t)(cw / 4);
  int16_t codeRelY = (int16_t)(bh + 3);
  int16_t codeH    = (int16_t)((ch - bh - 6) * 3 / 5);
  int16_t resRelY  = (int16_t)(codeRelY + codeH + 3);
  int16_t resH     = (int16_t)(ch - resRelY - 1);
  int cols = (cw - 6 - kSbW - 2) / 6;

  if (isDown && lx >= cw - kSbW - 4 && ly >= codeRelY) {
    if (ly < codeRelY + codeH && countWrappedLines(st->code, cols) > 1) {
      st->activeSb = 1;
    } else if (resH > 12 && countWrappedLines(st->result, cols) > 1) {
      st->activeSb = 2;
    }
  }
  if (st->activeSb == 1) {
    int total = countWrappedLines(st->code, cols);
    int vis = (codeH - 4) / 10;
    int ns = scrollPosFromTouch(ly, codeRelY + 2, codeH - 4, vis, total);
    if (ns != st->codeScroll) { st->codeScroll = ns; win.dirty = true; }
    return;
  }
  if (st->activeSb == 2) {
    int total = countWrappedLines(st->result, cols);
    int vis = (resH - 3) / 10;
    int ns = scrollPosFromTouch(ly, resRelY + 2, resH - 3, vis, total);
    if (ns != st->resScroll) { st->resScroll = ns; win.dirty = true; }
    return;
  }
  if (!isDown) return;

  if (ly < 20) {
    int btn = lx / bw;
    if (btn == 0) {
      if (wm.os && wm.os->prompt_keyboard) {
        wm.os->prompt_keyboard("TerseTalk Code", st->code, sizeof(st->code), false);
        st->codeScroll = 0;
        wm.needsRedraw = true;
      }
    } else if (btn == 1 || btn == 2) {
      Oop r = vm.evalCode(kOopNil, st->code);
      if (vm.hasErr) {
        strncpy(st->result, vm.errMsg, sizeof(st->result) - 1);
        st->result[sizeof(st->result) - 1] = '\0';
        st->isError = true;
        vm.clearErr();
      } else {
        TtStr s = (btn == 2) ? vm.toReprString(r) : vm.toStdString(r);
        strncpy(st->result, s.c_str(), sizeof(st->result) - 1);
        st->result[sizeof(st->result) - 1] = '\0';
        st->isError = false;
      }
      st->resScroll = 0;
      win.dirty = true;
    } else {
      st->code[0] = '\0';
      st->result[0] = '\0';
      st->codeScroll = 0;
      st->resScroll = 0;
      st->isError = false;
      win.dirty = true;
    }
  } else if (ly < codeRelY + codeH) {
    if (wm.os && wm.os->prompt_keyboard) {
      wm.os->prompt_keyboard("TerseTalk Code", st->code, sizeof(st->code), false);
      st->codeScroll = 0;
      wm.needsRedraw = true;
    }
  }
}

static void wsDestroy(void* ctx) { free(ctx); }

// ===========================================================================
// 2. Class Browser
// ===========================================================================
struct BrowserState {
  int      selClsId;     // actual VM class ID (1..vm.classCount)
  int      selMeth;
  int      clsScroll;    // 0-based index into visible class list
  int      methScroll;
  int      srcScroll;
  int8_t   activeSb;     // 0=none, 1=cls, 2=meth, 3=src
  bool     classSide;    // false = INST methods, true = CLASS methods
  uint16_t filterIds[32];
  int      filterCount;  // >0 when "Find Class" filter is active
};

static const char* brName(void*) { return "Browser"; }

static void brCollectMethodKeys(ObjCls* cls, bool classSide, VM& vm, TtVec<Oop>& outKeys) {
  outKeys.clear();
  if (!cls) return;
  Oop uDict = classSide ? cls->clsMethDict : cls->instMethDict;
  if (isObj(uDict)) {
    vm.dictSortedKeys(uDict, outKeys);
  }
  collectClassPrims(cls->clsId, classSide, vm, outKeys);
  for (size_t i = 1; i < outKeys.size(); i++) {
    Oop key = outKeys[i];
    size_t j = i;
    while (j > 0 && vm.oopCompare(key, outKeys[j - 1]) < 0) {
      outKeys[j] = outKeys[j - 1];
      j--;
    }
    outKeys[j] = key;
  }
}

static int brBuildVisibleClasses(BrowserState* st, VM& vm, uint16_t* out, int maxOut) {
  int n = 0;
  if (st->filterCount > 0) {
    for (int i = 0; i < st->filterCount && n < maxOut; i++) {
      if (vm.clsById(st->filterIds[i])) out[n++] = st->filterIds[i];
    }
    return n;
  }
  for (uint16_t id = 1; id <= vm.classCount && n < maxOut; id++) {
    if (vm.clsById(id)) out[n++] = id;
  }
  return n;
}

static bool brApplyFindClass(BrowserState* st, VM& vm, const char* query) {
  if (!query || !query[0]) return false;
  uint16_t foundId = 0;
  for (uint16_t id = 1; id <= vm.classCount; id++) {
    ObjCls* c = vm.clsById(id);
    if (c && tt_strcasecmp(vm.symCStr(c->nameSym), query) == 0) {
      foundId = id;
      break;
    }
  }
  if (foundId == 0) return false;

  st->filterCount = 0;
  uint16_t cur = foundId;
  for (int depth = 0; depth < 16 && cur != 0 && st->filterCount < 32; depth++) {
    ObjCls* c = vm.clsById(cur);
    if (!c) break;
    st->filterIds[st->filterCount++] = cur;
    if (c->superClsId == cur) break;
    cur = c->superClsId;
  }
  st->selClsId = foundId;
  st->clsScroll = 0;
  st->selMeth = 0;
  st->methScroll = 0;
  st->srcScroll = 0;
  return true;
}

static void brGetSrcBuf(BrowserState* st, VM& vm, char* out, size_t outSz) {
  out[0] = '\0';
  ObjCls* cls = vm.clsById((uint16_t)st->selClsId);
  if (!cls) return;
  TtVec<Oop> keys;
  brCollectMethodKeys(cls, st->classSide, vm, keys);
  if (keys.empty()) {
    strncpy(out, st->classSide ? "(no class methods)" : "(no instance methods)", outSz - 1);
    out[outSz - 1] = '\0';
    return;
  }
  if (st->selMeth >= 0 && st->selMeth < (int)keys.size()) {
    Oop uDict = st->classSide ? cls->clsMethDict : cls->instMethDict;
    Oop mv = isObj(uDict) ? vm.dictGet(uDict, keys[(size_t)st->selMeth]) : kOopNil;
    if (isObj(mv) && objFromOop(mv)->format == OBJ_METH) {
      auto* m = reinterpret_cast<ObjMeth*>(objFromOop(mv));
      if (m->source && m->sourceLen > 0) {
        size_t n = (m->sourceLen < outSz - 1) ? m->sourceLen : (outSz - 1);
        memcpy(out, m->source, n);
        out[n] = '\0';
        return;
      }
    }
    strncpy(out, "(C++ primitive)", outSz - 1);
    out[outSz - 1] = '\0';
  }
}

static void brEditSelected(BrowserState* st, VM& vm, WindowManager& wm, Window& win) {
  if (!wm.os || !wm.os->prompt_keyboard) return;
  ObjCls* cls = vm.clsById((uint16_t)st->selClsId);
  if (!cls) return;
  TtVec<Oop> keys;
  brCollectMethodKeys(cls, st->classSide, vm, keys);
  if (st->selMeth < 0 || st->selMeth >= (int)keys.size()) return;
  TtStr selName = vm.toStdString(keys[(size_t)st->selMeth]);
  Oop uDict = st->classSide ? cls->clsMethDict : cls->instMethDict;
  Oop mv = isObj(uDict) ? vm.dictGet(uDict, keys[(size_t)st->selMeth]) : kOopNil;
  if (!isObj(mv) || objFromOop(mv)->format != OBJ_METH) {
    wm.showBanner("Cannot edit C++ primitive", 2000);
    return;
  }
  auto* m = reinterpret_cast<ObjMeth*>(objFromOop(mv));

  char buf[384];
  size_t len = 0;
  if (m->source && m->sourceLen > 0) {
    len = (m->sourceLen < sizeof(buf) - 1) ? m->sourceLen : (sizeof(buf) - 1);
    for (size_t i = 0; i < len; i++) {
      char c = m->source[i];
      buf[i] = (c == '\n' || c == '\r') ? ' ' : c;
    }
  }
  buf[len] = '\0';

  char title[48];
  snprintf(title, sizeof(title), "%s%s %s",
           vm.symCStr(cls->nameSym), st->classSide ? " cls" : "", selName.c_str());
  int r = wm.os->prompt_keyboard(title, buf, sizeof(buf), false);
  wm.needsRedraw = true;
  if (r <= 0) return;

  vm.clearErr();
  vm.addUsrMeth(cls, st->classSide, selName.c_str(), "", buf, strlen(buf), false, true);
  if (vm.hasErr) {
    wm.showBanner(vm.errMsg, 4000);
    vm.clearErr();
  } else {
    wm.showBanner("Method compiled", 2000);
  }
  st->srcScroll = 0;
  win.dirty = true;
}

static void brNewMethod(BrowserState* st, VM& vm, WindowManager& wm, Window& win) {
  if (!wm.os || !wm.os->prompt_keyboard) return;
  ObjCls* cls = vm.clsById((uint16_t)st->selClsId);
  if (!cls) return;

  char selBuf[48];
  selBuf[0] = '\0';
  char title[48];
  snprintf(title, sizeof(title), "New %sselector on %s",
           st->classSide ? "cls " : "", vm.symCStr(cls->nameSym));
  if (wm.os->prompt_keyboard(title, selBuf, sizeof(selBuf), false) <= 0 || !selBuf[0]) {
    wm.needsRedraw = true;
    return;
  }

  char bodyBuf[384];
  strncpy(bodyBuf, "me", sizeof(bodyBuf) - 1);
  bodyBuf[sizeof(bodyBuf) - 1] = '\0';
  snprintf(title, sizeof(title), "%s%s %s",
           vm.symCStr(cls->nameSym), st->classSide ? " cls" : "", selBuf);
  int r = wm.os->prompt_keyboard(title, bodyBuf, sizeof(bodyBuf), false);
  wm.needsRedraw = true;
  if (r <= 0) return;

  vm.clearErr();
  vm.addUsrMeth(cls, st->classSide, selBuf, "", bodyBuf, strlen(bodyBuf), false, true);
  if (vm.hasErr) {
    wm.showBanner(vm.errMsg, 4000);
    vm.clearErr();
  } else {
    wm.showBanner("Method added", 2000);
  }
  st->srcScroll = 0;
  win.dirty = true;
}

static void brMenuFindClass(WindowManager& wm, void* ctx) {
  auto* st = (BrowserState*)ctx;
  if (!wm.os || !wm.os->prompt_keyboard) return;
  char buf[48];
  buf[0] = '\0';
  int r = wm.os->prompt_keyboard("Find Class", buf, sizeof(buf), false);
  wm.needsRedraw = true;
  if (r <= 0 || !buf[0]) return;
  if (!brApplyFindClass(st, wm.vm, buf)) {
    wm.showBanner("Class not found", 2500);
  }
}

static void brMenuShowAll(WindowManager& wm, void* ctx) {
  auto* st = (BrowserState*)ctx;
  st->filterCount = 0;
  st->clsScroll = 0;
  wm.needsRedraw = true;
}

static void brPopulateMenu(void* ctx, WindowManager& wm) {
  auto* st = (BrowserState*)ctx;
  wm.addMenuItem("Find Class...", "", brMenuFindClass, st);
  if (st->filterCount > 0) {
    wm.addMenuItem("Show All Classes", "", brMenuShowAll, st);
  }
}

static void brPaint(void* ctx, VM& vm, const LakatosApi* os, Window&,
                    int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
  auto* st = (BrowserState*)ctx;

  int16_t bh   = 16;
  int16_t btnW = (int16_t)(cw / 3);
  drawBtn(os, cx,            cy, btnW - 1,      bh, st->classSide ? "CLASS" : "INST",
          st->classSide ? 0x5280 : 0x2945);
  drawBtn(os, cx + btnW,     cy, btnW - 1,      bh, "EDIT", 0x0339);
  drawBtn(os, cx + btnW * 2, cy, cw - btnW * 2, bh, "NEW",  LAKATOS_DARKGREEN);

  int16_t halfW = (int16_t)(cw / 2);
  int16_t listY = (int16_t)(cy + bh + 1);
  int16_t listH = (int16_t)(((ch - bh - 3) * 3) / 4);
  int rows = listH / 12;
  if (rows < 2) rows = 2;

  uint16_t visCls[kMaxClasses];
  int totalCls = brBuildVisibleClasses(st, vm, visCls, kMaxClasses);
  if (totalCls > 0) {
    bool foundSel = false;
    for (int i = 0; i < totalCls; i++) {
      if (visCls[i] == st->selClsId) { foundSel = true; break; }
    }
    if (!foundSel) {
      st->selClsId = visCls[0];
      st->selMeth = 0;
      st->methScroll = 0;
      st->srcScroll = 0;
    }
  }

  // Left pane: visible classes + scrollbar
  os->tft_draw_rect(cx, listY, halfW, listH, LAKATOS_DARKGREY);
  os->tft_set_text_datum(LAKATOS_TL_DATUM);
  int maxClsScroll = totalCls - rows;
  if (maxClsScroll < 0) maxClsScroll = 0;
  if (st->clsScroll < 0) st->clsScroll = 0;
  if (st->clsScroll > maxClsScroll) st->clsScroll = maxClsScroll;
  for (int r = 0; r < rows; r++) {
    int i = st->clsScroll + r;
    if (i >= totalCls) break;
    uint16_t cid = visCls[i];
    ObjCls* cls = vm.clsById(cid);
    const char* cname = cls ? vm.symCStr(cls->nameSym) : "?";
    uint16_t bg = (cid == st->selClsId) ? LAKATOS_BLUE : LAKATOS_BLACK;
    os->tft_fill_rect(cx + 1, listY + 1 + r * 12, halfW - kSbW - 2, 11, bg);
    os->tft_set_text_color(LAKATOS_WHITE, bg);
    os->tft_draw_string(cname, cx + 3, listY + 2 + r * 12, 1);
  }
  drawScrollbar(os, (int16_t)(cx + halfW - kSbW), listY, listH,
                st->clsScroll, rows, totalCls);

  // Right pane: methods of selected class + scrollbar
  int16_t rightW = (int16_t)(cw - halfW);
  os->tft_draw_rect(cx + halfW, listY, rightW, listH, LAKATOS_DARKGREY);
  int totalM = 0;
  ObjCls* cls = vm.clsById((uint16_t)st->selClsId);
  if (cls) {
    TtVec<Oop> keys;
    brCollectMethodKeys(cls, st->classSide, vm, keys);
    totalM = (int)keys.size();
    int maxMScroll = totalM - rows;
    if (maxMScroll < 0) maxMScroll = 0;
    if (st->methScroll < 0) st->methScroll = 0;
    if (st->methScroll > maxMScroll) st->methScroll = maxMScroll;
    for (int r = 0; r < rows; r++) {
      int idx = st->methScroll + r;
      if (idx >= totalM) break;
      TtStr mname = vm.toStdString(keys[(size_t)idx]);
      uint16_t bg = (idx == st->selMeth) ? LAKATOS_DARKGREEN : LAKATOS_BLACK;
      os->tft_fill_rect(cx + halfW + 1, listY + 1 + r * 12, rightW - kSbW - 2, 11, bg);
      os->tft_set_text_color(LAKATOS_WHITE, bg);
      os->tft_draw_string(mname.c_str(), cx + halfW + 3, listY + 2 + r * 12, 1);
    }
  }
  drawScrollbar(os, (int16_t)(cx + cw - kSbW), listY, listH,
                st->methScroll, rows, totalM);

  // Bottom pane (25%): method source + scrollbar (tap text to edit)
  char srcBuf[384];
  brGetSrcBuf(st, vm, srcBuf, sizeof(srcBuf));
  int16_t srcY = (int16_t)(listY + listH + 2);
  int16_t srcH = (int16_t)(cy + ch - srcY - 1);
  drawWrappedTextScrolled(os, srcBuf, cx + 3, srcY, cw - 4, srcH,
                          st->srcScroll, LAKATOS_CYAN, LAKATOS_BLACK);
}

static void brTouch(void* ctx, VM& vm, WindowManager& wm, Window& win,
                    const char* kind, int16_t lx, int16_t ly) {
  auto* st = (BrowserState*)ctx;
  if (strcmp(kind, "up") == 0) {
    st->activeSb = 0;
    return;
  }
  bool isDown = (strcmp(kind, "down") == 0);
  bool isMove = (strcmp(kind, "move") == 0);
  if (!isDown && !isMove) return;

  int16_t cx, cy, cw, ch;
  wm.clientRect(win, cx, cy, cw, ch);
  int16_t bh = 16;
  int16_t btnW = (int16_t)(cw / 3);
  int16_t halfW = (int16_t)(cw / 2);
  int16_t listY = (int16_t)(bh + 1);
  int16_t listH = (int16_t)(((ch - bh - 3) * 3) / 4);
  int rows = listH / 12;
  if (rows < 2) rows = 2;

  uint16_t visCls[kMaxClasses];
  int totalCls = brBuildVisibleClasses(st, vm, visCls, kMaxClasses);
  int16_t srcRelY = (int16_t)(listY + listH + 2);
  int16_t srcH    = (int16_t)(ch - srcRelY - 1);

  // Grab scrollbar on touch-down; glide smoothly on move even if stylus drifts horizontally
  if (isDown) {
    int16_t listRelY = (int16_t)(ly - listY);
    if (listRelY >= 0 && listRelY < listH) {
      if (lx < halfW && lx >= halfW - kSbW - 3) {
        st->activeSb = 1;
      } else if (lx >= cw - kSbW - 3) {
        st->activeSb = 2;
      }
    } else if (ly >= srcRelY && lx >= cw - kSbW - 4) {
      st->activeSb = 3;
    }
  }

  if (st->activeSb == 1) {
    int ns = scrollPosFromTouch(ly, listY, listH, rows, totalCls);
    if (ns != st->clsScroll) { st->clsScroll = ns; win.dirty = true; }
    return;
  }
  if (st->activeSb == 2) {
    ObjCls* cls = vm.clsById((uint16_t)st->selClsId);
    TtVec<Oop> keys;
    brCollectMethodKeys(cls, st->classSide, vm, keys);
    int totalM = (int)keys.size();
    int ns = scrollPosFromTouch(ly, listY, listH, rows, totalM);
    if (ns != st->methScroll) { st->methScroll = ns; win.dirty = true; }
    return;
  }
  if (st->activeSb == 3) {
    char srcBuf[384];
    brGetSrcBuf(st, vm, srcBuf, sizeof(srcBuf));
    int cols = (cw - 4 - kSbW - 2) / 6;
    int total = countWrappedLines(srcBuf, cols);
    int vis = srcH / 10;
    if (total > 1) {
      int ns = scrollPosFromTouch(ly, srcRelY, srcH, vis, total);
      if (ns != st->srcScroll) { st->srcScroll = ns; win.dirty = true; }
    }
    return;
  }
  if (!isDown) return;

  if (ly < listY) {
    if (lx < btnW) {
      st->classSide  = !st->classSide;
      st->selMeth    = 0;
      st->methScroll = 0;
      st->srcScroll  = 0;
      win.dirty      = true;
    } else if (lx < btnW * 2) {
      brEditSelected(st, vm, wm, win);
    } else {
      brNewMethod(st, vm, wm, win);
    }
    return;
  }

  int16_t listRelY = (int16_t)(ly - listY);
  if (listRelY < listH) {
    int row = listRelY / 12;
    if (lx < halfW) {
      int i = st->clsScroll + row;
      if (i >= 0 && i < totalCls) {
        st->selClsId = visCls[i];
        st->selMeth = 0;
        st->methScroll = 0;
        st->srcScroll = 0;
        win.dirty = true;
      }
    } else {
      ObjCls* cls = vm.clsById((uint16_t)st->selClsId);
      if (cls) {
        TtVec<Oop> keys;
        brCollectMethodKeys(cls, st->classSide, vm, keys);
        int idx = st->methScroll + row;
        if (idx >= 0 && idx < (int)keys.size()) {
          st->selMeth = idx;
          st->srcScroll = 0;
          win.dirty = true;
        }
      }
    }
  } else {
    brEditSelected(st, vm, wm, win);
  }
}

static void brDestroy(void* ctx) { free(ctx); }

// ===========================================================================
// 3. Transcript
// ===========================================================================
struct TranscriptState {
  int    scroll;
  int8_t activeSb;
  bool   autoFollow;
};

static const char* trName(void*) { return "Transcript"; }

static void trPaint(void* ctx, VM& vm, const LakatosApi* os, Window&,
                    int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
  auto* st = (TranscriptState*)ctx;
  int rows = ch / 10;
  if (rows < 1) rows = 1;
  int n = (int)vm.logCount;
  int maxScroll = n - rows;
  if (maxScroll < 0) maxScroll = 0;
  if (st->autoFollow) st->scroll = maxScroll;
  if (st->scroll < 0) st->scroll = 0;
  if (st->scroll > maxScroll) st->scroll = maxScroll;

  int show = (n - st->scroll < rows) ? (n - st->scroll) : rows;
  os->tft_set_text_datum(LAKATOS_TL_DATUM);
  os->tft_set_text_color(LAKATOS_GREEN, LAKATOS_BLACK);
  for (int i = 0; i < show; i++) {
    int lineFromOldest = st->scroll + i;
    int age = n - lineFromOldest;
    size_t idx = (vm.logWriteIdx + kLogRingSize - (size_t)age) % kLogRingSize;
    os->tft_draw_string(vm.logRing[idx], cx + 3, cy + 2 + i * 10, 1);
  }
  if (n > 1) {
    drawScrollbar(os, (int16_t)(cx + cw - kSbW), cy, ch, st->scroll, rows, n);
  }
}

static void trTouch(void* ctx, VM& vm, WindowManager& wm, Window& win,
                    const char* kind, int16_t lx, int16_t ly) {
  auto* st = (TranscriptState*)ctx;
  if (strcmp(kind, "up") == 0) {
    st->activeSb = 0;
    return;
  }
  bool isDown = (strcmp(kind, "down") == 0);
  bool isMove = (strcmp(kind, "move") == 0);
  if (!isDown && !isMove) return;

  int16_t cx, cy, cw, ch;
  wm.clientRect(win, cx, cy, cw, ch);
  int n = (int)vm.logCount;
  if (isDown && lx >= cw - kSbW - 4 && n > 1) {
    st->activeSb = 1;
  }
  if (st->activeSb == 1) {
    int rows = ch / 10;
    if (rows < 1) rows = 1;
    int ns = scrollPosFromTouch(ly, 0, ch, rows, n);
    if (ns != st->scroll) {
      st->scroll = ns;
      st->autoFollow = (st->scroll >= n - rows);
      win.dirty = true;
    }
    return;
  }
  if (isDown) {
    vm.logCount = 0;
    st->scroll = 0;
    st->autoFollow = true;
    win.dirty = true;
  }
}

static void trDestroy(void* ctx) { free(ctx); }

}  // namespace

int openWorkspaceWindow(WindowManager& wm) {
  auto* st = (WorkspaceState*)calloc(1, sizeof(WorkspaceState));
  auto* ctrl = (NativeWinController*)calloc(1, sizeof(NativeWinController));
  if (!st || !ctrl) { free(st); free(ctrl); return -1; }
  strncpy(st->code, "3 + 4 * 5", sizeof(st->code) - 1);
  strncpy(st->result, "Tap DO IT or EDIT", sizeof(st->result) - 1);
  ctrl->ctx = st;
  ctrl->appName = wsName;
  ctrl->onPaint = wsPaint;
  ctrl->onTouch = wsTouch;
  ctrl->destroy = wsDestroy;
  return wm.openWindow("Workspace", 268, 178, kOopNil, ctrl);
}

int openBrowserWindow(WindowManager& wm) {
  auto* st = (BrowserState*)calloc(1, sizeof(BrowserState));
  auto* ctrl = (NativeWinController*)calloc(1, sizeof(NativeWinController));
  if (!st || !ctrl) { free(st); free(ctrl); return -1; }
  st->selClsId = 1;
  ctrl->ctx = st;
  ctrl->appName = brName;
  ctrl->onPaint = brPaint;
  ctrl->onTouch = brTouch;
  ctrl->populateMenu = brPopulateMenu;
  ctrl->destroy = brDestroy;
  return wm.openWindow("Class Browser", 280, 188, kOopNil, ctrl);
}

int openBrowserForClass(WindowManager& wm, const char* className) {
  char buf[48];
  if (className && className[0]) {
    strncpy(buf, className, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
  } else {
    if (!wm.os || !wm.os->prompt_keyboard) return -1;
    buf[0] = '\0';
    int r = wm.os->prompt_keyboard("Find Class", buf, sizeof(buf), false);
    wm.needsRedraw = true;
    if (r <= 0 || !buf[0]) return -1;
  }

  auto* st = (BrowserState*)calloc(1, sizeof(BrowserState));
  auto* ctrl = (NativeWinController*)calloc(1, sizeof(NativeWinController));
  if (!st || !ctrl) { free(st); free(ctrl); return -1; }
  if (!brApplyFindClass(st, wm.vm, buf)) {
    free(st);
    free(ctrl);
    wm.showBanner("Class not found", 2500);
    return -1;
  }
  ctrl->ctx = st;
  ctrl->appName = brName;
  ctrl->onPaint = brPaint;
  ctrl->onTouch = brTouch;
  ctrl->populateMenu = brPopulateMenu;
  ctrl->destroy = brDestroy;
  char title[32];
  snprintf(title, sizeof(title), "Class: %s", buf);
  return wm.openWindow(title, 280, 188, kOopNil, ctrl);
}

int openTranscriptWindow(WindowManager& wm) {
  auto* st = (TranscriptState*)calloc(1, sizeof(TranscriptState));
  auto* ctrl = (NativeWinController*)calloc(1, sizeof(NativeWinController));
  if (!st || !ctrl) { free(st); free(ctrl); return -1; }
  st->autoFollow = true;
  ctrl->ctx = st;
  ctrl->appName = trName;
  ctrl->onPaint = trPaint;
  ctrl->onTouch = trTouch;
  ctrl->destroy = trDestroy;
  return wm.openWindow("Transcript", 240, 150, kOopNil, ctrl);
}

}  // namespace tt
