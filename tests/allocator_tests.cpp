// Stage 3 regression tests: allocation, alignment, metadata and First Fit reuse.
#include "BumpAllocator.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>

static_assert(!std::is_copy_constructible_v<BumpAllocator>);
static_assert(!std::is_copy_assignable_v<BumpAllocator>);

// ---- Allocation, alignment and capacity ----

// Reject zero-byte requests without changing state.
void test_zero_size() {
    BumpAllocator allocator(4096);

    void* ptr = allocator.allocate(0);

    assert(ptr == nullptr);
    assert(allocator.getOffset() == 0);
}

// Verify payload alignment, padding and cursor accounting.
void test_alignment() {
    BumpAllocator allocator(4096);
    const std::size_t headerSize = BumpAllocator::getHeaderSize();
    const std::size_t effectiveAlignment = std::max(std::size_t{8}, BumpAllocator::getHeaderAlignment());
    void* a = allocator.allocate(13, 1);
    void* b = allocator.allocate(20, 8);
    assert(a != nullptr);
    assert(b != nullptr);
    const std::size_t firstOffset = headerSize + 13;
    const std::uintptr_t potentialUserAddress = reinterpret_cast<std::uintptr_t>(a) + 13 + headerSize;
    const std::size_t expectedPadding = (effectiveAlignment - (potentialUserAddress % effectiveAlignment)) % effectiveAlignment;
    const std::size_t expectedDistance = 13 + expectedPadding + headerSize;
    const std::size_t expectedOffset = firstOffset + expectedPadding + headerSize + 20;
    assert(reinterpret_cast<std::uintptr_t>(b) % 8 == 0);
    assert(reinterpret_cast<std::uintptr_t>(b) - reinterpret_cast<std::uintptr_t>(a) == expectedDistance);
    assert(allocator.getOffset() == expectedOffset);
}

// Exhaust the mapping and reject further allocations.
void test_capacity() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(allocator.getCapacity() - BumpAllocator::getHeaderSize(), 1);
    assert(a != nullptr);
    assert(allocator.getOffset() == allocator.getCapacity());
    void* b = allocator.allocate(1);
    assert(b == nullptr);
    assert(allocator.getOffset() == allocator.getCapacity());
}

// Reject invalid alignment values and accept a valid power of two.
void test_invalid_alignment() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100, 0);
    void* b = allocator.allocate(100, 3);
    assert(a == nullptr);
    assert(b == nullptr);
    assert(allocator.getOffset() == 0);
    void* c = allocator.allocate(100, 16);
    assert(c != nullptr);
    assert(reinterpret_cast<std::uintptr_t>(c) % 16 == 0);
    const std::size_t headerSize = BumpAllocator::getHeaderSize();
    const std::size_t effectiveAlignment = std::max(std::size_t{16}, BumpAllocator::getHeaderAlignment());
    const std::size_t expectedPadding = (effectiveAlignment - (headerSize % effectiveAlignment)) % effectiveAlignment;
    assert(allocator.getOffset() == expectedPadding + headerSize + 100);
}

// Reject oversized requests without arithmetic overflow.
void test_overflow() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(13);
    assert(a != nullptr);
    std::size_t temp = allocator.getOffset();
    void* b = allocator.allocate(std::numeric_limits<std::size_t>::max());
    assert(b == nullptr);
    assert(temp == allocator.getOffset());
}

// Verify independent mappings and allocator state.
void test_multiple_allocators() {
    BumpAllocator a(4096);
    BumpAllocator b(8192);

    void* p1 = a.allocate(100, 1);
    void* p2 = b.allocate(200, 1);
    assert(p1 != nullptr);
    assert(p2 != nullptr);
    assert(a.getOffset() == 100 + BumpAllocator::getHeaderSize());
    assert(b.getOffset() == 200 + BumpAllocator::getHeaderSize());
    assert(p1 != p2);
    assert(a.getCapacity() == 4096);
    assert(b.getCapacity() == 8192);
}

// Exercise scope-based cleanup (does not directly verify unmapping).
void test_raii() {
    {
        BumpAllocator allocator(4096);

        void* ptr = allocator.allocate(100);
        assert(ptr != nullptr);

    }
}

