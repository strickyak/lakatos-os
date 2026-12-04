#pragma once

#include "tt_vm.h"

namespace tt {

CompiledCode* compileMethod(VM& vm, ObjCls* onCls, bool isClassSide,
                            uint32_t methNameSym, const char* src, size_t srcLen);

}  // namespace tt
