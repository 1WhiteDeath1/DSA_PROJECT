#include <cstddef>
#include <cstdlib>
#include <new>
using namespace std;

using Count = unsigned long long;
static Count made = 0, freed = 0;

Count allocationsMade() {
    return made;
}

Count allocationsFreed() {
    return freed;
}

void noteMade() {
    ++made;
}

void noteFreed() {
    ++freed;
}

void *trackedAcquire(size_t bytes) {
    void *block = malloc(bytes ? bytes : 1);
    if (!block) {
        throw bad_alloc();
    }
    ++made;
    return block;
}

void trackedRelease(void *p) {
    if (p) {
        free(p);
        ++freed;
    }
}
