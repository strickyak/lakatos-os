#include "tt_vm.h"
#include "tt_compiler.h"
#include "tt_world.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef TT_HOST_TEST
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace tt {

// ---------------------------------------------------------------------------
// Logging, Errors & Host VFS Fallbacks
// ---------------------------------------------------------------------------
void VM::say(const char* fmt, ...) {
  char buf[192];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);

  strncpy(logRing[logWriteIdx], buf, sizeof(logRing[0]) - 1);
  logRing[logWriteIdx][sizeof(logRing[0]) - 1] = '\0';
  logWriteIdx = (logWriteIdx + 1u) % kLogRingSize;
  if (logCount < kLogRingSize) logCount++;

  if (host.onSay) {
    host.onSay(host.user, buf);
  }
#ifdef TT_HOST_TEST
  else {
    fprintf(stderr, "%s\n", buf);
  }
#endif
}

Oop VM::fail(const char* fmt, ...) {
  if (!hasErr) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(errMsg, sizeof(errMsg), fmt, ap);
    va_end(ap);
    errMsg[sizeof(errMsg) - 1] = '\0';
    hasErr = true;
    errIsInterrupt = false;
  }
  return kOopNil;
}

Oop VM::failInterrupt(const char* msg) {
  strncpy(errMsg, msg ? msg : "Interrupted", sizeof(errMsg) - 1);
  errMsg[sizeof(errMsg) - 1] = '\0';
  hasErr = true;
  errIsInterrupt = true;
  return kOopNil;
}

bool VM::readVfsFile(const char* path, TtStr& out) const {
  if (host.vfsRead) {
    return host.vfsRead(host.user, path, out);
  }
#ifdef TT_HOST_TEST
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (sz < 0) {
    fclose(f);
    return false;
  }
  out.clear();
  if (sz > 0) {
    char* tmp = (char*)malloc((size_t)sz);
    if (!tmp) { fclose(f); return false; }
    size_t got = fread(tmp, 1, (size_t)sz, f);
    out.assign(tmp, got);
    free(tmp);
  }
  fclose(f);
  return true;
#else
  (void)path;
  (void)out;
  return false;
#endif
}

bool VM::writeVfsFile(const char* path, const char* data, size_t len, bool append) {
  if (host.vfsWrite) {
    return host.vfsWrite(host.user, path, data, len, append);
  }
#ifdef TT_HOST_TEST
  FILE* f = fopen(path, append ? "ab" : "wb");
  if (!f) return false;
  size_t wr = (len > 0) ? fwrite(data, 1, len, f) : 0;
  fclose(f);
  return wr == len;
#else
  (void)path; (void)data; (void)len; (void)append;
  return false;
#endif
}

bool VM::deleteVfsFile(const char* path) {
  if (host.vfsDelete) {
    return host.vfsDelete(host.user, path);
  }
#ifdef TT_HOST_TEST
  return remove(path) == 0;
#else
  (void)path;
  return false;
#endif
}

bool VM::listVfsFiles(const char* dir, TtVec<VfsFileInfo>& out) const {
  out.clear();
  if (host.vfsList) {
    return host.vfsList(host.user, dir, out);
  }
#ifdef TT_HOST_TEST
  const char* dpath = (dir && dir[0]) ? dir : ".";
  DIR* d = opendir(dpath);
  if (!d) return false;
  struct dirent* ent = nullptr;
  while ((ent = readdir(d)) != nullptr) {
    if (ent->d_name[0] == '.') continue;
    TtStr full(dpath);
    full += "/";
    full += ent->d_name;
    struct stat st{};
    VfsFileInfo info;
    memset(&info, 0, sizeof(info));
    strncpy(info.name, ent->d_name, sizeof(info.name) - 1);
    if (stat(full.c_str(), &st) == 0) info.size = (uint32_t)st.st_size;
    out.push_back(info);
  }
  closedir(d);
  return true;
#else
  (void)dir;
  return false;
#endif
}

uint32_t VM::nowMillis() const {
  if (host.millisFn) return host.millisFn(host.user);
  return 0;
}

void VM::appendWorldEntry(const char* headerLine, const char* bodyText) {
  if (loadingWorld || worldPath[0] == '\0') return;
  uint32_t ts = nowMillis() / 1000u;
  char tsBuf[24];
  snprintf(tsBuf, sizeof(tsBuf), "%u", (unsigned)ts);
  TtStr rec("( ");
  rec += tsBuf;
  rec += " ";
  rec += headerLine;
  rec += "\n";
  if (bodyText && bodyText[0]) {
    const char* p = bodyText;
    while (*p) {
      const char* nl = strchr(p, '\n');
      size_t l = nl ? static_cast<size_t>(nl - p) : strlen(p);
      rec.push_back(' ');
      rec.append(p, l);
      rec.push_back('\n');
      if (!nl) break;
      p = nl + 1;
    }
  }
  rec += ") ";
  rec += tsBuf;
  rec += "\n";
  writeVfsFile(worldPath, rec.data(), rec.size(), true);
}

// ---------------------------------------------------------------------------
// Class & Method Hierarchy Management
// ---------------------------------------------------------------------------
static uint16_t gGenerationCounter = 0; // incremented in allocRawCls

static ObjCls* allocRawCls(VM& vm, uint16_t metaClsId, uint16_t thisClsId,
                           uint16_t superClsId, const char* name, bool isUsr) {
  auto* c = reinterpret_cast<ObjCls*>(vm.allocObj(metaClsId, OBJ_CLS, 0, sizeof(ObjCls)));
  Oop cOop = oopFromObj(&c->hdr);
  if (thisClsId >= kMaxClasses) {
    vm.fail("Class table overflow (%s)", name);
    return nullptr;
  }
  vm.classById[thisClsId] = cOop;
  if (thisClsId > vm.classCount) vm.classCount = thisClsId;

  c->clsId          = thisClsId;
  c->superClsId     = superClsId;
  c->generation     = gGenerationCounter++;
  c->isUsrCls       = isUsr;
  c->trace          = false;
  c->nameSym        = vm.internSym(name);
  c->nameStr        = vm.newStr(name);
  c->methDict       = vm.newDict(4);
  c->myVarsList     = kOopNil;
  c->subsList       = kOopNil;
  c->savedInstsDict = kOopNil;
  for (int i = 0; i < kUsrLruSize; i++) c->lruCache[i] = kOopNil;

  // Inherit superclass instVars
  if (superClsId != 0) {
    ObjCls* sup = vm.clsById(superClsId);
    if (sup) {
      if (!isObj(sup->subsList)) sup->subsList = vm.newList(2);
      vm.listAppend(sup->subsList, c->nameStr);
      if (sup->allVarCount > 0) {
        c->allVarCount = sup->allVarCount;
        c->allVarSyms  = static_cast<uint32_t*>(vm.allocExternal(c->allVarCount * sizeof(uint32_t)));
        memcpy(c->allVarSyms, sup->allVarSyms, c->allVarCount * sizeof(uint32_t));
      }
    }
  }

  vm.dictPut(vm.globalsDict, makeSym(c->nameSym), cOop);
  return c;
}

Oop VM::defineClass(const char* name, uint16_t superClsId, bool isUsr,
                    uint16_t fixedClsId, uint16_t fixedMetaId) {
  uint32_t nameSym = internSym(name);
  Oop existing = dictGet(globalsDict, makeSym(nameSym));
  if (existing != kOopNil) {
    return fail("Class or global <%s> already exists", name);
  }
  ObjCls* sup = clsById(superClsId);
  if (!sup) return fail("Superclass id %u does not exist for <%s>", superClsId, name);

  TtStr metaName(name);
  metaName += "Cls";
  uint16_t metaId = fixedMetaId ? fixedMetaId : static_cast<uint16_t>(classCount + 1);
  uint16_t clsId  = fixedClsId  ? fixedClsId  : static_cast<uint16_t>(metaId + 1);

  uint16_t supMetaId = sup->hdr.clsId;
  allocRawCls(*this, CLS_METACLS, metaId, supMetaId, metaName.c_str(), false);
  if (hasErr) return kOopNil;
  ObjCls* newCls = allocRawCls(*this, metaId, clsId, superClsId, name, isUsr || sup->isUsrCls);
  if (hasErr || !newCls) return kOopNil;

  if (!loadingWorld) {
    TtStr supName = toStdString(oopFromObj(&sup->hdr));
    TtStr hdr("cls ");
    hdr += name;
    hdr += " ";
    hdr += supName;
    appendWorldEntry(hdr.c_str(), nullptr);
  }
  return oopFromObj(&newCls->hdr);
}

