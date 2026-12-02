#include <iostream>
#include <cstddef>
#include <cstdint>
#include <sys/mman.h>

void* base = nullptr;
std::size_t capacity = 4096;
std::size_t offset = 0;

bool initialize() {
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

    // 1. Check initialization
    if (base == nullptr || base == MAP_FAILED) {
        return nullptr;
    }

    // 2. Validate alignment
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
        return nullptr;
    }

    // 3. Calculate actual address
    std::uintptr_t address =
        reinterpret_cast<std::uintptr_t>(base) + offset;

    // 4. Calculate padding
    std::size_t padding =
        (alignment - (address % alignment)) % alignment;

    // 5. Check available capacity safely
    if (padding > capacity - offset ||
        size > capacity - offset - padding) {
        return nullptr;
    }

    // 6. Skip padding
    offset += padding;

    // 7. Calculate allocation address
    void* ptr = static_cast<char*>(base) + offset;

    // 8. Advance cursor
    offset += size;

    return ptr;
}

int main() {
    if (!initialize()) {
        return 1;
    }

    void* a = allocate(13);
    void* b = allocate(20);

    std::cout << a << '\n';
    std::cout << b << '\n';
    std::cout << "Used memory: " << offset << '\n';

    munmap(base, capacity);

    return 0;
}