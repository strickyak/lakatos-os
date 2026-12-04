#include "tt_pen.h"
#include "tt_wm.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace tt {

namespace {

static const LakatosApi* gOs = nullptr;
static WindowManager*    gWm = nullptr;

uint16_t defaultPal565(uint8_t idx) {
  if (idx == 0) return LAKATOS_BLACK;
  if (idx == 1) return LAKATOS_WHITE;
  if (idx == 2) return LAKATOS_RED;
  if (idx == 3) return LAKATOS_GREEN;
  if (idx == 4) return LAKATOS_BLUE;
  if (idx == 5) return LAKATOS_YELLOW;
  if (idx == 6) return LAKATOS_CYAN;
  if (idx == 7) return LAKATOS_MAGENTA;
  if (idx == 8) return LAKATOS_ORANGE;
  // RGB332 fallback for 9..255
  int r = ((idx >> 5) & 7) * 255 / 7;
  int g = ((idx >> 2) & 7) * 255 / 7;
  int b = (idx & 3) * 255 / 3;
  return rgb888To565(r, g, b);
}

static ObjPen* reqPen(VM& vm, Oop v) {
  if (!isObj(v) || objFromOop(v)->format != OBJ_PEN) {
    vm.fail("Expected Pen");
    return nullptr;
  }
  return reinterpret_cast<ObjPen*>(objFromOop(v));
}

static ObjBmp* reqBmp(VM& vm, Oop v) {
  if (!isObj(v) || objFromOop(v)->format != OBJ_BMP) {
    vm.fail("Expected Bmp");
    return nullptr;
  }
  return reinterpret_cast<ObjBmp*>(objFromOop(v));
}

static int32_t reqNumI(VM& vm, Oop v) {
  if (!isNum(v)) { vm.fail("Expected Num"); return 0; }
  return toNearestIntUnchecked(v);
}

static float reqNumF(VM& vm, Oop v) {
  if (!isNum(v)) { vm.fail("Expected Num"); return 0.0f; }
  return toFloatUnchecked(v);
}

static void reqXY(VM& vm, Oop v, float& ox, float& oy) {
  if (!isObj(v) || objFromOop(v)->format != OBJ_LIST) {
    vm.fail("Expected [x, y] List");
    ox = oy = 0.0f;
    return;
  }
  auto* l = reinterpret_cast<ObjList*>(objFromOop(v));
  if (l->len < 2 || !isNum(l->items[0]) || !isNum(l->items[1])) {
    vm.fail("Expected [x, y] numeric List");
    ox = oy = 0.0f;
    return;
  }
  ox = toFloatUnchecked(l->items[0]);
  oy = toFloatUnchecked(l->items[1]);
}

static void bmpPlot(ObjBmp* b, int x, int y, uint8_t idx) {
  if (!b || !b->pixels) return;
  if (x >= 0 && x < b->wid && y >= 0 && y < b->hei) {
    b->pixels[(uint32_t)y * b->wid + (uint32_t)x] = idx;
  }
}

static void bmpLine(ObjBmp* b, int x0, int y0, int x1, int y1, uint8_t idx) {
  int dx = tt_abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int dy = -tt_abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    bmpPlot(b, x0, y0, idx);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

static void penDrawPix(ObjPen* p, int lx, int ly) {
  if (isObj(p->targetBmp)) {
    bmpPlot(reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp)), lx, ly, p->palIdx);
    return;
  }
  if (!gOs) return;
  if (lx < 0 || ly < 0 || lx >= p->vpW || ly >= p->vpH) return;
  gOs->tft_fill_rect(p->vpX + lx, p->vpY + ly, 1, 1, p->color565);
}

