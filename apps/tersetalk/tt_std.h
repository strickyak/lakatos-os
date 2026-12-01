#pragma once

// Minimal -nostdlib / -fno-exceptions C++ helpers for Lakatos TerseTalk.
// Works identically on ESP32 Lakatos native.bin and Linux host unit tests.

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <new>

namespace tt {

static inline bool tt_isspace(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}
static inline bool tt_isdigit(char c) { return c >= '0' && c <= '9'; }
static inline bool tt_isupper(char c) { return c >= 'A' && c <= 'Z'; }
static inline bool tt_islower(char c) { return c >= 'a' && c <= 'z'; }
static inline bool tt_isalpha(char c) { return tt_isupper(c) || tt_islower(c); }
static inline bool tt_isalnum(char c) { return tt_isalpha(c) || tt_isdigit(c); }
static inline bool tt_isxdigit(char c) {
  return tt_isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
static inline char tt_tolower(char c) { return tt_isupper(c) ? (char)(c + 32) : c; }
static inline char tt_toupper(char c) { return tt_islower(c) ? (char)(c - 32) : c; }

static inline int tt_strcasecmp(const char* a, const char* b) {
  while (*a && *b) {
    char ca = tt_tolower(*a++);
    char cb = tt_tolower(*b++);
    if (ca != cb) return (int)(uint8_t)ca - (int)(uint8_t)cb;
  }
  return (int)(uint8_t)tt_tolower(*a) - (int)(uint8_t)tt_tolower(*b);
}

static inline int tt_abs(int x) { return x < 0 ? -x : x; }

static inline int64_t tt_strtoll(const char* s, char** endp, int base) {
  const char* p = s;
  while (tt_isspace(*p)) p++;
  bool neg = false;
  if (*p == '-') { neg = true; p++; }
  else if (*p == '+') { p++; }
  if (base == 0) {
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) { base = 16; p += 2; }
    else base = 10;
  } else if (base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
    p += 2;
  }
  const char* start = p;
  uint64_t acc = 0;
  while (*p) {
    int d = -1;
    if (*p >= '0' && *p <= '9') d = *p - '0';
    else if (*p >= 'a' && *p <= 'f') d = 10 + (*p - 'a');
    else if (*p >= 'A' && *p <= 'F') d = 10 + (*p - 'A');
    if (d < 0 || d >= base) break;
    acc = acc * (uint64_t)base + (uint64_t)d;
    p++;
  }
  if (endp) *endp = (char*)(p == start ? s : p);
  return neg ? -(int64_t)acc : (int64_t)acc;
}

static inline uint32_t tt_strtoul(const char* s, char** endp, int base) {
  return (uint32_t)tt_strtoll(s, endp, base);
}

static inline const char* tt_strstr(const char* hay, const char* needle) {
  if (!needle || !*needle) return hay;
  size_t nlen = strlen(needle);
  for (const char* p = hay; *p; p++) {
    if (*p == *needle && memcmp(p, needle, nlen) == 0) return p;
  }
  return nullptr;
}

class TtStr {
 public:
  static constexpr size_t npos = (size_t)-1;

  TtStr() : buf_(nullptr), len_(0), cap_(0) {}
  TtStr(size_t n, char c) : buf_(nullptr), len_(0), cap_(0) {
    assign(n, c);
  }
  TtStr(const char* s) : buf_(nullptr), len_(0), cap_(0) {
    if (s) assign(s, strlen(s));
  }
  TtStr(const char* s, size_t n) : buf_(nullptr), len_(0), cap_(0) {
    if (s && n > 0) assign(s, n);
  }
  TtStr(const TtStr& o) : buf_(nullptr), len_(0), cap_(0) {
    if (o.len_ > 0) assign(o.buf_, o.len_);
  }
  TtStr(TtStr&& o) noexcept : buf_(o.buf_), len_(o.len_), cap_(o.cap_) {
    o.buf_ = nullptr;
    o.len_ = 0;
    o.cap_ = 0;
  }
  ~TtStr() {
    if (buf_) free(buf_);
  }