// Reject construction with zero capacity.
void test_zero_capacity() {
    bool exceptionThrown = false;

    try {
        BumpAllocator allocator(0);
    }
    catch (const std::invalid_argument&) {
        exceptionThrown = true;
    }

    assert(exceptionThrown);
}

// Reject requests whose alignment padding cannot fit.
void test_insufficient_padding() {
    BumpAllocator allocator(100);
    void* a = allocator.allocate(29, 1);
    assert(a != nullptr);
    std::size_t temp = allocator.getOffset();
    void* b = allocator.allocate(1, 128);
    assert(b == nullptr);
    assert(temp == allocator.getOffset());
}

// Support alignment larger than a typical page.
void test_large_alignment() {
    BumpAllocator allocator(16384);

    void* ptr = allocator.allocate(100, 8192);

    assert(ptr != nullptr);
    assert(reinterpret_cast<std::uintptr_t>(ptr) % 8192 == 0);
    assert(allocator.getOffset() <= allocator.getCapacity());
    assert(allocator.getOffset() >= 100);
}

// Verify independent payloads retain their written contents.
void test_read_write() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    void* b = allocator.allocate(100);
    assert(a != nullptr);
    assert(b != nullptr);
    std::memset(a, 1, 100);
    std::memset(b, 1, 100);
    assert(std::memcmp(a, b, 100) == 0);
    std::memset(b, 2, 100);
    unsigned char* p1 = static_cast<unsigned char*>(a);
    unsigned char* p2 = static_cast<unsigned char*>(b);
    for (std::size_t i = 0; i < 100; ++i) {
        assert(p1[i] == 1);
        assert(p2[i] == 2);
    }
}

// ---- Block metadata ----

// Inspect payload capacities and null-pointer behavior.
void test_block_size() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    assert(a != nullptr);
    void* b = allocator.allocate(200);
    assert(b != nullptr);
    void* c = allocator.allocate(50);
    assert(c != nullptr);
    assert(allocator.getBlockSize(a) == 100);
    assert(allocator.getBlockSize(b) == 200);
    assert(allocator.getBlockSize(c) == 50);
    assert(allocator.getBlockSize(nullptr) == 0);
}

// Inspect allocation status and null-pointer behavior.
void test_block_status() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    assert(a != nullptr);
    void* b = allocator.allocate(200);
    assert(b != nullptr);
    void* c = allocator.allocate(50);
    assert(c != nullptr);
    assert(!allocator.isBlockFree(a));
    assert(!allocator.isBlockFree(b));
    assert(!allocator.isBlockFree(c));
    assert(!allocator.isBlockFree(nullptr));
}

// Verify header and payload alignment across multiple requests.
void test_header_alignment() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(13, 1);
    void* b = allocator.allocate(25, 4);
    void* c = allocator.allocate(37, 16);
    void* d = allocator.allocate(50, 128);
    assert(a != nullptr);
    assert(b != nullptr);
    assert(c != nullptr);
    assert(d != nullptr);
    assert(allocator.isHeaderAligned(a));
    assert(allocator.isHeaderAligned(b));
    assert(allocator.isHeaderAligned(c));
    assert(allocator.isHeaderAligned(d));
    assert(reinterpret_cast<std::uintptr_t>(a) % 1 == 0);
    assert(reinterpret_cast<std::uintptr_t>(b) % 4 == 0);
    assert(reinterpret_cast<std::uintptr_t>(c) % 16 == 0);
    assert(reinterpret_cast<std::uintptr_t>(d) % 128 == 0);
    assert(!allocator.isHeaderAligned(nullptr));
}

// ---- Deallocation and reuse ----

// Mark a block free without changing its capacity or cursor.
void test_deallocate() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    assert(a != nullptr);
    void* b = allocator.allocate(200);
    assert(b != nullptr);
    void* c = allocator.allocate(50);
    assert(c != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(b);
    assert(allocator.getBlockSize(b) == 200);
    assert(allocator.getOffset() == previousOffset);
    assert(allocator.isBlockFree(b));
    assert(!allocator.isBlockFree(a));
    assert(!allocator.isBlockFree(c));
    allocator.deallocate(nullptr);
    assert(allocator.getOffset() == previousOffset);
}

