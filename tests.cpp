#include "allocator.hpp"
#include <iostream>
#include <cstddef>
#include <cstdint>
#include <sys/mman.h>
#include <cassert> 
#include <limits> 
#include <cstdio>
#include <stdexcept>
#include <cstring>
#include <type_traits>
#include <algorithm>
#include <new>
#include <string>


// Test if the allocator returns nullptr for zero size allocation and does not change the offset
void test_zero_size() {
    BumpAllocator allocator(4096);

    void* ptr = allocator.allocate(0);

    assert(ptr == nullptr);
    assert(allocator.getOffset() == 0);
}

// Test allocation alignment and offset calculation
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

// Test if the allocator correctly handles capacity limits and returns nullptr when exceeding capacity
void test_capacity(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(allocator.getCapacity() - BumpAllocator::getHeaderSize(),1);
    assert(a != nullptr);
    assert(allocator.getOffset() == allocator.getCapacity());
    void* b = allocator.allocate(1);
    assert(b == nullptr);
    assert(allocator.getOffset() == allocator.getCapacity());
}

// Test if the allocator correctly handles invalid alignment values and does not change the offset
void test_invalid_alignment(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100,0) ; 
    void* b = allocator.allocate(100,3) ; 
    assert(a == nullptr) ; 
    assert(b == nullptr) ; 
    assert(allocator.getOffset() == 0) ; 
    void* c = allocator.allocate(100,16) ; 
    assert(c != nullptr) ; 
    assert(reinterpret_cast<std::uintptr_t>(c)%16 == 0) ; 
    const std::size_t headerSize = BumpAllocator::getHeaderSize();
    const std::size_t effectiveAlignment = std::max(std::size_t{16}, BumpAllocator::getHeaderAlignment());
    const std::size_t expectedPadding = (effectiveAlignment - (headerSize % effectiveAlignment)) % effectiveAlignment;
    assert(allocator.getOffset() == expectedPadding + headerSize + 100);
}

// Test if the allocator correctly handles overflow scenarios and does not change the offset
void test_overflow(){
    BumpAllocator allocator(4096) ;
    void* a = allocator.allocate(13) ; 
    assert(a != nullptr) ; 
    std::size_t temp = allocator.getOffset() ; 
    void* b = allocator.allocate(std::numeric_limits<std::size_t>::max()) ;
    assert(b == nullptr) ; 
    assert(temp == allocator.getOffset()) ; 
}

// Test if multiple allocators can coexist and manage their own memory independently
void test_multiple_allocators() {
    BumpAllocator a(4096);
    BumpAllocator b(8192);

    void* p1 = a.allocate(100,1);
    void* p2 = b.allocate(200,1);
    assert(p1 != nullptr);
    assert(p2 != nullptr);
    assert(a.getOffset() == 100 + BumpAllocator::getHeaderSize());
    assert(b.getOffset() == 200 + BumpAllocator::getHeaderSize());
    assert(p1 != p2) ; 
    assert(a.getCapacity() == 4096) ;
    assert(b.getCapacity() == 8192) ;
}

// Test if the allocator correctly cleans up resources when going out of scope
void test_raii() {
    {
        BumpAllocator allocator(4096);

        void* ptr = allocator.allocate(100);
        assert(ptr != nullptr);

    } 
}

// Test if the allocator throws an exception when initialized with zero capacity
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

// Test if the allocator correctly handles insufficient padding for alignment and does not change the offset
void test_insufficient_padding(){
    BumpAllocator allocator(100) ;
    void* a = allocator.allocate(29,1) ; 
    assert(a != nullptr) ;
    std::size_t temp = allocator.getOffset() ;
    void* b = allocator.allocate(1,128) ; 
    assert(b == nullptr) ;
    assert(temp == allocator.getOffset()) ;
}

// Test if the allocator correctly handles large alignment requirements and updates the offset accordingly
void test_large_alignment() {
    BumpAllocator allocator(16384);

    void* ptr = allocator.allocate(100, 8192);

    assert(ptr != nullptr);
    assert(reinterpret_cast<std::uintptr_t>(ptr) % 8192 == 0);
    assert(allocator.getOffset() <= allocator.getCapacity());
    assert(allocator.getOffset() >= 100);
}