Oop VM::ensureSavedInstsDict(ObjCls* cls) {
  if (!cls) return kOopNil;
  if (!isObj(cls->savedInstsDict)) {
    Oop clsOop = oopFromObj(&cls->hdr);
    TempRootGuard rg(*this, clsOop);
    Oop d = newDict(4);
    reinterpret_cast<ObjCls*>(objFromOop(clsOop))->savedInstsDict = d;
    return d;
  }
  return cls->savedInstsDict;
}

static void recalcVarsBelow(VM& vm, ObjCls* c) {
  TtVec<uint32_t> merged;
  if (c->superClsId != 0) {
    ObjCls* sup = vm.clsById(c->superClsId);
    if (sup && sup->allVarCount > 0) {
      merged.reserve(sup->allVarCount);
      for (uint16_t i = 0; i < sup->allVarCount; i++) merged.push_back(sup->allVarSyms[i]);
    }
  }
  if (isObj(c->myVarsList)) {
    auto* mv = reinterpret_cast<ObjList*>(objFromOop(c->myVarsList));
    for (uint32_t i = 0; i < mv->len; i++) {
      auto* s = reinterpret_cast<ObjStr*>(objFromOop(mv->items[i]));
      uint32_t sym = vm.internSym(s->chars, s->hdr.size);
      for (size_t k = 0; k < merged.size(); k++) {
        if (merged[k] == sym) {
          vm.fail("Duplicate inst var <%s> on class <%s>", s->chars, vm.symCStr(c->nameSym));
          return;
        }
      }
      merged.push_back(sym);
    }
  }
  if (c->allVarSyms) {
    vm.freeExternal(c->allVarSyms, c->allVarCount * sizeof(uint32_t));
    c->allVarSyms = nullptr;
  }
  c->allVarCount = static_cast<uint16_t>(merged.size());
  if (c->allVarCount > 0) {
    c->allVarSyms = static_cast<uint32_t*>(vm.allocExternal(c->allVarCount * sizeof(uint32_t)));
    memcpy(c->allVarSyms, merged.data(), c->allVarCount * sizeof(uint32_t));
  }
  c->generation = gGenerationCounter++;

  // Invalidate any already-compiled methods on `c` so instVar slot offsets recompile lazily!
  if (isObj(c->methDict)) {
    auto* md = reinterpret_cast<ObjDict*>(objFromOop(c->methDict));
    for (uint32_t i = 0; i < md->cap; i++) {
      Oop k = md->entries[i].key;
      if (k == kOopNull || k == kOopSuper) continue;
      Oop v = md->entries[i].val;
      if (isObj(v) && objFromOop(v)->format == OBJ_METH) {
        auto* m = reinterpret_cast<ObjMeth*>(objFromOop(v));
        if (!m->isPrim && m->comp) {
          freeCompiledCode(m->comp, vm.heap);
          m->comp = nullptr;
        }
      }
    }
  }

  // Recurse into direct subclasses
  if (isObj(c->subsList)) {
    auto* subs = reinterpret_cast<ObjList*>(objFromOop(c->subsList));
    for (uint32_t i = 0; i < subs->len; i++) {
      auto* subStr = reinterpret_cast<ObjStr*>(objFromOop(subs->items[i]));
      uint32_t subSym = vm.internSym(subStr->chars, subStr->hdr.size);
      Oop subOop = vm.dictGet(vm.globalsDict, makeSym(subSym));
      if (isObj(subOop) && objFromOop(subOop)->format == OBJ_CLS) {
        recalcVarsBelow(vm, reinterpret_cast<ObjCls*>(objFromOop(subOop)));
      }
    }
  }
}

void VM::defineVars(ObjCls* cls, const char* spaceSepVars, bool autoAccessors) {
  if (!cls) return;
  if (!isObj(cls->myVarsList)) cls->myVarsList = newList(2);
  auto* mv = reinterpret_cast<ObjList*>(objFromOop(cls->myVarsList));
  if (!mv) return;
  mv->len = 0;

  TtStr names[32];
  int nameCount = 0;
  const char* p = spaceSepVars ? spaceSepVars : "";
  while (*p && nameCount < 32) {
    while (*p && tt_isspace(*p)) p++;
    if (!*p) break;
    const char* start = p;
    while (*p && !tt_isspace(*p)) p++;
    names[nameCount].assign(start, static_cast<size_t>(p - start));
    listAppend(cls->myVarsList, newStr(names[nameCount].c_str(), names[nameCount].size()));
    nameCount++;
  }
  cls->myVarCount   = static_cast<uint16_t>(nameCount);
  cls->varsModified = 1;
  recalcVarsBelow(*this, cls);
  if (hasErr) return;

  if (autoAccessors) {
    bool prevLoad = loadingWorld;
    loadingWorld = true;
    for (int i = 0; i < nameCount; i++) {
      const TtStr& nm = names[i];
      TtStr setterSel(nm);
      setterSel += ":";
      TtStr setterBody(nm);
      setterBody += "=a. me";

      Oop eg = dictGet(cls->methDict, makeSym(internSym(nm.c_str(), nm.size())));
      if (!isObj(eg) || reinterpret_cast<ObjMeth*>(objFromOop(eg))->isAutoAccessor) {
        ObjMeth* gm = addUsrMeth(cls, nm.c_str(), "", nm.c_str(), nm.size(), false, false);
        if (gm) gm->isAutoAccessor = true;
      }

      Oop es = dictGet(cls->methDict, makeSym(internSym(setterSel.c_str(), setterSel.size())));
      if (!isObj(es) || reinterpret_cast<ObjMeth*>(objFromOop(es))->isAutoAccessor) {
        ObjMeth* sm = addUsrMeth(cls, setterSel.c_str(), "", setterBody.c_str(), setterBody.size(), false, false);
        if (sm) sm->isAutoAccessor = true;
      }
    }
    loadingWorld = prevLoad;
  }

  if (!loadingWorld) {
    TtStr cname = toStdString(oopFromObj(&cls->hdr));
    TtStr hdr   = "vars " + cname;
    appendWorldEntry(hdr.c_str(), spaceSepVars);
  }
}

ObjMeth* VM::addPrim(uint16_t clsId, const char* name, const char* abbrev, PrimFn fn) {
  ObjCls* c = clsById(clsId);
  if (!c) return nullptr;
  auto* m = reinterpret_cast<ObjMeth*>(allocObj(CLS_PRIM_METH, OBJ_METH, 0, sizeof(ObjMeth)));
  if (!m) return nullptr;
  m->onClsId   = clsId;
  m->isPrim       = true;
  m->ownsSource   = false;
  m->trace        = false;
  m->isPrimordial = true;
  m->isAutoAccessor = false;
  m->nameSym   = internSym(name);
  m->abbrevSym = (abbrev && abbrev[0]) ? internSym(abbrev) : m->nameSym;
  m->prim      = fn;
  m->comp      = nullptr;
  m->source    = nullptr;
  m->sourceLen = 0;

  Oop mOop = oopFromObj(&m->hdr);
  TempRootGuard rg(*this, mOop);
  dictPut(c->methDict, makeSym(m->nameSym), mOop);
  if (m->abbrevSym != m->nameSym) {
    dictPut(c->methDict, makeSym(m->abbrevSym), mOop);
  }
  c->generation = gGenerationCounter++;
  return m;
}

