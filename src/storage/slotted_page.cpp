#include "minidb/storage/slotted_page.h"
#include <cstring>
#include <algorithm>

namespace minidb::storage {

SlottedPage::SlottedPage(char *page_data) : data_(page_data) {}

void SlottedPage::Init() {
    Header *header = GetHeader();
    header->lsn = INVALID_LSN;
    header->slot_count = 0;
    header->free_space_pointer = static_cast<uint16_t>(PAGE_SIZE);
    
    // Zero out the rest of the page (from end of header to page end)
    std::memset(data_ + sizeof(Header), 0, PAGE_SIZE - sizeof(Header));
}

lsn_t SlottedPage::GetLSN() const {
    return GetHeader()->lsn;
}

void SlottedPage::SetLSN(lsn_t lsn) {
    GetHeader()->lsn = lsn;
}

uint16_t SlottedPage::GetSlotCount() const {
    return GetHeader()->slot_count;
}

uint32_t SlottedPage::GetFreeSpaceRemaining() const {
    const Header *header = GetHeader();
    uint32_t slot_array_end = sizeof(Header) + (header->slot_count * sizeof(Slot));
    if (header->free_space_pointer < slot_array_end) {
        return 0;
    }
    return header->free_space_pointer - slot_array_end;
}

bool SlottedPage::IsSlotDeleted(uint32_t slot_num) const {
    if (slot_num >= GetSlotCount()) {
        return true;
    }
    const Slot *slots = GetSlotArray();
    return slots[slot_num].offset == 0;
}

std::expected<uint32_t, std::string> SlottedPage::InsertTuple(const char *tuple_data, uint16_t tuple_len) {
    Header *header = GetHeader();
    Slot *slots = GetSlotArray();

    // 1. Scan for deleted slots to reuse
    for (uint32_t i = 0; i < header->slot_count; ++i) {
        if (slots[i].offset == 0 && slots[i].length == 0) {
            // Found a deleted slot. Reusing this slot doesn't grow the slot array.
            // Check if we have enough free space for the tuple content alone
            if (GetFreeSpaceRemaining() < tuple_len) {
                return std::unexpected("SlottedPage::InsertTuple: Out of space on page (reusing slot).");
            }

            // Write tuple data
            header->free_space_pointer = static_cast<uint16_t>(header->free_space_pointer - tuple_len);
            std::memcpy(data_ + header->free_space_pointer, tuple_data, tuple_len);

            // Update slot
            slots[i].offset = header->free_space_pointer;
            slots[i].length = tuple_len;

            return i;
        }
    }

    // 2. If no deleted slot can be reused, we grow the slot array
    uint32_t total_required_space = tuple_len + sizeof(Slot);
    if (GetFreeSpaceRemaining() < total_required_space) {
        return std::unexpected("SlottedPage::InsertTuple: Out of space on page (new slot).");
    }

    // Write tuple data
    header->free_space_pointer = static_cast<uint16_t>(header->free_space_pointer - tuple_len);
    std::memcpy(data_ + header->free_space_pointer, tuple_data, tuple_len);

    // Initialize new slot at end of slot array
    uint32_t new_slot_idx = header->slot_count;
    slots[new_slot_idx].offset = header->free_space_pointer;
    slots[new_slot_idx].length = tuple_len;
    header->slot_count++;

    return new_slot_idx;
}

std::expected<std::vector<char>, std::string> SlottedPage::ReadTuple(uint32_t slot_num) const {
    const Header *header = GetHeader();
    if (slot_num >= header->slot_count) {
        return std::unexpected("SlottedPage::ReadTuple: Slot number out of bounds.");
    }

    const Slot *slots = GetSlotArray();
    if (slots[slot_num].offset == 0) {
        return std::unexpected("SlottedPage::ReadTuple: Slot is deleted.");
    }

    std::vector<char> tuple_data(slots[slot_num].length);
    std::memcpy(tuple_data.data(), data_ + slots[slot_num].offset, slots[slot_num].length);
    return tuple_data;
}

std::expected<void, std::string> SlottedPage::UpdateTuple(uint32_t slot_num, const char *tuple_data, uint16_t tuple_len) {
    Header *header = GetHeader();
    if (slot_num >= header->slot_count) {
        return std::unexpected("SlottedPage::UpdateTuple: Slot number out of bounds.");
    }

    Slot *slots = GetSlotArray();
    if (slots[slot_num].offset == 0) {
        return std::unexpected("SlottedPage::UpdateTuple: Cannot update deleted slot.");
    }

    // If new length is smaller or equal, we can update in-place
    if (tuple_len <= slots[slot_num].length) {
        std::memcpy(data_ + slots[slot_num].offset, tuple_data, tuple_len);
        slots[slot_num].length = tuple_len;
        // Note: this might leave a tiny hole if tuple_len < old_len, which defragmentation will recover later.
        return {};
    }

    // If new length is larger, we need to relocate the tuple.
    // Calculate total page space excluding the current tuple's size.
    uint32_t space_needed = tuple_len;
    uint32_t space_available_with_defrag = GetFreeSpaceRemaining() + slots[slot_num].length;

    if (space_available_with_defrag < space_needed) {
        return std::unexpected("SlottedPage::UpdateTuple: Out of space to grow tuple.");
    }

    // Relocate. To make life simple and correct, we mark the slot as deleted,
    // run defragmentation to consolidate the page, and then insert the updated tuple.
    slots[slot_num].offset = 0;
    slots[slot_num].length = 0;

    Defragment();

    // Now we write the updated tuple at the new free space pointer
    header->free_space_pointer = static_cast<uint16_t>(header->free_space_pointer - tuple_len);
    std::memcpy(data_ + header->free_space_pointer, tuple_data, tuple_len);

    slots[slot_num].offset = header->free_space_pointer;
    slots[slot_num].length = tuple_len;

    return {};
}

std::expected<void, std::string> SlottedPage::DeleteTuple(uint32_t slot_num) {
    Header *header = GetHeader();
    if (slot_num >= header->slot_count) {
        return std::unexpected("SlottedPage::DeleteTuple: Slot number out of bounds.");
    }

    Slot *slots = GetSlotArray();
    slots[slot_num].offset = 0;
    slots[slot_num].length = 0;

    return {};
}

void SlottedPage::Defragment() {
    Header *header = GetHeader();
    Slot *slots = GetSlotArray();

    // Allocate temporary buffer to rebuild page structure
    char temp_data[PAGE_SIZE];
    std::memset(temp_data, 0, PAGE_SIZE);

    // Reconstruct the header and slots on temp buffer
    Header *temp_header = reinterpret_cast<Header *>(temp_data);
    temp_header->lsn = header->lsn;
    temp_header->slot_count = header->slot_count;
    
    Slot *temp_slots = reinterpret_cast<Slot *>(temp_data + sizeof(Header));
    uint16_t temp_free_ptr = static_cast<uint16_t>(PAGE_SIZE);

    // Copy active tuples to the end of the temp buffer
    for (uint16_t i = 0; i < header->slot_count; ++i) {
        if (slots[i].offset != 0) {
            temp_free_ptr = static_cast<uint16_t>(temp_free_ptr - slots[i].length);
            std::memcpy(temp_data + temp_free_ptr, data_ + slots[i].offset, slots[i].length);
            
            temp_slots[i].offset = temp_free_ptr;
            temp_slots[i].length = slots[i].length;
        } else {
            temp_slots[i].offset = 0;
            temp_slots[i].length = 0;
        }
    }

    temp_header->free_space_pointer = temp_free_ptr;

    // Copy temp buffer back to page memory
    std::memcpy(data_, temp_data, PAGE_SIZE);
}

} // namespace minidb::storage
