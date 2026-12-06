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
            head = nullptr;
            tail = nullptr;
            return true ; 
        }
        // Unmapping failed
        return false;
    }
    // Structure to represent the header of each allocated block
    struct BlockHeader {
        std::size_t size; // Payload capacity of the block
        bool isFree;
        BlockHeader* next;
    };
    // Pointers to the head and tail of the linked list of block headers
    BlockHeader* head = nullptr;
    BlockHeader* tail = nullptr;
    // Method to find a free block that fits the requested size and alignment
    BlockHeader* findFreeBlock(std::size_t size,std::size_t alignment) {
        BlockHeader* current = head;
        while(current != nullptr) {
            // Check if the block is free and large enough
            if(current->isFree && current->size >= size){
               std::uintptr_t userAddress = reinterpret_cast<std::uintptr_t>(current) + sizeof(BlockHeader);
               // Check if the user address is aligned
               if(userAddress % alignment == 0) {
                    return current;
                }
            }
            current = current->next;
        }
        return nullptr;
    }
    // Method to find the block header corresponding to a given user pointer
    BlockHeader* findBlock(void* ptr){
        BlockHeader* current = head ; 
        while(current != nullptr){
            void* userPtr = reinterpret_cast<char*>(current) + sizeof(BlockHeader);
            if(ptr == userPtr){
                return current ; 
            }
            current = current->next ;
        }
        return nullptr ;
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
    void* allocate(std::size_t size, std::size_t alignment = alignof(std::max_align_t)) {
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
        // Find a free block that fits the requested size and alignment
        BlockHeader* freeBlock = findFreeBlock(size, effectiveAlignment);
        // If a suitable free block is found, mark it as used and return the user pointer else continue with allocation
        if(freeBlock != nullptr) {
            freeBlock->isFree = false;
            return static_cast<void*>(reinterpret_cast<char*>(freeBlock) + sizeof(BlockHeader));
        }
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
        const std::size_t padding = (effectiveAlignment - (userAddress % effectiveAlignment)) % effectiveAlignment;
        // Check available capacity for padding and user memory
        if (padding > remaining - sizeof(BlockHeader) ||
            size > remaining - sizeof(BlockHeader) - padding) {
            return nullptr;
        }

        // Skip padding
        offset += padding;

        // Construct block Header
        BlockHeader* header = new (static_cast<char*>(base) + offset) BlockHeader{size, false, nullptr};
        // Link the new header into the list
        if(tail != nullptr) {
            tail->next = header;
        }
        tail = header;
        // Set head if it's the first allocation
        if(head == nullptr) {
            head = header;
        }
        // Move offset past the header
        offset += sizeof(BlockHeader);
        
        // Get the user pointer
        void* ptr = static_cast<char*>(base) + offset;
        // Advance cursor
        offset += size;
        return ptr;
    }
    // Method to retrieve the size of the allocated block corresponding to a given pointer
    std::size_t getBlockSize(void* ptr) {
        if (ptr == nullptr) {
            return 0;
        }
        const BlockHeader* header = findBlock(ptr);
        if(header == nullptr){
            throw std::invalid_argument("Invalid pointer");
        }
        return header->size;
    }
    // Method to check if the block corresponding to a given pointer is free
    bool isBlockFree(void* ptr) {
        if (ptr == nullptr) {
            return false;
        }
        const BlockHeader* header = findBlock(ptr);
        if(header == nullptr){
            throw std::invalid_argument("Invalid pointer");
        }
        return header->isFree;
    }
    // Method to check if the header corresponding to a given pointer is aligned
    bool isHeaderAligned(void* ptr) {
        if(ptr == nullptr) {
            return false;
        }
        const BlockHeader* header = findBlock(ptr);
        if(header == nullptr){
            throw std::invalid_argument("Invalid pointer");
        }
        std::uintptr_t headerAddress = reinterpret_cast<std::uintptr_t>(header);
        return headerAddress % alignof(BlockHeader) == 0;
    }
    // Static method to get the size of the block header
    static constexpr std::size_t getHeaderSize() noexcept {
        return sizeof(BlockHeader);
    }
    // Static method to get the alignment requirement of the block header
    static constexpr std::size_t getHeaderAlignment() noexcept {
        return alignof(BlockHeader);
    }
    // Method to deallocate a block of memory corresponding to a given pointer
    void deallocate(void* ptr) {
        if(ptr == nullptr){
            return ; 
        }
        BlockHeader* header = findBlock(ptr) ; 
        if(header == nullptr){
            throw std::invalid_argument("Invalid pointer");
        }
        if(header->isFree){
            throw std::logic_error("Double free detected") ;
        }
        header->isFree = true ; 
    }
    std::size_t getBlockCount() const {
        std::size_t count = 0 ; 
        const BlockHeader* current = head ;
        while(current != nullptr){
            count++ ;
            current = current->next ;
        }
        return count ;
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

void test_insufficient_block_size(){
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

void test_reuse_alignment() {
    BumpAllocator allocator(4096);
    void* a = allocator.allocate(100,1);
    assert(a != nullptr);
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
    assert(allocator.getBlockCount() == 2);
    assert(allocator.isBlockFree(a));
    assert(reinterpret_cast<std::uintptr_t>(c) % 64 == 0);
}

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
    assert(allocator.getBlockCount() == 1);
}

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

void tester(){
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
    test_header_alignment() ; 
    test_memory_reuse() ;
    test_first_fit() ;
    test_insufficient_block_size() ;
    test_reuse_alignment() ;
    test_reuse_when_full() ;
    test_double_free() ;
    test_invalid_pointer() ;
    test_invalid_metadata_access() ;
}

int main() {
    tester();
    std::cout << "All tests passed!\n";

    return 0;
}