static void penDrawLine(ObjPen* p, int x0, int y0, int x1, int y1) {
  if (isObj(p->targetBmp)) {
    bmpLine(reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp)), x0, y0, x1, y1, p->palIdx);
    return;
  }
  if (!gOs) return;
  // Simple viewport clamp
  int sx0 = p->vpX + x0, sy0 = p->vpY + y0;
  int sx1 = p->vpX + x1, sy1 = p->vpY + y1;
  gOs->tft_draw_line(sx0, sy0, sx1, sy1, p->color565);
}

static void worldToLocal(ObjPen* p, float wx, float wy, int& lx, int& ly) {
  int w = isObj(p->targetBmp) ? reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp))->wid : p->vpW;
  int h = isObj(p->targetBmp) ? reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp))->hei : p->vpH;
  if (!p->hasWorld || p->wx1 == p->wx0 || p->wy1 == p->wy0) {
    lx = (int)floorf(wx + 0.5f);
    ly = (int)floorf(wy + 0.5f);
    return;
  }
  lx = (int)floorf(((wx - p->wx0) / (p->wx1 - p->wx0)) * (float)(w - 1) + 0.5f);
  ly = (int)floorf(((p->wy1 - wy) / (p->wy1 - p->wy0)) * (float)(h - 1) + 0.5f);
}

static Oop primPenWid(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  int w = isObj(p->targetBmp) ? reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp))->wid : p->vpW;
  return makeInt30(w);
}
static Oop primPenHei(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  int h = isObj(p->targetBmp) ? reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp))->hei : p->vpH;
  return makeInt30(h);
}
static Oop primPenSize(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  Oop xy[2] = {primPenWid(vm, rcvr, nullptr, 0), primPenHei(vm, rcvr, nullptr, 0)};
  return vm.newListFrom(xy, 2);
}

static Oop primPenClear(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  if (isObj(p->targetBmp)) {
    auto* b = reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp));
    if (b->pixels) memset(b->pixels, 0, (size_t)b->wid * b->hei);
  } else if (gOs) {
    gOs->tft_fill_rect(p->vpX, p->vpY, p->vpW, p->vpH, LAKATOS_BLACK);
  }
  return rcvr;
}

static Oop primPenClearCol(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  int32_t c = reqNumI(vm, args[0]);
  if (vm.hasErr) return kOopNil;
  if (isObj(p->targetBmp)) {
    auto* b = reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp));
    if (b->pixels) memset(b->pixels, (uint8_t)(c & 0xFF), (size_t)b->wid * b->hei);
  } else if (gOs) {
    gOs->tft_fill_rect(p->vpX, p->vpY, p->vpW, p->vpH, color999To565(c));
  }
  return rcvr;
}

static Oop primPenColor(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  int32_t c = reqNumI(vm, args[0]);
  if (vm.hasErr) return kOopNil;
  p->color565 = color999To565(c);
  p->palIdx   = (uint8_t)(c & 0xFF);
  return rcvr;
}

static Oop primPenRgb(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  if (!isObj(args[0]) || objFromOop(args[0])->format != OBJ_LIST) return vm.fail("rgb: needs [r,g,b]");
  auto* l = reinterpret_cast<ObjList*>(objFromOop(args[0]));
  if (l->len < 3) return vm.fail("rgb: needs [r,g,b]");
  int r = reqNumI(vm, l->items[0]);
  int g = reqNumI(vm, l->items[1]);
  int b = reqNumI(vm, l->items[2]);
  if (vm.hasErr) return kOopNil;
  p->color565 = rgb888To565(r, g, b);
  p->palIdx = (uint8_t)(((r >> 5) << 5) | ((g >> 5) << 2) | (b >> 6));
  return rcvr;
}

