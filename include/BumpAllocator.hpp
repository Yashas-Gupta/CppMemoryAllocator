#pragma once

#include <cstddef>

class BumpAllocator {
private:
    // Block metadata
    struct BlockHeader {
        std::size_t size;
        bool isFree;
        BlockHeader* next;
    };

    // Allocator state
    void* base = nullptr;
    std::size_t capacity;
    std::size_t offset = 0;

    // Linked list of memory blocks
    BlockHeader* head = nullptr;
    BlockHeader* tail = nullptr;

    // Internal helpers
    bool initialize();
    bool cleanup();

    BlockHeader* findFreeBlock(std::size_t size, std::size_t alignment);
    BlockHeader* findBlock(void* ptr);

public:
    // Construction and destruction
    explicit BumpAllocator(std::size_t cap);
    ~BumpAllocator() noexcept;

    // Prevent copying
    BumpAllocator(const BumpAllocator&) = delete;
    BumpAllocator& operator=(const BumpAllocator&) = delete;

    // Memory management
    void* allocate(
        std::size_t size,
        std::size_t alignment = alignof(std::max_align_t)
    );

    void deallocate(void* ptr);

    // Allocator inspection
    std::size_t getOffset() const;
    std::size_t getCapacity() const;
    std::size_t getBlockCount() const;

    // Block inspection
    std::size_t getBlockSize(void* ptr);
    bool isBlockFree(void* ptr);
    bool isHeaderAligned(void* ptr);

    // Header properties
    static constexpr std::size_t getHeaderSize() noexcept {
        return sizeof(BlockHeader);
    }

    static constexpr std::size_t getHeaderAlignment() noexcept {
        return alignof(BlockHeader);
    }
};