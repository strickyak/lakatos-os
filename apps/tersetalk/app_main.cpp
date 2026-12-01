#include "lakatos_api.h"

#if !USE_TERSETALK

extern "C" void tersetalk_main(const LakatosApi* os) {
  os->tft_fill_screen(LAKATOS_BLACK);
  lakatos_draw_exit_wedge(os);
  os->tft_fill_round_rect(24, 72, 272, 96, 10, LAKATOS_NAVY);
  os->tft_draw_round_rect(24, 72, 272, 96, 10, LAKATOS_CYAN);
  os->tft_set_text_datum(LAKATOS_MC_DATUM);
  os->tft_set_text_color(LAKATOS_WHITE, LAKATOS_NAVY);
  os->tft_draw_string("TerseTalk disabled;", 160, 104, 2);
  os->tft_draw_string("try SmallerTalk", 160, 130, 2);
  os->tft_set_text_color(LAKATOS_LIGHTGREY, LAKATOS_BLACK);
  os->tft_draw_string("Tap screen to exit", 160, 198, 1);

  for (;;) {
    LakatosTouchSample ts = os->read_touch();
    if (ts.touched) {
      while (os->read_touch().touched) os->delay_ms(10);
      break;
    }
    if (os->serial_available && os->serial_available() > 0) {
      int c = os->serial_read();
      if (c == 'q' || c == 'Q' || c == 3 || c == 27) break;
    }
    os->delay_ms(20);
  }
  os->exit(0);
}

#else  // USE_TERSETALK

#include "tt_ide.h"
#include "tt_pen.h"
#include "tt_vm.h"
#include "tt_wm.h"
#include "tt_world.h"

#include <new>
#include <stdlib.h>
#include <string.h>

namespace {

static const LakatosApi* gOs = nullptr;
static tt::WindowManager* gWm = nullptr;

// Place VM (~12.4 KB) and WindowManager (~2.1 KB) in the overlaid .bss.tersetalk
// static RAM arena (31.7 KB available) instead of consuming dynamic 8-bit heap.
alignas(tt::VM) static uint8_t gVmBuf[sizeof(tt::VM)]
    __attribute__((section(".bss.tersetalk")));
alignas(tt::WindowManager) static uint8_t gWmBuf[sizeof(tt::WindowManager)]
    __attribute__((section(".bss.tersetalk")));

static int32_t hostReadRaw(void*, const char* path, char* dst, size_t maxLen) {
  if (!gOs || !gOs->fs_stat || !gOs->fs_read || !path || !dst) return -1;
  LakatosFsEntry st;
  if (!gOs->fs_stat(path, &st) || st.isDir || st.size <= 0) return -1;
  uint32_t off = 0;
  size_t outLen = 0;
  bool atLineStart = true;
  bool skipLine = false;
  char chunk[512];
  while ((int64_t)off < st.size) {
    size_t want = (size_t)(st.size - (int64_t)off);
    if (want > sizeof(chunk)) want = sizeof(chunk);
    int32_t got = gOs->fs_read(path, off, chunk, want);
    if (got <= 0) break;
    for (int32_t i = 0; i < got; i++) {
      char c = chunk[i];
      if (atLineStart) {
        if (c == '#' || c == '\r' || c == '\n') {
          skipLine = (c == '#');
          atLineStart = (c == '\r' || c == '\n');
          continue;
        }
        atLineStart = false;
      }
      if (c == '\n') {
        atLineStart = true;
        if (skipLine) { skipLine = false; continue; }
      }
      if (!skipLine && c != '\r') {
        if (outLen >= maxLen) return -1;
        dst[outLen++] = c;
      }
    }
    off += (uint32_t)got;
  }
  return ((int64_t)off == st.size) ? (int32_t)outLen : -1;
}

static bool hostReadFile(void*, const char* path, tt::TtStr& out) {
  if (!gOs || !gOs->fs_stat || !gOs->fs_read || !path) return false;
  LakatosFsEntry st;
  if (!gOs->fs_stat(path, &st) || st.isDir || st.size < 0 || st.size > 65536) return false;
  out.clear();
  if (st.size == 0) return true;
  if (!out.reserve((size_t)st.size)) return false;
  uint32_t off = 0;
  char chunk[512];
  while ((int64_t)off < st.size) {
    size_t want = (size_t)(st.size - (int64_t)off);
    if (want > sizeof(chunk)) want = sizeof(chunk);
    int32_t got = gOs->fs_read(path, off, chunk, want);
    if (got <= 0) break;
    out.append(chunk, (size_t)got);
    off += (uint32_t)got;
  }
  return (int64_t)off == st.size;
}

static bool hostWriteFile(void*, const char* path, const char* data, size_t len, bool append) {
  if (!gOs || !gOs->fs_write || !path) return false;
  if (!append) return gOs->fs_write(path, data, len);
  if (gOs->fs_stat && gOs->fs_write_at) {
    LakatosFsEntry st;
    if (gOs->fs_stat(path, &st) && !st.isDir && st.size >= 0) {
      return gOs->fs_write_at(path, (uint32_t)st.size, data, len);
    }
  }
  return gOs->fs_write(path, data, len);
}

static bool hostRemoveFile(void*, const char* path) {
  if (!gOs || !gOs->fs_rm || !path) return false;
  return gOs->fs_rm(path);
}

static bool hostListDir(void*, const char* path, tt::TtVec<tt::VfsFileInfo>& out) {
  if (!gOs || !gOs->fs_ls || !path) return false;
  LakatosFsEntry entries[32];
  int n = gOs->fs_ls(path, entries, 32);
  if (n < 0) return false;
  for (int i = 0; i < n; i++) {
    tt::VfsFileInfo fi;
    strncpy(fi.name, entries[i].name, sizeof(fi.name) - 1);
    fi.name[sizeof(fi.name) - 1] = '\0';
    fi.size = (entries[i].size > 0) ? (uint32_t)entries[i].size : 0u;
    out.push_back(fi);
  }
  return true;
}

static void hostLog(void*, const char* msg) {
  if (!gOs || !gOs->serial_write || !msg) return;
  gOs->serial_write(msg, strlen(msg));
  gOs->serial_write("\r\n", 2);
}

static uint32_t hostMillis(void*) {
  return (gOs && gOs->millis) ? gOs->millis() : 0u;
}

static void hostGcMark(void*, tt::VM&) {
  if (gWm) gWm->markGcRoots();
}

}  // namespace

