#pragma once

#include "minidb/utils/types.h"
#include <expected>
#include <string>
#include <vector>
#include <cstdint>

namespace minidb::storage {

/**
 * @brief SlottedPage wraps a raw PAGE_SIZE byte buffer and structures it as a slotted page.
 * 
 * Slotted Page Layout:
 * -------------------------------------------------------------
 * | Header (LSN, Slot Count, Free Space Pointer)               |
 * |-----------------------------------------------------------|
 * | Slot Array (grow downwards: Slot 0, Slot 1, ...)           |
 * |   - Slot = {offset (2B), length (2B)}                     |
 * |-----------------------------------------------------------|
 * |                        < Free Space >                     |
 * |-----------------------------------------------------------|
 * | Tuples (grow upwards: ... Tuple 1, Tuple 0)                |
 * -------------------------------------------------------------
 */
class SlottedPage {
public:
    // Slot structure (4 bytes)
    struct Slot {
        uint16_t offset{0}; // 0 offset indicates slot is deleted/empty
        uint16_t length{0}; // 0 length indicates slot is deleted/empty
    };

    // Header structure (8 bytes)
    struct Header {
        lsn_t lsn{INVALID_LSN};
        uint16_t slot_count{0};
        uint16_t free_space_pointer{static_cast<uint16_t>(PAGE_SIZE)};
    };

    static_assert(sizeof(Header) == 8, "SlottedPage::Header must be exactly 8 bytes");
    static_assert(sizeof(Slot) == 4, "SlottedPage::Slot must be exactly 4 bytes");

    /**
     * @brief Construct a SlottedPage wrapper over a raw page data buffer.
     * @param page_data Pointer to the raw PAGE_SIZE bytes.
     */
    explicit SlottedPage(char *page_data);

    /**
     * @brief Initialize the slotted page header.
     */
    void Init();

    /**
     * @brief Get the Log Sequence Number (LSN) of the page.
     */
    lsn_t GetLSN() const;

    /**
     * @brief Set the Log Sequence Number (LSN) of the page.
     */
    void SetLSN(lsn_t lsn);

    /**
     * @brief Get the number of slots (both active and deleted) on the page.
     */
    uint16_t GetSlotCount() const;

    /**
     * @brief Insert a new tuple into the page.
     * @param tuple_data Pointer to the tuple data.
     * @param tuple_len Length of the tuple.
     * @return The slot number assigned to the tuple, or an error string if insertion fails.
     */
    std::expected<uint32_t, std::string> InsertTuple(const char *tuple_data, uint16_t tuple_len);

    /**
     * @brief Read a tuple from a slot.
     * @param slot_num The slot number to read.
     * @return The tuple data as a vector of bytes, or an error string.
     */
    std::expected<std::vector<char>, std::string> ReadTuple(uint32_t slot_num) const;

    /**
     * @brief Update a tuple in a slot.
     * @param slot_num The slot number to update.
     * @param tuple_data Pointer to the new tuple data.
     * @param tuple_len Length of the new tuple.
     * @return Success, or an error string if update fails.
     */
    std::expected<void, std::string> UpdateTuple(uint32_t slot_num, const char *tuple_data, uint16_t tuple_len);

    /**
     * @brief Delete a tuple by clearing its slot offset and length.
     * @param slot_num The slot number to delete.
     */
    std::expected<void, std::string> DeleteTuple(uint32_t slot_num);

    /**
     * @brief Check if a slot is deleted or empty.
     */
    bool IsSlotDeleted(uint32_t slot_num) const;

    /**
     * @brief Defragment the page to coalesce free space from deleted or updated tuples.
     */
    void Defragment();

    /**
     * @brief Get the amount of contiguous free space currently available for new tuple payloads (including slot overhead).
     */
    uint32_t GetFreeSpaceRemaining() const;

private:
    char *data_;

    Header *GetHeader() { return reinterpret_cast<Header *>(data_); }
    const Header *GetHeader() const { return reinterpret_cast<const Header *>(data_); }

    Slot *GetSlotArray() { return reinterpret_cast<Slot *>(data_ + sizeof(Header)); }
    const Slot *GetSlotArray() const { return reinterpret_cast<const Slot *>(data_ + sizeof(Header)); }
};

} // namespace minidb::storage
