#pragma once

#include "minidb/utils/types.h"
#include <unordered_map>
#include <vector>
#include <mutex>
#include <expected>
#include <string>

namespace minidb::cache {

/**
 * @brief LRUKReplacer implements the LRU-K eviction policy for the buffer pool.
 * 
 * LRU-K tracks the last K access times of each page frame. The frame with the
 * maximum backward K-distance is selected as the eviction victim.
 * - Backward K-distance is: (current_time - timestamp_of_kth_previous_access)
 * - If a frame has fewer than K accesses, its backward K-distance is infinity.
 * - Frames with infinite backward K-distance are evicted first, using FIFO order of
 *   their first access to break ties.
 */
class LRUKReplacer {
public:
    /**
     * @brief Construct an LRU-K replacer.
     * @param num_frames Maximum number of frames that can be tracked.
     * @param k The 'K' parameter representing history size.
     */
    explicit LRUKReplacer(size_t num_frames, size_t k);
    ~LRUKReplacer() = default;

    // Disable copy/move
    LRUKReplacer(const LRUKReplacer &) = delete;
    LRUKReplacer &operator=(const LRUKReplacer &) = delete;
    LRUKReplacer(LRUKReplacer &&) = delete;
    LRUKReplacer &operator=(LRUKReplacer &&) = delete;

    /**
     * @brief Record that a frame was accessed at the current timestamp.
     * @param frame_id The frame ID accessed.
     */
    void RecordAccess(frame_id_t frame_id);

    /**
     * @brief Control whether a frame is evictable or not.
     * Only frames with pin_count == 0 are evictable (tracked for eviction).
     * @param frame_id The frame ID to configure.
     * @param set_evictable True if the frame can be evicted.
     */
    void SetEvictable(frame_id_t frame_id, bool set_evictable);

    /**
     * @brief Evict the frame with the largest backward K-distance.
     * @return The evicted frame ID, or an error string if no frames are evictable.
     */
    std::expected<frame_id_t, std::string> Evict();

    /**
     * @brief Remove a frame's tracking history entirely (e.g. when a page is deleted).
     * @param frame_id The frame ID to remove.
     */
    void Remove(frame_id_t frame_id);

    /**
     * @brief Get the number of evictable frames currently tracked.
     */
    size_t Size() const;

private:
    struct FrameNode {
        std::vector<size_t> history;
        bool is_evictable{false};
    };

    size_t num_frames_;
    size_t k_;
    size_t current_timestamp_{0};
    std::unordered_map<frame_id_t, FrameNode> node_map_;
    mutable std::mutex latch_;
};

} // namespace minidb::cache