  TtStr& operator=(const TtStr& o) {
    if (this != &o) assign(o.c_str(), o.len_);
    return *this;
  }
  TtStr& operator=(TtStr&& o) noexcept {
    if (this != &o) {
      if (buf_) free(buf_);
      buf_ = o.buf_;
      len_ = o.len_;
      cap_ = o.cap_;
      o.buf_ = nullptr;
      o.len_ = 0;
      o.cap_ = 0;
    }
    return *this;
  }
  TtStr& operator=(const char* s) {
    assign(s ? s : "", s ? strlen(s) : 0);
    return *this;
  }

  const char* c_str() const { return buf_ ? buf_ : ""; }
  const char* data() const { return buf_ ? buf_ : ""; }
  char* mutableData() { return buf_; }
  size_t size() const { return len_; }
  size_t length() const { return len_; }
  bool empty() const { return len_ == 0; }

  void clear() {
    len_ = 0;
    if (buf_) buf_[0] = '\0';
  }

  bool reserve(size_t want) {
    if (want > 0x100000u) return false;
    if (want + 1 <= cap_) return true;
    size_t need = want + 1;
    size_t ncap;
    if (need >= 4096) {
      ncap = (need + 255u) & ~(size_t)255u;
    } else {
      ncap = (cap_ == 0) ? 32 : cap_;
      while (ncap < need) ncap *= 2;
    }
    char* nb = (char*)realloc(buf_, ncap);
    if (!nb && ncap > need) {
      ncap = need;
      nb = (char*)realloc(buf_, ncap);
    }
    if (!nb) return false;
    buf_ = nb;
    cap_ = ncap;
    buf_[len_] = '\0';
    return true;
  }

  void assign(const char* s, size_t n) {
    if (n == 0) {
      clear();
      return;
    }
    if (!reserve(n)) return;
    memmove(buf_, s, n);
    len_ = n;
    buf_[len_] = '\0';
  }

  void assign(size_t n, char c) {
    if (n == 0) { clear(); return; }
    if (!reserve(n)) return;
    memset(buf_, c, n);
    len_ = n;
    buf_[len_] = '\0';
  }
  char* begin() { return buf_; }
  char* end() { return buf_ ? buf_ + len_ : nullptr; }
  const char* begin() const { return c_str(); }
  const char* end() const { return c_str() + len_; }

  void append(const char* s, size_t n) {
    if (!s || n == 0) return;
    if (!reserve(len_ + n)) return;
    memcpy(buf_ + len_, s, n);
    len_ += n;
    buf_[len_] = '\0';
  }

  void append(const TtStr& o, size_t pos, size_t n) {
    if (pos >= o.len_) return;
    size_t rem = o.len_ - pos;
    if (n > rem) n = rem;
    append(o.c_str() + pos, n);
  }

  void append(const char* s) {
    if (s) append(s, strlen(s));
  }
  void append(const TtStr& o) { append(o.c_str(), o.len_); }
  void push_back(char c) { append(&c, 1); }
  void pop_back() {
    if (len_ > 0) {
      len_--;
      buf_[len_] = '\0';
    }
  }

  TtStr& operator+=(const char* s) { append(s); return *this; }
  TtStr& operator+=(const TtStr& o) { append(o); return *this; }
  TtStr& operator+=(char c) { push_back(c); return *this; }

  char operator[](size_t i) const { return (buf_ && i < len_) ? buf_[i] : '\0'; }
  char& operator[](size_t i) { return buf_[i]; }

  TtStr substr(size_t pos, size_t n = (size_t)-1) const {
    if (pos >= len_) return TtStr();
    size_t rem = len_ - pos;
    if (n > rem) n = rem;
    return TtStr(buf_ + pos, n);
  }

  size_t find(const char* needle, size_t pos = 0) const {
    if (!needle) return npos;
    size_t nlen = strlen(needle);
    if (nlen == 0) return (pos <= len_) ? pos : npos;
    if (pos + nlen > len_) return npos;
    for (size_t i = pos; i + nlen <= len_; i++) {
      if (buf_[i] == needle[0] && memcmp(buf_ + i, needle, nlen) == 0) return i;
    }
    return npos;
  }
  size_t find(const TtStr& needle, size_t pos = 0) const {
    return find(needle.c_str(), pos);
  }
  size_t find(char c, size_t pos = 0) const {
    for (size_t i = pos; i < len_; i++) {
      if (buf_[i] == c) return i;
    }
    return npos;
  }
  size_t rfind(const char* needle, size_t pos = npos) const {
    if (!needle) return npos;
    size_t nlen = strlen(needle);
    if (nlen == 0) return (pos < len_) ? pos : len_;
    if (nlen > len_) return npos;
    size_t start = (pos < len_ - nlen) ? pos : (len_ - nlen);
    for (size_t i = start + 1; i > 0; i--) {
      size_t idx = i - 1;
      if (buf_[idx] == needle[0] && memcmp(buf_ + idx, needle, nlen) == 0) return idx;
    }
    return npos;
  }
  size_t rfind(const TtStr& needle, size_t pos = npos) const {
    return rfind(needle.c_str(), pos);
  }