// Track both allocated and free blocks in the linked list.
void test_block_count() {
    BumpAllocator allocator(4096);
    assert(allocator.getBlockCount() == 0);
    void* a = allocator.allocate(100);
    assert(a != nullptr);
    assert(allocator.getBlockCount() == 1);
    void* b = allocator.allocate(200);
    assert(b != nullptr);
    assert(allocator.getBlockCount() == 2);
    void* c = allocator.allocate(50);
    assert(c != nullptr);
    assert(allocator.getBlockCount() == 3);
    allocator.deallocate(b);
    assert(allocator.getBlockCount() == 3);
    void* d = allocator.allocate(3000);
    assert(d != nullptr);
    assert(allocator.getBlockCount() == 4);
    void* e = allocator.allocate(1000);
    assert(e == nullptr);
    assert(allocator.getBlockCount() == 4);
}

// Reuse a freed block without extending the mapping.
void test_memory_reuse() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    assert(a != nullptr);
    void* b = allocator.allocate(200);
    assert(b != nullptr);
    void* c = allocator.allocate(50);
    assert(c != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(b);
    assert(allocator.isBlockFree(b));
    void* d = allocator.allocate(150);
    assert(d != nullptr);
    assert(d == b);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator.isBlockFree(d));
    assert(allocator.getBlockCount() == 3);
    assert(allocator.getBlockSize(d) == 200);
}

// Select the first suitable block rather than the smallest or largest.
void test_first_fit() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    assert(a != nullptr);
    void* b = allocator.allocate(500);
    assert(b != nullptr);
    void* c = allocator.allocate(300);
    assert(c != nullptr);
    void* d = allocator.allocate(600);
    assert(d != nullptr);
    allocator.deallocate(b);
    allocator.deallocate(c);
    allocator.deallocate(d);
    const std::size_t previousOffset = allocator.getOffset();
    void* e = allocator.allocate(150);
    assert(e != nullptr);
    assert(e == b);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator.isBlockFree(e));
    assert(allocator.isBlockFree(c));
    assert(allocator.isBlockFree(d));
    assert(allocator.getBlockCount() == 4);
}

// Skip free blocks that are too small.
void test_insufficient_block_size() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    assert(a != nullptr);
    void* b = allocator.allocate(50);
    assert(b != nullptr);
    void* c = allocator.allocate(200);
    assert(c != nullptr);
    allocator.deallocate(b);
    allocator.deallocate(c);
    const std::size_t previousOffset = allocator.getOffset();
    void* d = allocator.allocate(150);
    assert(d != nullptr);
    assert(d == c);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator.isBlockFree(d));
    assert(allocator.isBlockFree(b));
    assert(allocator.getBlockCount() == 3);
    assert(allocator.getBlockSize(d) == 200);
}

// Skip free blocks with incompatible payload alignment.
void test_reuse_alignment() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100, 1);
    assert(a != nullptr);
    void* b = allocator.allocate(200, 64);
    assert(b != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    assert(reinterpret_cast<std::uintptr_t>(a) % 64 != 0);
    assert(reinterpret_cast<std::uintptr_t>(b) % 64 == 0);
    allocator.deallocate(a);
    allocator.deallocate(b);
    assert(allocator.isBlockFree(a));
    assert(allocator.isBlockFree(b));
    assert(allocator.getOffset() == previousOffset);
    void* c = allocator.allocate(50, 64);
    assert(c != nullptr);
    assert(c == b);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator.isBlockFree(c));
    assert(allocator.getBlockCount() == 2);
    assert(allocator.isBlockFree(a));
    assert(reinterpret_cast<std::uintptr_t>(c) % 64 == 0);
}

