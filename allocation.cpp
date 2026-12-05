#include <cstddef> // max_align_t names the strongest fundamental alignment portably.
#include <cstdlib> // malloc/free provide raw storage without calling the replaced new.
#include <new> // Standard bad_alloc, nothrow_t, new_handler and (in C++17) align_val_t.
// Use the platform's size type for byte counts and alignments.
using Size=std::size_t;
// Keep allocation totals large enough for long fuzz runs.
using Count=unsigned long long;
// Zero-initialized counters are safe even for allocations before main.
static Count made=0,freed=0;
// Expose the successful allocation total without allocating memory.
Count allocationsMade(){return made;}
// Expose the number of released blocks.
Count allocationsFreed(){return freed;}
// Reserve one raw block that can satisfy the requested size and alignment.
static void* acquire(Size bytes,Size alignment){
    if(!bytes)bytes=1; // Even new char[0] must return a separately releasable pointer.
    // Ensure the hidden owner-pointer header itself has a suitable alignment.
    if(alignment<alignof(void*))alignment=alignof(void*);
    // Reserve room for that pointer and the worst possible alignment padding.
    Size extra=alignment-1+sizeof(void*);
    // Detect integer overflow before requesting a smaller-than-needed block.
    if(bytes>static_cast<Size>(-1)-extra)throw std::bad_alloc();
    void* block=nullptr;
    // Allocate directly from the C storage allocator so this function cannot recurse into global new.
    while(!(block=std::malloc(bytes+extra))){
        // Ask whether the application installed an allocation-failure recovery handler.
        auto handler=std::get_new_handler();
        // Without one, report the standard throwing-new failure.
        if(!handler)throw std::bad_alloc();
        handler(); // A handler can make room, throw, or terminate.
    }
    // Leave space for the header before choosing the aligned user address.
    auto start=static_cast<unsigned char*>(block)+sizeof(void*);
    // Measure the candidate's distance from the last alignment boundary.
    Size remainder=reinterpret_cast<Size>(start)%alignment;
    // Round up to the next boundary only if the pointer is misaligned.
    auto result=start+(remainder?alignment-remainder:0);
    // Store the original block immediately before the aligned user storage.
    // Placement new stores the original malloc address inside already reserved memory.
    ::new(static_cast<void*>(result-sizeof(void*))) void*(block);
    // Count only successful allocations.
    ++made;
    // Return the aligned area after the hidden header.
    return result;
}
static void release(void* p)noexcept{
    // Deleting a null pointer is a no-op and must not increment the free count.
    if(!p)return;
    // Locate the hidden pointer associated with this user address.
    auto header=static_cast<unsigned char*>(p)-sizeof(void*);
    // Recover the original malloc block and release it exactly once.
    std::free(*reinterpret_cast<void**>(header));
    // Count the released block after returning it to the allocator.
    ++freed;
}
// Fundamental alignment is supplied by the compiler for ordinary new expressions.
// Ordinary scalar new requests the platform's fundamental alignment.
void* operator new(Size n){
    Size alignment=alignof(std::max_align_t);
#if defined(__STDCPP_DEFAULT_NEW_ALIGNMENT__)
    // Some ABIs promise stronger default new alignment than the fundamental types need.
    if(alignment<__STDCPP_DEFAULT_NEW_ALIGNMENT__)alignment=__STDCPP_DEFAULT_NEW_ALIGNMENT__;
#endif
    return acquire(n,alignment);
}
// Array new uses the same counted allocation path.
void* operator new[](Size n){return ::operator new(n);}
// Scalar delete returns the hidden original block.
void operator delete(void* p)noexcept{release(p);}
// Array delete uses the same ownership header as scalar delete.
void operator delete[](void* p)noexcept{release(p);}
// Sized scalar delete can recover the original block without needing the supplied size.
void operator delete(void* p,Size)noexcept{release(p);}
// Sized array delete is counted once in exactly the same way.
void operator delete[](void* p,Size)noexcept{release(p);}
void* operator new(Size n,const std::nothrow_t&)noexcept{
    // The nonthrowing allocation form signals failure with a null pointer.
    try{return ::operator new(n);}catch(...){return nullptr;}
}
// Route nonthrowing arrays through the corresponding nonthrowing allocator.
void* operator new[](Size n,const std::nothrow_t& tag)noexcept{return ::operator new(n,tag);}
// Provide matching cleanup if nonthrowing construction fails after allocation.
void operator delete(void* p,const std::nothrow_t&)noexcept{release(p);}
// Cover the corresponding array-construction failure.
void operator delete[](void* p,const std::nothrow_t&)noexcept{release(p);}
#if defined(__cpp_aligned_new)
// For C++17 over-aligned scalar types, honor the explicit alignment.
void* operator new(Size n,std::align_val_t a){return acquire(n,static_cast<Size>(a));}
// Forward an over-aligned array allocation with its requested alignment.
void* operator new[](Size n,std::align_val_t a){return ::operator new(n,a);}
// Release a scalar allocated with explicit alignment.
void operator delete(void* p,std::align_val_t)noexcept{release(p);}
// Release an array allocated with explicit alignment.
void operator delete[](void* p,std::align_val_t)noexcept{release(p);}
// Cover sized, aligned scalar deletion.
void operator delete(void* p,Size,std::align_val_t)noexcept{release(p);}
// Cover sized, aligned array deletion.
void operator delete[](void* p,Size,std::align_val_t)noexcept{release(p);}
void* operator new(Size n,std::align_val_t a,const std::nothrow_t&)noexcept{
    // Return null if a nonthrowing over-aligned request cannot be satisfied.
    try{return ::operator new(n,a);}catch(...){return nullptr;}
}
// Handle the corresponding nonthrowing over-aligned array request.
void* operator new[](Size n,std::align_val_t a,const std::nothrow_t& tag)noexcept{return ::operator new(n,a,tag);}
// Match the aligned nonthrowing scalar allocation during construction failure.
void operator delete(void* p,std::align_val_t,const std::nothrow_t&)noexcept{release(p);}
// Match the aligned nonthrowing array allocation during construction failure.
void operator delete[](void* p,std::align_val_t,const std::nothrow_t&)noexcept{release(p);}
#endif
