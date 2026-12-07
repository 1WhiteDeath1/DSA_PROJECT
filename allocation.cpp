#include <cstddef>
#include <cstdlib>
#include <new>
using namespace std;

using Size = size_t;
using Count = unsigned long long;
static Count made = 0, freed = 0;

Count allocationsMade() {
    return made;
}

Count allocationsFreed() {
    return freed;
}

static void *acquire(Size bytes, Size alignment) {
    if (!bytes) {
        bytes = 1;
    }
    if (alignment < alignof(void *)) {
        alignment = alignof(void *);
    }
    Size extra = alignment - 1 + sizeof(void *);
    if (bytes > static_cast<Size>(-1) - extra) {
        throw bad_alloc();
    }
    void *block = nullptr;
    while (!(block = malloc(bytes + extra))) {
        new_handler handler = get_new_handler();
        if (!handler) {
            throw bad_alloc();
        }
        handler();
    }
    unsigned char *start = static_cast<unsigned char *>(block) + sizeof(void *);
    Size remainder = reinterpret_cast<Size>(start) % alignment;
    unsigned char *result = start + (remainder ? alignment - remainder : 0);
    ::new (static_cast<void *>(result - sizeof(void *))) void *(block);
    ++made;
    return result;
}

static void release(void *p) noexcept {
    if (!p) {
        return;
    }
    unsigned char *header = static_cast<unsigned char *>(p) - sizeof(void *);
    free(*reinterpret_cast<void **>(header));
    ++freed;
}

void *operator new(Size n) {
    Size alignment = alignof(max_align_t);
#if defined(__STDCPP_DEFAULT_NEW_ALIGNMENT__)
    if (alignment < __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        alignment = __STDCPP_DEFAULT_NEW_ALIGNMENT__;
    }
#endif
    return acquire(n, alignment);
}

void *operator new[](Size n) {
    return ::operator new(n);
}

void operator delete(void *p) noexcept {
    release(p);
}

void operator delete[](void *p) noexcept {
    release(p);
}

void operator delete(void *p, Size) noexcept {
    release(p);
}

void operator delete[](void *p, Size) noexcept {
    release(p);
}

void *operator new(Size n, const nothrow_t &) noexcept {
    try {
        return ::operator new(n);
    } catch (...) {
        return nullptr;
    }
}

void *operator new[](Size n, const nothrow_t &tag) noexcept {
    return ::operator new(n, tag);
}

void operator delete(void *p, const nothrow_t &) noexcept {
    release(p);
}

void operator delete[](void *p, const nothrow_t &) noexcept {
    release(p);
}
#if defined(__cpp_aligned_new)
void *operator new(Size n, align_val_t a) {
    return acquire(n, static_cast<Size>(a));
}

void *operator new[](Size n, align_val_t a) {
    return ::operator new(n, a);
}

void operator delete(void *p, align_val_t) noexcept {
    release(p);
}

void operator delete[](void *p, align_val_t) noexcept {
    release(p);
}

void operator delete(void *p, Size, align_val_t) noexcept {
    release(p);
}

void operator delete[](void *p, Size, align_val_t) noexcept {
    release(p);
}

void *operator new(Size n, align_val_t a, const nothrow_t &) noexcept {
    try {
        return ::operator new(n, a);
    } catch (...) {
        return nullptr;
    }
}

void *operator new[](Size n, align_val_t a, const nothrow_t &tag) noexcept {
    return ::operator new(n, a, tag);
}

void operator delete(void *p, align_val_t, const nothrow_t &) noexcept {
    release(p);
}

void operator delete[](void *p, align_val_t, const nothrow_t &) noexcept {
    release(p);
}
#endif
