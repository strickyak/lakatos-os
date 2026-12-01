#pragma once

#include "lakatos_api.h"
#include "tt_std.h"
#include "tt_vm.h"

#include <stdint.h>

namespace tt {

class WindowManager;
struct Window;

struct MenuItem {
  char  label[32];
  char  selector[32];
  void (*action)(WindowManager& wm, void* ctx);
  void* ctx;
};

struct NativeWinController {
  void* ctx;
  const char* (*appName)(void* ctx);
  void (*onPaint)(void* ctx, VM& vm, const LakatosApi* os, Window& win,
                  int16_t cx, int16_t cy, int16_t cw, int16_t ch);
  void (*onTouch)(void* ctx, VM& vm, WindowManager& wm, Window& win,
                  const char* kind, int16_t lx, int16_t ly);
  void (*populateMenu)(void* ctx, WindowManager& wm);
  void (*markGcRoots)(void* ctx, VM& vm);
  void (*destroy)(void* ctx);
};

struct Window {
  int16_t              id             = -1;
  bool                 alive          = false;
  int16_t              x              = 8;
  int16_t              y              = 28;
  int16_t              w              = 240;
  int16_t              h              = 180;
  char                 title[32];
  Oop                  appObj         = kOopNil;
  Oop                  winObj         = kOopNil;
  NativeWinController* native         = nullptr;
  uint32_t             animIntervalMs = 0;
  uint32_t             lastStepMs     = 0;
  bool                 dirty          = true;
};

static constexpr int kMaxWindows = 8;

enum class DragMode : uint8_t {
  NONE = 0,
  MOVE_WIN,
  RESIZE_WIN,
  CLIENT_TOUCH,
};

class WindowManager {
 public:
  VM&               vm;
  const LakatosApi* os;

  Window   windows[kMaxWindows];
  int      zOrder[kMaxWindows];
  int      zCount        = 0;
  bool     maximized     = false;
  bool     needsRedraw   = true;
  uint8_t  menuOpen      = 0;  // 0=closed, 1=NW Global, 2=NE App
  bool     shouldExit    = false;

  MenuItem menuItems[16];
  int      menuItemCount = 0;
  int16_t  menuX = 0, menuY = 0, menuW = 0, menuH = 0;

  bool     prevTouchDown = false;
  int16_t  lastTouchX    = 0;
  int16_t  lastTouchY    = 0;
  int16_t  dragStartX    = 0;
  int16_t  dragStartY    = 0;
  int16_t  dragOrigX     = 0;
  int16_t  dragOrigY     = 0;
  int16_t  dragOrigW     = 0;
  int16_t  dragOrigH     = 0;
  int      dragSlot      = -1;
  DragMode dragMode      = DragMode::NONE;

  char     banner[96];
  uint32_t bannerExpireMs = 0;

  WindowManager(VM& v, const LakatosApi* api);
  ~WindowManager();

  int     openWindow(const char* title, int16_t w, int16_t h, Oop appObj, NativeWinController* native);
  void    closeWindow(int slot);
  void    bringToFront(int slot);
  Window* topWindow();
  void    clientRect(const Window& win, int16_t& cx, int16_t& cy, int16_t& cw, int16_t& ch) const;

  void showBanner(const char* msg, uint32_t durationMs = 3500);
  void addMenuItem(const char* label, const char* sel,
                   void (*fn)(WindowManager&, void*), void* ctx);
  void openGlobalMenu();
  void openAppMenu();
  void closeMenu();
  void repaintAll();
  void step();
  void markGcRoots();

 private:
  void drawDesktopHeader();
  void drawWindow(int slot, bool isTop);
  void drawDropdownMenu();
  void handleTouchDown(int16_t tx, int16_t ty);
  void handleTouchMove(int16_t tx, int16_t ty);
  void handleTouchUp(int16_t tx, int16_t ty);
};

}  // namespace tt