static Oop primPenHsv(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  if (!isObj(args[0]) || objFromOop(args[0])->format != OBJ_LIST) return vm.fail("hsv: needs [h,s,v]");
  auto* l = reinterpret_cast<ObjList*>(objFromOop(args[0]));
  if (l->len < 3) return vm.fail("hsv: needs [h,s,v]");
  float h = fmodf(reqNumF(vm, l->items[0]), 360.0f);
  if (h < 0.0f) h += 360.0f;
  float s = reqNumF(vm, l->items[1]);
  float v = reqNumF(vm, l->items[2]);
  if (vm.hasErr) return kOopNil;
  if (s > 1.0f) s /= 100.0f;
  if (v > 1.0f) v /= 100.0f;
  float c = v * s;
  float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
  float m = v - c;
  float rf = 0, gf = 0, bf = 0;
  if (h < 60)       { rf = c; gf = x; }
  else if (h < 120) { rf = x; gf = c; }
  else if (h < 180) { gf = c; bf = x; }
  else if (h < 240) { gf = x; bf = c; }
  else if (h < 300) { rf = x; bf = c; }
  else              { rf = c; bf = x; }
  int r = (int)((rf + m) * 255.0f);
  int g = (int)((gf + m) * 255.0f);
  int b = (int)((bf + m) * 255.0f);
  p->color565 = rgb888To565(r, g, b);
  return rcvr;
}

static Oop primPenPal(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  uint8_t idx = (uint8_t)(reqNumI(vm, args[0]) & 0xFF);
  p->palIdx = idx;
  p->color565 = defaultPal565(idx);
  return rcvr;
}

static Oop primPenDot(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float x, y; reqXY(vm, args[0], x, y);
  if (vm.hasErr) return kOopNil;
  penDrawPix(p, (int)floorf(x + 0.5f), (int)floorf(y + 0.5f));
  return rcvr;
}

static Oop primPenPixXY(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  int x = reqNumI(vm, args[0]);
  int y = reqNumI(vm, args[1]);
  if (vm.hasErr) return kOopNil;
  penDrawPix(p, x, y);
  return rcvr;
}

static Oop primPenLineTo(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float x0, y0, x1, y1;
  reqXY(vm, args[0], x0, y0);
  reqXY(vm, args[1], x1, y1);
  if (vm.hasErr) return kOopNil;
  penDrawLine(p, (int)floorf(x0 + 0.5f), (int)floorf(y0 + 0.5f),
                 (int)floorf(x1 + 0.5f), (int)floorf(y1 + 0.5f));
  return rcvr;
}

static Oop primPenBoxSize(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float x, y, w, h;
  reqXY(vm, args[0], x, y);
  reqXY(vm, args[1], w, h);
  if (vm.hasErr) return kOopNil;
  int ix = (int)x, iy = (int)y, iw = (int)w, ih = (int)h;
  if (isObj(p->targetBmp)) {
    auto* b = reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp));
    for (int dy = 0; dy < ih; dy++)
      for (int dx = 0; dx < iw; dx++) bmpPlot(b, ix + dx, iy + dy, p->palIdx);
  } else if (gOs) {
    gOs->tft_fill_rect(p->vpX + ix, p->vpY + iy, iw, ih, p->color565);
  }
  return rcvr;
}

static Oop primPenRectSize(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float x, y, w, h;
  reqXY(vm, args[0], x, y);
  reqXY(vm, args[1], w, h);
  if (vm.hasErr) return kOopNil;
  if (isObj(p->targetBmp)) {
    auto* b = reinterpret_cast<ObjBmp*>(objFromOop(p->targetBmp));
    int ix = (int)x, iy = (int)y, iw = (int)w, ih = (int)h;
    bmpLine(b, ix, iy, ix + iw - 1, iy, p->palIdx);
    bmpLine(b, ix, iy + ih - 1, ix + iw - 1, iy + ih - 1, p->palIdx);
    bmpLine(b, ix, iy, ix, iy + ih - 1, p->palIdx);
    bmpLine(b, ix + iw - 1, iy, ix + iw - 1, iy + ih - 1, p->palIdx);
  } else if (gOs) {
    gOs->tft_draw_rect(p->vpX + (int)x, p->vpY + (int)y, (int)w, (int)h, p->color565);
  }
  return rcvr;
}

