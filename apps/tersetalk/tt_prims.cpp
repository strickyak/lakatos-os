#include "tt_vm.h"
#include "tt_compiler.h"
#include "tt_world.h"

#ifdef ARDUINO
#include <Arduino.h>
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctime>

namespace tt {

PrimFn findPenPrim(uint16_t clsId, bool isClassSide, const char* selector);
void   collectPenPrims(uint16_t clsId, bool isClassSide, VM& vm, TtVec<Oop>& ioKeys);

namespace {

// ---------------------------------------------------------------------------
// Argument Extraction Helpers
// ---------------------------------------------------------------------------
static const char* reqCStr(VM& vm, Oop v, const char* ctx, size_t* outLen = nullptr) {
  if (isObj(v) && objFromOop(v)->format == OBJ_STR) {
    auto* s = reinterpret_cast<ObjStr*>(objFromOop(v));
    if (outLen) *outLen = s->hdr.size;
    return s->chars;
  }
  if (isSym(v)) {
    const char* sc = vm.symCStr(asSym(v));
    if (outLen) *outLen = strlen(sc);
    return sc;
  }
  vm.fail("%s expected Str, got <%s>", ctx, vm.toStdString(v).c_str());
  return "";
}

static TtStr reqStdStr(VM& vm, Oop v, const char* ctx) {
  if (isObj(v) && objFromOop(v)->format == OBJ_STR) {
    auto* s = reinterpret_cast<ObjStr*>(objFromOop(v));
    return TtStr(s->chars, s->hdr.size);
  }
  if (isChar(v)) {
    char c = static_cast<char>(asChar(v) & 0xFFu);
    return TtStr(1, c);
  }
  if (isSym(v)) {
    return TtStr(vm.symCStr(asSym(v)));
  }
  vm.fail("%s expected Str, got <%s>", ctx, vm.toStdString(v).c_str());
  return "";
}

static int32_t reqInt(VM& vm, Oop v, const char* ctx) {
  if (isInt(v)) return asInt30(v);
  if (isFloat(v)) return static_cast<int32_t>(floorf(asFloat(v) + 0.5f));
  vm.fail("%s expected Num, got <%s>", ctx, vm.toStdString(v).c_str());
  return 0;
}

static float reqFloat(VM& vm, Oop v, const char* ctx) {
  if (isInt(v)) return static_cast<float>(asInt30(v));
  if (isFloat(v)) return asFloat(v);
  vm.fail("%s expected Num, got <%s>", ctx, vm.toStdString(v).c_str());
  return 0;
}

static ObjList* reqList(VM& vm, Oop v, const char* ctx) {
  if (isObj(v) && objFromOop(v)->format == OBJ_LIST) {
    return reinterpret_cast<ObjList*>(objFromOop(v));
  }
  vm.fail("%s expected List, got <%s>", ctx, vm.toStdString(v).c_str());
  return nullptr;
}

static ObjDict* reqDict(VM& vm, Oop v, const char* ctx) {
  if (isObj(v) && objFromOop(v)->format == OBJ_DICT) {
    return reinterpret_cast<ObjDict*>(objFromOop(v));
  }
  vm.fail("%s expected Dict, got <%s>", ctx, vm.toStdString(v).c_str());
  return nullptr;
}

// Fast seeded xorshift32 PRNG for Num rand / Num rand:
static uint32_t gRngState = 0;
static uint32_t nextRandU32() {
  uint32_t x = gRngState ? gRngState : 0x9E3779B9u;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  gRngState = x;
  return x;
}

// ---------------------------------------------------------------------------
// 1. Ur / Obj / Undefined Primitives
// ---------------------------------------------------------------------------
static Oop primCls(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return oopFromObj(&vm.oopCls(rcvr)->hdr);
}

static Oop primStr(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  if (isObj(rcvr) && objFromOop(rcvr)->format == OBJ_STR) return rcvr;
  TtStr s = vm.toStdString(rcvr);
  return vm.newStr(s.data(), s.size());
}

static Oop primRepr(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  TtStr s = vm.toReprString(rcvr);
  return vm.newStr(s.data(), s.size());
}

static Oop primTruth(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return makeBool(vm.truth(rcvr));
}

static Oop primNot(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return makeBool(!vm.truth(rcvr));
}

static Oop primNull(VM&, Oop rcvr, const Oop*, uint8_t) {
  return makeBool(isNil(rcvr));
}

static Oop primHash(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return makeInt30(static_cast<int32_t>(vm.oopHash(rcvr) & 0x1FFFFFFFu));
}

static Oop primSysHash(VM&, Oop rcvr, const Oop*, uint8_t) {
  return makeInt30(static_cast<int32_t>(rcvr & 0x1FFFFFFFu));
}

static Oop primIs(VM&, Oop rcvr, const Oop* args, uint8_t) {
  return makeBool(rcvr == args[0]);
}

static Oop primEquals(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return makeBool(vm.oopEquals(rcvr, args[0]));
}

static Oop primNe(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return makeBool(!vm.oopEquals(rcvr, args[0]));
}

static Oop primLt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return makeBool(vm.oopCompare(rcvr, args[0]) < 0);
}

static Oop primLe(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return makeBool(vm.oopCompare(rcvr, args[0]) <= 0);
}

static Oop primGt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return makeBool(vm.oopCompare(rcvr, args[0]) > 0);
}

static Oop primGe(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return makeBool(vm.oopCompare(rcvr, args[0]) >= 0);
}

static Oop primIsa(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop target = args[0];
  if (isObj(target) && objFromOop(target)->format == OBJ_STR) {
    auto* s = reinterpret_cast<ObjStr*>(objFromOop(target));
    target = vm.dictGet(vm.globalsDict, makeSym(vm.internSym(s->chars, s->hdr.size)));
  }
  if (!isObj(target) || objFromOop(target)->format != OBJ_CLS) {
    vm.fail("isa: expected Cls, got <%s>", vm.toStdString(args[0]).c_str());
  }
  auto* tc = reinterpret_cast<ObjCls*>(objFromOop(target));
  return makeBool(vm.isa(rcvr, tc->clsId));
}

static Oop primDoes(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  size_t slen = 0;
  const char* s = reqCStr(vm, args[0], "does:", &slen);
  uint32_t sym = vm.internSym(s, slen);
  bool isClsSide = isObj(rcvr) && objFromOop(rcvr)->format == OBJ_CLS;
  uint16_t cid = isClsSide ? reinterpret_cast<ObjCls*>(objFromOop(rcvr))->clsId : vm.oopClsId(rcvr);
  ObjMeth* m = nullptr;
  PrimFn pf  = nullptr;
  return makeBool(vm.resolveDispatch(cid, isClsSide, sym, m, pf));
}

static Oop primNearestInt(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return makeInt64OrFloat(static_cast<int64_t>(floorf(reqFloat(vm, rcvr, "nearestInt") + 0.5f)));
}

static Oop primMust(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  if (!vm.truth(rcvr)) {
    vm.fail("Assertion failed (must): got <%s>", vm.toStdString(rcvr).c_str());
  }
  return rcvr;
}

static Oop primMust1(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  if (!vm.truth(rcvr)) {
    Oop msg = args[0];
    if (isObj(msg) && objFromOop(msg)->format == OBJ_BLK) {
      msg = vm.evalBlk(msg, nullptr, 0);
    }
    vm.fail("Assertion failed: %s", vm.toStdString(msg).c_str());
  }
  return rcvr;
}

static Oop primCant(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  if (vm.truth(rcvr)) {
    vm.fail("Assertion failed (cant) on <%s>", vm.toStdString(rcvr).c_str());
  }
  return rcvr;
}

static Oop primCant1(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  if (vm.truth(rcvr)) {
    Oop msg = args[0];
    if (isObj(msg) && objFromOop(msg)->format == OBJ_BLK) {
      msg = vm.evalBlk(msg, nullptr, 0);
    }
    vm.fail("Assertion failed (cant): %s", vm.toStdString(msg).c_str());
  }
  return rcvr;
}

static Oop primErr(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return vm.fail("%s", vm.toStdString(rcvr).c_str());
}

static Oop primErr1(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return vm.fail("%s: %s", vm.toStdString(rcvr).c_str(), vm.toStdString(args[0]).c_str());
}

static Oop primSay(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  vm.say("#SAY# %s", vm.toStdString(rcvr).c_str());
  return rcvr;
}

static Oop primSay1(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  vm.say("#SAY# %s: %s", vm.toStdString(args[0]).c_str(), vm.toStdString(rcvr).c_str());
  return rcvr;
}

static Oop primEval(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  TtStr code = reqStdStr(vm, args[0], "eval:");
  return vm.evalCode(rcvr, code.c_str(), nullptr, 0);
}

static Oop primEval1(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  TtStr code = reqStdStr(vm, args[0], "eval:arg:");
  return vm.evalCode(rcvr, code.c_str(), &args[1], 1);
}

static Oop primEval2(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  TtStr code = reqStdStr(vm, args[0], "eval:arg:arg:");
  return vm.evalCode(rcvr, code.c_str(), &args[1], 2);
}

static Oop primSend(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  size_t slen = 0;
  const char* sel = reqCStr(vm, args[0], "send:", &slen);
  return vm.send(rcvr, vm.internSym(sel, slen), nullptr, 0);
}

static Oop primSend1(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  size_t slen = 0;
  const char* sel = reqCStr(vm, args[0], "send:arg:", &slen);
  return vm.send(rcvr, vm.internSym(sel, slen), &args[1], 1);
}

static Oop primApplyArgs(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  size_t slen = 0;
  const char* sel = reqCStr(vm, args[0], "apply:args:", &slen);
  ObjList* av = reqList(vm, args[1], "apply:args:");
  return vm.send(rcvr, vm.internSym(sel, slen), av->items, static_cast<uint8_t>(av->len));
}

static Oop primPeekVars(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  ObjCls* c = vm.oopCls(rcvr);
  Oop d = vm.newDict(c->allVarCount * 2u + 4u);
  TempRootGuard rg(vm, d);
  if (isObj(rcvr)) {
    ObjHeader* h = objFromOop(rcvr);
    if (h->format == OBJ_SLOTS) {
      auto* s = reinterpret_cast<ObjSlots*>(h);
      uint16_t n = (c->allVarCount < h->size) ? c->allVarCount : static_cast<uint16_t>(h->size);
      for (uint16_t i = 0; i < n; i++) {
        const char* vname = vm.symCStr(c->allVarSyms[i]);
        vm.dictPut(d, vm.newStr(vname), s->slots[i]);
      }
    } else if (h->format == OBJ_CLS) {
      auto* clsObj = reinterpret_cast<ObjCls*>(h);
      for (uint16_t i = 0; i < c->allVarCount; i++) {
        const char* vname = vm.symCStr(c->allVarSyms[i]);
        Oop val = vm.dictGet(clsObj->savedInstsDict, makeInt30(-1 - static_cast<int32_t>(i)));
        vm.dictPut(d, vm.newStr(vname), val);
      }
    }
  }
  return d;
}

