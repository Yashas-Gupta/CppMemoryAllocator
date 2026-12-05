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
class BumpAllocator {
private:
    void* base = nullptr;
    std::size_t capacity;
    std::size_t offset = 0;

    bool initialize(){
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
    struct BlockHeader {
        std::size_t size;
        bool isFree;
    };
    BlockHeader* getHeader(void* ptr) {
        return reinterpret_cast<BlockHeader*>(
            static_cast<char*>(ptr) - sizeof(BlockHeader)
        );
    }
    

public:
    // Delete copy constructor to prevent copying
    BumpAllocator(const BumpAllocator&) = delete;
    // Delete copy assignment operator to prevent copying
    BumpAllocator& operator=(const BumpAllocator&) = delete;
    // Constructor to initialize the allocator with a given capacity
    explicit BumpAllocator(std::size_t cap) : capacity(cap) {
        if(capacity == 0){
            throw std::invalid_argument("Capacity must be greater than zero");
        }
        bool initialized = initialize() ;
        if(!initialized){
            throw std::runtime_error("Failed to initialize allocator");
        }
    } 
    // Destructor to clean up the allocated memory
    ~BumpAllocator() noexcept {
        // Clean up memory if it was allocated
        if(base != nullptr && base != MAP_FAILED){
            bool cleaned = cleanup() ; 
            // If cleanup fails, print an error message
            if(!cleaned){
                std::perror("munmap failed") ; 
            }
        }
    }
    // Method to get the current offset in the allocated memory
    std::size_t getOffset() const {
        return offset;
    }
    // Method to get the total capacity of the allocated memory
    std::size_t getCapacity() const {
        return capacity;
    }
    void* allocate(std::size_t size,
               std::size_t alignment = alignof(std::max_align_t)) {
        // Validate allocator state and requested size
        if (base == nullptr || base == MAP_FAILED || size == 0) {
            return nullptr;
        }

        // Validate alignment (must be a nonzero power of two)
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
            return nullptr;
        }

        // Calculate effective alignment
        const std::size_t effectiveAlignment =
            std::max(alignment, alignof(BlockHeader));

        // Check available capacity for the header
        const std::size_t remaining = capacity - offset;

        if (sizeof(BlockHeader) > remaining) {
            return nullptr;
        }

        // Calculate current and potential user addresses
        const std::uintptr_t address =
            reinterpret_cast<std::uintptr_t>(base) + offset;

        const std::uintptr_t userAddress =
            address + sizeof(BlockHeader);

        // Calculate alignment padding
        const std::size_t padding =
            (effectiveAlignment - (userAddress % effectiveAlignment))
            % effectiveAlignment;

        // Check available capacity for padding and user memory
        if (padding > remaining - sizeof(BlockHeader) ||
            size > remaining - sizeof(BlockHeader) - padding) {
            return nullptr;
        }

        // Skip padding
        offset += padding;

        // Construct block Header
        new (static_cast<char*>(base) + offset) BlockHeader{size, false};
        
        // Move offset past the header
        offset += sizeof(BlockHeader);
        
        // Get the user pointer
        void* ptr = static_cast<char*>(base) + offset;
        // Advance cursor
        offset += size;
        return ptr;
    }
    std::size_t getBlockSize(void* ptr) {
        if (ptr == nullptr) {
            return 0;
        }
        BlockHeader* header = getHeader(ptr);
        return header->size;
    }
    bool isBlockFree(void* ptr) {
        if (ptr == nullptr) {
            return false;
        }
        BlockHeader* header = getHeader(ptr);
        return header->isFree;
    }
    bool isHeaderAligned(void* ptr) {
        if(ptr == nullptr) {
            return false;
        }
        BlockHeader* header = getHeader(ptr);
        std::uintptr_t headerAddress = reinterpret_cast<std::uintptr_t>(header);
        return headerAddress % alignof(BlockHeader) == 0;
    }
    static constexpr std::size_t getHeaderSize() noexcept {
        return sizeof(BlockHeader);
    }
    static constexpr std::size_t getHeaderAlignment() noexcept {
        return alignof(BlockHeader);
    }
};
static_assert(!std::is_copy_constructible_v<BumpAllocator>);
static_assert(!std::is_copy_assignable_v<BumpAllocator>);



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
    assert(allocator.getOffset() == 100 + BumpAllocator::getHeaderSize()) ; 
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

    void* p1 = a.allocate(100);
    void* p2 = b.allocate(200);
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

int main() {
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
    test_header_alignment() ; 
    std::cout << "All tests passed!\n";

    return 0;
}