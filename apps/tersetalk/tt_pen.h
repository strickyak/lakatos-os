#pragma once

#include "lakatos_api.h"
#include "tt_vm.h"

namespace tt {

class WindowManager;

void installPenPrimitives(VM& vm, const LakatosApi* os, WindowManager* wm);
Oop  makeScreenPen(VM& vm, int16_t vpX, int16_t vpY, int16_t vpW, int16_t vpH);
uint16_t color999To565(int32_t c999);
uint16_t rgb888To565(int r, int g, int b);

}  // namespace tt
