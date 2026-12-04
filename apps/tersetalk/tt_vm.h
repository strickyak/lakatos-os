#pragma once

#include "tt_memory.h"
#include "tt_std.h"

#include <stddef.h>
#include <stdint.h>

namespace tt {

static constexpr uint32_t kDefaultArenaBytes = 49152u;  // 48 KB self-contained arena on ESP32
static constexpr uint16_t kMaxClasses        = 64;
static constexpr uint16_t kMaxSymbols        = 640;
static constexpr uint16_t kMaxTempRoots      = 64;
static constexpr uint32_t kValueStackSize    = 256;
static constexpr uint16_t kMaxCallDepth      = 40;
static constexpr uint16_t kMaxTryDepth       = 12;
static constexpr size_t   kLogRingSize       = 12;
static constexpr size_t   kPreludeBufSize    = 12800u;
static constexpr size_t   kGcWorklistCap     = 192u;

enum BuiltinClsId : uint16_t {
  CLS_NONE = 0,
  CLS_UR,
  CLS_OBJ,
  CLS_CLS,
  CLS_SUPER,
  CLS_UNDEFINED,
  CLS_NUM,
  CLS_INT,
  CLS_FLOAT,
  CLS_CHAR,
  CLS_STR,
  CLS_LIST,
  CLS_DICT,
  CLS_BLK,
  CLS_METH,
  CLS_USR_METH,
  CLS_FRAME,
  CLS_USR,
  CLS_TMP,
  CLS_ORPHAN,
  CLS_SYS,
  CLS_FILE,
  CLS_JSON,
  CLS_PEN,
  CLS_BMP,
  CLS_WIN,
  CLS_FIRST_DYNAMIC
};

struct CallFrame {
  ObjMeth*        meth;
  CompiledCode*   comp;
  const uint32_t* pc;
  Oop             self;
  Oop             heapFrame;
  uint32_t        stackBase;
  uint32_t        exprBase;
};

struct TryHandler {
  uint16_t        callDepth;
  uint32_t        stackTop;
  const uint32_t* catchPc;
};

struct VfsFileInfo {
  char     name[48];
  uint32_t size;
};

struct HostCallbacks {
  void* user = nullptr;
  void (*onSay)(void* user, const char* msg) = nullptr;
  bool (*pollInterrupt)(void* user) = nullptr;
  void (*markUiRoots)(void* user, VM& vm) = nullptr;

  bool (*vfsRead)(void* user, const char* path, TtStr& outContent) = nullptr;
  int32_t (*vfsReadRaw)(void* user, const char* path, char* dst, size_t maxLen) = nullptr;
  bool (*vfsWrite)(void* user, const char* path, const char* data, size_t len, bool append) = nullptr;
  bool (*vfsDelete)(void* user, const char* path) = nullptr;
  bool (*vfsList)(void* user, const char* dir, TtVec<VfsFileInfo>& outFiles) = nullptr;
  uint32_t (*millisFn)(void* user) = nullptr;
};

struct TempRootGuard {
  VM&      vm;
  uint16_t saved;
  explicit TempRootGuard(VM& v);
  TempRootGuard(VM& v, Oop o);
  void push(Oop o);
  ~TempRootGuard();
};

struct VM {
  HeapArena     heap;
  HostCallbacks host;

  char*         symChars[kMaxSymbols];
  uint16_t      symLens[kMaxSymbols];
  uint32_t      symHashes[kMaxSymbols];
  uint16_t      symCount = 0;
  char          symPool[5120];
  uint32_t      symPoolUsed = 0;

  Oop           classById[kMaxClasses];
  uint16_t      classCount = 0;
  Oop           globalsDict = kOopNil;

  Oop           stack[kValueStackSize];
  uint32_t      sp = 0;
  CallFrame     frames[kMaxCallDepth];
  uint16_t      frameCount = 0;

  int32_t       ticksRemaining = 2000000;
  uint32_t      pollCountdown  = 1024;
  bool          interrupted    = false;

  // Error / exception state (replaces C++ throw/catch under -fno-exceptions)
  bool          hasErr         = false;
  bool          errIsInterrupt = false;
  char          errMsg[160];

  Oop           tempRoots[kMaxTempRoots];
  uint16_t      tempRootCount = 0;
  bool          gcInhibit     = false;
  uint16_t      gcWorklist[kGcWorklistCap];

  char          worldName[32];
  char          worldPath[96];
  char          preludePath[96];
  char          preludeStaticBuf[kPreludeBufSize];
  uint32_t      preludeStaticLen = 0;
  bool          loadingWorld  = false;
  uint32_t      nextOid       = 101;

