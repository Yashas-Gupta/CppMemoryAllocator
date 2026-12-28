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

    // Initialize the allocator by mapping memory
    bool initialize(){
        if(base != nullptr && base != MAP_FAILED) {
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
    // Clean up the allocator by unmapping memory
    bool cleanup(){
        if(base == nullptr || base == MAP_FAILED){
            return false;
        }
        if(munmap(base,capacity) == 0){
            base = nullptr;
            offset = 0;
            head = nullptr;
            tail = nullptr;
            return true ; 
        }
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
            if(current->isFree && current->size >= size){
               std::uintptr_t userAddress = 
                    reinterpret_cast<std::uintptr_t>(current) + sizeof(BlockHeader);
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

    // Split a free block if the remaining space can hold a new header and a minimum usable payload taken as alignof(BlockHeader) 
    void splitBlock(BlockHeader* block, std::size_t size) {
        const std::size_t alignment = alignof(BlockHeader);
        const std::size_t headerSize = sizeof(BlockHeader);

        const std::size_t padding =
            (alignment - (size % alignment)) % alignment;
        std::size_t remaining = block->size - size;

        if (remaining < padding) {
            return;
        }
        remaining -= padding;

        if (remaining < headerSize + alignment) {
            return;
        }

        const std::size_t alignedSize = size + padding;

        char* newHeaderAddress =
            reinterpret_cast<char*>(block) + headerSize + alignedSize;

        BlockHeader* newBlock = 
            new (newHeaderAddress) BlockHeader{ remaining - headerSize, true, block->next};

        block->size = alignedSize;
        block->next = newBlock;

        if (tail == block) {
            tail = newBlock;
        }
    }
    // Method to merge adjacent free blocks
    void mergeBlocks(BlockHeader* block) {
        if(block == nullptr) return ; 
        if(block->isFree == false) return ;
        if(block->next == nullptr) return ;
        if(block->next->isFree == false) return ;
        BlockHeader* nextBlock = block->next;
        if(tail == nextBlock) {
            tail = block ; 
        }
        block->size = 
            (reinterpret_cast<std::uintptr_t>(nextBlock) - reinterpret_cast<std::uintptr_t>(block)) + nextBlock->size; 
        block->next = nextBlock->next ;
        nextBlock->~BlockHeader();
    }
    
    // Method to coalesce adjacent free blocks in the linked list
    void coalesce(BlockHeader* block) {
        if(block == nullptr) return ;
        if(block->isFree == false) return ;
        BlockHeader* current = head ;
        mergeBlocks(block) ;
        while(current != nullptr){
            if(current-> next == block && current->isFree){
                mergeBlocks(current) ; 
                break ; 
            }
            current = current->next ;
        }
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
        if(base != nullptr && base != MAP_FAILED){
            bool cleaned = cleanup() ; 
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

    //Method to allocate requested memory 
    void* allocate(std::size_t size, std::size_t alignment = alignof(std::max_align_t)) {

        if (base == nullptr || base == MAP_FAILED || size == 0) {
            return nullptr;
        }


        if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
            return nullptr;
        }


        const std::size_t effectiveAlignment =
            std::max(alignment, alignof(BlockHeader));

        BlockHeader* freeBlock = findFreeBlock(size, effectiveAlignment);

        if(freeBlock != nullptr) {

            splitBlock(freeBlock,size) ; 

            freeBlock->isFree = false;
            return static_cast<void*>(reinterpret_cast<char*>(freeBlock) + sizeof(BlockHeader));
        }

        const std::size_t remaining = capacity - offset;

        if (sizeof(BlockHeader) > remaining) {
            return nullptr;
        }


        const std::uintptr_t address =
            reinterpret_cast<std::uintptr_t>(base) + offset;

        const std::uintptr_t userAddress =
            address + sizeof(BlockHeader);


        const std::size_t padding = 
            (effectiveAlignment - (userAddress % effectiveAlignment)) % effectiveAlignment;

        if (padding > remaining - sizeof(BlockHeader) ||
            size > remaining - sizeof(BlockHeader) - padding) {
            return nullptr;
        }


        offset += padding;

        BlockHeader* header = 
            new (static_cast<char*>(base) + offset) BlockHeader{size, false, nullptr};

        if(tail != nullptr) {
            tail->next = header;
        }
        tail = header;

        if(head == nullptr) {
            head = header;
        }

        offset += sizeof(BlockHeader);
        
        void* ptr = static_cast<char*>(base) + offset;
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
        coalesce(header); 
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