ObjMeth* VM::addUsrMeth(ObjCls* cls, const char* name, const char* abbrev,
                        const char* src, size_t srcLen, bool borrowStaticSrc, bool compileNow) {
  if (!cls) return nullptr;
  uint32_t nSym = internSym(name);
  uint32_t aSym = (abbrev && abbrev[0]) ? internSym(abbrev) : nSym;

  CompiledCode* cc = nullptr;
  if (compileNow) {
    cc = compileMethod(*this, cls, nSym, src, srcLen);
  }

  auto* m = reinterpret_cast<ObjMeth*>(allocObj(CLS_USR_METH, OBJ_METH, 0, sizeof(ObjMeth)));
  if (!m) {
    if (cc) freeCompiledCode(cc, heap);
    return nullptr;
  }
  m->onClsId   = cls->clsId;
  m->isPrim       = false;
  m->trace        = false;
  m->isPrimordial = false;
  m->isAutoAccessor = false;
  m->nameSym   = nSym;
  m->abbrevSym = aSym;
  m->prim      = nullptr;
  m->comp      = cc;
  m->sourceLen = static_cast<uint32_t>(srcLen);

  if (borrowStaticSrc) {
    m->source     = src;
    m->ownsSource = false;
  } else {
    char* copy = static_cast<char*>(allocExternal(srcLen + 1u));
    if (!copy) {
      if (cc) freeCompiledCode(cc, heap);
      return nullptr;
    }
    if (srcLen > 0 && src) memcpy(copy, src, srcLen);
    copy[srcLen] = '\0';
    m->source     = copy;
    m->ownsSource = true;
  }

  Oop mOop = oopFromObj(&m->hdr);
  TempRootGuard rg(*this, mOop);
  dictPut(cls->methDict, makeSym(nSym), mOop);
  if (aSym != nSym) {
    dictPut(cls->methDict, makeSym(aSym), mOop);
  }
  cls->generation = gGenerationCounter++;

  if (!loadingWorld) {
    TtStr cname = toStdString(oopFromObj(&cls->hdr));
    TtStr body(m->source, m->sourceLen);
    TtStr hdr1 = "meth " + cname + " " + symCStr(nSym);
    appendWorldEntry(hdr1.c_str(), body.c_str());
    if (aSym != nSym) {
      TtStr hdr2 = "meth " + cname + " " + symCStr(aSym);
      appendWorldEntry(hdr2.c_str(), body.c_str());
    }
  }
  return m;
}

ObjMeth* VM::lookupMeth(uint16_t startClsId, uint32_t selectorSym) const {
  Oop key = makeSym(selectorSym);
  uint16_t cid = startClsId;
  while (cid != 0) {
    ObjCls* c = clsById(cid);
    if (!c) break;
    Oop mOop = dictGet(c->methDict, key);
    if (isObj(mOop)) {
      return reinterpret_cast<ObjMeth*>(objFromOop(mOop));
    }
    cid = c->superClsId;
  }
  return nullptr;
}

// Helper to access instVar slots on either `ObjSlots` (`Usr`) OR `ObjCls` (for class vars on `*Cls`!)
static Oop getInstSlot(VM& vm, Oop self, uint16_t idx) {
  if (!isObj(self)) return kOopNil;
  ObjHeader* h = objFromOop(self);
  if (h->format == OBJ_SLOTS) {
    auto* s = reinterpret_cast<ObjSlots*>(h);
    return (idx < h->size) ? s->slots[idx] : kOopNil;
  }
  if (h->format == OBJ_CLS) {
    // Store class-instance variables in `savedInstsDict` keyed by `makeInt30(-1 - idx)`!
    auto* c = reinterpret_cast<ObjCls*>(h);
    return vm.dictGet(c->savedInstsDict, makeInt30(-1 - static_cast<int32_t>(idx)));
  }
  return kOopNil;
}

static void setInstSlot(VM& vm, Oop self, uint16_t idx, Oop val) {
  if (!isObj(self)) return;
  ObjHeader* h = objFromOop(self);
  if (h->format == OBJ_SLOTS) {
    auto* s = reinterpret_cast<ObjSlots*>(h);
    if (idx < h->size) s->slots[idx] = val;
    return;
  }
  if (h->format == OBJ_CLS) {
    auto* c = reinterpret_cast<ObjCls*>(h);
    Oop sd = vm.ensureSavedInstsDict(c);
    vm.dictPut(sd, makeInt30(-1 - static_cast<int32_t>(idx)), val);
  }
}

// ---------------------------------------------------------------------------
// Fast Iterative Bytecode Interpreter Loop
// ---------------------------------------------------------------------------
static Oop pushUsrFrameAndPrepare(VM& vm, ObjMeth* meth, Oop rcvr,
                                  const Oop* args, uint8_t numArgs,
                                  Oop existingHeapFrame = kOopNil) {
  if (!meth->comp) {
    TempRootGuard rg(vm, rcvr);
    rg.push(oopFromObj(&meth->hdr));
    rg.push(existingHeapFrame);
    for (uint8_t i = 0; i < numArgs; i++) rg.push(args[i]);
    ObjCls* onCls = vm.clsById(meth->onClsId);
    meth->comp = compileMethod(vm, onCls, meth->nameSym, meth->source, meth->sourceLen);
    if (vm.hasErr || !meth->comp) return kOopNil;
  }
  CompiledCode* comp = meth->comp;
  if (vm.frameCount >= kMaxCallDepth) {
    return vm.fail("Call stack overflow (depth %u) calling <%s>", vm.frameCount, vm.symCStr(meth->nameSym));
  }

  uint32_t stackBase = vm.sp;
  uint32_t exprBase  = vm.sp;
  Oop      hFrame    = existingHeapFrame;

  if (hFrame != kOopNil) {
    // Executing a Block inside its captured home ObjFrame
    exprBase = vm.sp;
  } else if (comp->capturesFrame) {
    // Allocate heap ObjFrame so nested Blks can capture locals safely
    TempRootGuard rg(vm, rcvr);
    rg.push(oopFromObj(&meth->hdr));
    for (uint8_t i = 0; i < numArgs; i++) rg.push(args[i]);
    uint16_t nLoc = comp->numLocals;
    size_t fBytes = offsetof(ObjFrame, locals) + (nLoc > 0 ? nLoc : 1u) * sizeof(Oop);
    auto* f = reinterpret_cast<ObjFrame*>(vm.allocObj(CLS_FRAME, OBJ_FRAME, nLoc, fBytes));
    if (!f) return kOopNil;
    f->prevFrame = (vm.frameCount > 0) ? vm.frames[vm.frameCount - 1].heapFrame : kOopNil;
    f->self      = rcvr;
    f->methObj   = oopFromObj(&meth->hdr);
    f->level     = vm.frameCount;
    for (uint16_t i = 0; i < nLoc; i++) {
      f->locals[i] = (i < numArgs) ? args[i] : kOopNil;
    }
    hFrame = oopFromObj(&f->hdr);
  } else {
    // Zero-allocation stack locals!
    uint16_t nLoc = comp->numLocals;
    if (vm.sp + nLoc + 32u >= kValueStackSize) {
      return vm.fail("Value stack overflow");
    }
    for (uint16_t i = 0; i < nLoc; i++) {
      vm.stack[vm.sp + i] = (i < numArgs) ? args[i] : kOopNil;
    }
    vm.sp += nLoc;
    exprBase = vm.sp;
  }

  CallFrame& cf = vm.frames[vm.frameCount++];
  cf.meth      = meth;
  cf.comp      = comp;
  cf.pc        = comp->code;
  cf.self      = rcvr;
  cf.heapFrame = hFrame;
  cf.stackBase = stackBase;
  cf.exprBase  = exprBase;
  return kOopNull;
}