// Test if the allocator correctly reads and writes data to allocated memory and maintains data integrity
void test_read_write() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    void* b = allocator.allocate(100);
    assert(a != nullptr);
    assert(b != nullptr);
    std::memset(a, 1, 100);
    std::memset(b, 1, 100);
    assert(std::memcmp(a,b,100) == 0) ; 
    std::memset(b, 2, 100);
    unsigned char* p1 = static_cast<unsigned char*>(a);
    unsigned char* p2 = static_cast<unsigned char*>(b);
    for (std::size_t i = 0; i < 100; ++i) {
        assert(p1[i] == 1);
        assert(p2[i] == 2);
    }
}
// Test if the allocator correctly retrieves the size of allocated blocks and handles nullptr appropriately
void test_block_size(){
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

// Test if the allocator correctly identifies the status (free or allocated) of blocks and handles nullptr appropriately
void test_block_status(){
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

// Test if the allocator correctly checks header alignment for allocated blocks and handles nullptr appropriately
void test_header_alignment() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(13,1) ; 
    void* b = allocator.allocate(25,4) ; 
    void* c = allocator.allocate(37,16) ; 
    void* d = allocator.allocate(50,128) ;
    assert(a != nullptr) ;
    assert(b != nullptr) ;
    assert(c != nullptr) ;
    assert(d != nullptr) ;
    assert(allocator.isHeaderAligned(a)) ;
    assert(allocator.isHeaderAligned(b)) ;
    assert(allocator.isHeaderAligned(c)) ;
    assert(allocator.isHeaderAligned(d)) ;
    assert(reinterpret_cast<std::uintptr_t>(a) % 1 == 0);
    assert(reinterpret_cast<std::uintptr_t>(b) % 4 == 0);
    assert(reinterpret_cast<std::uintptr_t>(c) % 16 == 0);
    assert(reinterpret_cast<std::uintptr_t>(d) % 128 == 0);
    assert(!allocator.isHeaderAligned(nullptr));
}

// Test if the allocator correctly deallocates blocks and maintains the correct offset and block status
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

// Test if the allocator correctly counts the number of allocated blocks and handles deallocation appropriately
void test_block_count() {
    BumpAllocator allocator(4096);
    assert(allocator.getBlockCount() == 0);
    void* a = allocator.allocate(100) ; 
    assert(a != nullptr) ;
    assert(allocator.getBlockCount() == 1);
    void* b = allocator.allocate(200) ;
    assert(b != nullptr) ;
    assert(allocator.getBlockCount() == 2);
    void* c = allocator.allocate(50) ;
    assert(c != nullptr) ;
    assert(allocator.getBlockCount() == 3);
    allocator.deallocate(b) ;
    assert(allocator.getBlockCount() == 3);
    void* d = allocator.allocate(3000) ; 
    assert(d != nullptr) ;
    assert(allocator.getBlockCount() == 4);
    void* e = allocator.allocate(1000) ; 
    assert(e == nullptr) ;
    assert(allocator.getBlockCount() == 4);
}

// Test if the allocator correctly reuses memory from deallocated blocks and maintains the correct offset and block status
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
    assert(allocator.getBlockCount() == 4);
    assert(allocator.getBlockSize(d) == 152);
}

// Test if the allocator correctly implements the first-fit allocation strategy and reuses freed blocks appropriately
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
    allocator.deallocate(d);
    const std::size_t previousOffset = allocator.getOffset();
    void* e = allocator.allocate(150);
    assert(e != nullptr);
    assert(e == b);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator.isBlockFree(e));
    assert(!allocator.isBlockFree(c));
    assert(allocator.isBlockFree(d));
    assert(allocator.getBlockCount() == 5);
}

// Test if the allocator correctly handles insufficient block size for reuse and maintains the correct offset and block status
void test_insufficient_block_size(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100);
    assert(a != nullptr);
    void* b = allocator.allocate(50);
    assert(b != nullptr);
    void* separator = allocator.allocate(100);
    assert(separator != nullptr);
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
    assert(allocator.getBlockCount() == 5);
    assert(allocator.getBlockSize(d) == 152);
}

