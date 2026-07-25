#pragma once

#include <cstdint>
#include <ostream>

namespace minidb {

// Base type aliases
using page_id_t = uint32_t;
using lsn_t = int32_t;
using txn_id_t = uint32_t;
using frame_id_t = int32_t;

// Constants
constexpr size_t PAGE_SIZE = 4096;
constexpr page_id_t INVALID_PAGE_ID = 0xFFFFFFFF;
constexpr lsn_t INVALID_LSN = -1;
constexpr txn_id_t INVALID_TXN_ID = 0;
constexpr frame_id_t INVALID_FRAME_ID = -1;

/**
 * @brief Record ID (RID) represents the physical identifier of a tuple on a page.
 * Format: [Page ID (32-bit)][Slot Number (32-bit)]
 */
struct RID {
    page_id_t page_id{INVALID_PAGE_ID};
    uint32_t slot_num{0};

    bool operator==(const RID &other) const {
        return page_id == other.page_id && slot_num == other.slot_num;
    }

    bool operator!=(const RID &other) const {
        return !(*this == other);
    }

    friend std::ostream &operator<<(std::ostream &os, const RID &rid) {
        os << "RID[" << rid.page_id << ", " << rid.slot_num << "]";
        return os;
    }
};

} // namespace minidb
