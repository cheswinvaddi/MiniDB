#include "minidb/cache/buffer_pool_manager.h"
#include "minidb/utils/logger.h"

namespace minidb::cache {

BufferPoolManager::BufferPoolManager(size_t pool_size, storage::DiskManager *disk_manager, size_t k_dist)
    : pool_size_(pool_size), disk_manager_(disk_manager), pages_(pool_size) {
    replacer_ = std::make_unique<LRUKReplacer>(pool_size, k_dist);

    // Initially, all frames are in the free list
    for (size_t i = 0; i < pool_size_; ++i) {
        free_list_.push_back(static_cast<frame_id_t>(i));
    }
}

BufferPoolManager::~BufferPoolManager() {
    auto res = FlushAllPages();
    if (!res.has_value()) {
        LOG_ERROR("BufferPoolManager::~BufferPoolManager: Failed to flush pages in destructor: {}", res.error());
    }
}

std::expected<frame_id_t, std::string> BufferPoolManager::FindAvailableFrame() {
    // 1. Check free list first
    if (!free_list_.empty()) {
        frame_id_t frame_id = free_list_.front();
        free_list_.pop_front();
        return frame_id;
    }

    // 2. Otherwise, evict a page using the replacer
    auto evict_res = replacer_->Evict();
    if (!evict_res.has_value()) {
        return std::unexpected("BPM: Out of memory. All page frames are currently pinned.");
    }

    frame_id_t evicted_frame = evict_res.value();
    Page &evicted_page = pages_[static_cast<size_t>(evicted_frame)];

    // If the evicted page is dirty, flush it to disk first
    if (evicted_page.is_dirty_) {
        auto write_res = disk_manager_->WritePage(evicted_page.page_id_, evicted_page.data_);
        if (!write_res.has_value()) {
            return std::unexpected("BPM: Failed to flush evicted dirty page ID " + std::to_string(evicted_page.page_id_) + " to disk.");
        }
        evicted_page.is_dirty_ = false;
    }

    LOG_DEBUG("BufferPoolManager: Evicted page ID {} from frame ID {}.", evicted_page.page_id_, evicted_frame);

    // Remove from the mapping table
    page_table_.erase(evicted_page.page_id_);
    evicted_page.ResetMemory();

    return evicted_frame;
}

std::expected<Page*, std::string> BufferPoolManager::FetchPage(page_id_t page_id) {
    std::lock_guard<std::mutex> lock(latch_);

    // 1. Check if page is already in the buffer pool
    auto iter = page_table_.find(page_id);
    if (iter != page_table_.end()) {
        frame_id_t frame_id = iter->second;
        Page &page = pages_[static_cast<size_t>(frame_id)];
        page.pin_count_++;
        replacer_->SetEvictable(frame_id, false);
        replacer_->RecordAccess(frame_id);
        return &page;
    }

    // 2. Not in buffer pool: Find an available frame
    auto frame_res = FindAvailableFrame();
    if (!frame_res.has_value()) {
        return std::unexpected(frame_res.error());
    }

    frame_id_t frame_id = frame_res.value();
    Page &page = pages_[static_cast<size_t>(frame_id)];

    // 3. Load the page data from disk
    auto read_res = disk_manager_->ReadPage(page_id, page.data_);
    if (!read_res.has_value()) {
        // Return frame back to free list since load failed
        free_list_.push_back(frame_id);
        return std::unexpected("BPM: Failed to read page " + std::to_string(page_id) + " from disk.");
    }

    // Set page metadata
    page.page_id_ = page_id;
    page.pin_count_ = 1;
    page.is_dirty_ = false;

    // Register in page table and configure replacer
    page_table_[page_id] = frame_id;
    replacer_->SetEvictable(frame_id, false);
    replacer_->RecordAccess(frame_id);

    return &page;
}

std::expected<void, std::string> BufferPoolManager::UnpinPage(page_id_t page_id, bool is_dirty) {
    std::lock_guard<std::mutex> lock(latch_);

    auto iter = page_table_.find(page_id);
    if (iter == page_table_.end()) {
        return std::unexpected("BPM: Failed to unpin. Page ID " + std::to_string(page_id) + " is not in the page table.");
    }

    frame_id_t frame_id = iter->second;
    Page &page = pages_[static_cast<size_t>(frame_id)];

    if (page.pin_count_ <= 0) {
        return std::unexpected("BPM: Failed to unpin. Page ID " + std::to_string(page_id) + " pin count is already 0.");
    }

    page.pin_count_--;
    if (is_dirty) {
        page.is_dirty_ = true;
    }

    if (page.pin_count_ == 0) {
        replacer_->SetEvictable(frame_id, true);
    }

    return {};
}

std::expected<void, std::string> BufferPoolManager::FlushPage(page_id_t page_id) {
    std::lock_guard<std::mutex> lock(latch_);

    auto iter = page_table_.find(page_id);
    if (iter == page_table_.end()) {
        return std::unexpected("BPM: Failed to flush. Page ID " + std::to_string(page_id) + " is not in the page table.");
    }

    frame_id_t frame_id = iter->second;
    Page &page = pages_[static_cast<size_t>(frame_id)];

    if (page.is_dirty_) {
        auto write_res = disk_manager_->WritePage(page_id, page.data_);
        if (!write_res.has_value()) {
            return std::unexpected("BPM: Flush failed. Unable to write page " + std::to_string(page_id) + " to disk.");
        }
        page.is_dirty_ = false;
    }

    return {};
}

std::expected<void, std::string> BufferPoolManager::FlushAllPages() {
    std::lock_guard<std::mutex> lock(latch_);

    for (const auto &[page_id, frame_id] : page_table_) {
        Page &page = pages_[static_cast<size_t>(frame_id)];
        if (page.is_dirty_) {
            auto write_res = disk_manager_->WritePage(page_id, page.data_);
            if (!write_res.has_value()) {
                return std::unexpected("BPM: FlushAll failed. Unable to write page " + std::to_string(page_id) + " to disk.");
            }
            page.is_dirty_ = false;
        }
    }

    return {};
}

std::expected<Page*, std::string> BufferPoolManager::NewPage(page_id_t &page_id) {
    std::lock_guard<std::mutex> lock(latch_);

    // 1. Find an available frame in the pool
    auto frame_res = FindAvailableFrame();
    if (!frame_res.has_value()) {
        return std::unexpected(frame_res.error());
    }

    // 2. Allocate a new page on disk via the DiskManager
    auto alloc_res = disk_manager_->AllocatePage();
    if (!alloc_res.has_value()) {
        return std::unexpected("BPM: Disk allocation failed during NewPage.");
    }

    page_id_t new_page_id = alloc_res.value();
    page_id = new_page_id;

    frame_id_t frame_id = frame_res.value();
    Page &page = pages_[static_cast<size_t>(frame_id)];

    // Reset frame memory, configure metadata
    page.ResetMemory();
    page.page_id_ = new_page_id;
    page.pin_count_ = 1;
    page.is_dirty_ = false;

    // Register in mapping and configure replacer
    page_table_[new_page_id] = frame_id;
    replacer_->SetEvictable(frame_id, false);
    replacer_->RecordAccess(frame_id);

    return &page;
}

std::expected<void, std::string> BufferPoolManager::DeletePage(page_id_t page_id) {
    std::lock_guard<std::mutex> lock(latch_);

    auto iter = page_table_.find(page_id);
    if (iter == page_table_.end()) {
        // Page is not in memory. Deallocate it directly on disk.
        auto dealloc_res = disk_manager_->DeallocatePage(page_id);
        if (!dealloc_res.has_value()) {
            return std::unexpected("BPM: Disk deallocation failed during DeletePage.");
        }
        return {};
    }

    frame_id_t frame_id = iter->second;
    Page &page = pages_[static_cast<size_t>(frame_id)];

    // Check if the page is currently pinned (cannot delete active pages)
    if (page.pin_count_ > 0) {
        return std::unexpected("BPM: Cannot delete page " + std::to_string(page_id) + " because it is currently pinned.");
    }

    // Remove from in-memory cache structures
    page_table_.erase(page_id);
    replacer_->Remove(frame_id);
    page.ResetMemory();
    free_list_.push_back(frame_id);

    // Deallocate on disk
    auto dealloc_res = disk_manager_->DeallocatePage(page_id);
    if (!dealloc_res.has_value()) {
        return std::unexpected("BPM: Disk deallocation failed during DeletePage.");
    }

    return {};
}

} // namespace minidb::cache