// Test if the allocator correctly reuses memory from deallocated blocks with specific alignment requirements and maintains the correct offset and block status
void test_reuse_alignment() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100,1);
    assert(a != nullptr);
    void* separator = allocator.allocate(100,1);
    assert(separator != nullptr);
    void* b = allocator.allocate(200,64);
    assert(b != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    assert(reinterpret_cast<std::uintptr_t>(a) % 64 != 0);
    assert(reinterpret_cast<std::uintptr_t>(b) % 64 == 0);
    allocator.deallocate(a);
    allocator.deallocate(b);
    assert(allocator.isBlockFree(a));
    assert(allocator.isBlockFree(b));
    assert(allocator.getOffset() == previousOffset);
    void* c = allocator.allocate(50,64);
    assert(c != nullptr);
    assert(c == b);
    assert(allocator.getOffset() == previousOffset);
    assert(!allocator.isBlockFree(c));
    assert(allocator.getBlockCount() == 4);
    assert(allocator.isBlockFree(a));
    assert(!allocator.isBlockFree(separator));
    assert(reinterpret_cast<std::uintptr_t>(c) % 64 == 0);
}

// Test if the allocator correctly reuses memory from deallocated blocks when the allocator is full and maintains the correct offset and block status
void test_reuse_when_full() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(allocator.getCapacity() - BumpAllocator::getHeaderSize(), 1);
    assert(a != nullptr);
    assert(allocator.getOffset() == allocator.getCapacity());
    void* b = allocator.allocate(1, 1);
    assert(b == nullptr);
    allocator.deallocate(a);
    assert(allocator.isBlockFree(a));
    void* c = allocator.allocate(100,1) ; 
    assert(c != nullptr) ;
    assert(c == a) ;
    assert(allocator.getOffset() == allocator.getCapacity());
    assert(!allocator.isBlockFree(c));
    assert(allocator.getBlockCount() == 2);
}

// Test if the allocator correctly detects double free attempts and maintains the correct offset and block status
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

// Test if the allocator correctly handles invalid pointer deallocation attempts and maintains the correct offset and block status
void test_invalid_pointer() {
    BumpAllocator allocator(4096) ; 
    void* a = allocator.allocate(100) ;
    const std::size_t previousOffset = allocator.getOffset();
    assert(a != nullptr) ;
    bool exceptionThrown = false ;
    try {
        allocator.deallocate(static_cast<char*>(a) + 50) ;
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true ;
        assert(std::string(e.what()) == "Invalid pointer") ;
    }
    assert(exceptionThrown) ;
    assert(allocator.getOffset() == previousOffset) ;
    assert(!allocator.isBlockFree(a)) ;
    assert(allocator.getBlockCount() == 1) ;
    BumpAllocator allocator2(4096) ;
    void* b = allocator2.allocate(100) ;
    assert(b != nullptr) ;
    exceptionThrown = false ;
    try {
        allocator.deallocate(b) ;
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true ;
        assert(std::string(e.what()) == "Invalid pointer") ;
    }
    assert(exceptionThrown) ;
    assert(allocator.getOffset() == previousOffset) ;
    assert(!allocator2.isBlockFree(b)) ;
    assert(allocator2.getBlockCount() == 1) ;
    int dummy ;
    exceptionThrown = false ;
    try {
        allocator.deallocate(&dummy) ;
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true ;
        assert(std::string(e.what()) == "Invalid pointer") ;
    }
    assert(exceptionThrown) ;
    assert(allocator.getOffset() == previousOffset) ;
    assert(!allocator.isBlockFree(a)) ;
    assert(allocator.getBlockCount() == 1) ;
}

// Test if the allocator correctly handles invalid metadata access attempts and maintains the correct offset and block status
void test_invalid_metadata_access() {
    BumpAllocator allocator(4096) ; 
    void* a = allocator.allocate(100) ;
    const std::size_t previousOffset = allocator.getOffset();
    assert(a != nullptr) ;
    int dummy = 0 ;
    bool exceptionThrown = false ;
    try {
        allocator.getBlockSize(&dummy) ;
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true ;
        assert(std::string(e.what()) == "Invalid pointer") ;
    }
    assert(exceptionThrown) ;
    exceptionThrown = false ;
    try {
        allocator.isBlockFree(&dummy) ;
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true ;
        assert(std::string(e.what()) == "Invalid pointer") ;
    }
    assert(exceptionThrown) ;
    exceptionThrown = false ;
    try {
        allocator.isHeaderAligned(&dummy) ;
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true ;
        assert(std::string(e.what()) == "Invalid pointer") ;
    }
    assert(exceptionThrown) ;
    assert(allocator.getOffset() == previousOffset) ;
    assert(!allocator.isBlockFree(a)) ;
    assert(allocator.getBlockCount() == 1) ;
    assert(allocator.getBlockSize(a) == 100);
}

