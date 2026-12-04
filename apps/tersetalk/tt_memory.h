#pragma once

#include "tt_bytecode.h"
#include "tt_value.h"

#include <stddef.h>
#include <stdint.h>

namespace tt {

struct VM;
struct ObjCls;
struct ObjMeth;
struct ObjFrame;
struct CompiledCode;

enum ObjFormat : uint8_t {
  OBJ_FREE  = 0,
  OBJ_SLOTS = 1,
  OBJ_STR   = 2,
  OBJ_LIST  = 5,
  OBJ_DICT  = 6,
  OBJ_CLS   = 7,
  OBJ_METH  = 8,
  OBJ_BLK   = 9,
  OBJ_FRAME = 10,
  OBJ_PEN   = 12,
  OBJ_BMP   = 13,
  OBJ_WIN   = 14,
};

enum GcFlags : uint8_t {
  GC_MARKED = 1u << 0,
};

struct alignas(8) ObjHeader {
  uint16_t clsId;
  uint8_t  format;
  uint8_t  gcFlags;
  uint32_t size;
};

static_assert(sizeof(ObjHeader) == 8, "ObjHeader must be 8 bytes");

struct ObjSlots {
  ObjHeader hdr;
  uint32_t  oid;
  uint32_t  onameSym;
  Oop       slots[1];
};

struct ObjStr {
  ObjHeader hdr;
  uint32_t  hash;
  char      chars[4];
};

struct ObjList {
  ObjHeader hdr;
  Oop*      items;
  uint32_t  len;
  uint32_t  cap;
};

struct DictEntry {
  Oop      key;
  Oop      val;
  uint32_t hash;
};

struct ObjDict {
  ObjHeader  hdr;
  DictEntry* entries;
  uint32_t   len;
  uint32_t   used;
  uint32_t   cap;
};

using PrimFn = Oop (*)(VM& vm, Oop rcvr, const Oop* args, uint8_t numArgs);

struct PrimEntry {
  uint16_t    clsId;
  uint8_t     isClassSide;
  uint8_t     pad;
  const char* name;
  PrimFn      fn;
};

struct SendSite {
  uint32_t selectorSym;
  uint16_t cachedKey;   // clsId | (isClassSide ? 0x8000u : 0u)
  uint16_t cachedGen;
  ObjMeth* cachedMeth;  // non-null if user/prelude method
  PrimFn   cachedPrim;  // non-null if C++ primitive
  uint16_t sourceLoc;
  uint16_t pad;
};

struct BlkParamVar {
  uint8_t  isInst;
  uint16_t index;
};

struct BlkParam {
  uint8_t     isTuple;
  uint8_t     varCount;
  BlkParamVar vars[6];
};

struct CompiledCode {
  uint32_t      slabBytes;
  uint32_t*     code;
  uint32_t      codeLen;
  Oop*          consts;
  uint16_t      constCount;
  SendSite*     sendSites;
  uint16_t      sendSiteCount;
  uint16_t      numArgs;
  uint16_t      numLocals;
  uint16_t      onClsId;
  uint32_t      methNameSym;
  bool          isClassSide;
  bool          capturesFrame;
  uint8_t       blkParamCount;
  BlkParam*     blkParams;
};

struct ObjMeth {
  ObjHeader     hdr;
  uint16_t      onClsId;
  uint8_t       isClassSide    : 1;
  uint8_t       ownsSource     : 1;
  uint8_t       trace          : 1;
  uint8_t       isPrimordial   : 1;
  uint8_t       isAutoAccessor : 1;
  uint8_t       flagsPad       : 3;
  uint8_t       padByte;
  uint32_t      nameSym;
  uint32_t      abbrevSym;
  CompiledCode* comp;
  const char*   source;
  uint32_t      sourceLen;
};

static constexpr int kUsrLruSize = 4;

struct ObjCls {
  ObjHeader hdr;
  uint16_t  clsId;
  uint16_t  superClsId;
  uint16_t  generation;
  uint8_t   isUsrCls     : 1;
  uint8_t   trace        : 1;
  uint8_t   isPrimordial : 1;
  uint8_t   varsModified : 1;
  uint8_t   flagsPad     : 4;
  uint8_t   padByte;
  Oop       nameStr;
  uint32_t  nameSym;
  Oop       instMethDict;
  Oop       clsMethDict;
  uint16_t  myVarCount;
  uint16_t  allVarCount;
  uint32_t* allVarSyms;
  Oop       myVarsList;
  Oop       subsList;
  Oop       savedInstsDict;
  Oop       lruCache[kUsrLruSize];
};

struct ObjFrame {
  ObjHeader     hdr;
  Oop           prevFrame;
  Oop           self;
  Oop           methObj;
  uint16_t      level;
  uint16_t      pad;
  Oop           locals[1];
};

struct ObjBlk {
  ObjHeader hdr;
  Oop       blockMeth;
  Oop       homeFrame;
};

struct ObjPen {
  ObjHeader hdr;
  int16_t   vpX, vpY, vpW, vpH;
  Oop       targetBmp;
  uint16_t  color565;
  uint8_t   palIdx;
  uint8_t   thickness;
  uint8_t   font;
  bool      penDown;
  bool      hasWorld;
  float     turtleX, turtleY;
  float     turtleDeg;
  float     wx0, wy0, wx1, wy1;
};

struct ObjBmp {
  ObjHeader hdr;
  uint16_t  wid;
  uint16_t  hei;
  uint8_t*  pixels;
  uint16_t* palette;
};

struct ObjWin {
  ObjHeader hdr;
  int16_t   winId;
  int16_t   pad;
  Oop       appObj;
};

struct HeapArena {
  uint8_t* base          = nullptr;
  uint32_t totalBytes    = 0;
  uint32_t usedBytes     = 0;
  uint32_t externalBytes = 0;
  uint32_t gcThreshold   = 0;
  uint32_t gcCount       = 0;
  uint32_t searchCursor  = 4;

  bool     init(uint32_t arenaBytes);
  void     resetInPlace();
  void     destroy();
  void*    allocRaw(uint32_t payloadBytes, bool isGcObj);
  void     freeRaw(void* payloadPtr);
  uint32_t rawPayloadCap(const void* payloadPtr) const;
};

void freeCompiledCode(CompiledCode* cc, HeapArena& arena);

}  // namespace tt
