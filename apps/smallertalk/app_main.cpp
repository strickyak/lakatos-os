#include "lakatos_api.h"
#include <stdio.h>
#include <string.h>

#if defined(USE_TERSETALK) && USE_TERSETALK

extern "C" void app_main(const LakatosApi* os) {
  if (!os) return;
  os->tft_fill_screen(LAKATOS_BLACK);
  lakatos_draw_exit_wedge(os);
  os->tft_fill_round_rect(24, 72, 272, 96, 10, 0x2124);
  os->tft_draw_round_rect(24, 72, 272, 96, 10, LAKATOS_YELLOW);
  os->tft_set_text_datum(LAKATOS_MC_DATUM);
  os->tft_set_text_color(LAKATOS_YELLOW, 0x2124);
  os->tft_draw_string("SmallerTalk disabled;", 160, 104, 2);
  os->tft_set_text_color(LAKATOS_CYAN, 0x2124);
  os->tft_draw_string("try TerseTalk", 160, 130, 2);
  os->tft_set_text_color(LAKATOS_LIGHTGREY, LAKATOS_BLACK);
  os->tft_draw_string("Tap anywhere to return", 160, 194, 2);
  os->tft_set_text_datum(LAKATOS_TL_DATUM);

  // Wait for touch release then a tap (or serial q/^C)
  while (os->read_touch().touched) os->delay_ms(15);
  for (;;) {
    while (os->serial_available() > 0) {
      int ch = os->serial_read();
      if (ch == 'q' || ch == 3) os->exit(0);
    }
    if (os->read_touch().touched) {
      while (os->read_touch().touched) os->delay_ms(15);
      os->exit(0);
    }
    os->delay_ms(20);
  }
}

#else

#include "st_ui.h"
#include "st_vm.h"

static VMState     gVm;
static StUiManager gUi;

extern "C" void app_main(const LakatosApi* os) {
  if (!os) return;

  stVmInit(&gVm, os);
  if (!gVm.objects || !gVm.payload) {
    char err[96];
    int n = snprintf(err, sizeof(err),
                     "\r\n[SmallerTalk-80] Heap alloc failed (free_heap=%u B)\r\n",
                     (unsigned)(os->free_heap_bytes ? os->free_heap_bytes() : 0));
    if (n > 0 && os->serial_write) os->serial_write(err, (size_t)n);
    os->tft_fill_screen(LAKATOS_BLACK);
    os->tft_set_text_color(LAKATOS_RED, LAKATOS_BLACK);
    os->tft_draw_string("SmallerTalk: Out of Heap", 20, 110, 2);
    os->delay_ms(2000);
    os->exit(1);
    return;
  }

  stUiInit(&gUi, &gVm, os);
  stUiRender(&gUi);

  if (os->serial_write) {
    char msg[128];
    int n = snprintf(msg, sizeof(msg),
                     "\r\n[SmallerTalk-80] Ready: %u classes, %u symbols, %u live objects, free heap %u B\r\n",
                     (unsigned)gVm.classCount, (unsigned)gVm.symbolCount,
                     (unsigned)gVm.liveObjCount, (unsigned)os->free_heap_bytes());
    if (n > 0) os->serial_write(msg, (size_t)n);
  }

  while (stUiStep(&gUi)) {
    os->delay_ms(10);
  }

  stMemDestroy(&gVm);
  os->exit(0);
}

#endif