static Oop primPokeVars(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  ObjDict* d = reqDict(vm, args[0], "pokeVars:");
  if (!isObj(rcvr)) return rcvr;
  ObjCls* c = vm.oopCls(rcvr);
  ObjHeader* h = objFromOop(rcvr);
  for (uint32_t capIdx = 0; capIdx < d->cap; capIdx++) {
    Oop k = d->entries[capIdx].key;
    if (k == kOopNull || k == kOopSuper) continue;
    Oop v = d->entries[capIdx].val;
    TtStr ks = vm.toStdString(k);
    uint32_t ksym = vm.internSym(ks.c_str(), ks.size());
    for (uint16_t i = 0; i < c->allVarCount; i++) {
      if (c->allVarSyms[i] == ksym) {
        if (h->format == OBJ_SLOTS && i < h->size) {
          reinterpret_cast<ObjSlots*>(h)->slots[i] = v;
        } else if (h->format == OBJ_CLS) {
          Oop sd = vm.ensureSavedInstsDict(reinterpret_cast<ObjCls*>(h));
          vm.dictPut(sd, makeInt30(-1 - static_cast<int32_t>(i)), v);
        }
        break;
      }
    }
  }
  return rcvr;
}

// ---------------------------------------------------------------------------
// 2. Num (Int, Float) Primitives
// ---------------------------------------------------------------------------
static Oop primNumAdd(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop b = args[0];
  if (isInt(rcvr) && isInt(b)) {
    return makeInt64OrFloat(static_cast<int64_t>(asInt30(rcvr)) + static_cast<int64_t>(asInt30(b)));
  }
  if (isNum(b)) {
    return vm.makeFloatChecked(toFloatUnchecked(rcvr) + toFloatUnchecked(b));
  }
  if (isObj(b) && objFromOop(b)->format == OBJ_LIST) {
    return vm.send(b, vm.symAdd, &rcvr, 1);
  }
  return vm.fail("Num + expected Num or List, got <%s>", vm.toStdString(b).c_str());
}

static Oop primNumSub(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop b = args[0];
  if (isInt(rcvr) && isInt(b)) {
    return makeInt64OrFloat(static_cast<int64_t>(asInt30(rcvr)) - static_cast<int64_t>(asInt30(b)));
  }
  if (isNum(b)) {
    return vm.makeFloatChecked(toFloatUnchecked(rcvr) - toFloatUnchecked(b));
  }
  return vm.fail("Num - expected Num, got <%s>", vm.toStdString(b).c_str());
}

static Oop primNumMul(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop b = args[0];
  if (isInt(rcvr) && isInt(b)) {
    return makeInt64OrFloat(static_cast<int64_t>(asInt30(rcvr)) * static_cast<int64_t>(asInt30(b)));
  }
  if (isNum(b)) {
    return vm.makeFloatChecked(toFloatUnchecked(rcvr) * toFloatUnchecked(b));
  }
  if (isObj(b) && objFromOop(b)->format == OBJ_LIST) {
    return vm.send(b, vm.symMul, &rcvr, 1);
  }
  return vm.fail("Num * expected Num or List, got <%s>", vm.toStdString(b).c_str());
}

static Oop primNumDiv(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop b = args[0];
  if (isNum(b)) {
    return vm.makeFloatChecked(toFloatUnchecked(rcvr) / toFloatUnchecked(b));
  }
  return vm.fail("Num / expected Num, got <%s>", vm.toStdString(b).c_str());
}

static Oop primNumMod(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop b = args[0];
  if (isInt(rcvr) && isInt(b)) {
    int32_t ib = asInt30(b);
    if (ib == 0) vm.fail("Modulo by zero");
    int32_t r = asInt30(rcvr) % ib;
    if (r < 0) r += (ib > 0 ? ib : -ib);
    return makeInt30(r);
  }
  float fb = reqFloat(vm, b, "Num %");
  float r  = fmodf(toFloatUnchecked(rcvr), fb);
  if (r < 0.0f) r += fb;
  return vm.makeFloatChecked(r);
}

static Oop primNumIdiv(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop b = args[0];
  if (isInt(rcvr) && isInt(b)) {
    int32_t ib = asInt30(b);
    if (ib == 0) vm.fail("Integer division by zero");
    return makeInt64OrFloat(static_cast<int64_t>(asInt30(rcvr)) / static_cast<int64_t>(ib));
  }
  float fb = reqFloat(vm, b, "idiv:");
  if (fb == 0.0f) vm.fail("Integer division by zero");
  int64_t q = static_cast<int64_t>(toFloatUnchecked(rcvr)) / static_cast<int64_t>(fb);
  return makeInt64OrFloat(q);
}

static Oop primNumImod(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop b = args[0];
  if (isInt(rcvr) && isInt(b)) {
    int32_t ib = asInt30(b);
    if (ib == 0) vm.fail("Integer modulo by zero");
    return makeInt64OrFloat(static_cast<int64_t>(asInt30(rcvr)) % static_cast<int64_t>(ib));
  }
  float fb = reqFloat(vm, b, "imod:");
  if (fb == 0.0f) vm.fail("Integer modulo by zero");
  int64_t r = static_cast<int64_t>(toFloatUnchecked(rcvr)) % static_cast<int64_t>(fb);
  return makeInt64OrFloat(r);
}

static Oop primNumPow(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  Oop b = args[0];
  if (isInt(rcvr) && isInt(b)) {
    int32_t exp = asInt30(b);
    if (exp >= 0 && exp <= 30) {
      int64_t base = asInt30(rcvr);
      int64_t acc  = 1;
      bool    ovf  = false;
      for (int32_t i = 0; i < exp; i++) {
        acc *= base;
        if (acc < kMinInt30 || acc > kMaxInt30) { ovf = true; break; }
      }
      if (!ovf) return makeInt30(static_cast<int32_t>(acc));
    }
  }
  float fb = reqFloat(vm, b, "pow:");
  return vm.makeFloatChecked(powf(toFloatUnchecked(rcvr), fb));
}

static Oop primNumBitAnd(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return makeInt64OrFloat(reqInt(vm, rcvr, "&") & reqInt(vm, args[0], "&"));
}
static Oop primNumBitOr(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return makeInt64OrFloat(reqInt(vm, rcvr, "|") | reqInt(vm, args[0], "|"));
}
static Oop primNumBitXor(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return makeInt64OrFloat(reqInt(vm, rcvr, "^") ^ reqInt(vm, args[0], "^"));
}
static Oop primNumShl(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  int32_t s = reqInt(vm, args[0], "<<");
  if (s < 0 || s >= 62) return makeInt30(0);
  return makeInt64OrFloat(static_cast<int64_t>(reqInt(vm, rcvr, "<<")) << s);
}
static Oop primNumShr(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  int32_t s = reqInt(vm, args[0], ">>");
  if (s < 0 || s >= 31) return makeInt30(reqInt(vm, rcvr, ">>") < 0 ? -1 : 0);
  return makeInt64OrFloat(reqInt(vm, rcvr, ">>") >> s);
}

static Oop primNumNeg(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  if (isInt(rcvr)) return makeInt64OrFloat(-static_cast<int64_t>(asInt30(rcvr)));
  return vm.makeFloatChecked(-asFloat(rcvr));
}
static Oop primNumAbs(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  if (isInt(rcvr)) {
    int64_t v = asInt30(rcvr);
    return makeInt64OrFloat(v < 0 ? -v : v);
  }
  return vm.makeFloatChecked(fabsf(asFloat(rcvr)));
}
static Oop primNumSqrt(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return vm.makeFloatChecked(sqrtf(toFloatUnchecked(rcvr)));
}
static Oop primNumInt(VM&, Oop rcvr, const Oop*, uint8_t) {
  if (isInt(rcvr)) return rcvr;
  return makeInt64OrFloat(static_cast<int64_t>(asFloat(rcvr)));
}
static Oop primNumFloor(VM&, Oop rcvr, const Oop*, uint8_t) {
  if (isInt(rcvr)) return rcvr;
  return makeInt64OrFloat(static_cast<int64_t>(floorf(asFloat(rcvr))));
}
static Oop primNumCeil(VM&, Oop rcvr, const Oop*, uint8_t) {
  if (isInt(rcvr)) return rcvr;
  return makeInt64OrFloat(static_cast<int64_t>(ceilf(asFloat(rcvr))));
}
static Oop primNumRound(VM&, Oop rcvr, const Oop*, uint8_t) {
  if (isInt(rcvr)) return rcvr;
  return makeInt64OrFloat(static_cast<int64_t>(floorf(asFloat(rcvr) + 0.5f)));
}
static Oop primNumFloat(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return vm.makeFloatChecked(toFloatUnchecked(rcvr));
}
static Oop primNumSelf(VM&, Oop rcvr, const Oop*, uint8_t) { return rcvr; }

static Oop primNumSin(VM& vm, Oop rcvr, const Oop*, uint8_t)   { return vm.makeFloatChecked(sinf(toFloatUnchecked(rcvr))); }
static Oop primNumCos(VM& vm, Oop rcvr, const Oop*, uint8_t)   { return vm.makeFloatChecked(cosf(toFloatUnchecked(rcvr))); }
static Oop primNumTan(VM& vm, Oop rcvr, const Oop*, uint8_t)   { return vm.makeFloatChecked(tanf(toFloatUnchecked(rcvr))); }
static Oop primNumAsin(VM& vm, Oop rcvr, const Oop*, uint8_t)  { return vm.makeFloatChecked(asinf(toFloatUnchecked(rcvr))); }
static Oop primNumAcos(VM& vm, Oop rcvr, const Oop*, uint8_t)  { return vm.makeFloatChecked(acosf(toFloatUnchecked(rcvr))); }
static Oop primNumAtan(VM& vm, Oop rcvr, const Oop*, uint8_t)  { return vm.makeFloatChecked(atanf(toFloatUnchecked(rcvr))); }
static Oop primNumAtan2(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return vm.makeFloatChecked(atan2f(toFloatUnchecked(rcvr), reqFloat(vm, args[0], "atan2:")));
}
static Oop primNumSinh(VM& vm, Oop rcvr, const Oop*, uint8_t)  { return vm.makeFloatChecked(sinhf(toFloatUnchecked(rcvr))); }
static Oop primNumCosh(VM& vm, Oop rcvr, const Oop*, uint8_t)  { return vm.makeFloatChecked(coshf(toFloatUnchecked(rcvr))); }
static Oop primNumTanh(VM& vm, Oop rcvr, const Oop*, uint8_t)  { return vm.makeFloatChecked(tanhf(toFloatUnchecked(rcvr))); }
static Oop primNumLn(VM& vm, Oop rcvr, const Oop*, uint8_t)    { return vm.makeFloatChecked(logf(toFloatUnchecked(rcvr))); }
static Oop primNumLog10(VM& vm, Oop rcvr, const Oop*, uint8_t) { return vm.makeFloatChecked(log10f(toFloatUnchecked(rcvr))); }
static Oop primNumLog2(VM& vm, Oop rcvr, const Oop*, uint8_t)  { return vm.makeFloatChecked(log2f(toFloatUnchecked(rcvr))); }
static Oop primNumExp(VM& vm, Oop rcvr, const Oop*, uint8_t)   { return vm.makeFloatChecked(expf(toFloatUnchecked(rcvr))); }


static Oop primNumChr(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  int32_t cp = reqInt(vm, rcvr, "chr");
  char c = static_cast<char>(cp & 0xFF);
  return vm.newStr(&c, 1);
}
static Oop primNumChar(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return makeChar(static_cast<uint32_t>(reqInt(vm, rcvr, "char")) & 0x1FFFFFu);
}

