#include <iostream>
#include <cstddef>
#include <cstdint>
#include <sys/mman.h>
#include <cassert> 
#include <limits> 

void* base = nullptr;
std::size_t capacity = 4096;
std::size_t offset = 0;

bool initialize() {
    // Check if already initialized
    if(base != nullptr && base != MAP_FAILED) {
        return false;
    }
    // Map memory
    base = mmap(
        nullptr,
        capacity,
        PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS,
        -1,
        0
    );

    return base != MAP_FAILED;
}

void* allocate(std::size_t size, std::size_t alignment = 8) {

    // Check initialization
    if (base == nullptr || base == MAP_FAILED) {
        return nullptr;
    }
    // Check size
    if (size == 0){
        return nullptr;
    }
    // Validate alignment
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
        return nullptr;
    }

    // Calculate actual address
    std::uintptr_t address =
        reinterpret_cast<std::uintptr_t>(base) + offset;

    // Calculate padding
    std::size_t padding =
        (alignment - (address % alignment)) % alignment;

    // Check available capacity safely
    if (padding > capacity - offset ||
        size > capacity - offset - padding) {
        return nullptr;
    }

    // Skip padding
    offset += padding;

    // Calculate allocation address
    void* ptr = static_cast<char*>(base) + offset;

    // Advance cursor
    offset += size;

    return ptr;
}
bool cleanup(){
    // Check if initialized
    if(base == nullptr || base == MAP_FAILED){
        return false;
    }
    // Unmap memory
    if(munmap(base,capacity) == 0){
        base = nullptr;
        offset = 0;
        return true ; 
    }
    // Unmapping failed
    return false;
}

void test_zero_size(){
    bool initialized = initialize();
    assert(initialized);
    void* ptr = allocate(0);
    assert(ptr == nullptr);
    assert(offset == 0);
    bool cleaned = cleanup();
    assert(cleaned);
}

void test_alignment(){
    bool initialized = initialize();
    assert(initialized);
    void* a = allocate(13,1); 
    void* b = allocate(20,8); 
    assert(a != nullptr);
    assert(b != nullptr);
    assert(reinterpret_cast<std::uintptr_t>(b) % 8 == 0);
    assert(reinterpret_cast<std::uintptr_t>(b) - reinterpret_cast<std::uintptr_t>(a) == 16);
    assert(offset == 36) ; 
    bool cleaned = cleanup();
    assert(cleaned);
}

void test_capacity(){
    bool initialized = initialize() ; 
    assert(initialized);
    void* a = allocate(capacity);
    assert(a != nullptr);
    assert(offset == capacity);
    void* b = allocate(1);
    assert(b == nullptr);
    assert(offset == capacity);
    bool cleaned = cleanup();
    assert(cleaned);
}

void test_invalid_alignment(){
    bool initialized = initialize() ; 
    assert(initialized) ; 
    void* a = allocate(100,0) ; 
    void* b = allocate(100,3) ; 
    assert(a == nullptr) ; 
    assert(b == nullptr) ; 
    assert(offset == 0) ;
    void* c = allocate(100,16) ; 
    assert(c != nullptr) ; 
    assert(reinterpret_cast<std::uintptr_t>(c)%16 == 0) ; 
    assert(offset == 100) ; 
    bool cleaned = cleanup() ; 
    assert(cleaned) ; 
}

void test_overflow(){
    bool initialized = initialize() ; 
    assert(initialized) ; 
    void* a = allocate(13) ; 
    assert(a != nullptr) ; 
    std::size_t temp = offset ; 
    void* b = allocate(std::numeric_limits<std::size_t>::max()) ;
    assert(b == nullptr) ; 
    assert(temp == offset) ; 
    bool cleaned = cleanup() ; 
    assert(cleaned) ; 
}

void test_lifecycle(){
    bool initialized = initialize() ; 
    assert(initialized) ; 
    initialized = initialize() ; 
    assert(!initialized) ; 
    void* a = allocate(100) ; 
    assert(a != nullptr) ; 
    bool cleaned = cleanup() ; 
    assert(cleaned) ; 
    void* b = allocate(100) ; 
    assert(b == nullptr) ; 
    initialized = initialize() ; 
    assert(initialized) ; 
    assert(offset == 0); 
    cleaned = cleanup() ; 
    assert(cleaned) ; 
}

int main() {
    test_zero_size();
    test_alignment();
    test_capacity();
    test_invalid_alignment();
    test_overflow();
    test_lifecycle();

    std::cout << "All tests passed!\n";

    return 0;
}