static Oop primPenCircR(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float x, y; reqXY(vm, args[0], x, y);
  int r = reqNumI(vm, args[1]);
  if (vm.hasErr) return kOopNil;
  if (!isObj(p->targetBmp) && gOs) {
    gOs->tft_draw_circle(p->vpX + (int)x, p->vpY + (int)y, r, p->color565);
  }
  return rcvr;
}

static Oop primPenDiscR(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float x, y; reqXY(vm, args[0], x, y);
  int r = reqNumI(vm, args[1]);
  if (vm.hasErr) return kOopNil;
  if (!isObj(p->targetBmp) && gOs) {
    gOs->tft_fill_circle(p->vpX + (int)x, p->vpY + (int)y, r, p->color565);
  }
  return rcvr;
}

static Oop primPenTextAt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  TtStr s = vm.toStdString(args[0]);
  float x, y; reqXY(vm, args[1], x, y);
  if (vm.hasErr) return kOopNil;
  if (!isObj(p->targetBmp) && gOs) {
    gOs->tft_set_text_datum(LAKATOS_TL_DATUM);
    gOs->tft_set_text_color(p->color565, LAKATOS_BLACK);
    gOs->tft_draw_string(s.c_str(), p->vpX + (int)x, p->vpY + (int)y, p->font ? p->font : 1);
  }
  return rcvr;
}

static Oop primPenAtText(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop sw[2] = {args[1], args[0]};
  return primPenTextAt(vm, rcvr, sw, 2);
}

static Oop primPenBlit(VM& vm, Oop rcvr, const Oop* args, uint8_t nArgs) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  ObjBmp* b = reqBmp(vm, args[0]);
  if (!b || !b->pixels || !gOs) return rcvr;
  int ox = 0, oy = 0;
  if (nArgs >= 2) {
    float fx, fy; reqXY(vm, args[1], fx, fy);
    if (vm.hasErr) return kOopNil;
    ox = (int)fx; oy = (int)fy;
  }
  int maxW = (b->wid < p->vpW - ox) ? b->wid : (p->vpW - ox);
  int maxH = (b->hei < p->vpH - oy) ? b->hei : (p->vpH - oy);
  if (maxW <= 0 || maxH <= 0) return rcvr;
  uint16_t* rowBuf = (uint16_t*)malloc((size_t)maxW * sizeof(uint16_t));
  if (!rowBuf) return rcvr;
  for (int y = 0; y < maxH; y++) {
    const uint8_t* srcRow = b->pixels + (size_t)y * b->wid;
    for (int x = 0; x < maxW; x++) {
      uint8_t idx = srcRow[x];
      rowBuf[x] = b->palette ? b->palette[idx] : defaultPal565(idx);
    }
    gOs->tft_push_rgb565(p->vpX + ox, p->vpY + oy + y, maxW, 1, rowBuf);
  }
  free(rowBuf);
  return rcvr;
}

static Oop primPenWorldTo(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  reqXY(vm, args[0], p->wx0, p->wy0);
  reqXY(vm, args[1], p->wx1, p->wy1);
  if (!vm.hasErr) p->hasWorld = true;
  return rcvr;
}

static Oop primPenScreenCoords(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (p) p->hasWorld = false;
  return rcvr;
}

static Oop primPenWDot(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float wx, wy; reqXY(vm, args[0], wx, wy);
  if (vm.hasErr) return kOopNil;
  int lx, ly; worldToLocal(p, wx, wy, lx, ly);
  penDrawPix(p, lx, ly);
  return rcvr;
}

static Oop primPenWLineTo(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float wx0, wy0, wx1, wy1;
  reqXY(vm, args[0], wx0, wy0);
  reqXY(vm, args[1], wx1, wy1);
  if (vm.hasErr) return kOopNil;
  int lx0, ly0, lx1, ly1;
  worldToLocal(p, wx0, wy0, lx0, ly0);
  worldToLocal(p, wx1, wy1, lx1, ly1);
  penDrawLine(p, lx0, ly0, lx1, ly1);
  return rcvr;
}