static Oop runInterpreterFrom(VM& vm, uint16_t stopDepth) {
  TryHandler tryStack[kMaxTryDepth];
  uint16_t   tryCount = 0;

  CallFrame*      cf        = nullptr;
  CompiledCode*   comp      = nullptr;
  const uint32_t* pc        = nullptr;
  Oop             self      = kOopNil;
  Oop*            localsPtr = nullptr;

load_frame:
  cf   = &vm.frames[vm.frameCount - 1];
  comp = cf->comp;
  pc   = cf->pc;
  self = cf->self;
  if (cf->heapFrame != kOopNil) {
    localsPtr = reinterpret_cast<ObjFrame*>(objFromOop(cf->heapFrame))->locals;
  } else {
    localsPtr = &vm.stack[cf->stackBase];
  }

  while (true) {
    if (--vm.ticksRemaining <= 0) {
      vm.failInterrupt("TooManyTicks: execution limit exceeded");
      goto handle_err;
    }
    if (--vm.pollCountdown == 0) {
      vm.pollCountdown = 1024;
      if (vm.interrupted || (vm.host.pollInterrupt && vm.host.pollInterrupt(vm.host.user))) {
        vm.interrupted = false;
        vm.failInterrupt("Interrupted");
        goto handle_err;
      }
    }

    {
        uint32_t ins = *pc++;
        Op       op  = insOp(ins);

        switch (op) {
          case OP_NOP:
            break;

          case OP_PUSH_NIL:
            vm.stack[vm.sp++] = kOopNil;
            break;

          case OP_PUSH_ME:
            vm.stack[vm.sp++] = self;
            break;

          case OP_PUSH_UP:
            vm.stack[vm.sp++] = kOopSuper;
            break;

          case OP_PUSH_FRAME:
            vm.stack[vm.sp++] = cf->heapFrame;
            break;

          case OP_PUSH_INT16:
            vm.stack[vm.sp++] = makeInt30(insSBC(ins));
            break;

          case OP_PUSH_CONST:
            vm.stack[vm.sp++] = comp->consts[insBC(ins)];
            break;

          case OP_POP:
            vm.sp--;
            break;

          case OP_DUP:
            vm.stack[vm.sp] = vm.stack[vm.sp - 1];
            vm.sp++;
            break;

          case OP_GET_LOCAL:
            vm.stack[vm.sp++] = localsPtr[insBC(ins)];
            break;

          case OP_SET_LOCAL:
            localsPtr[insBC(ins)] = vm.stack[vm.sp - 1];
            break;

          case OP_GET_INST:
            vm.stack[vm.sp++] = getInstSlot(vm, self, insBC(ins));
            break;

          case OP_SET_INST:
            setInstSlot(vm, self, insBC(ins), vm.stack[vm.sp - 1]);
            break;

          case OP_GET_GLOBAL: {
            uint32_t sym = insBC(ins);
            Oop val = vm.dictGet(vm.globalsDict, makeSym(sym));
            if (val == kOopNil) {
              cf->pc = pc;
              vm.fail("Global <%s> is not defined", vm.symCStr(sym));
              break;
            }
            vm.stack[vm.sp++] = val;
            break;
          }

          case OP_UNPACK_LIST: {
            uint16_t need = insBC(ins);
            Oop top = vm.stack[vm.sp - 1];
            if (!isObj(top) || objFromOop(top)->format != OBJ_LIST) {
              cf->pc = pc;
              vm.fail("Destructuring expected List, got <%s>", vm.toStdString(top).c_str());
              break;
            }
            auto* l = reinterpret_cast<ObjList*>(objFromOop(top));
            if (l->len < need) {
              cf->pc = pc;
              vm.fail("Destructuring needed %u items, got %u", need, l->len);
              break;
            }
            // Push items[need-1 .. 0] so items[0] is on top, keeping `top` underneath!
            for (int i = static_cast<int>(need) - 1; i >= 0; i--) {
              vm.stack[vm.sp++] = l->items[i];
            }
            break;
          }

          case OP_MAKE_LIST: {
            uint16_t n = insBC(ins);
            cf->pc = pc;
            Oop listOop = vm.newListFrom(&vm.stack[vm.sp - n], n);
            vm.sp -= n;
            vm.stack[vm.sp++] = listOop;
            break;
          }

          case OP_MAKE_DICT: {
            uint16_t n = insBC(ins);
            cf->pc = pc;
            Oop dictOop = vm.newDict(n * 2u + 4u);
            TempRootGuard rg(vm, dictOop);
            Oop* base = &vm.stack[vm.sp - n];
            if (n == 2 && (!isObj(base[0]) || objFromOop(base[0])->format != OBJ_LIST)) {
              // Single `DICT(k, v)` pair without trailing `;`!
              vm.dictPut(dictOop, base[0], base[1]);
            } else {
              for (uint16_t i = 0; i < n; i++) {
                Oop pair = base[i];
                if (!isObj(pair) || objFromOop(pair)->format != OBJ_LIST) {
                  vm.fail("DICT(...) expected 2-element List pair, got <%s>", vm.toStdString(pair).c_str());
                  break;
                }
                auto* pl = reinterpret_cast<ObjList*>(objFromOop(pair));
                if (pl->len != 2) {
                  vm.fail("DICT(...) pair must have length 2, got %u", pl->len);
                  break;
                }
                vm.dictPut(dictOop, pl->items[0], pl->items[1]);
              }
            }
            vm.sp -= n;
            vm.stack[vm.sp++] = dictOop;
            break;
          }

          case OP_MAKE_BLK: {
            cf->pc = pc;
            Oop bm = comp->consts[insBC(ins)];
            auto* blk = reinterpret_cast<ObjBlk*>(vm.allocObj(CLS_BLK, OBJ_BLK, 0, sizeof(ObjBlk)));
            blk->blockMeth = bm;
            blk->homeFrame = cf->heapFrame;
            vm.stack[vm.sp++] = oopFromObj(&blk->hdr);
            break;
          }

          case OP_STR_JAM: {
            uint16_t n = insBC(ins);
            if (n == 1 && isObj(vm.stack[vm.sp - 1]) && objFromOop(vm.stack[vm.sp - 1])->format == OBJ_STR) {
              break;  // Already a Str on top of stack!
            }
            cf->pc = pc;
            TtStr acc;
            for (uint16_t i = 0; i < n; i++) {
              acc += vm.toStdString(vm.stack[vm.sp - n + i]);
            }
            Oop s = vm.newStr(acc.data(), acc.size());
            vm.sp -= n;
            vm.stack[vm.sp++] = s;
            break;
          }

          // -----------------------------------------------------------------
          // Fast-Path Arithmetic & Comparisons (1-cycle Int30 & HW-FPU Float)
          // -----------------------------------------------------------------
          case OP_ADD: {
            Oop b = vm.stack[vm.sp - 1];
            Oop a = vm.stack[vm.sp - 2];
            if (isInt(a) && isInt(b)) {
              int64_t r = static_cast<int64_t>(asInt30(a)) + static_cast<int64_t>(asInt30(b));
              vm.sp--;
              vm.stack[vm.sp - 1] = makeInt64OrFloat(r);
              break;
            }
            if (isNum(a) && isNum(b)) {
              cf->pc = pc;
              Oop r = vm.makeFloatChecked(toFloatUnchecked(a) + toFloatUnchecked(b));
              vm.sp--;
              vm.stack[vm.sp - 1] = r;
              break;
            }
            goto generic_send;
          }

          case OP_SUB: {
            Oop b = vm.stack[vm.sp - 1];
            Oop a = vm.stack[vm.sp - 2];
            if (isInt(a) && isInt(b)) {
              int64_t r = static_cast<int64_t>(asInt30(a)) - static_cast<int64_t>(asInt30(b));
              vm.sp--;
              vm.stack[vm.sp - 1] = makeInt64OrFloat(r);
              break;
            }
            if (isNum(a) && isNum(b)) {
              cf->pc = pc;
              Oop r = vm.makeFloatChecked(toFloatUnchecked(a) - toFloatUnchecked(b));
              vm.sp--;
              vm.stack[vm.sp - 1] = r;
              break;
            }
            goto generic_send;
          }

          case OP_MUL: {
            Oop b = vm.stack[vm.sp - 1];
            Oop a = vm.stack[vm.sp - 2];
            if (isInt(a) && isInt(b)) {
              int64_t r = static_cast<int64_t>(asInt30(a)) * static_cast<int64_t>(asInt30(b));
              vm.sp--;
              vm.stack[vm.sp - 1] = makeInt64OrFloat(r);
              break;
            }
            if (isNum(a) && isNum(b)) {
              cf->pc = pc;
              Oop r = vm.makeFloatChecked(toFloatUnchecked(a) * toFloatUnchecked(b));
              vm.sp--;
              vm.stack[vm.sp - 1] = r;
              break;
            }
            goto generic_send;
          }

          case OP_DIV: {
            Oop b = vm.stack[vm.sp - 1];
            Oop a = vm.stack[vm.sp - 2];
            if (isNum(a) && isNum(b)) {
              cf->pc = pc;
              float fa = toFloatUnchecked(a);
              float fb = toFloatUnchecked(b);
              Oop r = vm.makeFloatChecked(fa / fb);
              vm.sp--;
              vm.stack[vm.sp - 1] = r;
              break;
            }
            goto generic_send;
          }

          case OP_MOD: {
            Oop b = vm.stack[vm.sp - 1];
            Oop a = vm.stack[vm.sp - 2];
            if (isInt(a) && isInt(b)) {
              int32_t ib = asInt30(b);
              if (ib == 0) { cf->pc = pc; vm.fail("Modulo by zero"); break; }
              int32_t r = asInt30(a) % ib;
              if (r < 0) r += (ib > 0 ? ib : -ib);
              vm.sp--;
              vm.stack[vm.sp - 1] = makeInt30(r);
              break;
            }
            if (isNum(a) && isNum(b)) {
              cf->pc = pc;
              float fa = toFloatUnchecked(a);
              float fb = toFloatUnchecked(b);
              float r  = fmodf(fa, fb);
              if (r < 0.0f) r += fb;
              Oop ro = vm.makeFloatChecked(r);
              vm.sp--;
              vm.stack[vm.sp - 1] = ro;
              break;
            }
            goto generic_send;
          }

          case OP_BIT_AND:
          case OP_BIT_OR:
          case OP_BIT_XOR: {
            Oop b = vm.stack[vm.sp - 1];
            Oop a = vm.stack[vm.sp - 2];
            if (isNum(a) && isNum(b)) {
              int32_t ia = isInt(a) ? asInt30(a) : static_cast<int32_t>(asFloat(a));
              int32_t ib = isInt(b) ? asInt30(b) : static_cast<int32_t>(asFloat(b));
              int32_t r  = (op == OP_BIT_AND) ? (ia & ib) : (op == OP_BIT_OR ? (ia | ib) : (ia ^ ib));
              vm.sp--;
              vm.stack[vm.sp - 1] = makeInt64OrFloat(r);
              break;
            }
            goto generic_send;
          }

          case OP_EQ:
          case OP_NE: {
            Oop b = vm.stack[vm.sp - 1];
            Oop a = vm.stack[vm.sp - 2];
            if (isNum(a) && isNum(b)) {
              bool eq = (isInt(a) && isInt(b)) ? (a == b) : (toFloatUnchecked(a) == toFloatUnchecked(b));
              vm.sp--;
              vm.stack[vm.sp - 1] = makeBool(op == OP_EQ ? eq : !eq);
              break;
            }
            goto generic_send;
          }

          case OP_LT:
          case OP_LE:
          case OP_GT:
          case OP_GE: {
            Oop b = vm.stack[vm.sp - 1];
            Oop a = vm.stack[vm.sp - 2];
            if (isInt(a) && isInt(b)) {
              int32_t ia = asInt30(a), ib = asInt30(b);
              bool r = (op == OP_LT) ? (ia < ib) : (op == OP_LE ? (ia <= ib) : (op == OP_GT ? (ia > ib) : (ia >= ib)));
              vm.sp--;
              vm.stack[vm.sp - 1] = makeBool(r);
              break;
            }
            if (isNum(a) && isNum(b)) {
              float fa = toFloatUnchecked(a), fb = toFloatUnchecked(b);
              bool r = (op == OP_LT) ? (fa < fb) : (op == OP_LE ? (fa <= fb) : (op == OP_GT ? (fa > fb) : (fa >= fb)));
              vm.sp--;
              vm.stack[vm.sp - 1] = makeBool(r);
              break;
            }
            goto generic_send;
          }

          case OP_SEND:
          generic_send: {
            uint8_t   nArgs = insA(ins);
            SendSite& ss    = comp->sendSites[insBC(ins)];
            Oop       rcvr  = vm.stack[vm.sp - nArgs - 1];
            ObjMeth*  targetMeth = nullptr;

            if (rcvr == kOopSuper) {
              // Superclass lookup starting above the lexical owner class of current method!
              ObjCls* lexicalCls = vm.clsById(comp->onClsId);
              uint16_t supId = lexicalCls ? lexicalCls->superClsId : 0;
              targetMeth = vm.lookupMeth(supId, ss.selectorSym);
              rcvr = self;
              vm.stack[vm.sp - nArgs - 1] = self;
            } else {
              uint16_t rClsId = vm.oopClsId(rcvr);
              ObjCls*  rCls   = vm.clsById(rClsId);
              if (rCls && ss.cachedClsId == rClsId && ss.cachedGen == rCls->generation && ss.cachedMeth) {
                targetMeth = ss.cachedMeth;
              } else {
                targetMeth = vm.lookupMeth(rClsId, ss.selectorSym);
                if (targetMeth && rCls) {
                  ss.cachedClsId = rClsId;
                  ss.cachedGen   = rCls->generation;
                  ss.cachedMeth  = targetMeth;
                }
              }
            }

            if (!targetMeth) {
              cf->pc = pc;
              ObjCls* rCls = vm.oopCls(rcvr);
              TtStr cname = rCls ? vm.toStdString(oopFromObj(&rCls->hdr)) : "?";
              vm.fail("MessageNotUnderstood: <%s> on <%s> (%s)",
                      vm.symCStr(ss.selectorSym), cname.c_str(), vm.toStdString(rcvr).c_str());
              break;
            }

            cf->pc = pc;
            const Oop* argPtr = &vm.stack[vm.sp - nArgs];
            if (targetMeth->isPrim) {
              Oop res = targetMeth->prim(vm, rcvr, argPtr, nArgs);
              vm.sp -= (nArgs + 1u);
              vm.stack[vm.sp++] = res;
              // Refresh pointers in case primitive modified stack frames? No, frameCount unchanged!
            } else {
              // Copy args out before popping receiver+args from caller's expression stack
              Oop argBuf[16];
              if (nArgs > 16) { vm.fail("Too many method arguments (%u)", nArgs); break; }
              for (uint8_t i = 0; i < nArgs; i++) argBuf[i] = argPtr[i];
              vm.sp -= (nArgs + 1u);
              pushUsrFrameAndPrepare(vm, targetMeth, rcvr, argBuf, nArgs);
              goto load_frame;
            }
            break;
          }

          case OP_SUPER_SEND:
            break;

          // -----------------------------------------------------------------
          // Control Flow & Zero-Allocation FOR Loops
          // -----------------------------------------------------------------
          case OP_JMP:
            pc += insSBC(ins);
            break;

          case OP_JMP_FALSE: {
            Oop cond = vm.stack[--vm.sp];
            if (!vm.truth(cond)) pc += insSBC(ins);
            break;
          }

          case OP_JMP_TRUE: {
            Oop cond = vm.stack[--vm.sp];
            if (vm.truth(cond)) pc += insSBC(ins);
            break;
          }

          case OP_JMP_FALSE_PEEK:
            if (!vm.truth(vm.stack[vm.sp - 1])) pc += insSBC(ins);
            break;

          case OP_JMP_TRUE_PEEK:
            if (vm.truth(vm.stack[vm.sp - 1])) pc += insSBC(ins);
            break;

          case OP_JMP_NOT_NIL_PEEK:
            if (vm.stack[vm.sp - 1] != kOopNil) pc += insSBC(ins);
            break;

          case OP_CASE_MATCH: {
            Oop key    = vm.stack[--vm.sp];
            Oop target = vm.stack[vm.sp - 1];
            if (vm.oopEquals(target, key)) {
              vm.sp--;  // pop target too!
              pc += insSBC(ins);
            }
            break;
          }

          case OP_FOR_PREP: {
            uint8_t tBase = insA(ins);
            Oop coll = vm.stack[--vm.sp];
            if (isNum(coll)) {
              int32_t n = toNearestIntUnchecked(coll);
              if (n < 0) n = 0;
              localsPtr[tBase + 0] = kOopNil;
              localsPtr[tBase + 1] = makeInt30(n);
              localsPtr[tBase + 2] = makeInt30(0);
            } else if (isObj(coll)) {
              ObjHeader* h = objFromOop(coll);
              if (h->format == OBJ_LIST) {
                auto* l = reinterpret_cast<ObjList*>(h);
                localsPtr[tBase + 0] = coll;
                localsPtr[tBase + 1] = makeInt30(static_cast<int32_t>(l->len));
                localsPtr[tBase + 2] = makeInt30(0);
              } else if (h->format == OBJ_DICT) {
                cf->pc = pc;
                TtVec<Oop> keys;
                vm.dictSortedKeys(coll, keys);
                Oop pairs = vm.newList(static_cast<uint32_t>(keys.size()));
                TempRootGuard rg(vm, pairs);
                for (size_t ki = 0; ki < keys.size(); ki++) {
                  Oop k = keys[ki];
                  Oop kv[2] = {k, vm.dictGet(coll, k)};
                  vm.listAppend(pairs, vm.newListFrom(kv, 2));
                }
                localsPtr[tBase + 0] = pairs;
                // Tag length with makeSym so OP_FOR_STEP knows items are Dict [k,v] pairs!
                localsPtr[tBase + 1] = makeSym(static_cast<uint32_t>(keys.size()));
                localsPtr[tBase + 2] = makeInt30(0);
              } else if (h->format == OBJ_STR) {
                localsPtr[tBase + 0] = coll;
                localsPtr[tBase + 1] = makeInt30(static_cast<int32_t>(h->size));
                localsPtr[tBase + 2] = makeInt30(0);
              } else {
                cf->pc = pc;
                vm.fail("FOR(...) requires Num, List, Dict, or Str, got <%s>", vm.toStdString(coll).c_str());
              }
            } else {
              cf->pc = pc;
              vm.fail("FOR(...) requires Num, List, Dict, or Str, got <%s>", vm.toStdString(coll).c_str());
            }
            break;
          }

          case OP_FOR_STEP_0:
          case OP_FOR_STEP_1:
          case OP_FOR_STEP_2: {
            uint8_t tBase  = insA(ins);
            Oop     coll   = localsPtr[tBase + 0];
            Oop     lenOop = localsPtr[tBase + 1];
            int32_t idx    = asInt30(localsPtr[tBase + 2]);
            bool    isDict = isSym(lenOop);
            int32_t len    = isDict ? static_cast<int32_t>(asSym(lenOop)) : asInt30(lenOop);

            if (idx >= len) {
              pc += insSBC(ins);
              break;
            }
            localsPtr[tBase + 2] = makeInt30(idx + 1);

            if (op == OP_FOR_STEP_0) break;

            Oop kVal = makeInt30(idx);
            Oop vVal = kVal;
            if (coll != kOopNil) {
              ObjHeader* h = objFromOop(coll);
              if (isDict) {
                auto* pl   = reinterpret_cast<ObjList*>(h);
                auto* pair = reinterpret_cast<ObjList*>(objFromOop(pl->items[idx]));
                kVal = pair->items[0];
                vVal = pair->items[1];
              } else if (h->format == OBJ_LIST) {
                auto* l = reinterpret_cast<ObjList*>(h);
                vVal = (static_cast<uint32_t>(idx) < l->len) ? l->items[idx] : kOopNil;
              } else if (h->format == OBJ_STR) {
                cf->pc = pc;
                auto* s = reinterpret_cast<ObjStr*>(h);
                vVal = vm.newStr(s->chars + idx, 1);
              }
            }

            if (op == OP_FOR_STEP_1) {
              vm.stack[vm.sp++] = vVal;
            } else {
              vm.stack[vm.sp++] = kVal;
              vm.stack[vm.sp++] = vVal;
            }
            break;
          }

          case OP_TRY_PUSH: {
            if (tryCount >= kMaxTryDepth) {
              cf->pc = pc;
              vm.fail("TRY nesting overflow");
              break;
            }
            TryHandler& th = tryStack[tryCount++];
            th.callDepth   = vm.frameCount;
            th.stackTop    = vm.sp;
            th.catchPc     = pc + insSBC(ins);
            break;
          }

          case OP_TRY_POP:
            if (tryCount > 0) tryCount--;
            break;

          case OP_RET: {
            Oop retVal = vm.stack[--vm.sp];
            vm.sp = cf->stackBase;  // unwinds uncaptured locals + expr temps!
            vm.frameCount--;
            if (vm.frameCount == stopDepth) {
              return retVal;
            }
            vm.stack[vm.sp++] = retVal;
            goto load_frame;
          }

          default:
            cf->pc = pc;
            vm.fail("Unknown bytecode opcode %u", static_cast<unsigned>(op));
            break;
        }
    }
    if (vm.hasErr) {
    handle_err:
      if (!vm.errIsInterrupt && tryCount > 0) {
        TryHandler th = tryStack[--tryCount];
        vm.frameCount = th.callDepth;
        vm.sp         = th.stackTop;
        char savedMsg[160];
        memcpy(savedMsg, vm.errMsg, sizeof(savedMsg));
        vm.clearErr();
        Oop errStr    = vm.newStr(savedMsg, strlen(savedMsg));
        vm.stack[vm.sp++] = errStr;
        vm.frames[vm.frameCount - 1].pc = th.catchPc;
        goto load_frame;
      }
      if (stopDepth == 0 && vm.host.onSay) {
        TtStr trace("[TerseTalk Error] ");
        trace += vm.errMsg;
        trace += " | stack:";
        for (int fi = (int)vm.frameCount - 1; fi >= 0 && fi >= (int)vm.frameCount - 6; fi--) {
          ObjMeth* fm = vm.frames[fi].meth;
          if (!fm) continue;
          ObjCls* fc = vm.clsById(fm->onClsId);
          trace += " ";
          trace += fc ? vm.symCStr(fc->nameSym) : "?";
          trace += ">>";
          trace += vm.symCStr(fm->nameSym);
        }
        vm.host.onSay(vm.host.user, trace.c_str());
      }
      while (vm.frameCount > stopDepth) {
        vm.sp = vm.frames[vm.frameCount - 1].stackBase;
        vm.frameCount--;
      }
      return kOopNil;
    }
  }
}