static Oop primNumFmt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  char buf[128];
  if (isNum(args[0])) {
    int prec = reqInt(vm, args[0], "fmt:");
    if (prec < 0) prec = 0;
    if (prec > 12) prec = 12;
    snprintf(buf, sizeof(buf), "%.*f", prec, static_cast<double>(toFloatUnchecked(rcvr)));
    return vm.newStr(buf);
  }
  const char* fmt = reqCStr(vm, args[0], "fmt:");
  // Detect whether format conversion specifier expects integer vs float
  bool wantInt = false;
  for (const char* p = fmt; *p; p++) {
    if (*p == '%' && p[1] != '%') {
      while (*++p && (*p == '-' || *p == '+' || *p == ' ' || *p == '#' || *p == '0' ||
                      tt_isdigit(*p) || *p == '.')) {}
      if (*p == 'd' || *p == 'i' || *p == 'u' || *p == 'x' || *p == 'X' || *p == 'o' || *p == 'c') {
        wantInt = true;
      }
      break;
    }
  }
  if (wantInt) {
    snprintf(buf, sizeof(buf), fmt, static_cast<int>(reqInt(vm, rcvr, "fmt:")));
  } else {
    snprintf(buf, sizeof(buf), fmt, static_cast<double>(toFloatUnchecked(rcvr)));
  }
  return vm.newStr(buf);
}

static Oop primNumRange(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  int32_t n = reqInt(vm, rcvr, "range");
  if (n <= 0) return vm.newList(0);
  if (n > 65536) vm.fail("range too large (%d)", static_cast<int>(n));
  Oop res = vm.newList(static_cast<uint32_t>(n));
  auto* l = reinterpret_cast<ObjList*>(objFromOop(res));
  for (int32_t i = 0; i < n; i++) l->items[i] = makeInt30(i);
  l->len = static_cast<uint32_t>(n);
  return res;
}


static Oop primNumClsRand(VM& vm, Oop, const Oop*, uint8_t) {
  float f = static_cast<float>(nextRandU32() >> 8) * (1.0f / 16777216.0f);
  return vm.makeFloatChecked(f);
}
static Oop primNumClsRand1(VM& vm, Oop, const Oop* args, uint8_t) {
  int32_t n = reqInt(vm, args[0], "Num rand:");
  if (n <= 0) return makeInt30(0);
  return makeInt30(static_cast<int32_t>(nextRandU32() % static_cast<uint32_t>(n)));
}
static Oop primNumClsSeed(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  gRngState = static_cast<uint32_t>(reqInt(vm, args[0], "Num seed:"));
  if (gRngState == 0) gRngState = 1u;
  return rcvr;
}

// ---------------------------------------------------------------------------
// 3. Char & CharCls Primitives
// ---------------------------------------------------------------------------
static Oop primCharClsNew(VM& vm, Oop, const Oop* args, uint8_t) {
  if (isChar(args[0])) return args[0];
  if (isNum(args[0])) return makeChar(static_cast<uint32_t>(reqInt(vm, args[0], "Char new:")));
  if (isObj(args[0]) && objFromOop(args[0])->format == OBJ_STR) {
    auto* s = reinterpret_cast<ObjStr*>(objFromOop(args[0]));
    if (s->hdr.size == 0) vm.fail("Char new: got empty Str");
    return makeChar(static_cast<unsigned char>(s->chars[0]));
  }
  return vm.fail("Char new: expected Num or Str");
}
static Oop primCharOrd(VM&, Oop rcvr, const Oop*, uint8_t) {
  return makeInt30(static_cast<int32_t>(asChar(rcvr)));
}
static Oop primCharStr(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  char c = static_cast<char>(asChar(rcvr) & 0xFFu);
  return vm.newStr(&c, 1);
}
static Oop primCharIsAlpha(VM&, Oop rcvr, const Oop*, uint8_t) {
  uint32_t cp = asChar(rcvr);
  return makeBool(cp < 128 && tt_isalpha(static_cast<char>(cp)) != 0);
}
static Oop primCharIsDigit(VM&, Oop rcvr, const Oop*, uint8_t) {
  uint32_t cp = asChar(rcvr);
  return makeBool(cp < 128 && tt_isdigit(static_cast<char>(cp)) != 0);
}
static Oop primCharIsSpace(VM&, Oop rcvr, const Oop*, uint8_t) {
  uint32_t cp = asChar(rcvr);
  return makeBool(cp < 128 && tt_isspace(static_cast<char>(cp)) != 0);
}
static Oop primCharUpper(VM&, Oop rcvr, const Oop*, uint8_t) {
  uint32_t cp = asChar(rcvr);
  return (cp < 128) ? makeChar(static_cast<uint32_t>(tt_toupper(static_cast<char>(cp)))) : rcvr;
}
static Oop primCharLower(VM&, Oop rcvr, const Oop*, uint8_t) {
  uint32_t cp = asChar(rcvr);
  return (cp < 128) ? makeChar(static_cast<uint32_t>(tt_tolower(static_cast<char>(cp)))) : rcvr;
}

// ---------------------------------------------------------------------------
// 4. Str, Buf, Bytes, Rex Primitives
// ---------------------------------------------------------------------------
static Oop primStrClsNew(VM& vm, Oop, const Oop*, uint8_t) { return vm.newStr("", 0); }

static Oop primStrLen(VM&, Oop rcvr, const Oop*, uint8_t) {
  return makeInt30(static_cast<int32_t>(objFromOop(rcvr)->size));
}

static Oop primStrAt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  int32_t len = static_cast<int32_t>(s->hdr.size);
  int32_t idx = reqInt(vm, args[0], "Str at:");
  if (idx < 0) idx += len;
  if (idx < 0 || idx >= len) vm.fail("Str index %d out of range (len %d)", idx, len);
  return vm.newStr(s->chars + idx, 1);
}

static Oop primStrCharAt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  int32_t len = static_cast<int32_t>(s->hdr.size);
  int32_t idx = reqInt(vm, args[0], "Str charAt:");
  if (idx < 0) idx += len;
  if (idx < 0 || idx >= len) vm.fail("Str index %d out of range (len %d)", idx, len);
  return makeChar(static_cast<unsigned char>(s->chars[idx]));
}






static Oop primStrCutTo(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  int32_t len = static_cast<int32_t>(s->hdr.size);
  int32_t p = reqInt(vm, args[0], "Str cut:to:");
  int32_t q = reqInt(vm, args[1], "Str cut:to:");
  if (p < 0) p += len;
  if (q < 0) q += len;
  if (p < 0) p = 0;
  if (q > len) q = len;
  if (q <= p) return vm.newStr("", 0);
  return vm.newStr(s->chars + p, static_cast<size_t>(q - p));
}

static Oop primStrCutLen(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  int32_t len = static_cast<int32_t>(s->hdr.size);
  int32_t p = reqInt(vm, args[0], "Str cut:len:");
  int32_t n = reqInt(vm, args[1], "Str cut:len:");
  if (p < 0) p += len;
  if (p < 0) p = 0;
  if (n <= 0 || p >= len) return vm.newStr("", 0);
  if (p + n > len) n = len - p;
  return vm.newStr(s->chars + p, static_cast<size_t>(n));
}

static Oop primStrAppend(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  TtStr rhs = reqStdStr(vm, args[0], "Str append:");
  TtStr out;
  out.reserve(s->hdr.size + rhs.size());
  out.append(s->chars, s->hdr.size);
  out.append(rhs);
  return vm.newStr(out.data(), out.size());
}

static Oop primStrRepeat(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  int32_t n = reqInt(vm, args[0], "Str *");
  if (n <= 0 || s->hdr.size == 0) return vm.newStr("", 0);
  TtStr out;
  out.reserve(s->hdr.size * static_cast<size_t>(n));
  for (int32_t i = 0; i < n; i++) out.append(s->chars, s->hdr.size);
  return vm.newStr(out.data(), out.size());
}

static Oop primStrSplit(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  size_t dlen = 0;
  const char* delim = reqCStr(vm, args[0], "Str split:", &dlen);
  Oop res = vm.newList(4);
  TempRootGuard rg(vm, res);

  // Re-fetch `s` after allocations or copy to TtStr first (GC safety!)
  TtStr str(s->chars, s->hdr.size);
  TtStr del(delim, dlen);

  if (del.empty()) {
    for (size_t i = 0; i < str.size(); i++) {
      vm.listAppend(res, vm.newStr(str.data() + i, 1));
    }
    return res;
  }

  // TTA splitNonEmpty on first delimiter char (or substring if multi-char):
  if (del.size() == 1) {
    char dc = del[0];
    size_t i = 0;
    while (i < str.size()) {
      while (i < str.size() && str[i] == dc) i++;
      if (i >= str.size()) break;
      size_t j = i;
      while (j < str.size() && str[j] != dc) j++;
      vm.listAppend(res, vm.newStr(str.data() + i, j - i));
      i = j;
    }
  } else {
    size_t pos = 0;
    while (pos <= str.size()) {
      size_t found = str.find(del, pos);
      size_t end = (found == TtStr::npos) ? str.size() : found;
      if (end > pos) {
        vm.listAppend(res, vm.newStr(str.data() + pos, end - pos));
      }
      if (found == TtStr::npos) break;
      pos = found + del.size();
    }
  }
  return res;
}



static Oop primStrTrim(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  size_t a = 0, b = s->hdr.size;
  while (a < b && tt_isspace(s->chars[a])) a++;
  while (b > a && tt_isspace(s->chars[b - 1])) b--;
  return vm.newStr(s->chars + a, b - a);
}

static Oop primStrLower(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  TtStr out(s->chars, s->hdr.size);
  for (char& c : out) c = tt_tolower(c);
  return vm.newStr(out.data(), out.size());
}

static Oop primStrUpper(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  TtStr out(s->chars, s->hdr.size);
  for (char& c : out) c = tt_toupper(c);
  return vm.newStr(out.data(), out.size());
}

static Oop primStrToNum(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  const char* p = s->chars;
  while (*p && tt_isspace(*p)) p++;
  if (*p == '\0') vm.fail("Str num on blank string");
  char* endi = nullptr;
  int64_t iv = tt_strtoll(p, &endi, 10);
  if (endi && endi > p) {
    const char* q = endi;
    while (*q && tt_isspace(*q)) q++;
    if (*q == '\0' && iv >= kMinInt30 && iv <= kMaxInt30) {
      return makeInt30(static_cast<int32_t>(iv));
    }
  }
  char* endf = nullptr;
  float fv = strtof(p, &endf);
  if (!endf || endf == p) vm.fail("Cannot parse Str <%s> as Num", s->chars);
  while (*endf && tt_isspace(*endf)) endf++;
  if (*endf != '\0') vm.fail("Cannot parse Str <%s> as Num", s->chars);
  return vm.makeFloatChecked(fv);
}

static Oop primStrOrd(VM&, Oop rcvr, const Oop*, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  if (s->hdr.size == 0) return makeInt30(-1);
  return makeInt30(static_cast<unsigned char>(s->chars[0]));
}

static Oop primStrChar(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  if (s->hdr.size == 0) vm.fail("Str char on empty string");
  return makeChar(static_cast<unsigned char>(s->chars[0]));
}

static Oop primStrChars(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  TtStr str(s->chars, s->hdr.size);
  Oop res = vm.newList(static_cast<uint32_t>(str.size()));
  auto* l = reinterpret_cast<ObjList*>(objFromOop(res));
  for (size_t i = 0; i < str.size(); i++) {
    l->items[i] = makeChar(static_cast<unsigned char>(str[i]));
  }
  l->len = static_cast<uint32_t>(str.size());
  return res;
}