// Reuse existing storage even when the bump region is exhausted.
void test_reuse_when_full() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(allocator.getCapacity() - BumpAllocator::getHeaderSize(), 1);
    assert(a != nullptr);
    assert(allocator.getOffset() == allocator.getCapacity());
    void* b = allocator.allocate(1, 1);
    assert(b == nullptr);
    allocator.deallocate(a);
    assert(allocator.isBlockFree(a));
    void* c = allocator.allocate(100, 1);
    assert(c != nullptr);
    assert(c == a);
    assert(allocator.getOffset() == allocator.getCapacity());
    assert(!allocator.isBlockFree(c));
    assert(allocator.getBlockCount() == 1);
}

// ---- Pointer validation ----

// Reject a second deallocation of the same free block.
void test_double_free() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    const std::size_t previousOffset = allocator.getOffset();
    assert(a != nullptr);
    allocator.deallocate(a);
    assert(allocator.isBlockFree(a));
    assert(allocator.getOffset() == previousOffset);
    bool exceptionThrown = false;
    try {
        allocator.deallocate(a);
    } catch (const std::logic_error& e) {
        exceptionThrown = true;
        assert(std::string(e.what()) == "Double free detected");
    }
    assert(exceptionThrown);
    assert(allocator.isBlockFree(a));
    assert(allocator.getBlockCount() == 1);
    assert(allocator.getOffset() == previousOffset);
}

// Reject interior, foreign and unrelated pointers.
void test_invalid_pointer() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    const std::size_t previousOffset = allocator.getOffset();
    assert(a != nullptr);
    bool exceptionThrown = false;
    try {
        allocator.deallocate(static_cast<char*>(a) + 50);
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true;
        assert(std::string(e.what()) == "Invalid pointer");
    }
    assert(exceptionThrown);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator.isBlockFree(a));
    assert(allocator.getBlockCount() == 1);
    BumpAllocator allocator2(4096);
    void* b = allocator2.allocate(100);
    assert(b != nullptr);
    exceptionThrown = false;
    try {
        allocator.deallocate(b);
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true;
        assert(std::string(e.what()) == "Invalid pointer");
    }
    assert(exceptionThrown);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator2.isBlockFree(b));
    assert(allocator2.getBlockCount() == 1);
    int dummy;
    exceptionThrown = false;
    try {
        allocator.deallocate(&dummy);
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true;
        assert(std::string(e.what()) == "Invalid pointer");
    }
    assert(exceptionThrown);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator.isBlockFree(a));
    assert(allocator.getBlockCount() == 1);
}

// Reject invalid pointers in every metadata inspection method.
void test_invalid_metadata_access() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    const std::size_t previousOffset = allocator.getOffset();
    assert(a != nullptr);
    int dummy = 0;
    bool exceptionThrown = false;
    try {
        allocator.getBlockSize(&dummy);
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true;
        assert(std::string(e.what()) == "Invalid pointer");
    }
    assert(exceptionThrown);
    exceptionThrown = false;
    try {
        allocator.isBlockFree(&dummy);
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true;
        assert(std::string(e.what()) == "Invalid pointer");
    }
    assert(exceptionThrown);
    exceptionThrown = false;
    try {
        allocator.isHeaderAligned(&dummy);
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true;
        assert(std::string(e.what()) == "Invalid pointer");
    }
    assert(exceptionThrown);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator.isBlockFree(a));
    assert(allocator.getBlockCount() == 1);
    assert(allocator.getBlockSize(a) == 100);
}

// Run all regression tests with assertions enabled.
void tester() {
    test_zero_size();
    test_alignment();
    test_capacity();
    test_invalid_alignment();
    test_overflow();
    test_multiple_allocators();
    test_raii();
    test_zero_capacity();
    test_insufficient_padding();
    test_large_alignment();
    test_read_write();
    test_block_size();
    test_block_status();
    test_deallocate();
    test_block_count();
    test_header_alignment();
    test_memory_reuse();
    test_first_fit();
    test_insufficient_block_size();
    test_reuse_alignment();
    test_reuse_when_full();
    test_double_free();
    test_invalid_pointer();
    test_invalid_metadata_access();
}

int main() {
    tester();
    std::cout << "All tests passed!\n";

    return 0;
}