// Turtle state primitives (core move/heading/penDown; higher-level helpers live in prelude.tt)
static Oop primPenHome(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  p->turtleX = p->vpW * 0.5f;
  p->turtleY = p->vpH * 0.5f;
  p->turtleDeg = 0.0f;
  p->penDown = true;
  return rcvr;
}
static Oop primPenGo(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float dist = reqNumF(vm, args[0]);
  if (vm.hasErr) return kOopNil;
  float rad = p->turtleDeg * 0.0174532925f;
  float nx = p->turtleX + cosf(rad) * dist;
  float ny = p->turtleY - sinf(rad) * dist;
  if (p->penDown) {
    penDrawLine(p, (int)floorf(p->turtleX + 0.5f), (int)floorf(p->turtleY + 0.5f),
                   (int)floorf(nx + 0.5f), (int)floorf(ny + 0.5f));
  }
  p->turtleX = nx;
  p->turtleY = ny;
  return rcvr;
}
static Oop primPenTurn(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  p->turtleDeg += reqNumF(vm, args[0]);
  return rcvr;
}
static Oop primPenHead(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  p->turtleDeg = reqNumF(vm, args[0]);
  return rcvr;
}
static Oop primPenGoto(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  float nx, ny; reqXY(vm, args[0], nx, ny);
  if (vm.hasErr) return kOopNil;
  if (p->penDown) {
    penDrawLine(p, (int)floorf(p->turtleX + 0.5f), (int)floorf(p->turtleY + 0.5f),
                   (int)floorf(nx + 0.5f), (int)floorf(ny + 0.5f));
  }
  p->turtleX = nx;
  p->turtleY = ny;
  return rcvr;
}
static Oop primPenJump(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  reqXY(vm, args[0], p->turtleX, p->turtleY);
  return rcvr;
}
static Oop primPenDown(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (p) p->penDown = true;
  return rcvr;
}
static Oop primPenUp(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (p) p->penDown = false;
  return rcvr;
}
static Oop primPenPos(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjPen* p = reqPen(vm, rcvr);
  if (!p) return kOopNil;
  Oop xy[2] = {vm.makeFloatChecked(p->turtleX), vm.makeFloatChecked(p->turtleY)};
  return vm.newListFrom(xy, 2);
}

// Bmp primitives
static Oop primBmpNew(VM& vm, Oop, const Oop* args, uint8_t) {
  int w = reqNumI(vm, args[0]);
  int h = reqNumI(vm, args[1]);
  if (vm.hasErr || w <= 0 || h <= 0 || (uint32_t)w * (uint32_t)h > 32768u) {
    return vm.fail("Bmp size out of range (max 32768 px)");
  }
  auto* b = reinterpret_cast<ObjBmp*>(vm.allocObj(CLS_BMP, OBJ_BMP, 0, sizeof(ObjBmp)));
  if (!b) return kOopNil;
  b->wid = (uint16_t)w;
  b->hei = (uint16_t)h;
  b->pixels  = nullptr;
  b->palette = nullptr;
  Oop bOop = oopFromObj(&b->hdr);
  TempRootGuard rg(vm, bOop);
  b->pixels = (uint8_t*)vm.allocExternal((size_t)w * h);
  if (!b->pixels) return kOopNil;
  memset(b->pixels, 0, (size_t)w * h);
  return bOop;
}
static Oop primBmpWid(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjBmp* b = reqBmp(vm, rcvr);
  return b ? makeInt30(b->wid) : kOopNil;
}
static Oop primBmpHei(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjBmp* b = reqBmp(vm, rcvr);
  return b ? makeInt30(b->hei) : kOopNil;
}
static Oop primBmpAtY(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjBmp* b = reqBmp(vm, rcvr);
  if (!b || !b->pixels) return makeInt30(0);
  int x = reqNumI(vm, args[0]), y = reqNumI(vm, args[1]);
  if (x < 0 || x >= b->wid || y < 0 || y >= b->hei) return makeInt30(0);
  return makeInt30(b->pixels[(uint32_t)y * b->wid + (uint32_t)x]);
}
static Oop primBmpAtYPut(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjBmp* b = reqBmp(vm, rcvr);
  if (!b || !b->pixels) return rcvr;
  int x = reqNumI(vm, args[0]), y = reqNumI(vm, args[1]), v = reqNumI(vm, args[2]);
  bmpPlot(b, x, y, (uint8_t)(v & 0xFF));
  return rcvr;
}
static Oop primBmpPen(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjBmp* b = reqBmp(vm, rcvr);
  if (!b) return kOopNil;
  TempRootGuard rg(vm, rcvr);
  auto* p = reinterpret_cast<ObjPen*>(vm.allocObj(CLS_PEN, OBJ_PEN, 0, sizeof(ObjPen)));
  if (!p) return kOopNil;
  p->vpX = 0; p->vpY = 0; p->vpW = b->wid; p->vpH = b->hei;
  p->targetBmp = rcvr;
  p->color565 = LAKATOS_WHITE;
  p->palIdx = 1;
  p->thickness = 1;
  p->font = 1;
  p->penDown = true;
  p->turtleX = b->wid * 0.5f;
  p->turtleY = b->hei * 0.5f;
  return oopFromObj(&p->hdr);
}