// Test if the allocator correctly splits blocks when allocating smaller sizes and maintains the correct offset and block status
void test_block_splitting(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(512) ; 
    assert(a != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(a);
    assert(allocator.isBlockFree(a));
    void* b = allocator.allocate(128) ;
    assert(b != nullptr);
    assert(b == a);
    assert(!allocator.isBlockFree(b));
    assert(allocator.getBlockCount() == 2);
    assert(allocator.getBlockSize(b) == 128);
    assert(allocator.getOffset() == previousOffset);
}

// Test if the allocator can completely reuse a split block
void test_split_block_reuse(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(512,1);
    assert(a != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(a);
    assert(allocator.isBlockFree(a));
    void* b = allocator.allocate(128,1);
    assert(b != nullptr);
    assert(b == a);
    assert(!allocator.isBlockFree(b));
    assert(allocator.getBlockCount() == 2);
    assert(allocator.getBlockSize(b) == 128);
    assert(allocator.getOffset() == previousOffset);
    size_t remainingSize = 512 - 128 - BumpAllocator::getHeaderSize();
    void* c = allocator.allocate(remainingSize,1);
    assert(c != nullptr);
    assert(c == static_cast<char*>(b) + 128 + BumpAllocator::getHeaderSize());
    assert(!allocator.isBlockFree(c));
    assert(allocator.getBlockCount() == 2);
    assert(allocator.getBlockSize(c) == remainingSize);
    assert(allocator.getOffset() == previousOffset);
}

// test if the allocator doesnt split when there is insufficient space for a new header and minimum payload
void test_no_split_insufficient_space(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(512,1);
    assert(a != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(a);
    assert(allocator.isBlockFree(a));
    void* b = allocator.allocate(488,1);
    assert(b != nullptr);
    assert(b == a);
    assert(!allocator.isBlockFree(b));
    assert(allocator.getBlockCount() == 1);
    assert(allocator.getBlockSize(b) == 512);
    assert(allocator.getOffset() == previousOffset);
}


// test if the allocator splits when the remaining space is exactly enough for a new header and minimum payload
void test_split_exact_threshold(){
    BumpAllocator allocator(4096) ; 
    void* a = allocator.allocate(512,1) ;
    assert(a != nullptr) ;
    const std::size_t previousOffset = allocator.getOffset() ;
    allocator.deallocate(a) ;
    assert(allocator.isBlockFree(a)) ;
    const std::size_t minimumPayload = 
        BumpAllocator::getHeaderAlignment();
    const std::size_t requestedSize =
        512 - BumpAllocator::getHeaderSize() - minimumPayload;
    void* b = allocator.allocate(requestedSize,1) ;
    assert(b != nullptr) ;
    assert(b == a) ;
    assert(!allocator.isBlockFree(b)) ;
    assert(allocator.getBlockCount() == 2) ;
    assert(allocator.getBlockSize(b) == requestedSize) ;
    assert(allocator.getOffset() == previousOffset) ;
    void *c = allocator.allocate(minimumPayload,1) ;
    assert(c != nullptr) ;
    assert(c == static_cast<char*>(b) + requestedSize + BumpAllocator::getHeaderSize()) ;
    assert(!allocator.isBlockFree(c)) ;
    assert(allocator.getBlockCount() == 2) ;
    assert(allocator.getBlockSize(c) == minimumPayload) ;
    assert(allocator.getOffset() == previousOffset) ;
}



// Test splitting with an unaligned requested payload size
void test_split_alignment() {
    BumpAllocator allocator(4096);

    void* a = allocator.allocate(512, 1);
    assert(a != nullptr);

    const std::size_t previousOffset = allocator.getOffset();

    allocator.deallocate(a);
    assert(allocator.isBlockFree(a));

    const std::size_t alignment = BumpAllocator::getHeaderAlignment();
    const std::size_t headerSize = BumpAllocator::getHeaderSize();
    const std::size_t requestedSize = 101;

    const std::size_t padding =
        (alignment - (requestedSize % alignment)) % alignment;

    const std::size_t alignedSize = requestedSize + padding;

    void* b = allocator.allocate(requestedSize, 1);

    assert(b != nullptr);
    assert(b == a);
    assert(!allocator.isBlockFree(b));
    assert(allocator.isHeaderAligned(b));
    assert(allocator.getBlockCount() == 2);
    assert(allocator.getBlockSize(b) == alignedSize);
    assert(allocator.getOffset() == previousOffset);

    const std::size_t remainingSize =
        512 - alignedSize - headerSize;

    void* c = allocator.allocate(remainingSize, 1);

    assert(c != nullptr);
    assert(c == static_cast<char*>(b) + alignedSize + headerSize);
    assert(!allocator.isBlockFree(c));
    assert(allocator.isHeaderAligned(c));
    assert(allocator.getBlockSize(c) == remainingSize);
    assert(allocator.getBlockCount() == 2);
    assert(allocator.getOffset() == previousOffset);
}

// Test whether tail is correctly updated after splitting the last block
void test_split_tail_update() {
    BumpAllocator allocator(4096);

    void* a = allocator.allocate(512, 1);
    assert(a != nullptr);

    const std::size_t previousOffset = allocator.getOffset();

    allocator.deallocate(a);
    assert(allocator.isBlockFree(a));

    void* b = allocator.allocate(128, 1);
    assert(b != nullptr);
    assert(b == a);
    assert(!allocator.isBlockFree(b));
    assert(allocator.getBlockCount() == 2);
    assert(allocator.getBlockSize(b) == 128);
    assert(allocator.getOffset() == previousOffset);

    void* c = allocator.allocate(512, 1);
    assert(c != nullptr);
    assert(c != b);
    assert(!allocator.isBlockFree(c));
    assert(allocator.getBlockCount() == 3);
    assert(allocator.getOffset() > previousOffset);

    const std::size_t offsetAfterFreshAllocation =
        allocator.getOffset();

    const std::size_t remainingSize =
        512 - 128 - BumpAllocator::getHeaderSize();

    void* d = allocator.allocate(remainingSize, 1);

    assert(d != nullptr);
    assert(d == static_cast<char*>(b)
                + 128 + BumpAllocator::getHeaderSize());
    assert(d != c);
    assert(!allocator.isBlockFree(d));
    assert(allocator.getBlockSize(d) == remainingSize);
    assert(allocator.getBlockCount() == 3);
    assert(allocator.getOffset() == offsetAfterFreshAllocation);
}

// Test data integrity and metadata after splitting a block
void test_split_data_integrity() {
    BumpAllocator allocator(4096);

    void* a = allocator.allocate(512, 1);
    assert(a != nullptr);

    const std::size_t previousOffset = allocator.getOffset();

    allocator.deallocate(a);
    assert(allocator.isBlockFree(a));

    void* b = allocator.allocate(128, 1);
    assert(b != nullptr);
    assert(b == a);

    const std::size_t remainingSize =
        512 - 128 - BumpAllocator::getHeaderSize();

    void* c = allocator.allocate(remainingSize, 1);
    assert(c != nullptr);
    assert(c == static_cast<char*>(b)
                + 128 + BumpAllocator::getHeaderSize());

    std::memset(b, 1, 128);
    std::memset(c, 2, remainingSize);

    unsigned char* p1 = static_cast<unsigned char*>(b);
    unsigned char* p2 = static_cast<unsigned char*>(c);

    for (std::size_t i = 0; i < 128; ++i) {
        assert(p1[i] == 1);
    }

    for (std::size_t i = 0; i < remainingSize; ++i) {
        assert(p2[i] == 2);
    }

    assert(allocator.getBlockSize(b) == 128);
    assert(allocator.getBlockSize(c) == remainingSize);
    assert(!allocator.isBlockFree(b));
    assert(!allocator.isBlockFree(c));
    assert(allocator.isHeaderAligned(b));
    assert(allocator.isHeaderAligned(c));
    assert(allocator.getBlockCount() == 2);
    assert(allocator.getOffset() == previousOffset);
}

// Test basic forward coalescing functionality of the allocator
void test_forward_coalescing(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(128,1);
    assert(a != nullptr);
    void* b = allocator.allocate(256,1);
    assert(b != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(b);
    allocator.deallocate(a);
    assert(allocator.getBlockCount() == 1);
    assert(allocator.isBlockFree(a));
    assert(allocator.getOffset() == previousOffset);
    assert(allocator.getBlockSize(a) == 128 + 256 + BumpAllocator::getHeaderSize());
}


// Test basic backward coalescing functionality of the allocator
void test_backward_coalescing(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(128,1);
    assert(a != nullptr);
    void* b = allocator.allocate(256,1);
    assert(b != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(a);
    allocator.deallocate(b);
    assert(allocator.getBlockCount() == 1);
    assert(allocator.isBlockFree(a));
    assert(allocator.getOffset() == previousOffset);
    assert(allocator.getBlockSize(a) == 128 + 256 + BumpAllocator::getHeaderSize());
}

// Test coalescing of three adjacent blocks in the allocator
void test_three_block_coalescing() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(128, 1);
    assert(a != nullptr);
    void* b = allocator.allocate(256, 1);
    assert(b != nullptr);
    void* c = allocator.allocate(384, 1);
    assert(c != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(a);
    allocator.deallocate(c);
    assert(allocator.getBlockCount() == 3);
    allocator.deallocate(b);
    assert(allocator.getBlockCount() == 1);
    assert(allocator.isBlockFree(a));
    assert(allocator.getOffset() == previousOffset);
    assert(allocator.getBlockSize(a) == 128 + 256 + 384 + 2 * BumpAllocator::getHeaderSize());
}

// Test coalescing of two adjacent blocks with padding due to alignment requirements
void test_coalescing_padding(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(101, 1);
    assert(a != nullptr);
    void* b = allocator.allocate(256, 1);
    assert(b != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    const std::size_t alignment = BumpAllocator::getHeaderAlignment();
    const std::size_t padding = (alignment - (101 % alignment)) % alignment;
    allocator.deallocate(b);
    allocator.deallocate(a);
    assert(allocator.getBlockCount() == 1);
    assert(allocator.isBlockFree(a));
    assert(allocator.getOffset() == previousOffset);
    assert(allocator.getBlockSize(a) == 101 + padding + 256 + BumpAllocator::getHeaderSize());
}

// Test coalescing of two adjacent blocks and reusing the coalesced block for a larger allocation
void test_coalesced_block_reuse(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(128, 1);
    assert(a != nullptr);
    void* b = allocator.allocate(256, 1);
    assert(b != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(a);
    allocator.deallocate(b);
    assert(allocator.getBlockCount() == 1);
    assert(allocator.isBlockFree(a));
    void* c = allocator.allocate(300,1) ; 
    assert(c != nullptr) ;
    assert(c == a) ;
    assert(!allocator.isBlockFree(c)) ;
    assert(allocator.getOffset() == previousOffset) ;
    assert(allocator.getBlockCount() == 2) ;
    const std::size_t align = BumpAllocator::getHeaderAlignment() ;
    assert(allocator.getBlockSize(c) == 300 + ( align - (300 % align)) % align) ;
}

// Test coalescing of two adjacent blocks and updating the tail pointer correctly after coalescing
void test_coalescing_tail_update(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(128, 1);
    assert(a != nullptr);
    void* b = allocator.allocate(256, 1);
    assert(b != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    allocator.deallocate(a);
    allocator.deallocate(b);
    assert(allocator.getBlockCount() == 1);
    assert(allocator.isBlockFree(a));
    assert(allocator.getOffset() == previousOffset);
    void* c = allocator.allocate(512,1) ;
    assert(c != nullptr) ;
    assert(c != a) ;
    assert(!allocator.isBlockFree(c)) ;
    assert(allocator.getBlockCount() == 2) ;
    assert(allocator.getBlockSize(c) == 512) ;
    assert(allocator.getOffset() > previousOffset) ;
    assert(allocator.isBlockFree(a)) ;
}

void test_coalesced_invalid_pointer(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(128, 1);
    assert(a != nullptr);
    void* b = allocator.allocate(256, 1);
    assert(b != nullptr);
    allocator.deallocate(a);
    allocator.deallocate(b);
    const std::size_t previousOffset = allocator.getOffset();
    const std::size_t previousSize = allocator.getBlockSize(a);
    bool exceptionThrown = false;
    try {
        allocator.deallocate(b) ; 
    } catch (const std::invalid_argument& e) {
        exceptionThrown = true;
        assert(std::string(e.what()) == "Invalid pointer");
    }
    assert(exceptionThrown);
    assert(allocator.getBlockCount() == 1);
    assert(allocator.isBlockFree(a));
    assert(allocator.getOffset() == previousOffset);
    assert(allocator.getBlockSize(a) == previousSize) ;
}

void test_coalescing_data_integrity(){
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(128, 1);
    assert(a != nullptr);
    void* b = allocator.allocate(128, 1);
    assert(b != nullptr);
    void* c = allocator.allocate(128, 1);
    assert(c != nullptr);
    void* d = allocator.allocate(128, 1);
    assert(d != nullptr);
    const std::size_t previousOffset = allocator.getOffset();
    std::memset(a, 1, 128);
    std::memset(d,2,128) ; 
    allocator.deallocate(b);
    allocator.deallocate(c);
    assert(allocator.getBlockCount() == 3);
    void* e = allocator.allocate(256,1) ;
    assert(allocator.getOffset() == previousOffset);
    assert(e != nullptr) ;
    assert(e == b) ;
    assert(!allocator.isBlockFree(e)) ;
    assert(allocator.getBlockCount() == 3) ;
    std::memset(e, 3, 256);
    for (std::size_t i = 0; i < 128; ++i) {
        assert(static_cast<unsigned char*>(a)[i] == 1);
        assert(static_cast<unsigned char*>(d)[i] == 2);
    }
    for (std::size_t i = 0; i < 256; ++i) {
        assert(static_cast<unsigned char*>(e)[i] == 3);
    }
    assert(!allocator.isBlockFree(a));
    assert(!allocator.isBlockFree(d));
    assert(!allocator.isBlockFree(e));
}

void tester(){
    std::cout << 1 ; 
    test_zero_size();
    std::cout << 2 ;
    test_alignment();
    std::cout << 3 ;
    test_capacity();
    std::cout << 4 ;
    test_invalid_alignment();
    std::cout << 5 ;
    test_overflow();
    std::cout << 6 ;
    test_multiple_allocators();
    std::cout << 7 ;
    test_raii();
    std::cout << 8 ;
    test_zero_capacity();
    std::cout << 9 ;
    test_insufficient_padding();
    std::cout << 10 ;
    test_large_alignment();
    std::cout << 11 ;
    test_read_write();
    std::cout << 12 ;
    test_block_size();
    std::cout << 13 ;
    test_block_status();
    std::cout << 14 ;
    test_deallocate();
    std::cout << 15 ;
    test_block_count();
    std::cout << 16 ;
    test_header_alignment() ;   
    std::cout << 17 ;
    test_memory_reuse() ;
    std::cout << 18 ;
    test_first_fit() ;
    std::cout << 19 ;
    test_insufficient_block_size() ;
    std::cout << 20 ;
    test_reuse_alignment() ;
    std::cout << 21 ;
    test_reuse_when_full() ;
    std::cout << 22 ;
    test_double_free() ;
    std::cout << 23 ;
    test_invalid_pointer() ;
    std::cout << 24 ;
    test_invalid_metadata_access() ;
    std::cout << 25 ;
    test_block_splitting() ;
    std::cout << 26 ;
    test_split_block_reuse() ;
    std::cout << 27 ;
    test_no_split_insufficient_space() ;
    std::cout << 28 ;
    test_split_exact_threshold() ;
    std::cout << 29 ;
    test_split_alignment() ;
    std::cout << 30 ;
    test_split_tail_update() ;
    std::cout << 31 ;
    test_split_data_integrity() ;
    std::cout << 32 ;
    test_forward_coalescing() ;
    std::cout << 33 ;
    test_backward_coalescing() ;
    std::cout << 34 ;
    test_three_block_coalescing() ;
    std::cout << 35 ;
    test_coalescing_padding() ;
    std::cout << 36 ;
    test_coalesced_block_reuse() ;
    std::cout << 37 ;
    test_coalescing_tail_update() ;
    std::cout << 38 ;
    test_coalesced_invalid_pointer() ;
    std::cout << 39 ;
    test_coalescing_data_integrity() ;
}

int main() {
    tester();
    std::cout << "All tests passed!\n";

    return 0;
}