static Oop primStrExplode(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  TtStr str(s->chars, s->hdr.size);
  Oop res = vm.newList(static_cast<uint32_t>(str.size()));
  auto* l = reinterpret_cast<ObjList*>(objFromOop(res));
  for (size_t i = 0; i < str.size(); i++) {
    l->items[i] = makeInt30(static_cast<unsigned char>(str[i]));
  }
  l->len = static_cast<uint32_t>(str.size());
  return res;
}

static Oop primStrIdx(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  TtStr sub = reqStdStr(vm, args[0], "Str idx:");
  TtStr hay(s->chars, s->hdr.size);
  size_t pos = hay.find(sub);
  return (pos == TtStr::npos) ? makeInt30(-1) : makeInt30(static_cast<int32_t>(pos));
}

static Oop primStrMatchP(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  TtStr text(s->chars, s->hdr.size);
  TtStr pat = reqStdStr(vm, args[0], "matchp:");
  return makeBool(text.find(pat) != TtStr::npos);
}

static Oop primStrMatch(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(rcvr));
  TtStr text(s->chars, s->hdr.size);
  TtStr pat = reqStdStr(vm, args[0], "match:");
  if (text.find(pat) == TtStr::npos) return kOopNil;
  Oop lst = vm.newList(1);
  vm.listAppend(lst, vm.newStr(pat.c_str(), pat.size()));
  return lst;
}

// ---------------------------------------------------------------------------
// 5. Pythonic List (aliased Vec) Primitives
// ---------------------------------------------------------------------------
static Oop primListClsNew(VM& vm, Oop, const Oop*, uint8_t) { return vm.newList(4); }
static Oop primListClsAp(VM& vm, Oop, const Oop* args, uint8_t) { return vm.newListFrom(args, 1); }

static Oop primListLen(VM&, Oop rcvr, const Oop*, uint8_t) {
  return makeInt30(static_cast<int32_t>(reinterpret_cast<ObjList*>(objFromOop(rcvr))->len));
}

static int32_t checkListIndex(VM& vm, ObjList* l, Oop idxOop, const char* ctx) {
  int32_t len = static_cast<int32_t>(l->len);
  int32_t idx = reqInt(vm, idxOop, ctx);
  if (idx < 0) idx += len;
  if (idx < 0 || idx >= len) {
    vm.fail("%s index %d out of range (len %d)", ctx, idx, len);
  }
  return idx;
}

static int32_t wrapListIndex(VM& vm, ObjList* l, Oop idxOop, const char* ctx) {
  int32_t len = static_cast<int32_t>(l->len);
  if (len == 0) vm.fail("%s on empty List", ctx);
  int32_t idx = reqInt(vm, idxOop, ctx) % len;
  if (idx < 0) idx += len;
  return idx;
}

static Oop primListAt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  return l->items[checkListIndex(vm, l, args[0], "List at:")];
}

static Oop primListAtPut(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  l->items[checkListIndex(vm, l, args[0], "List at:put:")] = args[1];
  return rcvr;
}

static Oop primListWrapAt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  return l->items[wrapListIndex(vm, l, args[0], "List wrapAt:")];
}

static Oop primListWrapAtPut(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  l->items[wrapListIndex(vm, l, args[0], "List wrapAt:put:")] = args[1];
  return rcvr;
}

static Oop primListAp(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  vm.listAppend(rcvr, args[0]);
  return rcvr;
}

static Oop primListPop(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  if (l->len == 0) vm.fail("List pop on empty List");
  return l->items[--l->len];
}

static Oop primListPopAt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  int32_t idx = checkListIndex(vm, l, args[0], "List pop:");
  Oop val = l->items[idx];
  for (uint32_t i = static_cast<uint32_t>(idx) + 1u; i < l->len; i++) {
    l->items[i - 1u] = l->items[i];
  }
  l->len--;
  return val;
}

static Oop primListInsAt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  int32_t len = static_cast<int32_t>(l->len);
  int32_t idx = reqInt(vm, args[1], "List ins:at:");
  if (idx < 0) idx += len;
  if (idx < 0) idx = 0;
  if (idx > len) idx = len;
  vm.listAppend(rcvr, kOopNil);
  l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  for (int32_t i = len; i > idx; i--) {
    l->items[i] = l->items[i - 1];
  }
  l->items[idx] = args[0];
  return rcvr;
}

static Oop primListRem(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  for (uint32_t i = 0; i < l->len; i++) {
    if (vm.oopEquals(l->items[i], args[0])) {
      for (uint32_t j = i + 1u; j < l->len; j++) l->items[j - 1u] = l->items[j];
      l->len--;
      return rcvr;
    }
  }
  return vm.fail("List rem: value <%s> not in List", vm.toStdString(args[0]).c_str());
}



static Oop primListCutTo(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  int32_t len = static_cast<int32_t>(l->len);
  int32_t p = reqInt(vm, args[0], "List cut:to:");
  int32_t q = reqInt(vm, args[1], "List cut:to:");
  if (p < 0) p += len;
  if (q < 0) q += len;
  if (p < 0) p = 0;
  if (q > len) q = len;
  if (q <= p) return vm.newList(0);
  TtVec<Oop> sub(l->items + p, l->items + q);
  return vm.newListFrom(sub.data(), static_cast<uint32_t>(sub.size()));
}

static Oop primListCutLen(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  int32_t len = static_cast<int32_t>(l->len);
  int32_t p = reqInt(vm, args[0], "List cut:len:");
  int32_t n = reqInt(vm, args[1], "List cut:len:");
  if (p < 0) p += len;
  if (p < 0) p = 0;
  if (n <= 0 || p >= len) return vm.newList(0);
  if (p + n > len) n = len - p;
  TtVec<Oop> sub(l->items + p, l->items + p + n);
  return vm.newListFrom(sub.data(), static_cast<uint32_t>(sub.size()));
}





static Oop primListClear(VM&, Oop rcvr, const Oop*, uint8_t) {
  reinterpret_cast<ObjList*>(objFromOop(rcvr))->len = 0;
  return rcvr;
}




static Oop primListSort(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  for (uint32_t i = 1; i < l->len; i++) {
    Oop key = l->items[i];
    uint32_t j = i;
    while (j > 0 && vm.oopCompare(key, l->items[j - 1]) < 0) {
      l->items[j] = l->items[j - 1];
      j--;
    }
    l->items[j] = key;
  }
  return rcvr;
}

static Oop primListCopy(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  return vm.newListFrom(l->items, l->len);
}

static Oop primListSorted(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  Oop cp = primListCopy(vm, rcvr, nullptr, 0);
  return primListSort(vm, cp, nullptr, 0);
}

static void flattenRec(VM& vm, Oop v, Oop dest, int depth) {
  if (depth > 32) return;
  if (isObj(v) && objFromOop(v)->format == OBJ_LIST) {
    auto* l = reinterpret_cast<ObjList*>(objFromOop(v));
    TtVec<Oop> copy(l->items, l->items + l->len);
    for (Oop item : copy) flattenRec(vm, item, dest, depth + 1);
  } else {
    vm.listAppend(dest, v);
  }
}

static Oop primListFlat(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  Oop dest = vm.newList(8);
  TempRootGuard rg(vm, dest);
  flattenRec(vm, rcvr, dest, 0);
  return dest;
}

static Oop primListJoinSep(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  TtStr sep = reqStdStr(vm, args[0], "List join:");
  TempRootGuard rg(vm, rcvr);
  auto* l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
  TtStr out;
  uint32_t n = l->len;
  for (uint32_t i = 0; i < n; i++) {
    if (i > 0 && !sep.empty()) out += sep;
    l = reinterpret_cast<ObjList*>(objFromOop(rcvr));
    out += vm.toStdString(l->items[i]);
  }
  return vm.newStr(out.data(), out.size());
}

// ---------------------------------------------------------------------------
// 6. Pythonic Dict Primitives
// ---------------------------------------------------------------------------
static Oop primDictClsNew(VM& vm, Oop, const Oop*, uint8_t) { return vm.newDict(8); }

static Oop primDictLen(VM&, Oop rcvr, const Oop*, uint8_t) {
  return makeInt30(static_cast<int32_t>(reinterpret_cast<ObjDict*>(objFromOop(rcvr))->len));
}

static Oop primDictAt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return vm.dictGet(rcvr, args[0]);
}

static Oop primDictAtPut(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  vm.dictPut(rcvr, args[0], args[1]);
  return rcvr;
}


static Oop primDictHas(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* d = reinterpret_cast<ObjDict*>(objFromOop(rcvr));
  if (d->len == 0) return kOopFalse;
  uint32_t h = vm.oopHash(args[0]);
  uint32_t mask = d->cap - 1u;
  uint32_t idx = h & mask;
  while (true) {
    DictEntry& e = d->entries[idx];
    if (e.key == kOopNull) return kOopFalse;
    if (e.key != kOopSuper && e.hash == h && vm.oopEquals(e.key, args[0])) return kOopTrue;
    idx = (idx + 1u) & mask;
  }
}

static Oop primDictKeys(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  TtVec<Oop> keys;
  vm.dictSortedKeys(rcvr, keys);
  return vm.newListFrom(keys.data(), static_cast<uint32_t>(keys.size()));
}

static Oop primDictVals(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  TtVec<Oop> keys;
  vm.dictSortedKeys(rcvr, keys);
  Oop res = vm.newList(static_cast<uint32_t>(keys.size()));
  TempRootGuard rg(vm, res);
  for (Oop k : keys) vm.listAppend(res, vm.dictGet(rcvr, k));
  return res;
}

static Oop primDictItems(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  TtVec<Oop> keys;
  vm.dictSortedKeys(rcvr, keys);
  Oop res = vm.newList(static_cast<uint32_t>(keys.size()));
  TempRootGuard rg(vm, res);
  for (Oop k : keys) {
    Oop pair[2] = {k, vm.dictGet(rcvr, k)};
    vm.listAppend(res, vm.newListFrom(pair, 2));
  }
  return res;
}

static Oop primDictDel(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return vm.dictDel(rcvr, args[0]);
}



static Oop primDictClear(VM&, Oop rcvr, const Oop*, uint8_t) {
  auto* d = reinterpret_cast<ObjDict*>(objFromOop(rcvr));
  for (uint32_t i = 0; i < d->cap; i++) {
    d->entries[i].key  = kOopNull;
    d->entries[i].val  = kOopNil;
    d->entries[i].hash = 0;
  }
  d->len  = 0;
  d->used = 0;
  return rcvr;
}

// ---------------------------------------------------------------------------
// 7. Blk Primitives
// ---------------------------------------------------------------------------
static Oop primBlkValue(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return vm.evalBlk(rcvr, nullptr, 0);
}
static Oop primBlkValue1(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return vm.evalBlk(rcvr, args, 1);
}
static Oop primBlkValue2(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  return vm.evalBlk(rcvr, args, 2);
}
static Oop primBlkStoreP0(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  vm.blkStoreKV(rcvr, kOopNil, args[0]);
  return rcvr;
}
static Oop primBlkStoreKV(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  vm.blkStoreKV(rcvr, args[0], args[1]);
  return rcvr;
}

// ---------------------------------------------------------------------------
// 8. Cls, Meth, Frame, Usr Reflection Primitives
// ---------------------------------------------------------------------------
static Oop primClsClsAll(VM& vm, Oop, const Oop*, uint8_t) {
  Oop d = vm.newDict(vm.classCount * 2u + 8u);
  TempRootGuard rg(vm, d);
  for (uint16_t i = 1; i <= vm.classCount; i++) {
    Oop cOop = vm.classById[i];
    if (!isObj(cOop)) continue;
    auto* c = reinterpret_cast<ObjCls*>(objFromOop(cOop));
    vm.dictPut(d, vm.newStr(vm.symCStr(c->nameSym)), cOop);
  }
  return d;
}

