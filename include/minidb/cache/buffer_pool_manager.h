#pragma once

#include "minidb/storage/disk_manager.h"
#include "minidb/cache/replacer.h"
#include "minidb/cache/page.h"
#include "minidb/utils/types.h"
#include <unordered_map>
#include <list>
#include <vector>
#include <mutex>
#include <memory>
#include <expected>
#include <string>

namespace minidb::cache {

/**
 * @brief BufferPoolManager orchestrates loading and caching disk pages into memory.
 * It manages an array of Page frames, tracks pins, flushes dirty pages, and triggers
 * eviction of unpinned pages using the LRU-K policy.
 */
class BufferPoolManager {
public:
    /**
     * @brief Construct a new Buffer Pool Manager.
     * @param pool_size Maximum number of pages to cache in memory.
     * @param disk_manager Injected pointer to the DiskManager.
     * @param k_dist The K distance parameter for the LRU-K replacer eviction policy.
     */
    BufferPoolManager(size_t pool_size, storage::DiskManager *disk_manager, size_t k_dist = 2);

    ~BufferPoolManager();

    // Disable copy/move
    BufferPoolManager(const BufferPoolManager &) = delete;
    BufferPoolManager &operator=(const BufferPoolManager &) = delete;
    BufferPoolManager(BufferPoolManager &&) = delete;
    BufferPoolManager &operator=(BufferPoolManager &&) = delete;

    /**
     * @brief Fetch a page by its ID. Pins the page in memory.
     * Loads page from disk if not present, evicting an unpinned page if cache is full.
     * @param page_id The ID of the page to fetch.
     * @return Pointer to Page object, or error string if page cannot be fetched or pool is full.
     */
    std::expected<Page*, std::string> FetchPage(page_id_t page_id);

    /**
     * @brief Unpin a page, indicating the caller is finished with it.
     * Decrements the page's pin count. If pin count reaches 0, the page becomes evictable.
     * @param page_id The ID of the page to unpin.
     * @param is_dirty True if the caller modified the page.
     * @return Success, or error string if page is not found or not pinned.
     */
    std::expected<void, std::string> UnpinPage(page_id_t page_id, bool is_dirty);

    /**
     * @brief Flush a page to disk if it is dirty.
     * Writes page data to disk via DiskManager, then clears the dirty flag.
     * @param page_id The ID of the page to flush.
     * @return Success, or error string if page is not in the buffer pool.
     */
    std::expected<void, std::string> FlushPage(page_id_t page_id);

    /**
     * @brief Flush all pages currently held in the buffer pool to disk.
     */
    std::expected<void, std::string> FlushAllPages();

    /**
     * @brief Allocate a new page on disk and pin it in the buffer pool.
     * @param[out] page_id Output parameter that receives the assigned new page ID.
     * @return Pointer to Page object, or error string if a frame cannot be allocated or pool is full.
     */
    std::expected<Page*, std::string> NewPage(page_id_t &page_id);

    /**
     * @brief Delete a page from both the buffer pool and disk.
     * Can only delete pages with pin count == 0.
     * @param page_id The ID of the page to delete.
     * @return Success, or error string if page is pinned or deletion fails.
     */
    std::expected<void, std::string> DeletePage(page_id_t page_id);

    /**
     * @brief Get the size of the buffer pool.
     */
    size_t GetPoolSize() const { return pool_size_; }

private:
    /**
     * @brief Helper to find a free frame or evict an unpinned frame to get a slot.
     * Must be called under the BPM latch protection.
     * @return Selected frame ID, or error string.
     */
    std::expected<frame_id_t, std::string> FindAvailableFrame();

    size_t pool_size_;
    storage::DiskManager *disk_manager_;
    std::vector<Page> pages_;
    std::unordered_map<page_id_t, frame_id_t> page_table_;
    std::unique_ptr<LRUKReplacer> replacer_;
    std::list<frame_id_t> free_list_;
    mutable std::mutex latch_;
};

} // namespace minidb::cache