  bool operator==(const char* s) const {
    if (!s) return len_ == 0;
    return strcmp(c_str(), s) == 0;
  }
  bool operator!=(const char* s) const { return !(*this == s); }
  bool operator==(const TtStr& o) const {
    return len_ == o.len_ && (len_ == 0 || memcmp(buf_, o.buf_, len_) == 0);
  }
  bool operator!=(const TtStr& o) const { return !(*this == o); }
  bool operator<(const TtStr& o) const { return strcmp(c_str(), o.c_str()) < 0; }
  char front() const { return len_ > 0 ? buf_[0] : '\0'; }
  char back() const { return len_ > 0 ? buf_[len_ - 1] : '\0'; }

 private:
  char*  buf_;
  size_t len_;
  size_t cap_;
};

static inline TtStr operator+(const TtStr& a, const TtStr& b) {
  TtStr r(a); r += b; return r;
}
static inline TtStr operator+(const TtStr& a, const char* b) {
  TtStr r(a); r += b; return r;
}
static inline TtStr operator+(const char* a, const TtStr& b) {
  TtStr r(a); r += b; return r;
}

// Lightweight growable vector for trivially-copyable POD types (no STL/exceptions)
template <typename T>
class TtVec {
 public:
  TtVec() : data_(nullptr), len_(0), cap_(0) {}
  explicit TtVec(size_t n) : data_(nullptr), len_(0), cap_(0) { resize(n); }
  TtVec(const T* first, const T* last) : data_(nullptr), len_(0), cap_(0) { assign(first, last); }
  TtVec(const TtVec& o) : data_(nullptr), len_(0), cap_(0) {
    if (o.len_ > 0) {
      reserve(o.len_);
      if (data_) {
        memcpy(data_, o.data_, o.len_ * sizeof(T));
        len_ = o.len_;
      }
    }
  }
  TtVec(TtVec&& o) noexcept : data_(o.data_), len_(o.len_), cap_(o.cap_) {
    o.data_ = nullptr;
    o.len_ = 0;
    o.cap_ = 0;
  }
  ~TtVec() {
    if (data_) free(data_);
  }

  TtVec& operator=(const TtVec& o) {
    if (this != &o) {
      clear();
      if (o.len_ > 0) {
        reserve(o.len_);
        if (data_) {
          memcpy(data_, o.data_, o.len_ * sizeof(T));
          len_ = o.len_;
        }
      }
    }
    return *this;
  }
  TtVec& operator=(TtVec&& o) noexcept {
    if (this != &o) {
      if (data_) free(data_);
      data_ = o.data_;
      len_ = o.len_;
      cap_ = o.cap_;
      o.data_ = nullptr;
      o.len_ = 0;
      o.cap_ = 0;
    }
    return *this;
  }

  size_t size() const { return len_; }
  bool empty() const { return len_ == 0; }
  T* data() { return data_; }
  const T* data() const { return data_; }
  T& operator[](size_t i) { return data_[i]; }
  const T& operator[](size_t i) const { return data_[i]; }
  T& back() { return data_[len_ - 1]; }
  const T& back() const { return data_[len_ - 1]; }
  void clear() { len_ = 0; }
  void assign(const T* first, const T* last) {
    clear();
    if (!first || last <= first) return;
    size_t n = (size_t)(last - first);
    if (!reserve(n)) return;
    memcpy(data_, first, n * sizeof(T));
    len_ = n;
  }

  bool reserve(size_t want) {
    if (want <= cap_) return true;
    size_t ncap = (cap_ == 0) ? 8 : cap_;
    while (ncap < want) ncap *= 2;
    T* nd = (T*)realloc(data_, ncap * sizeof(T));
    if (!nd && ncap > want) {
      ncap = want;
      nd = (T*)realloc(data_, ncap * sizeof(T));
    }
    if (!nd) return false;
    data_ = nd;
    cap_ = ncap;
    return true;
  }