static Oop primClsClsAt(VM& vm, Oop, const Oop* args, uint8_t) {
  size_t slen = 0;
  const char* s = reqCStr(vm, args[0], "Cls at:", &slen);
  Oop found = vm.dictGet(vm.globalsDict, makeSym(vm.internSym(s, slen)));
  return (isObj(found) && objFromOop(found)->format == OBJ_CLS) ? found : kOopNil;
}

static Oop primClsName(VM&, Oop rcvr, const Oop*, uint8_t) {
  return reinterpret_cast<ObjCls*>(objFromOop(rcvr))->nameStr;
}

static Oop primClsSuper(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  return (c->superClsId == 0) ? kOopNil : vm.classById[c->superClsId];
}

static Oop primClsSubs(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  if (!isObj(c->subsList)) return vm.newList(0);
  Oop cp = primListCopy(vm, c->subsList, nullptr, 0);
  return primListSort(vm, cp, nullptr, 0);
}

static Oop primClsDefSub(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* sup = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  TtStr name = reqStdStr(vm, args[0], "defSub:");
  return vm.defineClass(name.c_str(), sup->clsId, sup->isUsrCls);
}

static Oop primClsVars(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  if (!isObj(c->myVarsList)) return vm.newList(0);
  return primListCopy(vm, c->myVarsList, nullptr, 0);
}

static Oop primClsDefVars(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  TtStr vs = reqStdStr(vm, args[0], "defVars:");
  vm.defineVars(c, vs.c_str(), true);
  return rcvr;
}

static Oop buildClassMethDict(VM& vm, ObjCls* c, bool isClsSide) {
  TtVec<Oop> primKeys;
  collectClassPrims(c->clsId, isClsSide, vm, primKeys);
  Oop uDict = isClsSide ? c->clsMethDict : c->instMethDict;
  uint32_t est = static_cast<uint32_t>(primKeys.size()) +
                 (isObj(uDict) ? reinterpret_cast<ObjDict*>(objFromOop(uDict))->len : 0u);
  Oop out = vm.newDict(est * 2u + 4u);
  TempRootGuard rg(vm, out);
  Oop primTag = vm.newStr("(primitive)");
  rg.push(primTag);
  for (size_t i = 0; i < primKeys.size(); i++) {
    vm.dictPut(out, vm.newStr(vm.symCStr(asSym(primKeys[i]))), primTag);
  }
  uDict = isClsSide ? c->clsMethDict : c->instMethDict;
  if (isObj(uDict)) {
    auto* md = reinterpret_cast<ObjDict*>(objFromOop(uDict));
    if (md->entries) {
      for (uint32_t i = 0; i < md->cap; i++) {
        Oop k = md->entries[i].key;
        if (k == kOopNull || k == kOopSuper) continue;
        Oop m = md->entries[i].val;
        vm.dictPut(out, isSym(k) ? vm.newStr(vm.symCStr(asSym(k))) : k, m);
      }
    }
  }
  return out;
}

static Oop primClsMeths(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return buildClassMethDict(vm, reinterpret_cast<ObjCls*>(objFromOop(rcvr)), false);
}

static Oop primClsClsMeths(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return buildClassMethDict(vm, reinterpret_cast<ObjCls*>(objFromOop(rcvr)), true);
}

static Oop primClsAt(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  size_t slen = 0;
  const char* s = reqCStr(vm, args[0], "Cls>>at:", &slen);
  Oop key = makeSym(vm.internSym(s, slen));
  Oop m = vm.dictGet(c->instMethDict, key);
  if (isObj(m)) return m;
  return vm.dictGet(c->clsMethDict, key);
}

static Oop primClsDefC(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  TtStr sel  = reqStdStr(vm, args[0], "def:c:");
  TtStr code = reqStdStr(vm, args[1], "def:c:");
  vm.addUsrMeth(c, false, sel.c_str(), "", code.data(), code.size(), false, true);
  return rcvr;
}

static Oop primClsClsDefC(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  TtStr sel  = reqStdStr(vm, args[0], "clsDef:c:");
  TtStr code = reqStdStr(vm, args[1], "clsDef:c:");
  vm.addUsrMeth(c, true, sel.c_str(), "", code.data(), code.size(), false, true);
  return rcvr;
}

static Oop primClsDefMeth4(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  TtStr sel  = reqStdStr(vm, args[0], "defMeth:a:d:c:");
  TtStr abbr = isNil(args[1]) ? "" : reqStdStr(vm, args[1], "defMeth:a:d:c:");
  TtStr code = reqStdStr(vm, args[3], "defMeth:a:d:c:");
  vm.addUsrMeth(c, false, sel.c_str(), abbr.c_str(), code.data(), code.size(), false, true);
  return rcvr;
}

static Oop primClsTrace(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  reinterpret_cast<ObjCls*>(objFromOop(rcvr))->trace = vm.truth(args[0]);
  return rcvr;
}

// Meth
static Oop primMethOnCls(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return vm.classById[reinterpret_cast<ObjMeth*>(objFromOop(rcvr))->onClsId];
}
static Oop primMethName(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return vm.newStr(vm.symCStr(reinterpret_cast<ObjMeth*>(objFromOop(rcvr))->nameSym));
}
static Oop primMethAbbrev(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  return vm.newStr(vm.symCStr(reinterpret_cast<ObjMeth*>(objFromOop(rcvr))->abbrevSym));
}
static Oop primMethDoc(VM& vm, Oop, const Oop*, uint8_t) {
  return vm.newStr("", 0);
}
static Oop primUsrMethSrc(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* m = reinterpret_cast<ObjMeth*>(objFromOop(rcvr));
  return vm.newStr(m->source ? m->source : "", m->sourceLen);
}
static Oop primMethApply(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* m = reinterpret_cast<ObjMeth*>(objFromOop(rcvr));
  ObjList* av = reqList(vm, args[2], "applyFrame:receiver:args:");
  return vm.invokeMeth(m, args[1], av->items, static_cast<uint8_t>(av->len));
}

// Frame
static Oop primFramePrev(VM&, Oop rcvr, const Oop*, uint8_t) {
  return reinterpret_cast<ObjFrame*>(objFromOop(rcvr))->prevFrame;
}
static Oop primFrameRcvr(VM&, Oop rcvr, const Oop*, uint8_t) {
  return reinterpret_cast<ObjFrame*>(objFromOop(rcvr))->self;
}
static Oop primFrameLevel(VM&, Oop rcvr, const Oop*, uint8_t) {
  return makeInt30(reinterpret_cast<ObjFrame*>(objFromOop(rcvr))->level);
}

// Usr & UsrCls
static Oop primUsrClsNew(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  return vm.newUsr(c->clsId);
}

static Oop primUsrOid(VM& vm, Oop rcvr, const Oop*, uint8_t) {
  auto* u = reinterpret_cast<ObjSlots*>(objFromOop(rcvr));
  if (u->oid == 0) u->oid = vm.nextOid++;
  ObjCls* c = vm.clsById(u->hdr.clsId);
  if (c) c->lruCache[u->oid % kUsrLruSize] = rcvr;
  return makeInt30(static_cast<int32_t>(u->oid));
}

static Oop primUsrOname(VM& vm, Oop rcvr, const Oop* args, uint8_t na) {
  auto* u = reinterpret_cast<ObjSlots*>(objFromOop(rcvr));
  if (u->onameSym != 0) return vm.newStr(vm.symCStr(u->onameSym));
  Oop oid = primUsrOid(vm, rcvr, args, na);
  return primStr(vm, oid, nullptr, 0);
}

static Oop primUsrOpath(VM& vm, Oop rcvr, const Oop* args, uint8_t na) {
  Oop nm = primUsrOname(vm, rcvr, args, na);
  TtStr s = vm.toStdString(nm) + "@" + vm.toStdString(oopFromObj(&vm.oopCls(rcvr)->hdr));
  return vm.newStr(s.data(), s.size());
}

static Oop primUsrClsFind(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  TtStr key = reqStdStr(vm, args[0], "UsrCls find:");
  // 1. Check numeric oid in LRU cache
  char* endp = nullptr;
  long oid = static_cast<long>(tt_strtoll(key.c_str(), &endp, 10));
  if (endp && *endp == '\0' && oid > 0) {
    Oop cand = c->lruCache[oid % kUsrLruSize];
    if (isObj(cand) && objFromOop(cand)->format == OBJ_SLOTS) {
      if (reinterpret_cast<ObjSlots*>(objFromOop(cand))->oid == static_cast<uint32_t>(oid)) {
        return cand;
      }
    }
    return kOopNil;
  }
  // 2. Check saved `inst` dictionary (`name` or `name_<world>`)
  uint32_t ksym = vm.internSym(key.c_str(), key.size());
  Oop saved = vm.dictGet(c->savedInstsDict, makeSym(ksym));
  if (saved == kOopNil && key.find('_') == TtStr::npos) {
    TtStr wkey = key + "_" + vm.worldName;
    ksym  = vm.internSym(wkey.c_str(), wkey.size());
    saved = vm.dictGet(c->savedInstsDict, makeSym(ksym));
  }
  if (saved == kOopNil) return kOopNil;
  if (isObj(saved) && objFromOop(saved)->format == OBJ_SLOTS) return saved;
  if (isObj(saved) && objFromOop(saved)->format == OBJ_STR) {
    auto* codeStr = reinterpret_cast<ObjStr*>(objFromOop(saved));
    TtStr code(codeStr->chars, codeStr->hdr.size);
    Oop inst = vm.newUsr(c->clsId);
    TempRootGuard rg(vm, inst);
    reinterpret_cast<ObjSlots*>(objFromOop(inst))->onameSym = ksym;
    Oop sd = vm.ensureSavedInstsDict(c);
    vm.dictPut(sd, makeSym(ksym), inst);
    vm.evalCode(inst, code.c_str());
    return inst;
  }
  return kOopNil;
}

