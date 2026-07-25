#include "minidb/storage/disk_manager.h"
#include "minidb/utils/logger.h"
#include <cstring>
#include <stdexcept>

namespace minidb::storage {

std::string StorageErrorToString(StorageError error) {
    switch (error) {
        case StorageError::FILE_OPEN_FAILED: return "FILE_OPEN_FAILED";
        case StorageError::PAGE_OUT_OF_BOUNDS: return "PAGE_OUT_OF_BOUNDS";
        case StorageError::READ_FAILED: return "READ_FAILED";
        case StorageError::WRITE_FAILED: return "WRITE_FAILED";
        case StorageError::CORRUPT_HEADER: return "CORRUPT_HEADER";
    }
    return "UNKNOWN_ERROR";
}

DiskManager::DiskManager(const std::filesystem::path &db_path) : db_path_(db_path) {
    // 1. Create directory structure if needed
    auto parent_dir = db_path.parent_path();
    if (!parent_dir.empty() && !std::filesystem::exists(parent_dir)) {
        std::filesystem::create_directories(parent_dir);
    }

    // 2. Check if file exists, initialize if not
    bool exists = std::filesystem::exists(db_path_);
    if (!exists || std::filesystem::file_size(db_path_) == 0) {
        InitializeNewDatabase();
    }

    // 3. Open database file in binary read/write mode
    db_io_.open(db_path_, std::ios::binary | std::ios::in | std::ios::out);
    if (!db_io_.is_open()) {
        throw std::runtime_error("DiskManager: Failed to open database file: " + db_path_.string());
    }

    // 4. Verify DB header
    auto read_header_res = ReadHeader();
    if (!read_header_res.has_value()) {
        throw std::runtime_error("DiskManager: Failed to read database header: " + StorageErrorToString(read_header_res.error()));
    }

    if (header_.magic_number != MAGIC_NUMBER) {
        throw std::runtime_error("DiskManager: Database file header is corrupt (invalid magic number).");
    }

    // Populate free_pages_ set from disk free list
    page_id_t curr_free = header_.free_list_head;
    while (curr_free != INVALID_PAGE_ID) {
        free_pages_.insert(curr_free);
        db_io_.seekg(static_cast<std::streamoff>(curr_free) * static_cast<std::streamoff>(PAGE_SIZE), std::ios::beg);
        page_id_t next_free;
        db_io_.read(reinterpret_cast<char *>(&next_free), sizeof(page_id_t));
        if (db_io_.gcount() != sizeof(page_id_t)) {
            LOG_ERROR("DiskManager: Corrupted free list at page ID {}", curr_free);
            break;
        }
        curr_free = next_free;
    }
    db_io_.clear(); // Clear stream flags after free list traversal

    LOG_INFO("DiskManager: Opened database file. Total pages: {}, Free list head: {}, Free pages count: {}", 
             header_.total_pages, header_.free_list_head, free_pages_.size());
}

DiskManager::~DiskManager() {
    std::lock_guard<std::mutex> lock(db_io_latch_);
    if (db_io_.is_open()) {
        db_io_.close();
    }
}

void DiskManager::InitializeNewDatabase() {
    // Open/Create file via truncation, write initial header
    std::ofstream out(db_path_, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("DiskManager: Failed to create database file: " + db_path_.string());
    }

    DatabaseHeader initial_header;
    initial_header.magic_number = MAGIC_NUMBER;
    initial_header.total_pages = 1; // 1 page (the header itself)
    initial_header.free_list_head = INVALID_PAGE_ID;
    std::memset(initial_header.padding, 0, sizeof(initial_header.padding));

    out.write(reinterpret_cast<const char *>(&initial_header), PAGE_SIZE);
    out.close();

    LOG_INFO("DiskManager: Initialized new database file: {}", db_path_.string());
}

std::expected<void, StorageError> DiskManager::ReadHeader() {
    db_io_.seekg(0, std::ios::beg);
    db_io_.read(reinterpret_cast<char *>(&header_), PAGE_SIZE);
    if (db_io_.gcount() != PAGE_SIZE) {
        return std::unexpected(StorageError::CORRUPT_HEADER);
    }
    return {};
}

std::expected<void, StorageError> DiskManager::WriteHeader() {
    db_io_.seekp(0, std::ios::beg);
    db_io_.write(reinterpret_cast<const char *>(&header_), PAGE_SIZE);
    if (db_io_.bad()) {
        return std::unexpected(StorageError::WRITE_FAILED);
    }
    db_io_.flush();
    return {};
}

std::expected<void, StorageError> DiskManager::ReadPage(page_id_t page_id, char *page_data) {
    std::lock_guard<std::mutex> lock(db_io_latch_);

    if (page_id >= header_.total_pages || free_pages_.contains(page_id)) {
        LOG_ERROR("DiskManager: ReadPage out of bounds or deallocated. Page ID: {}, Total pages: {}", page_id, header_.total_pages);
        return std::unexpected(StorageError::PAGE_OUT_OF_BOUNDS);
    }

    db_io_.seekg(static_cast<std::streamoff>(page_id) * static_cast<std::streamoff>(PAGE_SIZE), std::ios::beg);
    db_io_.read(page_data, PAGE_SIZE);

    if (db_io_.gcount() != PAGE_SIZE) {
        LOG_ERROR("DiskManager: ReadPage I/O read failure. Page ID: {}", page_id);
        return std::unexpected(StorageError::READ_FAILED);
    }

    return {};
}

std::expected<void, StorageError> DiskManager::WritePage(page_id_t page_id, const char *page_data) {
    std::lock_guard<std::mutex> lock(db_io_latch_);

    if (page_id >= header_.total_pages || free_pages_.contains(page_id)) {
        LOG_ERROR("DiskManager: WritePage out of bounds or deallocated. Page ID: {}, Total pages: {}", page_id, header_.total_pages);
        return std::unexpected(StorageError::PAGE_OUT_OF_BOUNDS);
    }

    db_io_.seekp(static_cast<std::streamoff>(page_id) * static_cast<std::streamoff>(PAGE_SIZE), std::ios::beg);
    db_io_.write(page_data, PAGE_SIZE);

    if (db_io_.bad()) {
        LOG_ERROR("DiskManager: WritePage I/O write failure. Page ID: {}", page_id);
        return std::unexpected(StorageError::WRITE_FAILED);
    }

    db_io_.flush();
    return {};
}

std::expected<page_id_t, StorageError> DiskManager::AllocatePage() {
    std::lock_guard<std::mutex> lock(db_io_latch_);

    // 1. Recycle page from free list if available
    if (header_.free_list_head != INVALID_PAGE_ID) {
        page_id_t recycled_page = header_.free_list_head;

        // Read the recycled page to fetch the pointer to the next free page
        db_io_.seekg(static_cast<std::streamoff>(recycled_page) * static_cast<std::streamoff>(PAGE_SIZE), std::ios::beg);
        char buffer[PAGE_SIZE];
        db_io_.read(buffer, PAGE_SIZE);
        if (db_io_.gcount() != PAGE_SIZE) {
            return std::unexpected(StorageError::READ_FAILED);
        }

        page_id_t next_free;
        std::memcpy(&next_free, buffer, sizeof(page_id_t));

        // Update head of free list in header
        header_.free_list_head = next_free;
        free_pages_.erase(recycled_page);
        auto write_header_res = WriteHeader();
        if (!write_header_res.has_value()) {
            return std::unexpected(write_header_res.error());
        }

        // Zero-out recycled page before returning it
        std::memset(buffer, 0, PAGE_SIZE);
        db_io_.seekp(static_cast<std::streamoff>(recycled_page) * static_cast<std::streamoff>(PAGE_SIZE), std::ios::beg);
        db_io_.write(buffer, PAGE_SIZE);
        if (db_io_.bad()) {
            return std::unexpected(StorageError::WRITE_FAILED);
        }
        db_io_.flush();

        LOG_DEBUG("DiskManager: Recycled page ID {} from free list.", recycled_page);
        return recycled_page;
    }

    // 2. Otherwise, grow the database file
    page_id_t new_page_id = header_.total_pages;

    // Write a dummy zero page to physically extend the file
    char buffer[PAGE_SIZE] = {0};
    db_io_.seekp(static_cast<std::streamoff>(new_page_id) * static_cast<std::streamoff>(PAGE_SIZE), std::ios::beg);
    db_io_.write(buffer, PAGE_SIZE);
    if (db_io_.bad()) {
        return std::unexpected(StorageError::WRITE_FAILED);
    }

    header_.total_pages++;
    auto write_header_res = WriteHeader();
    if (!write_header_res.has_value()) {
        return std::unexpected(write_header_res.error());
    }

    db_io_.flush();
    LOG_DEBUG("DiskManager: Extended file. Allocated new page ID {}.", new_page_id);
    return new_page_id;
}

std::expected<void, StorageError> DiskManager::DeallocatePage(page_id_t page_id) {
    std::lock_guard<std::mutex> lock(db_io_latch_);

    if (page_id >= header_.total_pages) {
        return std::unexpected(StorageError::PAGE_OUT_OF_BOUNDS);
    }
    if (page_id == 0) {
        // Can never deallocate the header page
        return std::unexpected(StorageError::WRITE_FAILED);
    }
    if (free_pages_.contains(page_id)) {
        return {}; // Already deallocated
    }

    // Prepend page_id to the free list
    char buffer[PAGE_SIZE] = {0};
    page_id_t current_head = header_.free_list_head;
    std::memcpy(buffer, &current_head, sizeof(page_id_t));

    db_io_.seekp(static_cast<std::streamoff>(page_id) * static_cast<std::streamoff>(PAGE_SIZE), std::ios::beg);
    db_io_.write(buffer, PAGE_SIZE);
    if (db_io_.bad()) {
        return std::unexpected(StorageError::WRITE_FAILED);
    }

    header_.free_list_head = page_id;
    free_pages_.insert(page_id);
    auto write_header_res = WriteHeader();
    if (!write_header_res.has_value()) {
        return std::unexpected(write_header_res.error());
    }

    db_io_.flush();
    LOG_DEBUG("DiskManager: Deallocated page ID {}. Prepend to free list.", page_id);
    return {};
}

uint32_t DiskManager::GetNumPages() const {
    std::lock_guard<std::mutex> lock(db_io_latch_);
    return header_.total_pages;
}

} // namespace minidb::storage