  void push_back(const T& v) {
    if (len_ + 1 > cap_ && !reserve(len_ + 1)) return;
    data_[len_++] = v;
  }

  void pop_back() {
    if (len_ > 0) len_--;
  }

  void resize(size_t n) {
    if (n > cap_ && !reserve(n)) return;
    if (n > len_) memset(data_ + len_, 0, (n - len_) * sizeof(T));
    len_ = n;
  }

  void insertAt(size_t idx, const T& v) {
    if (idx > len_) idx = len_;
    if (len_ + 1 > cap_) reserve(len_ + 1);
    if (!data_ || len_ >= cap_) return;
    if (idx < len_) memmove(data_ + idx + 1, data_ + idx, (len_ - idx) * sizeof(T));
    data_[idx] = v;
    len_++;
  }

  T* begin() { return data_; }
  T* end() { return data_ + len_; }
  const T* begin() const { return data_; }
  const T* end() const { return data_ + len_; }

 private:
  T*     data_;
  size_t len_;
  size_t cap_;
};

// Growable vector for non-trivially-copyable C++ structs (placement-new, no STL/exceptions)
template <typename T>
class TtObjVec {
 public:
  TtObjVec() : data_(nullptr), len_(0), cap_(0) {}
  TtObjVec(const TtObjVec& o) : data_(nullptr), len_(0), cap_(0) {
    reserve(o.len_);
    for (size_t i = 0; i < o.len_; i++) push_back(o.data_[i]);
  }
  TtObjVec(TtObjVec&& o) noexcept : data_(o.data_), len_(o.len_), cap_(o.cap_) {
    o.data_ = nullptr;
    o.len_ = 0;
    o.cap_ = 0;
  }
  ~TtObjVec() {
    clear();
    if (data_) free(data_);
  }

  TtObjVec& operator=(const TtObjVec& o) {
    if (this != &o) {
      clear();
      reserve(o.len_);
      for (size_t i = 0; i < o.len_; i++) push_back(o.data_[i]);
    }
    return *this;
  }
  TtObjVec& operator=(TtObjVec&& o) noexcept {
    if (this != &o) {
      clear();
      if (data_) free(data_);
      data_ = o.data_;
      len_ = o.len_;
      cap_ = o.cap_;
      o.data_ = nullptr;
      o.len_ = 0;
      o.cap_ = 0;
    }
    return *this;
  }

  size_t size() const { return len_; }
  bool empty() const { return len_ == 0; }
  T& operator[](size_t i) { return data_[i]; }
  const T& operator[](size_t i) const { return data_[i]; }
  T& back() { return data_[len_ - 1]; }
  const T& back() const { return data_[len_ - 1]; }
  T* begin() { return data_; }
  T* end() { return data_ + len_; }
  const T* begin() const { return data_; }
  const T* end() const { return data_ + len_; }

  void clear() {
    for (size_t i = 0; i < len_; i++) data_[i].~T();
    len_ = 0;
  }

  void reserve(size_t want) {
    if (want <= cap_) return;
    size_t ncap = (cap_ == 0) ? 4 : cap_;
    while (ncap < want) ncap *= 2;
    T* nd = (T*)malloc(ncap * sizeof(T));
    if (!nd) return;
    for (size_t i = 0; i < len_; i++) {
      new (&nd[i]) T(static_cast<T&&>(data_[i]));
      data_[i].~T();
    }
    if (data_) free(data_);
    data_ = nd;
    cap_ = ncap;
  }

  void push_back(const T& v) {
    if (len_ + 1 > cap_) reserve(len_ + 1);
    if (data_ && len_ < cap_) {
      new (&data_[len_++]) T(v);
    }
  }
  void push_back(T&& v) {
    if (len_ + 1 > cap_) reserve(len_ + 1);
    if (data_ && len_ < cap_) {
      new (&data_[len_++]) T(static_cast<T&&>(v));
    }
  }
  void pop_back() {
    if (len_ > 0) {
      data_[len_ - 1].~T();
      len_--;
    }
  }

 private:
  T*     data_;
  size_t len_;
  size_t cap_;
};

}  // namespace tt