Oop VM::invokeMeth(ObjMeth* meth, Oop rcvr, const Oop* args, uint8_t numArgs) {
  if (hasErr) return kOopNil;
  if (meth->isPrim) {
    return meth->prim(*this, rcvr, args, numArgs);
  }
  uint16_t savedDepth = frameCount;
  pushUsrFrameAndPrepare(*this, meth, rcvr, args, numArgs);
  if (hasErr) return kOopNil;
  return runInterpreterFrom(*this, savedDepth);
}

Oop VM::send(Oop rcvr, uint32_t selectorSym, const Oop* args, uint8_t numArgs) {
  if (hasErr) return kOopNil;
  uint16_t cid = oopClsId(rcvr);
  ObjMeth* m   = lookupMeth(cid, selectorSym);
  if (!m) {
    ObjCls* c = oopCls(rcvr);
    TtStr cn = c ? toStdString(oopFromObj(&c->hdr)) : TtStr("?");
    return fail("MessageNotUnderstood: <%s> on <%s>", symCStr(selectorSym), cn.c_str());
  }
  return invokeMeth(m, rcvr, args, numArgs);
}

static void storeAtSingleBlkParam(VM& vm, ObjFrame* hf, const BlkParam& bp, Oop val) {
  if (!bp.isTuple) {
    if (bp.vars[0].isInst) {
      setInstSlot(vm, hf->self, bp.vars[0].index, val);
    } else if (bp.vars[0].index < hf->hdr.size) {
      hf->locals[bp.vars[0].index] = val;
    }
  } else {
    if (!isObj(val) || objFromOop(val)->format != OBJ_LIST) {
      vm.fail("Block tuple param expected List, got <%s>", vm.toStdString(val).c_str());
      return;
    }
    auto* l = reinterpret_cast<ObjList*>(objFromOop(val));
    if (l->len < bp.varCount) {
      vm.fail("Block tuple param needed %u items, got %u", bp.varCount, l->len);
      return;
    }
    for (uint8_t i = 0; i < bp.varCount; i++) {
      if (bp.vars[i].isInst) {
        setInstSlot(vm, hf->self, bp.vars[i].index, l->items[i]);
      } else if (bp.vars[i].index < hf->hdr.size) {
        hf->locals[bp.vars[i].index] = l->items[i];
      }
    }
  }
}

