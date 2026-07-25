#include "minidb/cache/replacer.h"
#include "minidb/utils/logger.h"
#include <stdexcept>
#include <limits>

namespace minidb::cache {

LRUKReplacer::LRUKReplacer(size_t num_frames, size_t k) : num_frames_(num_frames), k_(k) {
    if (k < 1) {
        throw std::invalid_argument("LRUKReplacer: K must be at least 1.");
    }
}

void LRUKReplacer::RecordAccess(frame_id_t frame_id) {
    std::lock_guard<std::mutex> lock(latch_);

    if (static_cast<size_t>(frame_id) >= num_frames_) {
        LOG_WARN("LRUKReplacer::RecordAccess: frame_id {} out of bounds (max: {})", frame_id, num_frames_);
        return;
    }

    current_timestamp_++;
    auto &node = node_map_[frame_id];
    node.history.push_back(current_timestamp_);
    
    if (node.history.size() > k_) {
        node.history.erase(node.history.begin());
    }
}

void LRUKReplacer::SetEvictable(frame_id_t frame_id, bool set_evictable) {
    std::lock_guard<std::mutex> lock(latch_);

    if (static_cast<size_t>(frame_id) >= num_frames_) {
        LOG_WARN("LRUKReplacer::SetEvictable: frame_id {} out of bounds (max: {})", frame_id, num_frames_);
        return;
    }

    // Register node if not already present
    auto &node = node_map_[frame_id];
    node.is_evictable = set_evictable;
}

std::expected<frame_id_t, std::string> LRUKReplacer::Evict() {
    std::lock_guard<std::mutex> lock(latch_);

    frame_id_t victim_id = INVALID_FRAME_ID;
    size_t earliest_inf_timestamp = std::numeric_limits<size_t>::max();
    size_t earliest_fin_timestamp = std::numeric_limits<size_t>::max();

    bool has_inf_candidate = false;

    for (const auto &[frame_id, node] : node_map_) {
        if (!node.is_evictable || node.history.empty()) {
            continue;
        }

        if (node.history.size() < k_) {
            // Infinite backward K-distance
            has_inf_candidate = true;
            if (node.history[0] < earliest_inf_timestamp) {
                earliest_inf_timestamp = node.history[0];
                victim_id = frame_id;
            }
        } else if (!has_inf_candidate) {
            // Finite backward K-distance (only consider if no infinite candidate is found yet)
            if (node.history[0] < earliest_fin_timestamp) {
                earliest_fin_timestamp = node.history[0];
                victim_id = frame_id;
            }
        }
    }

    // If an infinite candidate was found during iteration, we might have skipped some finite check,
    // but that is correct since infinite candidates are strictly preferred.
    // However, if we found an infinite candidate AFTER having found a finite candidate,
    // we need to make sure we select the infinite one.
    // Let's double check this logic:
    // If has_inf_candidate is true, does our loop select the best infinite candidate? Yes:
    // When has_inf_candidate becomes true, we enter the first branch for all subsequent infinite candidates.
    // But what about the one we just found? It set victim_id and earliest_inf_timestamp correctly.
    // What if there was a finite candidate found BEFORE this first infinite candidate?
    // Its earliest_fin_timestamp was set, and victim_id was set.
    // But then, once has_inf_candidate becomes true, we write over victim_id because we prefer infinite.
    // However, let's write this loop very cleanly to avoid any ambiguity:

    /* Re-evaluate loop with clean split */
    frame_id_t inf_victim = INVALID_FRAME_ID;
    size_t inf_min_time = std::numeric_limits<size_t>::max();

    frame_id_t fin_victim = INVALID_FRAME_ID;
    size_t fin_min_time = std::numeric_limits<size_t>::max();

    for (const auto &[frame_id, node] : node_map_) {
        if (!node.is_evictable || node.history.empty()) {
            continue;
        }
        if (node.history.size() < k_) {
            if (node.history[0] < inf_min_time) {
                inf_min_time = node.history[0];
                inf_victim = frame_id;
            }
        } else {
            if (node.history[0] < fin_min_time) {
                fin_min_time = node.history[0];
                fin_victim = frame_id;
            }
        }
    }

    if (inf_victim != INVALID_FRAME_ID) {
        victim_id = inf_victim;
    } else {
        victim_id = fin_victim;
    }

    if (victim_id == INVALID_FRAME_ID) {
        return std::unexpected("LRUKReplacer::Evict: No evictable frames available.");
    }

    // Remove the evicted node from tracking
    node_map_.erase(victim_id);
    return victim_id;
}

void LRUKReplacer::Remove(frame_id_t frame_id) {
    std::lock_guard<std::mutex> lock(latch_);
    node_map_.erase(frame_id);
}

size_t LRUKReplacer::Size() const {
    std::lock_guard<std::mutex> lock(latch_);
    size_t count = 0;
    for (const auto &[_, node] : node_map_) {
        if (node.is_evictable) {
            count++;
        }
    }
    return count;
}

} // namespace minidb::cache