// ---------------------------------------------------------------------------
// 9. Json & Hex Primitives
// ---------------------------------------------------------------------------
static void jsonAppendString(const TtStr& s, TtStr& out) {
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b";  break;
      case '\f': out += "\\f";  break;
      case '\n': out += "\\n";  break;
      case '\r': out += "\\r";  break;
      case '\t': out += "\\t";  break;
      default:
        if (c < 0x20) {
          char hex[8];
          snprintf(hex, sizeof(hex), "\\u%04x", c);
          out += hex;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
}

static void jsonEncodeRec(VM& vm, Oop v, TtStr& out, int depth) {
  if (depth > 32 || isNil(v)) {
    out += "null";
    return;
  }
  if (isInt(v)) {
    char buf[24];
    snprintf(buf, sizeof(buf), "%d", static_cast<int>(asInt30(v)));
    out += buf;
    return;
  }
  if (isFloat(v)) {
    float f = asFloat(v);
    if (isnan(f) || isinf(f)) { out += "null"; return; }
    char buf[48];
    snprintf(buf, sizeof(buf), "%.7g", static_cast<double>(f));
    out += buf;
    return;
  }
  if (isObj(v)) {
    ObjHeader* h = objFromOop(v);
    if (h->format == OBJ_LIST) {
      auto* l = reinterpret_cast<ObjList*>(h);
      out.push_back('[');
      for (uint32_t i = 0; i < l->len; i++) {
        if (i > 0) out.push_back(',');
        jsonEncodeRec(vm, l->items[i], out, depth + 1);
      }
      out.push_back(']');
      return;
    }
    if (h->format == OBJ_DICT) {
      TtVec<Oop> keys;
      vm.dictSortedKeys(v, keys);
      out.push_back('{');
      for (size_t i = 0; i < keys.size(); i++) {
        if (i > 0) out.push_back(',');
        jsonAppendString(vm.toStdString(keys[i]), out);
        out.push_back(':');
        jsonEncodeRec(vm, vm.dictGet(v, keys[i]), out, depth + 1);
      }
      out.push_back('}');
      return;
    }
  }
  jsonAppendString(vm.toStdString(v), out);
}

struct JsonParser {
  VM&         vm;
  const char* s;
  size_t      len;
  size_t      p = 0;

  void skipWs() {
    while (p < len && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) p++;
  }

  Oop parseVal() {
    skipWs();
    if (p >= len) vm.fail("JSON unexpected EOF");
    char c = s[p];
    if (c == 'n' && p + 4 <= len && memcmp(s + p, "null", 4) == 0)  { p += 4; return kOopNil; }
    if (c == 't' && p + 4 <= len && memcmp(s + p, "true", 4) == 0)  { p += 4; return kOopTrue; }
    if (c == 'f' && p + 5 <= len && memcmp(s + p, "false", 5) == 0) { p += 5; return kOopFalse; }
    if (c == '"') return parseStr();
    if (c == '[') return parseArr();
    if (c == '{') return parseObj();
    if (c == '-' || tt_isdigit(c)) return parseNum();
    return vm.fail("JSON syntax error at offset %u", static_cast<unsigned>(p));
  }

  Oop parseStr() {
    p++;  // skip '"'
    TtStr out;
    while (p < len && s[p] != '"') {
      if (s[p] == '\\' && p + 1 < len) {
        char e = s[p + 1];
        p += 2;
        switch (e) {
          case '"':  out.push_back('"');  break;
          case '\\': out.push_back('\\'); break;
          case '/':  out.push_back('/');  break;
          case 'b':  out.push_back('\b'); break;
          case 'f':  out.push_back('\f'); break;
          case 'n':  out.push_back('\n'); break;
          case 'r':  out.push_back('\r'); break;
          case 't':  out.push_back('\t'); break;
          case 'u':
            if (p + 4 <= len) {
              char hx[5] = {s[p], s[p+1], s[p+2], s[p+3], 0};
              unsigned cp = static_cast<unsigned>(tt_strtoul(hx, nullptr, 16));
              out.push_back(static_cast<char>(cp & 0xFFu));
              p += 4;
            }
            break;
          default: out.push_back(e); break;
        }
      } else {
        out.push_back(s[p++]);
      }
    }
    if (p >= len || s[p] != '"') vm.fail("JSON unterminated string");
    p++;
    return vm.newStr(out.data(), out.size());
  }

  Oop parseNum() {
    size_t start = p;
    bool isFlt = false;
    if (s[p] == '-') p++;
    while (p < len && tt_isdigit(s[p])) p++;
    if (p < len && s[p] == '.') {
      isFlt = true;
      p++;
      while (p < len && tt_isdigit(s[p])) p++;
    }
    if (p < len && (s[p] == 'e' || s[p] == 'E')) {
      isFlt = true;
      p++;
      if (p < len && (s[p] == '+' || s[p] == '-')) p++;
      while (p < len && tt_isdigit(s[p])) p++;
    }
    TtStr numStr(s + start, p - start);
    if (!isFlt) {
      int64_t iv = tt_strtoll(numStr.c_str(), nullptr, 10);
      if (iv >= kMinInt30 && iv <= kMaxInt30) return makeInt30(static_cast<int32_t>(iv));
    }
    return vm.makeFloatChecked(strtof(numStr.c_str(), nullptr));
  }

  Oop parseArr() {
    p++;  // skip '['
    Oop arr = vm.newList(4);
    TempRootGuard rg(vm, arr);
    skipWs();
    if (p < len && s[p] == ']') { p++; return arr; }
    while (true) {
      Oop item = parseVal();
      vm.listAppend(arr, item);
      skipWs();
      if (p < len && s[p] == ',') { p++; continue; }
      if (p < len && s[p] == ']') { p++; break; }
      vm.fail("JSON expected ',' or ']'");
    }
    return arr;
  }

  Oop parseObj() {
    p++;  // skip '{'
    Oop d = vm.newDict(8);
    TempRootGuard rg(vm, d);
    skipWs();
    if (p < len && s[p] == '}') { p++; return d; }
    while (true) {
      skipWs();
      if (p >= len || s[p] != '"') vm.fail("JSON expected string key");
      Oop k = parseStr();
      rg.push(k);
      skipWs();
      if (p >= len || s[p] != ':') vm.fail("JSON expected ':'");
      p++;
      Oop v = parseVal();
      vm.dictPut(d, k, v);
      skipWs();
      if (p < len && s[p] == ',') { p++; continue; }
      if (p < len && s[p] == '}') { p++; break; }
      vm.fail("JSON expected ',' or '}'");
    }
    return d;
  }
};

static Oop primJsonEn(VM& vm, Oop, const Oop* args, uint8_t) {
  TtStr out;
  jsonEncodeRec(vm, args[0], out, 0);
  return vm.newStr(out.data(), out.size());
}
static Oop primJsonDe(VM& vm, Oop, const Oop* args, uint8_t) {
  TtStr src = reqStdStr(vm, args[0], "Json de:");
  JsonParser jp{vm, src.data(), src.size(), 0};
  return jp.parseVal();
}

// ---------------------------------------------------------------------------
// 10. Sys & File Primitives
// ---------------------------------------------------------------------------
static Oop primSysMillis(VM& vm, Oop, const Oop*, uint8_t) {
  return makeInt64OrFloat(vm.nowMillis());
}
static Oop primSysSecs(VM& vm, Oop, const Oop*, uint8_t) {
  return vm.makeFloatChecked(static_cast<float>(vm.nowMillis()) * 0.001f);
}
static Oop primSysSleep(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  float secs = reqFloat(vm, args[0], "Sys sleep:");
  if (secs > 0.0f && vm.host.millisFn) {
    uint32_t ms = static_cast<uint32_t>(secs * 1000.0f);
    uint32_t t0 = vm.nowMillis();
    while ((vm.nowMillis() - t0) < ms) {
      if (vm.host.pollInterrupt && vm.host.pollInterrupt(vm.host.user)) break;
    }
  }
  return rcvr;
}
static Oop primSysSaid(VM& vm, Oop, const Oop*, uint8_t) {
  Oop res = vm.newList(static_cast<uint32_t>(vm.logCount));
  TempRootGuard rg(vm, res);
  for (size_t i = 0; i < vm.logCount; i++) {
    size_t idx = (vm.logWriteIdx + kLogRingSize - 1u - i) % kLogRingSize;
    vm.listAppend(res, vm.newStr(vm.logRing[idx], strlen(vm.logRing[idx])));
  }
  return res;
}
static Oop primSysFind(VM& vm, Oop, const Oop* args, uint8_t) {
  TtStr path = reqStdStr(vm, args[0], "Sys find:");
  size_t atPos = path.find('@');
  if (atPos == TtStr::npos) return kOopNil;
  TtStr idPart  = path.substr(0, atPos);
  TtStr clsPart = path.substr(atPos + 1);
  Oop clsOop = vm.dictGet(vm.globalsDict, makeSym(vm.internSym(clsPart.c_str(), clsPart.size())));
  if (!isObj(clsOop) || objFromOop(clsOop)->format != OBJ_CLS) return kOopNil;
  if (idPart.empty()) return clsOop;
  Oop idStr = vm.newStr(idPart.data(), idPart.size());
  TempRootGuard rg(vm, idStr);
  return primUsrClsFind(vm, clsOop, &idStr, 1);
}
static Oop primSysWorldName(VM& vm, Oop, const Oop*, uint8_t) {
  return vm.newStr(vm.worldName, strlen(vm.worldName));
}
static Oop primSysWorldFile(VM& vm, Oop, const Oop*, uint8_t) {
  return vm.newStr(vm.worldPath, strlen(vm.worldPath));
}
static Oop primSysGc(VM& vm, Oop, const Oop*, uint8_t) {
  vm.runGC();
  return makeInt64OrFloat(static_cast<int64_t>(vm.heap.totalBytes - vm.heap.usedBytes));
}
static Oop primSysFreeMem(VM& vm, Oop, const Oop*, uint8_t) {
  return makeInt64OrFloat(static_cast<int64_t>(vm.heap.totalBytes - vm.heap.usedBytes));
}
static Oop primSysUsedMem(VM& vm, Oop, const Oop*, uint8_t) {
  return makeInt64OrFloat(static_cast<int64_t>(vm.heap.usedBytes));
}
static Oop primSysFail(VM& vm, Oop, const Oop*, uint8_t) {
  return vm.fail("Sys fail");
}
static Oop primSysFail1(VM& vm, Oop, const Oop* args, uint8_t) {
  return vm.fail("%s", vm.toStdString(args[0]).c_str());
}
static Oop primClsIsPrimordial(VM&, Oop rcvr, const Oop*, uint8_t) {
  auto* c = reinterpret_cast<ObjCls*>(objFromOop(rcvr));
  return makeBool(c->isPrimordial != 0);
}
static Oop primMethIsPrimordial(VM&, Oop rcvr, const Oop*, uint8_t) {
  auto* m = reinterpret_cast<ObjMeth*>(objFromOop(rcvr));
  return makeBool(m->isPrimordial != 0);
}

static TtStr normalizeFilePath(VM& vm, const TtStr& p) {
  if (p.empty()) return vm.host.vfsRead ? "/sd" : ".";
  if (p[0] == '/' || p[0] == '.') return p;
  if (vm.host.vfsRead) return TtStr("/sd/") + p;
  return p;
}

static Oop listDirHelper(VM& vm, const TtStr& rawDir) {
  TtStr dir = normalizeFilePath(vm, rawDir);
  TtVec<VfsFileInfo> entries;
  vm.listVfsFiles(dir.c_str(), entries);
  for (size_t i = 1; i < entries.size(); i++) {
    VfsFileInfo key = entries[i];
    size_t j = i;
    while (j > 0 && strcmp(key.name, entries[j - 1].name) < 0) {
      entries[j] = entries[j - 1];
      j--;
    }
    entries[j] = key;
  }
  Oop res = vm.newList(static_cast<uint32_t>(entries.size()));
  TempRootGuard rg(vm, res);
  for (size_t i = 0; i < entries.size(); i++) {
    Oop ns = vm.newStr(entries[i].name, strlen(entries[i].name));
    TempRootGuard rg2(vm, ns);
    Oop tup[3] = {ns, makeInt30(0), makeInt64OrFloat(entries[i].size)};
    vm.listAppend(res, vm.newListFrom(tup, 3));
  }
  return res;
}

static Oop primFileDir(VM& vm, Oop, const Oop*, uint8_t) {
  return listDirHelper(vm, "");
}
static Oop primFileDir1(VM& vm, Oop, const Oop* args, uint8_t) {
  return listDirHelper(vm, reqStdStr(vm, args[0], "File dir:"));
}
static Oop primFileExists(VM& vm, Oop, const Oop* args, uint8_t) {
  TtStr p = normalizeFilePath(vm, reqStdStr(vm, args[0], "File exists:"));
  TtStr tmp;
  return makeBool(vm.readVfsFile(p.c_str(), tmp));
}
static Oop primFileRead(VM& vm, Oop, const Oop* args, uint8_t) {
  TtStr p = normalizeFilePath(vm, reqStdStr(vm, args[0], "File read:"));
  TtStr content;
  if (!vm.readVfsFile(p.c_str(), content)) {
    vm.fail("File read: cannot open <%s>", p.c_str());
  }
  // Normalize \r\n -> \n
  TtStr norm;
  norm.reserve(content.size());
  for (size_t i = 0; i < content.size(); i++) {
    if (content[i] == '\r' && i + 1 < content.size() && content[i + 1] == '\n') continue;
    norm.push_back(content[i]);
  }
  return vm.newStr(norm.data(), norm.size());
}
static Oop primFileWrite(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  TtStr p = normalizeFilePath(vm, reqStdStr(vm, args[0], "File write:value:"));
  if (p.rfind("/flash/", 0) == 0 || p == "/flash") {
    vm.fail("File write: /flash is immutable; write to /sd instead");
  }
  TtStr data = vm.toStdString(args[1]);
  if (!vm.writeVfsFile(p.c_str(), data.data(), data.size(), false)) {
    vm.fail("File write: failed writing <%s>", p.c_str());
  }
  return rcvr;
}
static Oop primFileAppend(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  TtStr p = normalizeFilePath(vm, reqStdStr(vm, args[0], "File append:value:"));
  if (p.rfind("/flash/", 0) == 0 || p == "/flash") {
    vm.fail("File append: /flash is immutable; write to /sd instead");
  }
  TtStr data = vm.toStdString(args[1]);
  if (!vm.writeVfsFile(p.c_str(), data.data(), data.size(), true)) {
    vm.fail("File append: failed appending <%s>", p.c_str());
  }
  return rcvr;
}
static Oop primFileDelete(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  TtStr p = normalizeFilePath(vm, reqStdStr(vm, args[0], "File delete:"));
  if (p.rfind("/flash/", 0) == 0 || p == "/flash") {
    vm.fail("File delete: /flash is immutable");
  }
  vm.deleteVfsFile(p.c_str());
  return rcvr;
}
static Oop primFileLoad(VM& vm, Oop rcvr, const Oop* args, uint8_t) {
  TtStr p = normalizeFilePath(vm, reqStdStr(vm, args[0], "File load:"));
  TtStr err;
  if (!loadWorldFile(vm, vm.worldName, p.c_str(), &err)) {
    vm.fail("File load <%s>: %s", p.c_str(), err.c_str());
  }
  return rcvr;
}
static Oop primFileRun(VM& vm, Oop, const Oop* args, uint8_t) {
  Oop srcStr = primFileRead(vm, kOopNil, args, 1);
  TempRootGuard rg(vm, srcStr);
  auto* s = reinterpret_cast<ObjStr*>(objFromOop(srcStr));
  TtStr code(s->chars, s->hdr.size);
  Oop tmp = vm.newUsr(CLS_TMP);
  rg.push(tmp);
  return vm.evalCode(tmp, code.c_str());
}

}  // namespace