// Win primitives
static Oop primWinOpen(VM& vm, Oop, const Oop* args, uint8_t) {
  if (!gWm) return kOopNil;
  Oop appObj = args[0];
  TtStr title = vm.toStdString(args[1]);
  float w = 220, h = 160;
  reqXY(vm, args[2], w, h);
  if (vm.hasErr) return kOopNil;
  int slot = gWm->openWindow(title.c_str(), (int16_t)w, (int16_t)h, appObj, nullptr);
  if (slot < 0) return vm.fail("Too many open windows");
  return gWm->windows[slot].winObj;
}
static Oop primWinClose(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  if (!gWm || !isObj(rcvr) || objFromOop(rcvr)->format != OBJ_WIN) return rcvr;
  auto* w = reinterpret_cast<ObjWin*>(objFromOop(rcvr));
  gWm->closeWindow(w->winId);
  return rcvr;
}
static Oop primWinRedraw(VM&, Oop rcvr, const Oop*, uint8_t) {
  if (!gWm || !isObj(rcvr) || objFromOop(rcvr)->format != OBJ_WIN) return rcvr;
  auto* w = reinterpret_cast<ObjWin*>(objFromOop(rcvr));
  if (w->winId >= 0 && w->winId < kMaxWindows) {
    gWm->windows[w->winId].dirty = true;
    gWm->needsRedraw = true;
  }
  return rcvr;
}
static Oop primWinAnimate(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  if (!gWm || !isObj(rcvr) || objFromOop(rcvr)->format != OBJ_WIN) return rcvr;
  auto* w = reinterpret_cast<ObjWin*>(objFromOop(rcvr));
  int ms = reqNumI(vm, args[0]);
  if (w->winId >= 0 && w->winId < kMaxWindows) {
    gWm->windows[w->winId].animIntervalMs = (ms > 0) ? (uint32_t)ms : 0u;
  }
  return rcvr;
}
static Oop primWinPrompt(VM& vm, Oop, const Oop* args, uint8_t) {
  if (!gOs || !gOs->prompt_keyboard) return kOopNil;
  TtStr title = vm.toStdString(args[0]);
  TtStr init  = vm.toStdString(args[1]);
  char buf[192];
  strncpy(buf, init.c_str(), sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  int r = gOs->prompt_keyboard(title.c_str(), buf, sizeof(buf), false);
  if (gWm) gWm->needsRedraw = true;
  if (r <= 0) return kOopNil;
  return vm.newStr(buf, strlen(buf));
}

static Oop primWinBanner(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  if (gWm) {
    TtStr msg = vm.toStdString(args[0]);
    gWm->showBanner(msg.c_str());
  }
  return rcvr;
}
static Oop primWinTitle(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  if (!gWm || !isObj(rcvr) || objFromOop(rcvr)->format != OBJ_WIN) return rcvr;
  auto* w = reinterpret_cast<ObjWin*>(objFromOop(rcvr));
  if (w->winId >= 0 && w->winId < kMaxWindows) {
    TtStr t = vm.toStdString(args[0]);
    strncpy(gWm->windows[w->winId].title, t.c_str(), sizeof(gWm->windows[w->winId].title) - 1);
    gWm->windows[w->winId].title[sizeof(gWm->windows[w->winId].title) - 1] = '\0';
    gWm->needsRedraw = true;
  }
  return rcvr;
}

}  // namespace