void VM::blkStoreKV(Oop blkOop, Oop k, Oop v) {
  if (!isObj(blkOop) || objFromOop(blkOop)->format != OBJ_BLK) return;
  auto* b  = reinterpret_cast<ObjBlk*>(objFromOop(blkOop));
  auto* bm = reinterpret_cast<ObjMeth*>(objFromOop(b->blockMeth));
  auto* hf = reinterpret_cast<ObjFrame*>(objFromOop(b->homeFrame));
  if (!bm || !bm->comp || !hf) return;
  if (bm->comp->blkParamCount == 1) {
    storeAtSingleBlkParam(*this, hf, bm->comp->blkParams[0], v);
  } else if (bm->comp->blkParamCount >= 2) {
    storeAtSingleBlkParam(*this, hf, bm->comp->blkParams[0], k);
    if (!hasErr) storeAtSingleBlkParam(*this, hf, bm->comp->blkParams[1], v);
  }
}

Oop VM::evalBlk(Oop blkOop, const Oop* args, uint8_t numArgs) {
  if (hasErr) return kOopNil;
  if (!isObj(blkOop) || objFromOop(blkOop)->format != OBJ_BLK) {
    return fail("Expected Blk, got <%s>", toStdString(blkOop).c_str());
  }
  auto* b  = reinterpret_cast<ObjBlk*>(objFromOop(blkOop));
  auto* bm = reinterpret_cast<ObjMeth*>(objFromOop(b->blockMeth));
  auto* hf = reinterpret_cast<ObjFrame*>(objFromOop(b->homeFrame));
  if (!bm || !bm->comp || !hf) return fail("Invalid Blk closure");

  if (numArgs > bm->comp->blkParamCount) {
    return fail("Block takes %u params, called with %u args", bm->comp->blkParamCount, numArgs);
  }
  for (uint8_t i = 0; i < numArgs; i++) {
    storeAtSingleBlkParam(*this, hf, bm->comp->blkParams[i], args[i]);
    if (hasErr) return kOopNil;
  }

  uint16_t savedDepth = frameCount;
  pushUsrFrameAndPrepare(*this, bm, hf->self, nullptr, 0, b->homeFrame);
  if (hasErr) return kOopNil;
  return runInterpreterFrom(*this, savedDepth);
}

