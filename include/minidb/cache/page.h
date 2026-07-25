#pragma once

#include "minidb/utils/types.h"
#include <shared_mutex>
#include <cstring>

namespace minidb::cache {

/**
 * @brief Page represents a block of memory (frame) in the buffer pool.
 * It encapsulates the 4096-byte memory buffer, the page metadata (page_id, pin_count, is_dirty),
 * and individual page-level concurrency latches.
 */
class Page {
    friend class BufferPoolManager;

public:
    Page() { ResetMemory(); }
    ~Page() = default;

    // Disable copy/move constructors for safety (held in a persistent buffer pool array)
    Page(const Page &) = delete;
    Page &operator=(const Page &) = delete;
    Page(Page &&) = delete;
    Page &operator=(Page &&) = delete;

    /**
     * @brief Get a pointer to the raw page data buffer.
     */
    char *GetData() { return data_; }
    const char *GetData() const { return data_; }

    /**
     * @brief Get the Page ID corresponding to this memory frame.
     */
    page_id_t GetPageId() const { return page_id_; }

    /**
     * @brief Get the current pin count (active readers/writers) of the page.
     */
    int GetPinCount() const { return pin_count_; }

    /**
     * @brief Check if the page is dirty (has modified contents).
     */
    bool IsDirty() const { return is_dirty_; }

    /**
     * @brief Acquire an exclusive write lock (latch) on the page contents.
     */
    void WLatch() { rwlatch_.lock(); }

    /**
     * @brief Release an exclusive write lock (latch) on the page contents.
     */
    void WUnlatch() { rwlatch_.unlock(); }

    /**
     * @brief Acquire a shared read lock (latch) on the page contents.
     */
    void RLatch() { rwlatch_.lock_shared(); }

    /**
     * @brief Release a shared read lock (latch) on the page contents.
     */
    void RUnlatch() { rwlatch_.unlock_shared(); }

private:
    /**
     * @brief Helper to clear memory and reset fields.
     */
    void ResetMemory() {
        std::memset(data_, 0, PAGE_SIZE);
        page_id_ = INVALID_PAGE_ID;
        pin_count_ = 0;
        is_dirty_ = false;
    }

    char data_[PAGE_SIZE];
    page_id_t page_id_{INVALID_PAGE_ID};
    int pin_count_{0};
    bool is_dirty_{false};
    std::shared_mutex rwlatch_;
};

} // namespace minidb::cache