// ---------------------------------------------------------------------------
// Static .rodata Table of Built-in Core Primitives (Zero Boot Heap Cost)
// ---------------------------------------------------------------------------
static const PrimEntry kCorePrims[] = {
  // 1. Ur & Obj
  {CLS_UR,  0, 0, "cls",          primCls},
  {CLS_UR,  0, 0, "str",          primStr},
  {CLS_UR,  0, 0, "repr",         primRepr},
  {CLS_UR,  0, 0, "truth",        primTruth},
  {CLS_UR,  0, 0, "hash",         primHash},
  {CLS_UR,  0, 0, "equals:",      primEquals},
  {CLS_UR,  0, 0, "does:",        primDoes},
  {CLS_UR,  0, 0, "respondsTo:",  primDoes},
  {CLS_UR,  0, 0, "peekVars",     primPeekVars},
  {CLS_UR,  0, 0, "pokeVars:",    primPokeVars},

  {CLS_OBJ, 0, 0, "is:",          primIs},
  {CLS_OBJ, 0, 0, "null",         primNull},
  {CLS_OBJ, 0, 0, "isa:",         primIsa},
  {CLS_OBJ, 0, 0, "sysHash",      primSysHash},
  {CLS_OBJ, 0, 0, "not",          primNot},
  {CLS_OBJ, 0, 0, "==",           primEquals},
  {CLS_OBJ, 0, 0, "eq:",          primEquals},
  {CLS_OBJ, 0, 0, "!=",           primNe},
  {CLS_OBJ, 0, 0, "ne:",          primNe},
  {CLS_OBJ, 0, 0, "<",            primLt},
  {CLS_OBJ, 0, 0, "lt:",          primLt},
  {CLS_OBJ, 0, 0, "<=",           primLe},
  {CLS_OBJ, 0, 0, "le:",          primLe},
  {CLS_OBJ, 0, 0, ">",            primGt},
  {CLS_OBJ, 0, 0, "gt:",          primGt},
  {CLS_OBJ, 0, 0, ">=",           primGe},
  {CLS_OBJ, 0, 0, "ge:",          primGe},
  {CLS_OBJ, 0, 0, "nearestInt",   primNearestInt},
  {CLS_OBJ, 0, 0, "must",         primMust},
  {CLS_OBJ, 0, 0, "must:",        primMust1},
  {CLS_OBJ, 0, 0, "cant",         primCant},
  {CLS_OBJ, 0, 0, "cant:",        primCant1},
  {CLS_OBJ, 0, 0, "err",          primErr},
  {CLS_OBJ, 0, 0, "err:",         primErr1},
  {CLS_OBJ, 0, 0, "say",          primSay},
  {CLS_OBJ, 0, 0, "say:",         primSay1},
  {CLS_OBJ, 0, 0, "eval:",        primEval},
  {CLS_OBJ, 0, 0, "eval:arg:",    primEval1},
  {CLS_OBJ, 0, 0, "eval:arg:arg:",primEval2},
  {CLS_OBJ, 0, 0, "send:",        primSend},
  {CLS_OBJ, 0, 0, "send:arg:",    primSend1},
  {CLS_OBJ, 0, 0, "apply:args:",  primApplyArgs},
  {CLS_OBJ, 0, 0, "send:args:",   primApplyArgs},

  // 2. Num (instance & class-side)
  {CLS_NUM, 0, 0, "+",            primNumAdd},
  {CLS_NUM, 0, 0, "-",            primNumSub},
  {CLS_NUM, 0, 0, "*",            primNumMul},
  {CLS_NUM, 0, 0, "/",            primNumDiv},
  {CLS_NUM, 0, 0, "%",            primNumMod},
  {CLS_NUM, 0, 0, "idiv:",        primNumIdiv},
  {CLS_NUM, 0, 0, "imod:",        primNumImod},
  {CLS_NUM, 0, 0, "pow:",         primNumPow},
  {CLS_NUM, 0, 0, "&",            primNumBitAnd},
  {CLS_NUM, 0, 0, "|",            primNumBitOr},
  {CLS_NUM, 0, 0, "^",            primNumBitXor},
  {CLS_NUM, 0, 0, "<<",           primNumShl},
  {CLS_NUM, 0, 0, "shl:",         primNumShl},
  {CLS_NUM, 0, 0, ">>",           primNumShr},
  {CLS_NUM, 0, 0, "shr:",         primNumShr},
  {CLS_NUM, 0, 0, "neg",          primNumNeg},
  {CLS_NUM, 0, 0, "abs",          primNumAbs},
  {CLS_NUM, 0, 0, "sqrt",         primNumSqrt},
  {CLS_NUM, 0, 0, "int",          primNumInt},
  {CLS_NUM, 0, 0, "trunc",        primNumInt},
  {CLS_NUM, 0, 0, "floor",        primNumFloor},
  {CLS_NUM, 0, 0, "ceil",         primNumCeil},
  {CLS_NUM, 0, 0, "round",        primNumRound},
  {CLS_NUM, 0, 0, "float",        primNumFloat},
  {CLS_NUM, 0, 0, "num",          primNumSelf},
  {CLS_NUM, 0, 0, "sin",          primNumSin},
  {CLS_NUM, 0, 0, "cos",          primNumCos},
  {CLS_NUM, 0, 0, "tan",          primNumTan},
  {CLS_NUM, 0, 0, "asin",         primNumAsin},
  {CLS_NUM, 0, 0, "acos",         primNumAcos},
  {CLS_NUM, 0, 0, "atan",         primNumAtan},
  {CLS_NUM, 0, 0, "atan2:",       primNumAtan2},
  {CLS_NUM, 0, 0, "sinh",         primNumSinh},
  {CLS_NUM, 0, 0, "cosh",         primNumCosh},
  {CLS_NUM, 0, 0, "tanh",         primNumTanh},
  {CLS_NUM, 0, 0, "ln",           primNumLn},
  {CLS_NUM, 0, 0, "log",          primNumLn},
  {CLS_NUM, 0, 0, "log10",        primNumLog10},
  {CLS_NUM, 0, 0, "log2",         primNumLog2},
  {CLS_NUM, 0, 0, "exp",          primNumExp},
  {CLS_NUM, 0, 0, "chr",          primNumChr},
  {CLS_NUM, 0, 0, "char",         primNumChar},
  {CLS_NUM, 0, 0, "fmt:",         primNumFmt},
  {CLS_NUM, 0, 0, "range",        primNumRange},
  {CLS_NUM, 1, 0, "rand",         primNumClsRand},
  {CLS_NUM, 1, 0, "rand:",        primNumClsRand1},
  {CLS_NUM, 1, 0, "seed:",        primNumClsSeed},

  // 3. Char
  {CLS_CHAR, 1, 0, "new:",        primCharClsNew},
  {CLS_CHAR, 0, 0, "ord",         primCharOrd},
  {CLS_CHAR, 0, 0, "int",         primCharOrd},
  {CLS_CHAR, 0, 0, "chr",         primCharStr},
  {CLS_CHAR, 0, 0, "isAlpha",     primCharIsAlpha},
  {CLS_CHAR, 0, 0, "isDigit",     primCharIsDigit},
  {CLS_CHAR, 0, 0, "isSpace",     primCharIsSpace},
  {CLS_CHAR, 0, 0, "upper",       primCharUpper},
  {CLS_CHAR, 0, 0, "upp",         primCharUpper},
  {CLS_CHAR, 0, 0, "lower",       primCharLower},
  {CLS_CHAR, 0, 0, "low",         primCharLower},

  // 4. Str
  {CLS_STR, 1, 0, "new",          primStrClsNew},
  {CLS_STR, 0, 0, "length",       primStrLen},
  {CLS_STR, 0, 0, "len",          primStrLen},
  {CLS_STR, 0, 0, "at:",          primStrAt},
  {CLS_STR, 0, 0, "charAt:",      primStrCharAt},
  {CLS_STR, 0, 0, "cut:to:",      primStrCutTo},
  {CLS_STR, 0, 0, "sub:to:",      primStrCutTo},
  {CLS_STR, 0, 0, "slice:to:",    primStrCutTo},
  {CLS_STR, 0, 0, "cut:len:",     primStrCutLen},
  {CLS_STR, 0, 0, "sub:len:",     primStrCutLen},
  {CLS_STR, 0, 0, "append:",      primStrAppend},
  {CLS_STR, 0, 0, "ap:",          primStrAppend},
  {CLS_STR, 0, 0, "+",            primStrAppend},
  {CLS_STR, 0, 0, "*",            primStrRepeat},
  {CLS_STR, 0, 0, "split:",       primStrSplit},
  {CLS_STR, 0, 0, "trimWhite",    primStrTrim},
  {CLS_STR, 0, 0, "trimw",        primStrTrim},
  {CLS_STR, 0, 0, "trim",         primStrTrim},
  {CLS_STR, 0, 0, "strip",        primStrTrim},
  {CLS_STR, 0, 0, "lower",        primStrLower},
  {CLS_STR, 0, 0, "low",          primStrLower},
  {CLS_STR, 0, 0, "upper",        primStrUpper},
  {CLS_STR, 0, 0, "upp",          primStrUpper},
  {CLS_STR, 0, 0, "toNumber",     primStrToNum},
  {CLS_STR, 0, 0, "num",          primStrToNum},
  {CLS_STR, 0, 0, "ord",          primStrOrd},
  {CLS_STR, 0, 0, "char",         primStrChar},
  {CLS_STR, 0, 0, "chars",        primStrChars},
  {CLS_STR, 0, 0, "explode",      primStrExplode},
  {CLS_STR, 0, 0, "idx:",         primStrIdx},
  {CLS_STR, 0, 0, "find:",        primStrIdx},
  {CLS_STR, 0, 0, "matchp:",      primStrMatchP},
  {CLS_STR, 0, 0, "match:",       primStrMatch},

  // 5. List
  {CLS_LIST, 1, 0, "new",         primListClsNew},
  {CLS_LIST, 1, 0, "append:",     primListClsAp},
  {CLS_LIST, 1, 0, "ap:",         primListClsAp},
  {CLS_LIST, 0, 0, "len",         primListLen},
  {CLS_LIST, 0, 0, "length",      primListLen},
  {CLS_LIST, 0, 0, "at:",         primListAt},
  {CLS_LIST, 0, 0, "at:put:",     primListAtPut},
  {CLS_LIST, 0, 0, "at:p:",       primListAtPut},
  {CLS_LIST, 0, 0, "wrapAt:",     primListWrapAt},
  {CLS_LIST, 0, 0, "wrapAt:put:", primListWrapAtPut},
  {CLS_LIST, 0, 0, "wrapAt:p:",   primListWrapAtPut},
  {CLS_LIST, 0, 0, "append:",     primListAp},
  {CLS_LIST, 0, 0, "ap:",         primListAp},
  {CLS_LIST, 0, 0, "push:",       primListAp},
  {CLS_LIST, 0, 0, "pop",         primListPop},
  {CLS_LIST, 0, 0, "pop:",        primListPopAt},
  {CLS_LIST, 0, 0, "ins:at:",     primListInsAt},
  {CLS_LIST, 0, 0, "insert:at:",  primListInsAt},
  {CLS_LIST, 0, 0, "rem:",        primListRem},
  {CLS_LIST, 0, 0, "remove:",     primListRem},
  {CLS_LIST, 0, 0, "cut:to:",     primListCutTo},
  {CLS_LIST, 0, 0, "slice:to:",   primListCutTo},
  {CLS_LIST, 0, 0, "cut:len:",    primListCutLen},
  {CLS_LIST, 0, 0, "clear",       primListClear},
  {CLS_LIST, 0, 0, "sort",        primListSort},
  {CLS_LIST, 0, 0, "sorted",      primListSorted},
  {CLS_LIST, 0, 0, "flat",        primListFlat},
  {CLS_LIST, 0, 0, "join:",       primListJoinSep},

  // 6. Dict
  {CLS_DICT, 1, 0, "new",         primDictClsNew},
  {CLS_DICT, 0, 0, "len",         primDictLen},
  {CLS_DICT, 0, 0, "length",      primDictLen},
  {CLS_DICT, 0, 0, "at:",         primDictAt},
  {CLS_DICT, 0, 0, "at:put:",     primDictAtPut},
  {CLS_DICT, 0, 0, "at:p:",       primDictAtPut},
  {CLS_DICT, 0, 0, "has:",        primDictHas},
  {CLS_DICT, 0, 0, "keys",        primDictKeys},
  {CLS_DICT, 0, 0, "dir",         primDictKeys},
  {CLS_DICT, 0, 0, "vals",        primDictVals},
  {CLS_DICT, 0, 0, "values",      primDictVals},
  {CLS_DICT, 0, 0, "items",       primDictItems},
  {CLS_DICT, 0, 0, "pairs",       primDictItems},
  {CLS_DICT, 0, 0, "del:",        primDictDel},
  {CLS_DICT, 0, 0, "pop:",        primDictDel},
  {CLS_DICT, 0, 0, "clear",       primDictClear},

  // 7. Blk
  {CLS_BLK,  0, 0, "value",              primBlkValue},
  {CLS_BLK,  0, 0, "value:",             primBlkValue1},
  {CLS_BLK,  0, 0, "value:value:",       primBlkValue2},
  {CLS_BLK,  0, 0, "storeAtParam0:",     primBlkStoreP0},
  {CLS_BLK,  0, 0, "storeAtParam:value:",primBlkStoreKV},

  // 8. Cls, Meth, Frame, Usr
  {CLS_CLS,  1, 0, "all",         primClsClsAll},
  {CLS_CLS,  1, 0, "at:",         primClsClsAt},
  {CLS_CLS,  0, 0, "name",        primClsName},
  {CLS_CLS,  0, 0, "superCls",    primClsSuper},
  {CLS_CLS,  0, 0, "sup",         primClsSuper},
  {CLS_CLS,  0, 0, "subs",        primClsSubs},
  {CLS_CLS,  0, 0, "defSub:",     primClsDefSub},
  {CLS_CLS,  0, 0, "vars",        primClsVars},
  {CLS_CLS,  0, 0, "defVars:",    primClsDefVars},
  {CLS_CLS,  0, 0, "vars:",       primClsDefVars},
  {CLS_CLS,  0, 0, "meths",       primClsMeths},
  {CLS_CLS,  0, 0, "allMeths",    primClsMeths},
  {CLS_CLS,  0, 0, "clsMeths",    primClsClsMeths},
  {CLS_CLS,  0, 0, "at:",         primClsAt},
  {CLS_CLS,  0, 0, "def:c:",      primClsDefC},
  {CLS_CLS,  0, 0, "clsDef:c:",   primClsClsDefC},
  {CLS_CLS,  0, 0, "defineMethod:abbrev:doc:code:", primClsDefMeth4},
  {CLS_CLS,  0, 0, "defMeth:a:d:c:", primClsDefMeth4},
  {CLS_CLS,  0, 0, "trace:",      primClsTrace},
  {CLS_CLS,  0, 0, "isPrimordial",primClsIsPrimordial},

  {CLS_METH,     0, 0, "onCls",                     primMethOnCls},
  {CLS_METH,     0, 0, "name",                      primMethName},
  {CLS_METH,     0, 0, "abbrev",                    primMethAbbrev},
  {CLS_METH,     0, 0, "doc",                       primMethDoc},
  {CLS_METH,     0, 0, "isPrimordial",              primMethIsPrimordial},
  {CLS_METH,     0, 0, "applyFrame:receiver:args:", primMethApply},
  {CLS_USR_METH, 0, 0, "src",                       primUsrMethSrc},

  {CLS_FRAME, 0, 0, "prevFrame",  primFramePrev},
  {CLS_FRAME, 0, 0, "receiver",   primFrameRcvr},
  {CLS_FRAME, 0, 0, "level",      primFrameLevel},

  {CLS_USR,  1, 0, "new",         primUsrClsNew},
  {CLS_USR,  1, 0, "find:",       primUsrClsFind},
  {CLS_USR,  0, 0, "oid",         primUsrOid},
  {CLS_USR,  0, 0, "omention",    primUsrOid},
  {CLS_USR,  0, 0, "oname",       primUsrOname},
  {CLS_USR,  0, 0, "opath",       primUsrOpath},

  // 9. Json
  {CLS_JSON, 1, 0, "en:",         primJsonEn},
  {CLS_JSON, 1, 0, "de:",         primJsonDe},

  // 10. Sys & File
  {CLS_SYS,  1, 0, "millis",        primSysMillis},
  {CLS_SYS,  1, 0, "secs",          primSysSecs},
  {CLS_SYS,  1, 0, "sleep:",        primSysSleep},
  {CLS_SYS,  1, 0, "said",          primSysSaid},
  {CLS_SYS,  1, 0, "find:",         primSysFind},
  {CLS_SYS,  1, 0, "worldName",     primSysWorldName},
  {CLS_SYS,  1, 0, "worldFileName", primSysWorldFile},
  {CLS_SYS,  1, 0, "gc",            primSysGc},
  {CLS_SYS,  1, 0, "freeMem",       primSysFreeMem},
  {CLS_SYS,  1, 0, "usedMem",       primSysUsedMem},
  {CLS_SYS,  1, 0, "fail",          primSysFail},
  {CLS_SYS,  1, 0, "fail:",         primSysFail1},

  {CLS_FILE, 1, 0, "dir",           primFileDir},
  {CLS_FILE, 1, 0, "dir:",          primFileDir1},
  {CLS_FILE, 1, 0, "exists:",       primFileExists},
  {CLS_FILE, 1, 0, "read:",         primFileRead},
  {CLS_FILE, 1, 0, "write:value:",  primFileWrite},
  {CLS_FILE, 1, 0, "save:data:",    primFileWrite},
  {CLS_FILE, 1, 0, "append:value:", primFileAppend},
  {CLS_FILE, 1, 0, "delete:",       primFileDelete},
  {CLS_FILE, 1, 0, "load:",         primFileLoad},
  {CLS_FILE, 1, 0, "run:",          primFileRun},
};