  uint32_t      symAdd = 0, symSub = 0, symMul = 0, symDiv = 0, symMod = 0;
  uint32_t      symBitAnd = 0, symBitOr = 0, symBitXor = 0;
  uint32_t      symEq = 0, symNe = 0, symLt = 0, symLe = 0, symGt = 0, symGe = 0;
  uint32_t      symValue = 0, symValue1 = 0, symValue2 = 0;
  uint32_t      symJam = 0, symStr = 0, symEquals = 0;

  char          logRing[kLogRingSize][96];
  size_t        logWriteIdx = 0;
  size_t        logCount    = 0;

  bool init(uint32_t arenaBytes = kDefaultArenaBytes);
  void bootstrapCore();
  void markPrimordialState();
  bool loadPreludeFromVfs(TtStr* outErr = nullptr);
  bool resetToPrelude(TtStr* outErr = nullptr);
  void releaseHeapContents();
  void destroy();

  uint32_t    internSym(const char* s, size_t len);
  uint32_t    internSym(const char* s);
  const char* symCStr(uint32_t symId) const;

  ObjHeader* allocObj(uint16_t clsId, ObjFormat fmt, uint32_t hdrSizeField, size_t totalStructBytes);
  void*      allocExternal(size_t bytes);
  void*      reallocExternal(void* ptr, size_t oldBytes, size_t newBytes);
  void       freeExternal(void* ptr, size_t bytes);
  void       runGC();
  void       markOop(Oop v);

  Oop newStr(const char* s, size_t len);
  Oop newStr(const char* s);
  Oop newList(uint32_t initialCap = 4);
  Oop newListFrom(const Oop* elems, uint32_t count);
  Oop newDict(uint32_t initialCap = 8);
  Oop newUsr(uint16_t clsId);
  Oop makeFloatChecked(float f);

  void listAppend(Oop listOop, Oop val);
  Oop  dictGet(Oop dictOop, Oop key) const;
  void dictPut(Oop dictOop, Oop key, Oop val);
  Oop  dictDel(Oop dictOop, Oop key);
  void dictSortedKeys(Oop dictOop, TtVec<Oop>& outKeys) const;

  uint16_t oopClsId(Oop v) const;
  ObjCls*  oopCls(Oop v) const;
  ObjCls*  clsById(uint16_t id) const;
  bool     isa(Oop v, uint16_t targetClsId) const;
  bool     truth(Oop v) const;
  uint32_t oopHash(Oop v) const;
  bool     oopEquals(Oop a, Oop b) const;
  int      oopCompare(Oop a, Oop b) const;
  TtStr    toStdString(Oop v);
  TtStr    toReprString(Oop v);

  Oop      defineClass(const char* name, uint16_t superClsId, bool isUsr, uint16_t fixedClsId = 0);
  Oop      ensureSavedInstsDict(ObjCls* cls);
  void     defineVars(ObjCls* cls, const char* spaceSepVars, bool autoAccessors);
  ObjMeth* addUsrMeth(ObjCls* cls, bool isClassSide, const char* name, const char* abbrev,
                      const char* src, size_t srcLen, bool borrowStaticSrc, bool compileNow);
  bool     resolveDispatch(uint16_t startClsId, bool isClassSide, uint32_t selectorSym,
                           ObjMeth*& outUsr, PrimFn& outPrim) const;

  Oop invokeMeth(ObjMeth* meth, Oop rcvr, const Oop* args, uint8_t numArgs);
  Oop send(Oop rcvr, uint32_t selectorSym, const Oop* args, uint8_t numArgs);
  Oop evalBlk(Oop blkOop, const Oop* args, uint8_t numArgs);
  void blkStoreKV(Oop blkOop, Oop k, Oop v);
  Oop evalCode(Oop rcvr, const char* code, const Oop* args = nullptr, uint8_t numArgs = 0);

  void say(const char* fmt, ...);
  Oop  fail(const char* fmt, ...);
  Oop  failInterrupt(const char* msg);
  void clearErr() { hasErr = false; errIsInterrupt = false; errMsg[0] = '\0'; }

  void     appendWorldEntry(const char* headerLine, const char* bodyText);
  bool     readVfsFile(const char* path, TtStr& out) const;
  bool     writeVfsFile(const char* path, const char* data, size_t len, bool append);
  bool     deleteVfsFile(const char* path);
  bool     listVfsFiles(const char* dir, TtVec<VfsFileInfo>& out) const;
  uint32_t nowMillis() const;
};

PrimFn findCorePrim(uint16_t clsId, bool isClassSide, const char* selector);
void   collectClassPrims(uint16_t clsId, bool isClassSide, VM& vm, TtVec<Oop>& ioKeys);

}  // namespace tt