Oop VM::evalCode(Oop rcvr, const char* code, const Oop* args, uint8_t numArgs) {
  if (hasErr) return kOopNil;
  TempRootGuard rg(*this, rcvr);
  for (uint8_t i = 0; i < numArgs; i++) rg.push(args[i]);

  TtStr evalSel("__eval__");
  if (numArgs > 0) {
    evalSel.clear();
    for (uint8_t i = 0; i < numArgs; i++) evalSel += "eval:";
  }

  ObjCls* cls = oopCls(rcvr);
  uint32_t selSym = internSym(evalSel.c_str(), evalSel.size());
  size_t len = code ? strlen(code) : 0;

  CompiledCode* cc = compileMethod(*this, cls, selSym, code ? code : "", len);
  if (hasErr || !cc) return kOopNil;
  auto* m = reinterpret_cast<ObjMeth*>(allocObj(CLS_USR_METH, OBJ_METH, 0, sizeof(ObjMeth)));
  if (!m) {
    if (cc) freeCompiledCode(cc, heap);
    return kOopNil;
  }
  if (hasErr) return kOopNil;
  m->onClsId    = cls ? cls->clsId : static_cast<uint16_t>(CLS_TMP);
  m->isPrim     = false;
  m->ownsSource = false;
  m->nameSym    = selSym;
  m->abbrevSym  = selSym;
  m->comp       = cc;
  m->source     = nullptr;
  m->sourceLen  = 0;

  rg.push(oopFromObj(&m->hdr));
  return invokeMeth(m, rcvr, args, numArgs);
}

// ---------------------------------------------------------------------------
// VM Bootstrap & Destruction
// ---------------------------------------------------------------------------
void VM::bootstrapCore() {
  gcInhibit     = true;
  loadingWorld  = true;
  sp            = 0;
  frameCount    = 0;
  tempRootCount = 0;
  symCount      = 0;
  classCount    = 0;
  nextOid       = 101;
  interrupted   = false;

  // Pre-intern common binary & core selectors
  symAdd    = internSym("+");
  symSub    = internSym("-");
  symMul    = internSym("*");
  symDiv    = internSym("/");
  symMod    = internSym("%");
  symBitAnd = internSym("&");
  symBitOr  = internSym("|");
  symBitXor = internSym("^");
  symEq     = internSym("==");
  symNe     = internSym("!=");
  symLt     = internSym("<");
  symLe     = internSym("<=");
  symGt     = internSym(">");
  symGe     = internSym(">=");
  symValue  = internSym("value");
  symValue1 = internSym("value:");
  symValue2 = internSym("value:value:");
  symJam    = internSym("jam");
  symStr    = internSym("str");
  symEquals = internSym("equals:");

  globalsDict = newDict(128);

  // Bootstrap the parallel Class / Metaclass cycle (matching Terp.java!)
  ObjCls* cUrCls      = allocRawCls(*this, CLS_METACLS, CLS_UR_CLS,      0,          "UrCls",      false);
  ObjCls* cUr         = allocRawCls(*this, CLS_UR_CLS,  CLS_UR,          0,          "Ur",         false);
  ObjCls* cObjCls     = allocRawCls(*this, CLS_METACLS, CLS_OBJ_CLS,     CLS_UR_CLS, "ObjCls",     false);
  ObjCls* cObj        = allocRawCls(*this, CLS_OBJ_CLS, CLS_OBJ,         CLS_UR,     "Obj",        false);
  ObjCls* cClsCls     = allocRawCls(*this, CLS_METACLS, CLS_CLS_CLS,     CLS_OBJ_CLS,"ClsCls",     false);
  ObjCls* cCls        = allocRawCls(*this, CLS_CLS_CLS, CLS_CLS,         CLS_OBJ,    "Cls",        false);
  ObjCls* cMetaclsCls = allocRawCls(*this, CLS_METACLS, CLS_METACLS_CLS, CLS_OBJ_CLS,"MetaclsCls", false);
  ObjCls* cMetacls    = allocRawCls(*this, CLS_METACLS_CLS, CLS_METACLS, CLS_CLS,    "Metacls",    false);

  (void)cUr; (void)cObj; (void)cObjCls; (void)cClsCls; (void)cMetaclsCls; (void)cMetacls;
  // Patch UrCls.superCls = Cls (so all *Cls inherit Cls instance methods!)
  cUrCls->superClsId = CLS_CLS;
  if (!isObj(cCls->subsList)) cCls->subsList = newList(2);
  listAppend(cCls->subsList, cUrCls->nameStr);

  auto bootPair = [&](uint16_t clsId, uint16_t metaId, const char* name,
                      uint16_t supId, uint16_t supMetaId, bool isUsr) {
    TtStr mname(name);
    mname += "Cls";
    allocRawCls(*this, CLS_METACLS, metaId, supMetaId, mname.c_str(), false);
    allocRawCls(*this, metaId, clsId, supId, name, isUsr);
  };

  bootPair(CLS_SUPER,     CLS_SUPER_CLS,     "Super",     CLS_UR,   CLS_UR_CLS,   false);
  bootPair(CLS_UNDEFINED, CLS_UNDEFINED_CLS, "Undefined", CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_NUM,       CLS_NUM_CLS,       "Num",       CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_INT,       CLS_INT_CLS,       "Int",       CLS_NUM,  CLS_NUM_CLS,  false);
  bootPair(CLS_FLOAT,     CLS_FLOAT_CLS,     "Float",     CLS_NUM,  CLS_NUM_CLS,  false);
  bootPair(CLS_CHAR,      CLS_CHAR_CLS,      "Char",      CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_STR,       CLS_STR_CLS,       "Str",       CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_BUF,       CLS_BUF_CLS,       "Buf",       CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_BYTES,     CLS_BYTES_CLS,     "Bytes",     CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_LIST,      CLS_LIST_CLS,      "List",      CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_DICT,      CLS_DICT_CLS,      "Dict",      CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_BLK,       CLS_BLK_CLS,       "Blk",       CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_METH,      CLS_METH_CLS,      "Meth",      CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_PRIM_METH, CLS_PRIM_METH_CLS, "PrimMeth",  CLS_METH, CLS_METH_CLS, false);
  bootPair(CLS_USR_METH,  CLS_USR_METH_CLS,  "UsrMeth",   CLS_METH, CLS_METH_CLS, false);
  bootPair(CLS_FRAME,     CLS_FRAME_CLS,     "Frame",     CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_USR,       CLS_USR_CLS,       "Usr",       CLS_OBJ,  CLS_OBJ_CLS,  true);
  bootPair(CLS_TMP,       CLS_TMP_CLS,       "Tmp",       CLS_USR,  CLS_USR_CLS,  true);
  bootPair(CLS_ORPHAN,    CLS_ORPHAN_CLS,    "Orphan",    CLS_USR,  CLS_USR_CLS,  true);
  bootPair(CLS_SYS,       CLS_SYS_CLS,       "Sys",       CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_FILE,      CLS_FILE_CLS,      "File",      CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_JSON,      CLS_JSON_CLS,      "Json",      CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_HEX,       CLS_HEX_CLS,       "Hex",       CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_PEN,       CLS_PEN_CLS,       "Pen",       CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_BMP,       CLS_BMP_CLS,       "Bmp",       CLS_OBJ,  CLS_OBJ_CLS,  false);
  bootPair(CLS_WIN,       CLS_WIN_CLS,       "Win",       CLS_OBJ,  CLS_OBJ_CLS,  false);

  // Register compatibility aliases: `Vec` -> `List`, `VecCls` -> `ListCls`, `Ink` -> `Pen`, `JavMeth` -> `PrimMeth`
  dictPut(globalsDict, makeSym(internSym("vec")),     classById[CLS_LIST]);
  dictPut(globalsDict, makeSym(internSym("veccls")),  classById[CLS_LIST_CLS]);
  dictPut(globalsDict, makeSym(internSym("ink")),     classById[CLS_PEN]);
  dictPut(globalsDict, makeSym(internSym("inkcls")),  classById[CLS_PEN_CLS]);
  dictPut(globalsDict, makeSym(internSym("javmeth")), classById[CLS_PRIM_METH]);

  installCorePrimitives(*this);
  gcInhibit = false;
}

