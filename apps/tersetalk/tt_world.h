#pragma once

#include "tt_vm.h"

namespace tt {

bool  loadWorldBuffer(VM& vm, const char* worldTag, const char* buf, size_t len,
                      bool borrowStaticSource, TtStr* outErr = nullptr);
bool  loadWorldFile(VM& vm, const char* worldTag, const char* vfsPath,
                    TtStr* outErr = nullptr);
TtStr normalizeStatePath(const char* nameOrPath);
TtStr serializeClassState(VM& vm);
bool  saveClassState(VM& vm, const char* nameOrPath,
                     TtStr* outResolvedPath = nullptr, TtStr* outErr = nullptr);

}  // namespace tt