uint16_t rgb888To565(int r, int g, int b) {
  if (r < 0) r = 0; else if (r > 255) r = 255;
  if (g < 0) g = 0; else if (g > 255) g = 255;
  if (b < 0) b = 0; else if (b > 255) b = 255;
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

uint16_t color999To565(int32_t c999) {
  if (c999 < 0) c999 = 0;
  if (c999 > 999) return (uint16_t)(c999 & 0xFFFF);
  int r = (c999 / 100) * 255 / 9;
  int g = ((c999 / 10) % 10) * 255 / 9;
  int b = (c999 % 10) * 255 / 9;
  return rgb888To565(r, g, b);
}

Oop makeScreenPen(VM& vm, int16_t vpX, int16_t vpY, int16_t vpW, int16_t vpH) {
  auto* p = reinterpret_cast<ObjPen*>(vm.allocObj(CLS_PEN, OBJ_PEN, 0, sizeof(ObjPen)));
  if (!p) return kOopNil;
  p->vpX = vpX; p->vpY = vpY; p->vpW = vpW; p->vpH = vpH;
  p->targetBmp = kOopNil;
  p->color565  = LAKATOS_WHITE;
  p->palIdx    = 1;
  p->thickness = 1;
  p->font      = 1;
  p->penDown   = true;
  p->hasWorld  = false;
  p->turtleX   = vpW * 0.5f;
  p->turtleY   = vpH * 0.5f;
  p->turtleDeg = 0.0f;
  return oopFromObj(&p->hdr);
}

static const PrimEntry kPenPrims[] = {
  {CLS_PEN, 0, 0, "wid",          primPenWid},
  {CLS_PEN, 0, 0, "hei",          primPenHei},
  {CLS_PEN, 0, 0, "size",         primPenSize},
  {CLS_PEN, 0, 0, "clear",        primPenClear},
  {CLS_PEN, 0, 0, "clear:",       primPenClearCol},
  {CLS_PEN, 0, 0, "color:",       primPenColor},
  {CLS_PEN, 0, 0, "rgb:",         primPenRgb},
  {CLS_PEN, 0, 0, "hsv:",         primPenHsv},
  {CLS_PEN, 0, 0, "pal:",         primPenPal},
  {CLS_PEN, 0, 0, "dot:",         primPenDot},
  {CLS_PEN, 0, 0, "pix:y:",       primPenPixXY},
  {CLS_PEN, 0, 0, "line:to:",     primPenLineTo},
  {CLS_PEN, 0, 0, "box:size:",    primPenBoxSize},
  {CLS_PEN, 0, 0, "rect:size:",   primPenRectSize},
  {CLS_PEN, 0, 0, "circ:r:",      primPenCircR},
  {CLS_PEN, 0, 0, "disc:r:",      primPenDiscR},
  {CLS_PEN, 0, 0, "text:at:",     primPenTextAt},
  {CLS_PEN, 0, 0, "at:text:",     primPenAtText},
  {CLS_PEN, 0, 0, "blit:",        primPenBlit},
  {CLS_PEN, 0, 0, "blit:at:",     primPenBlit},
  {CLS_PEN, 0, 0, "world:to:",    primPenWorldTo},
  {CLS_PEN, 0, 0, "screenCoords", primPenScreenCoords},
  {CLS_PEN, 0, 0, "wdot:",        primPenWDot},
  {CLS_PEN, 0, 0, "wline:to:",    primPenWLineTo},
  {CLS_PEN, 0, 0, "home",         primPenHome},
  {CLS_PEN, 0, 0, "go:",          primPenGo},
  {CLS_PEN, 0, 0, "fd:",          primPenGo},
  {CLS_PEN, 0, 0, "turn:",        primPenTurn},
  {CLS_PEN, 0, 0, "head:",        primPenHead},
  {CLS_PEN, 0, 0, "goto:",        primPenGoto},
  {CLS_PEN, 0, 0, "jump:",        primPenJump},
  {CLS_PEN, 0, 0, "down",         primPenDown},
  {CLS_PEN, 0, 0, "pd",           primPenDown},
  {CLS_PEN, 0, 0, "upPen",        primPenUp},
  {CLS_PEN, 0, 0, "pu",           primPenUp},
  {CLS_PEN, 0, 0, "pos",          primPenPos},

  {CLS_BMP, 1, 0, "new:h:",       primBmpNew},
  {CLS_BMP, 0, 0, "wid",          primBmpWid},
  {CLS_BMP, 0, 0, "hei",          primBmpHei},
  {CLS_BMP, 0, 0, "at:y:",        primBmpAtY},
  {CLS_BMP, 0, 0, "at:y:put:",    primBmpAtYPut},
  {CLS_BMP, 0, 0, "pen",          primBmpPen},

  {CLS_WIN, 1, 0, "open:title:size:", primWinOpen},
  {CLS_WIN, 1, 0, "prompt:init:",     primWinPrompt},
  {CLS_WIN, 1, 0, "banner:",          primWinBanner},
  {CLS_WIN, 0, 0, "close",            primWinClose},
  {CLS_WIN, 0, 0, "redraw",           primWinRedraw},
  {CLS_WIN, 0, 0, "dirty",            primWinRedraw},
  {CLS_WIN, 0, 0, "animate:",         primWinAnimate},
  {CLS_WIN, 0, 0, "every:",           primWinAnimate},
  {CLS_WIN, 0, 0, "title:",           primWinTitle},
};

void initPenContext(const LakatosApi* os, WindowManager* wm) {
  gOs = os;
  gWm = wm;
}

PrimFn findPenPrim(uint16_t clsId, bool isClassSide, const char* selector) {
  uint8_t wantSide = isClassSide ? 1u : 0u;
  for (size_t i = 0; i < sizeof(kPenPrims) / sizeof(kPenPrims[0]); i++) {
    const PrimEntry& e = kPenPrims[i];
    if (e.clsId == clsId && e.isClassSide == wantSide && tt_strcasecmp(e.name, selector) == 0) {
      return e.fn;
    }
  }
  return nullptr;
}

void collectPenPrims(uint16_t clsId, bool isClassSide, VM& vm, TtVec<Oop>& ioKeys) {
  uint8_t wantSide = isClassSide ? 1u : 0u;
  for (size_t i = 0; i < sizeof(kPenPrims) / sizeof(kPenPrims[0]); i++) {
    const PrimEntry& e = kPenPrims[i];
    if (e.clsId == clsId && e.isClassSide == wantSide) {
      Oop sym = makeSym(vm.internSym(e.name));
      bool dup = false;
      for (size_t k = 0; k < ioKeys.size(); k++) {
        if (ioKeys[k] == sym) { dup = true; break; }
      }
      if (!dup) ioKeys.push_back(sym);
    }
  }
}

}  // namespace tt
