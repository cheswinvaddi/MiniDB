#pragma once

#include "minidb/utils/types.h"
#include <filesystem>
#include <fstream>
#include <mutex>
#include <expected>
#include <string>
#include <unordered_set>

namespace minidb::storage {

enum class StorageError {
    FILE_OPEN_FAILED,
    PAGE_OUT_OF_BOUNDS,
    READ_FAILED,
    WRITE_FAILED,
    CORRUPT_HEADER
};

std::string StorageErrorToString(StorageError error);

class DiskManager {
public:
    /**
     * @brief Construct a new Disk Manager.
     * @param db_path Path to the binary database file.
     * @throws std::runtime_error if file cannot be opened/created.
     */
    explicit DiskManager(const std::filesystem::path &db_path);

    ~DiskManager();

    // Disable copy/move constructors for RAII safety
    DiskManager(const DiskManager &) = delete;
    DiskManager &operator=(const DiskManager &) = delete;
    DiskManager(DiskManager &&) = delete;
    DiskManager &operator=(DiskManager &&) = delete;

    /**
     * @brief Read a 4096-byte page from disk.
     * @param page_id The physical page ID to read.
     * @param page_data Buffer where the read page data will be copied (must be >= PAGE_SIZE).
     */
    std::expected<void, StorageError> ReadPage(page_id_t page_id, char *page_data);

    /**
     * @brief Write a 4096-byte page to disk.
     * @param page_id The physical page ID to write.
     * @param page_data Buffer containing the data to be written (must be >= PAGE_SIZE).
     */
    std::expected<void, StorageError> WritePage(page_id_t page_id, const char *page_data);

    /**
     * @brief Allocate a page on disk. Attempts to recycle a page from the free list first.
     * @return The page ID of the newly allocated/recycled page.
     */
    std::expected<page_id_t, StorageError> AllocatePage();

    /**
     * @brief Deallocate a page, putting it on the free list for future recycling.
     * @param page_id The physical page ID to free.
     */
    std::expected<void, StorageError> DeallocatePage(page_id_t page_id);

    /**
     * @brief Get the total number of pages currently in the database file (including header and free pages).
     */
    uint32_t GetNumPages() const;

private:
    /**
     * @brief Initialize a new database file with a valid header.
     */
    void InitializeNewDatabase();

    /**
     * @brief Read the database header page from disk.
     */
    std::expected<void, StorageError> ReadHeader();

    /**
     * @brief Write the database header page to disk.
     */
    std::expected<void, StorageError> WriteHeader();

    // System-wide page 0 header struct
    struct DatabaseHeader {
        uint32_t magic_number;
        uint32_t total_pages;
        page_id_t free_list_head;
        char padding[PAGE_SIZE - 12];
    };

    static_assert(sizeof(DatabaseHeader) == PAGE_SIZE, "DatabaseHeader size must equal PAGE_SIZE");

    std::filesystem::path db_path_;
    mutable std::fstream db_io_;
    mutable std::mutex db_io_latch_;
    DatabaseHeader header_;
    std::unordered_set<page_id_t> free_pages_;
    
    static constexpr uint32_t MAGIC_NUMBER = 0x4D494E49; // "MINI" in hex
};

} // namespace minidb::storage