void VM::markPrimordialState() {
  for (uint16_t i = 1; i <= classCount; i++) {
    ObjCls* c = clsById(i);
    if (!c) continue;
    c->isPrimordial = 1;
    c->varsModified = 0;
    if (isObj(c->methDict)) {
      auto* md = reinterpret_cast<ObjDict*>(objFromOop(c->methDict));
      for (uint32_t j = 0; j < md->cap; j++) {
        Oop k = md->entries[j].key;
        if (k == kOopNull || k == kOopSuper) continue;
        Oop v = md->entries[j].val;
        if (isObj(v) && objFromOop(v)->format == OBJ_METH) {
          reinterpret_cast<ObjMeth*>(objFromOop(v))->isPrimordial = true;
        }
      }
    }
  }
}

bool VM::loadPreludeFromVfs(TtStr* outErr) {
  const char* candidates[4] = {
    preludePath[0] ? preludePath : nullptr,
    "/sd/tersetalk/prelude.tt",
    "/net/tersetalk/prelude.tt",
    "/flash/tersetalk/prelude.tt",
  };
  TtStr lastErr;
  for (int i = 0; i < 4; i++) {
    if (!candidates[i]) continue;
    bool got = false;
    if (host.vfsReadRaw) {
      int32_t n = host.vfsReadRaw(host.user, candidates[i], preludeStaticBuf, sizeof(preludeStaticBuf) - 1u);
      if (n > 0) {
        preludeStaticBuf[n] = '\0';
        preludeStaticLen = (uint32_t)n;
        got = true;
      }
    } else {
      TtStr content;
      if (readVfsFile(candidates[i], content) && !content.empty() &&
          content.size() < sizeof(preludeStaticBuf)) {
        memcpy(preludeStaticBuf, content.data(), content.size());
        preludeStaticBuf[content.size()] = '\0';
        preludeStaticLen = (uint32_t)content.size();
        got = true;
      }
    }
    if (got) {
      if (!loadWorldBuffer(*this, "pre0", preludeStaticBuf, preludeStaticLen, true, &lastErr)) {
        if (outErr) *outErr = lastErr;
        return false;
      }
      if (candidates[i] != preludePath) {
        strncpy(preludePath, candidates[i], sizeof(preludePath) - 1);
        preludePath[sizeof(preludePath) - 1] = '\0';
      }
      return true;
    }
  }
  if (outErr) *outErr = "Missing prelude.tt in /{sd,net,flash}/tersetalk/";
  return false;
}

bool VM::init(uint32_t arenaBytes) {
  destroy();
  clearErr();
  if (!heap.init(arenaBytes)) return false;

  bootstrapCore();
  if (hasErr) {
    loadingWorld = false;
    return false;
  }

  TtStr err;
  if (!loadPreludeFromVfs(&err)) {
    say("Prelude error: %s", err.c_str());
    loadingWorld = false;
    return false;
  }
  markPrimordialState();
  loadingWorld = false;
  return true;
}

bool VM::resetToPrelude(TtStr* outErr) {
  if (!heap.base) return false;
  clearErr();
  releaseHeapContents();
  heap.resetInPlace();

  bootstrapCore();
  if (hasErr) {
    if (outErr) *outErr = errMsg;
    loadingWorld = false;
    return false;
  }

  TtStr err;
  if (!loadPreludeFromVfs(&err)) {
    if (outErr) *outErr = err;
    loadingWorld = false;
    return false;
  }
  markPrimordialState();
  loadingWorld = false;
  return true;
}

void VM::releaseHeapContents() {
  if (heap.base) {
    // Sweep everything to release external buffers
    const uint32_t endHdrOff = heap.totalBytes - 4u;
    uint32_t off = 4u;
    while (off < endHdrOff) {
      uint32_t hdr  = *reinterpret_cast<uint32_t*>(heap.base + off);
      uint32_t span = hdr & ~7u;
      if (span == 0u) break;
      if ((hdr & 3u) == 3u) {
        auto* obj = reinterpret_cast<ObjHeader*>(heap.base + off + 4u);
        obj->gcFlags = 0;
      }
      off += span;
    }
    // Clear roots and runGC once so finalizeObj frees all external mallocs cleanly
    globalsDict = kOopNil;
    for (uint16_t i = 0; i <= classCount; i++) classById[i] = kOopNil;
    sp = 0;
    frameCount = 0;
    tempRootCount = 0;
    auto savedUiMark = host.markUiRoots;
    host.markUiRoots = nullptr;
    gcInhibit = false;
    runGC();
    host.markUiRoots = savedUiMark;
  }
  for (uint16_t i = 1; i <= symCount; i++) {
    symChars[i] = nullptr;
  }
  symCount    = 0;
  symPoolUsed = 0;
  classCount  = 0;
}

void VM::destroy() {
  releaseHeapContents();
  if (heap.base) {
    heap.destroy();
  }
}

}  // namespace tt
