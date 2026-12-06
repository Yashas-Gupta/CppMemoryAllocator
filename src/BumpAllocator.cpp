// Stage 3: Fixed-capacity allocator with First Fit reuse.
#include "BumpAllocator.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <new>
#include <stdexcept>

#include <sys/mman.h>

// Reserve a fixed-size anonymous read/write mapping.
bool BumpAllocator::initialize() {

    if (base != nullptr && base != MAP_FAILED) {
        return false;
    }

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

// Release the mapping and reset state only on success.
bool BumpAllocator::cleanup() {

    if (base == nullptr || base == MAP_FAILED) {
        return false;
    }

    if (munmap(base, capacity) == 0) {
        base = nullptr;
        offset = 0;
        head = nullptr;
        tail = nullptr;
        return true;
    }

    return false;
}

// First Fit: find a free block satisfying size and alignment.
BumpAllocator::BlockHeader* BumpAllocator::findFreeBlock(std::size_t size, std::size_t alignment) {
    BlockHeader* current = head;
    while (current != nullptr) {

        if (current->isFree && current->size >= size) {
            std::uintptr_t userAddress =
                reinterpret_cast<std::uintptr_t>(current) + sizeof(BlockHeader);

            if (userAddress % alignment == 0) {
                return current;
            }
        }
        current = current->next;
    }
    return nullptr;
}

// Validate an exact payload address without dereferencing the supplied pointer.
BumpAllocator::BlockHeader* BumpAllocator::findBlock(void* ptr) {
    BlockHeader* current = head;
    while (current != nullptr) {
        void* userPtr = reinterpret_cast<char*>(current) + sizeof(BlockHeader);
        if (ptr == userPtr) {
            return current;
        }
        current = current->next;
    }
    return nullptr;
}

// Acquire the mapping during construction (RAII).
BumpAllocator::BumpAllocator(std::size_t cap) : capacity(cap) {
    if (capacity == 0) {
        throw std::invalid_argument("Capacity must be greater than zero");
    }
    bool initialized = initialize();
    if (!initialized) {
        throw std::runtime_error("Failed to initialize allocator");
    }
}

// Release resources without throwing.
BumpAllocator::~BumpAllocator() noexcept {

    if (base != nullptr && base != MAP_FAILED) {
        bool cleaned = cleanup();

        if (!cleaned) {
            std::perror("munmap failed");
        }
    }
}

// Reuse a suitable free block first; otherwise extend the bump cursor.
void* BumpAllocator::allocate(std::size_t size, std::size_t alignment) {

    if (base == nullptr || base == MAP_FAILED || size == 0) {
        return nullptr;
    }

    if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
        return nullptr;
    }

    // Both the payload and its preceding header must be aligned.
    const std::size_t effectiveAlignment =
        std::max(alignment, alignof(BlockHeader));

    // Reuse preserves the original capacity and does not advance the cursor.
    BlockHeader* freeBlock = findFreeBlock(size, effectiveAlignment);

    if (freeBlock != nullptr) {
        freeBlock->isFree = false;
        return static_cast<void*>(reinterpret_cast<char*>(freeBlock) + sizeof(BlockHeader));
    }

    // No reusable block: check the unused portion of the mapping.
    const std::size_t remaining = capacity - offset;

    if (sizeof(BlockHeader) > remaining) {
        return nullptr;
    }

    const std::uintptr_t address =
        reinterpret_cast<std::uintptr_t>(base) + offset;

    const std::uintptr_t userAddress =
        address + sizeof(BlockHeader);

    // Layout: [alignment padding][BlockHeader][user payload].
    const std::size_t padding =
        (effectiveAlignment - (userAddress % effectiveAlignment)) % effectiveAlignment;

    // Subtraction-based checks avoid overflow from adding untrusted sizes.
    if (padding > remaining - sizeof(BlockHeader) ||
        size > remaining - sizeof(BlockHeader) - padding) {
        return nullptr;
    }

    offset += padding;

    // Start the header object lifetime in mapped storage using placement new.
    BlockHeader* header = new (static_cast<char*>(base) + offset)
        BlockHeader{size, false, nullptr};

    // Append in O(1) time, preserving address order.
    if (tail != nullptr) {
        tail->next = header;
    }
    tail = header;

    if (head == nullptr) {
        head = header;
    }

    // Advance past metadata, then reserve the requested payload.
    offset += sizeof(BlockHeader);

    void* ptr = static_cast<char*>(base) + offset;

    offset += size;
    return ptr;
}

// Mark a block free; reject invalid pointers and double frees.
void BumpAllocator::deallocate(void* ptr) {
    if (ptr == nullptr) {
        return;
    }
    BlockHeader* header = findBlock(ptr);
    if (header == nullptr) {
        throw std::invalid_argument("Invalid pointer");
    }
    if (header->isFree) {
        throw std::logic_error("Double free detected");
    }
    header->isFree = true;
}

// Return the current bump cursor.
std::size_t BumpAllocator::getOffset() const {
    return offset;
}

// Return the mapping capacity.
std::size_t BumpAllocator::getCapacity() const {
    return capacity;
}

// Inspect payload capacity, including freed blocks.
std::size_t BumpAllocator::getBlockSize(void* ptr) {
    if (ptr == nullptr) {
        return 0;
    }
    const BlockHeader* header = findBlock(ptr);
    if (header == nullptr) {
        throw std::invalid_argument("Invalid pointer");
    }
    return header->size;
}

// Report whether a known block is free.
bool BumpAllocator::isBlockFree(void* ptr) {
    if (ptr == nullptr) {
        return false;
    }
    const BlockHeader* header = findBlock(ptr);
    if (header == nullptr) {
        throw std::invalid_argument("Invalid pointer");
    }
    return header->isFree;
}

// Check the metadata alignment invariant.
bool BumpAllocator::isHeaderAligned(void* ptr) {
    if (ptr == nullptr) {
        return false;
    }
    const BlockHeader* header = findBlock(ptr);
    if (header == nullptr) {
        throw std::invalid_argument("Invalid pointer");
    }
    std::uintptr_t headerAddress = reinterpret_cast<std::uintptr_t>(header);
    return headerAddress % alignof(BlockHeader) == 0;
}

// Count all tracked blocks, including free blocks.
std::size_t BumpAllocator::getBlockCount() const {
    std::size_t count = 0;
    const BlockHeader* current = head;
    while (current != nullptr) {
        count++;
        current = current->next;
    }
    return count;
}