extern "C" void tersetalk_main(const LakatosApi* os) {
  gOs = os;
  gWm = nullptr;
  lakatos_set_corner_exit_enabled(os, false);

  os->tft_fill_screen(LAKATOS_BLACK);
  os->tft_set_text_datum(LAKATOS_MC_DATUM);
  os->tft_set_text_color(LAKATOS_CYAN, LAKATOS_BLACK);
  os->tft_draw_string("Starting TerseTalk...", 160, 120, 2);

  memset(gVmBuf, 0, sizeof(gVmBuf));
  memset(gWmBuf, 0, sizeof(gWmBuf));
  tt::VM* vm = new (gVmBuf) tt::VM();
  vm->host.vfsRead     = hostReadFile;
  vm->host.vfsReadRaw  = hostReadRaw;
  vm->host.vfsWrite    = hostWriteFile;
  vm->host.vfsDelete   = hostRemoveFile;
  vm->host.vfsList     = hostListDir;
  vm->host.onSay       = hostLog;
  vm->host.millisFn    = hostMillis;
  vm->host.markUiRoots = hostGcMark;

  tt::WindowManager* wm = new (gWmBuf) tt::WindowManager(*vm, os);
  gWm = wm;

  if (!vm->init(tt::kDefaultArenaBytes)) {
    wm->showBanner("TerseTalk heap init failed", 6000);
  }
  tt::installPenPrimitives(*vm, os, wm);

  if (vm->preludePath[0] == '\0') {
    wm->showBanner("prelude.tt not found in VFS", 6000);
  }

  // Configure default change log (/sd/tersetalk/default.log if /sd mounted, else /flash)
  {
    LakatosFsEntry probe;
    bool hasSd = (os->fs_ls && os->fs_ls("/sd", &probe, 1) >= 0);
    const char* logDir  = hasSd ? "/sd/tersetalk" : "/flash/tersetalk";
    const char* logPath = hasSd ? "/sd/tersetalk/default.log" : "/flash/tersetalk/default.log";
    if (os->fs_mkdir) os->fs_mkdir(logDir, true);
    strncpy(vm->worldName, "default", sizeof(vm->worldName) - 1);
    vm->worldName[sizeof(vm->worldName) - 1] = '\0';
    strncpy(vm->worldPath, logPath, sizeof(vm->worldPath) - 1);
    vm->worldPath[sizeof(vm->worldPath) - 1] = '\0';

    tt::TtStr logContent;
    if (hostReadFile(nullptr, logPath, logContent) && !logContent.empty()) {
      tt::TtStr logErr;
      if (!tt::loadWorldBuffer(*vm, "default", logContent.data(), logContent.size(), false, &logErr)) {
        wm->showBanner(logErr.c_str(), 5000);
        vm->clearErr();
      }
    }
  }

  tt::openWorkspaceWindow(*wm);
  wm->repaintAll();

  while (!wm->shouldExit) {
    wm->step();
    os->delay_ms(12);
  }

  gWm = nullptr;
  wm->~WindowManager();
  vm->~VM();
  gOs = nullptr;
  lakatos_set_corner_exit_enabled(os, true);
  os->exit(0);
}

#endif  // USE_TERSETALK
