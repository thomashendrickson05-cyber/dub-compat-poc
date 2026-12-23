// SPDX-License-Identifier: AGPL-3.0-only
// Counting allocator (handoff section 4.12). Every executable that wants counts
// defines VCOMPAT_DEFINE_COUNTING_ALLOCATOR in exactly one translation unit before
// including this header. A thread-local flag marks "inside the audio callback";
// allocations and frees made while it is set are counted.
//
// Without sanitizers on glibc, malloc/calloc/realloc/free/aligned allocation are
// intercepted (this also covers operator new, which calls malloc). Under ASan only
// the global operator new/delete family is replaced. ThreadSanitizer's runtime
// defines operator new/delete and malloc itself and cannot be overridden, so under
// TSan nothing is counted: mode() is "none" and available() is false; tests must
// then report allocations as "not measured", never as zero. mode() says which.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define VCOMPAT_ALLOC_NONE 1
#endif
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#define VCOMPAT_ALLOC_SANITIZED 1
#endif
#endif
#if defined(__SANITIZE_THREAD__)
#define VCOMPAT_ALLOC_NONE 1
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define VCOMPAT_ALLOC_SANITIZED 1
#endif
#if defined(__GLIBC__) && !defined(VCOMPAT_ALLOC_SANITIZED)
#define VCOMPAT_ALLOC_MALLOC 1
#endif

namespace vcompat_alloc {

  struct Counters {
    std::atomic<std::uint64_t> allocations{0};
    std::atomic<std::uint64_t> frees{0};
    std::atomic<std::uint64_t> bytes{0};
  };

  Counters& counters();
  bool& inAudio();  // thread-local flag
  const char* mode();
  // False when nothing can be counted (TSan): zero counts then mean "not measured".
  constexpr bool available() {
#ifdef VCOMPAT_ALLOC_NONE
    return false;
#else
    return true;
#endif
  }

  struct AudioScope {
    AudioScope() { inAudio() = true; }
    ~AudioScope() { inAudio() = false; }
  };

  struct Snapshot {
    std::uint64_t allocations = 0, frees = 0, bytes = 0;
  };
  inline Snapshot snapshot() {
    return {counters().allocations.load(), counters().frees.load(), counters().bytes.load()};
  }

} // namespace vcompat_alloc

#ifdef VCOMPAT_DEFINE_COUNTING_ALLOCATOR

namespace vcompat_alloc {
  namespace {
#if defined(__APPLE__)
    // Darwin has one thread-local model (TLV descriptors); the ELF initial-exec hint does
    // not apply there (P9). Counting is operator_new mode on macOS, so the first-access
    // allocation dyld makes for a thread's TLV block (malloc) is not counted and cannot recurse.
    thread_local bool tlInAudio = false;
#else
    __attribute__((tls_model("initial-exec"))) thread_local bool tlInAudio = false;
#endif
    Counters gCounters;
    inline void noteAlloc(std::size_t n) {
      if (tlInAudio) {
        gCounters.allocations.fetch_add(1, std::memory_order_relaxed);
        gCounters.bytes.fetch_add(n, std::memory_order_relaxed);
      }
    }
    inline void noteFree(void* p) {
      if (p && tlInAudio) gCounters.frees.fetch_add(1, std::memory_order_relaxed);
    }
  }
  Counters& counters() { return gCounters; }
  bool& inAudio() { return tlInAudio; }
#if defined(VCOMPAT_ALLOC_NONE)
  const char* mode() { return "none"; }
#elif defined(VCOMPAT_ALLOC_MALLOC)
  const char* mode() { return "malloc"; }
#else
  const char* mode() { return "operator_new"; }
#endif
} // namespace vcompat_alloc

#ifdef VCOMPAT_ALLOC_MALLOC
// Clang's <mm_malloc.h> (pulled in by SIMD headers) redeclares posix_memalign without
// an exception specification. Include it before the noexcept definition below so the
// redeclaration is seen first, inside a system header, as with glibc's own prototype.
#if defined(__has_include)
#if __has_include(<mm_malloc.h>)
#include <mm_malloc.h>
#endif
#endif
extern "C" {
  void* __libc_malloc(std::size_t);
  void* __libc_calloc(std::size_t, std::size_t);
  void* __libc_realloc(void*, std::size_t);
  void __libc_free(void*);
  void* __libc_memalign(std::size_t, std::size_t);

  void* malloc(std::size_t n) noexcept {
    vcompat_alloc::noteAlloc(n);
    return __libc_malloc(n);
  }
  void* calloc(std::size_t a, std::size_t b) noexcept {
    vcompat_alloc::noteAlloc(a * b);
    return __libc_calloc(a, b);
  }
  void* realloc(void* p, std::size_t n) noexcept {
    vcompat_alloc::noteAlloc(n);
    if (p) vcompat_alloc::noteFree(p);
    return __libc_realloc(p, n);
  }
  void free(void* p) noexcept {
    vcompat_alloc::noteFree(p);
    __libc_free(p);
  }
  void* memalign(std::size_t a, std::size_t n) noexcept {
    vcompat_alloc::noteAlloc(n);
    return __libc_memalign(a, n);
  }
  void* aligned_alloc(std::size_t a, std::size_t n) noexcept {
    vcompat_alloc::noteAlloc(n);
    return __libc_memalign(a, n);
  }
  int posix_memalign(void** out, std::size_t a, std::size_t n) noexcept {
    vcompat_alloc::noteAlloc(n);
    void* p = __libc_memalign(a, n);
    if (!p) return 12;  // ENOMEM
    *out = p;
    return 0;
  }
}
#elif !defined(VCOMPAT_ALLOC_NONE)
// These replace the global operator new/delete family as a matched set: new takes
// memory from malloc/posix_memalign, delete returns it with free. GCC 13 with
// -fsanitize=address inlines the pair and reports -Wmismatched-new-delete on the
// free() call, which is a false positive for a replacement set. Narrowly scoped.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
void* operator new(std::size_t n) {
  vcompat_alloc::noteAlloc(n);
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  vcompat_alloc::noteAlloc(n);
  return std::malloc(n ? n : 1);
}
void* operator new[](std::size_t n, const std::nothrow_t& t) noexcept { return operator new(n, t); }
void* operator new(std::size_t n, std::align_val_t a) {
  vcompat_alloc::noteAlloc(n);
  void* p = nullptr;
  if (posix_memalign(&p, static_cast<std::size_t>(a) < sizeof(void*) ? sizeof(void*) : static_cast<std::size_t>(a), n ? n : 1)) throw std::bad_alloc();
  return p;
}
void* operator new[](std::size_t n, std::align_val_t a) { return operator new(n, a); }
void operator delete(void* p) noexcept { vcompat_alloc::noteFree(p); std::free(p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }
void operator delete(void* p, std::align_val_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::align_val_t) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { operator delete(p); }
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
#endif

#endif // VCOMPAT_DEFINE_COUNTING_ALLOCATOR