PrimFn findCorePrim(uint16_t clsId, bool isClassSide, const char* selector) {
  uint8_t wantSide = isClassSide ? 1u : 0u;
  for (size_t i = 0; i < sizeof(kCorePrims) / sizeof(kCorePrims[0]); i++) {
    const PrimEntry& e = kCorePrims[i];
    if (e.clsId == clsId && e.isClassSide == wantSide && tt_strcasecmp(e.name, selector) == 0) {
      return e.fn;
    }
  }
  if (clsId == CLS_PEN || clsId == CLS_BMP || clsId == CLS_WIN) {
    return findPenPrim(clsId, isClassSide, selector);
  }
  return nullptr;
}

void collectClassPrims(uint16_t clsId, bool isClassSide, VM& vm, TtVec<Oop>& ioKeys) {
  uint8_t wantSide = isClassSide ? 1u : 0u;
  for (size_t i = 0; i < sizeof(kCorePrims) / sizeof(kCorePrims[0]); i++) {
    const PrimEntry& e = kCorePrims[i];
    if (e.clsId == clsId && e.isClassSide == wantSide) {
      Oop sym = makeSym(vm.internSym(e.name));
      bool dup = false;
      for (size_t k = 0; k < ioKeys.size(); k++) {
        if (ioKeys[k] == sym) { dup = true; break; }
      }
      if (!dup) ioKeys.push_back(sym);
    }
  }
  if (clsId == CLS_PEN || clsId == CLS_BMP || clsId == CLS_WIN) {
    collectPenPrims(clsId, isClassSide, vm, ioKeys);
  }
}

}  // namespace tt
