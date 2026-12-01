#include "tt_world.h"

#include <stdio.h>
#include <string.h>

namespace tt {

namespace {

static int splitWords(const char* line, size_t len, TtStr out[], int maxWords) {
  int count = 0;
  size_t i = 0;
  while (i < len && count < maxWords) {
    while (i < len && tt_isspace(line[i])) i++;
    if (i >= len) break;
    size_t start = i;
    while (i < len && !tt_isspace(line[i])) i++;
    out[count++].assign(line + start, i - start);
  }
  return count;
}

static ObjCls* findOrDefineOrphan(VM& vm, const TtStr& className) {
  uint32_t sym = vm.internSym(className.c_str(), className.size());
  Oop cOop = vm.dictGet(vm.globalsDict, makeSym(sym));
  if (isObj(cOop) && objFromOop(cOop)->format == OBJ_CLS) {
    return reinterpret_cast<ObjCls*>(objFromOop(cOop));
  }
  Oop newC = vm.defineClass(className.c_str(), CLS_ORPHAN, true);
  if (vm.hasErr || !isObj(newC)) return nullptr;
  return reinterpret_cast<ObjCls*>(objFromOop(newC));
}

static void appendIndentedBody(TtStr& out, const char* body, size_t len) {
  size_t pos = 0;
  while (pos < len) {
    size_t nl = pos;
    while (nl < len && body[nl] != '\n') nl++;
    size_t lineLen = nl - pos;
    if (lineLen > 0 && body[pos + lineLen - 1] == '\r') lineLen--;
    out.push_back(' ');
    out.append(body + pos, lineLen);
    out.push_back('\n');
    pos = (nl < len) ? (nl + 1) : len;
  }
}

static void visitClsTopo(VM& vm, uint16_t cid, uint8_t* visited, TtVec<uint16_t>& topo) {
  if (cid == 0 || cid > vm.classCount || visited[cid]) return;
  visited[cid] = 1;
  ObjCls* c = vm.clsById(cid);
  if (!c) return;
  if (c->superClsId != 0 && c->superClsId <= vm.classCount) {
    visitClsTopo(vm, c->superClsId, visited, topo);
  }
  topo.push_back(cid);
}

}  // namespace

bool loadWorldBuffer(VM& vm, const char* worldTag, const char* buf, size_t len,
                     bool borrowStaticSource, TtStr* outErr) {
  (void)borrowStaticSource;
  bool prevLoading = vm.loadingWorld;
  vm.loadingWorld  = true;
  vm.clearErr();

  size_t pos     = 0;
  int    lineNum = 0;

  auto nextLine = [&](size_t& lineStart, size_t& lineLen) -> bool {
    if (pos >= len) return false;
    lineStart = pos;
    while (pos < len && buf[pos] != '\n') pos++;
    lineLen = pos - lineStart;
    if (lineLen > 0 && buf[lineStart + lineLen - 1] == '\r') lineLen--;
    if (pos < len && buf[pos] == '\n') pos++;
    lineNum++;
    return true;
  };

  size_t lStart = 0, lLen = 0;
  bool hasLine = nextLine(lStart, lLen);
  while (hasLine && !vm.hasErr) {
    size_t firstNonWs = 0;
    while (firstNonWs < lLen && tt_isspace(buf[lStart + firstNonWs])) firstNonWs++;
    if (firstNonWs == lLen || buf[lStart] == '#') {
      hasLine = nextLine(lStart, lLen);
      continue;
    }

    TtStr words[16];
    int nw = splitWords(buf + lStart, lLen, words, 16);
    if (nw == 0) {
      hasLine = nextLine(lStart, lLen);
      continue;
    }

    if (words[0] == ")") {
      hasLine = nextLine(lStart, lLen);
      continue;
    }
    int wOff = 0;
    if (words[0] == "(" && nw > 2) {
      wOff = 2;
      nw -= 2;
    }

    TtStr cmd = words[wOff];
    int cmdLineNum = lineNum;

    TtStr more;
    size_t rawBodyStart = (size_t)-1;
    size_t rawBodyEnd   = 0;
    while (true) {
      hasLine = nextLine(lStart, lLen);
      if (!hasLine) break;
      if (lLen == 0) {
        if (!borrowStaticSource || cmd != "meth") more.push_back('\n');
      } else if (tt_isspace(buf[lStart])) {
        if (rawBodyStart == (size_t)-1) rawBodyStart = lStart;
        rawBodyEnd = lStart + lLen;
        if (!borrowStaticSource || cmd != "meth") {
          more.append(buf + lStart + 1, lLen - 1);
          more.push_back('\n');
        }
      } else {
        break;
      }
    }
    while (!more.empty() && more[more.size() - 1] == '\n') {
      more.pop_back();
    }

    if (cmd == "stop") {
      break;
    } else if (cmd == "cls" || cmd == "class") {
      if (nw < 3) {
        vm.fail("Line %d: 'cls' requires <Sub> <Super>", cmdLineNum);
        break;
      }
      uint32_t subSym = vm.internSym(words[wOff + 1].c_str(), words[wOff + 1].size());
      uint32_t supSym = vm.internSym(words[wOff + 2].c_str(), words[wOff + 2].size());
      Oop supOop = vm.dictGet(vm.globalsDict, makeSym(supSym));
      if (!isObj(supOop) || objFromOop(supOop)->format != OBJ_CLS) {
        vm.fail("Line %d: Superclass <%s> missing for <%s>",
                cmdLineNum, words[wOff + 2].c_str(), words[wOff + 1].c_str());
        break;
      }
      Oop existing = vm.dictGet(vm.globalsDict, makeSym(subSym));
      if (existing == kOopNil) {
        auto* supCls = reinterpret_cast<ObjCls*>(objFromOop(supOop));
        vm.defineClass(words[wOff + 1].c_str(), supCls->clsId, supCls->isUsrCls);
      }
    } else if (cmd == "vars" || cmd == "instvars") {
      if (nw < 2) {
        vm.fail("Line %d: 'vars' requires <ClassName>", cmdLineNum);
        break;
      }
      ObjCls* cls = findOrDefineOrphan(vm, words[wOff + 1]);
      if (cls) vm.defineVars(cls, more.c_str(), true);
    } else if (cmd == "meth") {
      if (nw < 3) {
        vm.fail("Line %d: 'meth' requires <ClassName> <selector>", cmdLineNum);
        break;
      }
      ObjCls* cls = findOrDefineOrphan(vm, words[wOff + 1]);
      if (cls) {
        if (borrowStaticSource && rawBodyStart != (size_t)-1) {
          vm.addUsrMeth(cls, words[wOff + 2].c_str(), "",
                        buf + rawBodyStart, rawBodyEnd - rawBodyStart, true, false);
        } else {
          vm.addUsrMeth(cls, words[wOff + 2].c_str(), "",
                        more.c_str(), more.size(), false, false);
        }
      }
    } else if (cmd == "inst") {
      if (nw < 3) {
        vm.fail("Line %d: 'inst' requires <ClassName> <instName>", cmdLineNum);
        break;
      }
      ObjCls* cls = findOrDefineOrphan(vm, words[wOff + 1]);
      if (cls) {
        TtStr iname = words[wOff + 2];
        if (worldTag && worldTag[0] && strchr(iname.c_str(), '_') == nullptr) {
          iname += "_";
          iname += worldTag;
        }
        uint32_t isym = vm.internSym(iname.c_str(), iname.size());
        Oop sVal = vm.newStr(more.c_str(), more.size());
        if (!vm.hasErr) {
          TempRootGuard rg(vm, sVal);
          Oop sd = vm.ensureSavedInstsDict(cls);
          if (!vm.hasErr) vm.dictPut(sd, makeSym(isym), sVal);
        }
      }
    } else if (cmd == "equals") {
      TtStr expectedExpr;
      for (int i = 1; i < nw; i++) {
        if (i > 1) expectedExpr.push_back(' ');
        expectedExpr += words[wOff + i];
      }
      Oop tmp1 = vm.newUsr(CLS_TMP);
      if (vm.hasErr) break;
      TempRootGuard rg(vm, tmp1);
      Oop p1 = vm.evalCode(tmp1, expectedExpr.c_str());
      if (vm.hasErr) break;
      rg.push(p1);
      Oop tmp2 = vm.newUsr(CLS_TMP);
      if (vm.hasErr) break;
      rg.push(tmp2);
      Oop p2 = vm.evalCode(tmp2, more.c_str());
      if (vm.hasErr) break;
      if (!vm.oopEquals(p1, p2)) {
        TtStr s1 = vm.toStdString(p1);
        TtStr s2 = vm.toStdString(p2);
        vm.fail("Line %d: equals failed: expected <%s> (%s), got <%s>",
                cmdLineNum, expectedExpr.c_str(), s1.c_str(), s2.c_str());
        break;
      }
    } else {
      vm.fail("Line %d: Unknown world directive <%s>", cmdLineNum, cmd.c_str());
      break;
    }
  }

  vm.loadingWorld = prevLoading;
  if (vm.hasErr) {
    if (outErr) *outErr = vm.errMsg;
    return false;
  }
  return true;
}

bool loadWorldFile(VM& vm, const char* worldTag, const char* vfsPath, TtStr* outErr) {
  TtStr content;
  if (!vm.readVfsFile(vfsPath, content)) {
    if (outErr) {
      *outErr = "Cannot read file: ";
      *outErr += vfsPath;
    }
    return false;
  }
  return loadWorldBuffer(vm, worldTag, content.data(), content.size(), false, outErr);
}

TtStr normalizeStatePath(const char* nameOrPath) {
  if (!nameOrPath) return TtStr();
  const char* p = nameOrPath;
  while (*p && tt_isspace(*p)) p++;
  size_t len = strlen(p);
  while (len > 0 && tt_isspace(p[len - 1])) len--;
  if (len == 0) return TtStr();

  TtStr s;
  bool hasSlash = false;
  for (size_t i = 0; i < len; i++) {
    if (p[i] == '/') { hasSlash = true; break; }
  }
  if (!hasSlash) s += "/sd/worlds/";
  s.append(p, len);
  if (s.size() < 3 || strcmp(s.c_str() + s.size() - 3, ".tt") != 0) {
    s += ".tt";
  }
  return s;
}

TtStr serializeClassState(VM& vm) {
  TtStr out;
  uint8_t visited[kMaxClasses + 1];
  memset(visited, 0, sizeof(visited));
  TtVec<uint16_t> topo;
  topo.reserve(vm.classCount);

  for (uint16_t cid = 1; cid <= vm.classCount; cid++) {
    visitClsTopo(vm, cid, visited, topo);
  }

  for (size_t ti = 0; ti < topo.size(); ti++) {
    ObjCls* c = vm.clsById(topo[ti]);
    if (!c || c->isPrimordial || c->hdr.clsId == CLS_METACLS) continue;
    ObjCls* sup = vm.clsById(c->superClsId);
    TtStr cname   = vm.toStdString(c->nameStr);
    TtStr supName = sup ? vm.toStdString(sup->nameStr) : TtStr("Usr");
    out += "cls ";
    out += cname;
    out += " ";
    out += supName;
    out += "\n\n";
  }

  for (size_t ti = 0; ti < topo.size(); ti++) {
    ObjCls* c = vm.clsById(topo[ti]);
    if (!c || !c->varsModified) continue;
    if (!c->isPrimordial && c->myVarCount == 0) continue;
    TtStr cname = vm.toStdString(c->nameStr);
    TtStr vline;
    if (isObj(c->myVarsList)) {
      auto* vl = reinterpret_cast<ObjList*>(objFromOop(c->myVarsList));
      for (uint32_t i = 0; i < vl->len; i++) {
        if (i > 0) vline.push_back(' ');
        vline += vm.toStdString(vl->items[i]);
      }
    }
    out += "vars ";
    out += cname;
    out += "\n ";
    out += vline;
    out += "\n\n";
  }

  for (uint16_t cid = 1; cid <= vm.classCount; cid++) {
    ObjCls* c = vm.clsById(cid);
    if (!c || !isObj(c->methDict)) continue;
    TtVec<Oop> keys;
    vm.dictSortedKeys(c->methDict, keys);
    if (keys.empty()) continue;

    TtStr cname = vm.toStdString(c->nameStr);
    for (size_t j = 0; j < keys.size(); j++) {
      Oop v = vm.dictGet(c->methDict, keys[j]);
      if (!isObj(v) || objFromOop(v)->format != OBJ_METH) continue;
      auto* m = reinterpret_cast<ObjMeth*>(objFromOop(v));
      if (m->isPrim || m->isPrimordial || m->isAutoAccessor) continue;
      out += "meth ";
      out += cname;
      out += " ";
      out += vm.toStdString(keys[j]);
      out += "\n";
      if (m->source && m->sourceLen > 0) {
        appendIndentedBody(out, m->source, m->sourceLen);
      } else {
        out += " me\n";
      }
      out.push_back('\n');
    }
  }
  return out;
}

bool saveClassState(VM& vm, const char* nameOrPath,
                    TtStr* outResolvedPath, TtStr* outErr) {
  TtStr path = normalizeStatePath(nameOrPath);
  if (path.empty()) {
    if (outErr) *outErr = "Class state name cannot be empty";
    return false;
  }
  if (path == vm.worldPath || path == "/sd/worlds/w_main.tt") {
    if (outErr) *outErr = "Choose a savepoint name other than w_main";
    return false;
  }
  if (strncmp(path.c_str(), "/flash/", 7) == 0 || path == "/flash") {
    if (outErr) *outErr = "/flash is immutable; save to /sd/worlds";
    return false;
  }

  TtStr body("# TerseTalk Class State\n\n");
  body += serializeClassState(vm);
  if (!vm.writeVfsFile(path.c_str(), body.data(), body.size(), false)) {
    if (outErr) {
      *outErr = "Failed writing ";
      *outErr += path;
    }
    return false;
  }
  if (outResolvedPath) *outResolvedPath = path;
  return true;
}

}  // namespace tt
