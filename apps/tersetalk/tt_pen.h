#pragma once

#include "lakatos_api.h"
#include "tt_vm.h"

namespace tt {

class WindowManager;

void     initPenContext(const LakatosApi* os, WindowManager* wm);
PrimFn   findPenPrim(uint16_t clsId, bool isClassSide, const char* selector);
void     collectPenPrims(uint16_t clsId, bool isClassSide, VM& vm, TtVec<Oop>& ioKeys);
Oop      makeScreenPen(VM& vm, int16_t vpX, int16_t vpY, int16_t vpW, int16_t vpH);
uint16_t color999To565(int32_t c999);
uint16_t rgb888To565(int r, int g, int b);

}  // namespace tt
