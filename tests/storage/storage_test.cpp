#include "minidb/storage/disk_manager.h"
#include "minidb/storage/slotted_page.h"
#include "minidb/utils/logger.h"
#include <gtest/gtest.h>
#include <filesystem>
#include <vector>
#include <cstring>
#include <random>

namespace minidb::storage {

class StorageTest : public ::testing::Test {
protected:
    void SetUp() override {
        minidb::utils::Logger::Initialize();
        db_path_ = "test_db.bin";
        std::filesystem::remove(db_path_);
    }

    void TearDown() override {
        std::filesystem::remove(db_path_);
    }

    std::filesystem::path db_path_;
};

// --- DiskManager Tests ---

TEST_F(StorageTest, DiskManagerInit) {
    {
        DiskManager disk_manager(db_path_);
        EXPECT_EQ(disk_manager.GetNumPages(), 1); // 1 header page
    }
    EXPECT_TRUE(std::filesystem::exists(db_path_));
    EXPECT_EQ(std::filesystem::file_size(db_path_), PAGE_SIZE);
}

TEST_F(StorageTest, DiskManagerAllocationAndReadWrite) {
    DiskManager disk_manager(db_path_);

    // Allocate 3 pages
    auto p1 = disk_manager.AllocatePage();
    ASSERT_TRUE(p1.has_value());
    EXPECT_EQ(*p1, 1);

    auto p2 = disk_manager.AllocatePage();
    ASSERT_TRUE(p2.has_value());
    EXPECT_EQ(*p2, 2);

    auto p3 = disk_manager.AllocatePage();
    ASSERT_TRUE(p3.has_value());
    EXPECT_EQ(*p3, 3);

    EXPECT_EQ(disk_manager.GetNumPages(), 4); // 1 header + 3 allocated pages

    // Write content to page 1 and page 2
    char write_buf1[PAGE_SIZE];
    char write_buf2[PAGE_SIZE];
    std::memset(write_buf1, 'A', PAGE_SIZE);
    std::memset(write_buf2, 'B', PAGE_SIZE);

    EXPECT_TRUE(disk_manager.WritePage(*p1, write_buf1).has_value());
    EXPECT_TRUE(disk_manager.WritePage(*p2, write_buf2).has_value());

    // Read and verify content
    char read_buf[PAGE_SIZE];
    auto read_res = disk_manager.ReadPage(*p1, read_buf);
    ASSERT_TRUE(read_res.has_value());
    EXPECT_EQ(std::memcmp(read_buf, write_buf1, PAGE_SIZE), 0);

    read_res = disk_manager.ReadPage(*p2, read_buf);
    ASSERT_TRUE(read_res.has_value());
    EXPECT_EQ(std::memcmp(read_buf, write_buf2, PAGE_SIZE), 0);

    // Out of bounds check
    auto bad_read = disk_manager.ReadPage(999, read_buf);
    ASSERT_FALSE(bad_read.has_value());
    EXPECT_EQ(bad_read.error(), StorageError::PAGE_OUT_OF_BOUNDS);
}

TEST_F(StorageTest, DiskManagerPageRecycling) {
    DiskManager disk_manager(db_path_);

    auto p1 = disk_manager.AllocatePage();
    auto p2 = disk_manager.AllocatePage();
    auto p3 = disk_manager.AllocatePage();
    
    ASSERT_TRUE(p1.has_value());
    ASSERT_TRUE(p2.has_value());
    ASSERT_TRUE(p3.has_value());
    EXPECT_EQ(disk_manager.GetNumPages(), 4);

    // Write some dummy data to page 2 (Page ID 2)
    char data[PAGE_SIZE];
    std::memset(data, 'X', PAGE_SIZE);
    disk_manager.WritePage(*p2, data);

    // Deallocate page 2
    auto dealloc_res = disk_manager.DeallocatePage(*p2);
    ASSERT_TRUE(dealloc_res.has_value());
    EXPECT_EQ(disk_manager.GetNumPages(), 4); // File size shouldn't shrink

    // Re-allocate: Should yield page 2 (recycled)
    auto p_recycled = disk_manager.AllocatePage();
    ASSERT_TRUE(p_recycled.has_value());
    EXPECT_EQ(*p_recycled, *p2);

    // Recycled page should be zero-initialized
    char check_buf[PAGE_SIZE];
    disk_manager.ReadPage(*p_recycled, check_buf);
    for (size_t i = 0; i < PAGE_SIZE; ++i) {
        EXPECT_EQ(check_buf[i], 0);
    }

    // Verify header deallocation guard
    auto bad_dealloc = disk_manager.DeallocatePage(0);
    ASSERT_FALSE(bad_dealloc.has_value());
    EXPECT_EQ(bad_dealloc.error(), StorageError::WRITE_FAILED);
}

// --- SlottedPage Tests ---

TEST_F(StorageTest, SlottedPageInsertAndRead) {
    char page_data[PAGE_SIZE];
    SlottedPage page(page_data);
    page.Init();

    EXPECT_EQ(page.GetSlotCount(), 0);
    EXPECT_EQ(page.GetLSN(), INVALID_LSN);

    std::string tuple1 = "Hello, database engine!";
    std::string tuple2 = "C++23 is fantastic.";

    auto slot1 = page.InsertTuple(tuple1.data(), static_cast<uint16_t>(tuple1.size()));
    ASSERT_TRUE(slot1.has_value());
    EXPECT_EQ(*slot1, 0);

    auto slot2 = page.InsertTuple(tuple2.data(), static_cast<uint16_t>(tuple2.size()));
    ASSERT_TRUE(slot2.has_value());
    EXPECT_EQ(*slot2, 1);

    EXPECT_EQ(page.GetSlotCount(), 2);

    // Read back and compare
    auto r1 = page.ReadTuple(*slot1);
    ASSERT_TRUE(r1.has_value());
    std::string read_str1(r1->begin(), r1->end());
    EXPECT_EQ(read_str1, tuple1);

    auto r2 = page.ReadTuple(*slot2);
    ASSERT_TRUE(r2.has_value());
    std::string read_str2(r2->begin(), r2->end());
    EXPECT_EQ(read_str2, tuple2);
}

TEST_F(StorageTest, SlottedPageDeleteAndReuse) {
    char page_data[PAGE_SIZE];
    SlottedPage page(page_data);
    page.Init();

    std::string t1 = "Record 1";
    std::string t2 = "Record 2";
    std::string t3 = "Record 3";

    auto s1 = page.InsertTuple(t1.data(), static_cast<uint16_t>(t1.size()));
    auto s2 = page.InsertTuple(t2.data(), static_cast<uint16_t>(t2.size()));
    auto s3 = page.InsertTuple(t3.data(), static_cast<uint16_t>(t3.size()));

    EXPECT_EQ(page.GetSlotCount(), 3);
    EXPECT_FALSE(page.IsSlotDeleted(*s2));

    // Delete Record 2
    auto del_res = page.DeleteTuple(*s2);
    ASSERT_TRUE(del_res.has_value());
    EXPECT_TRUE(page.IsSlotDeleted(*s2));

    // Read deleted record should fail
    auto read_del = page.ReadTuple(*s2);
    ASSERT_FALSE(read_del.has_value());

    // Insert new record: Should reuse slot 1 (reclaimed Record 2 slot)
    std::string t4 = "New Rec";
    auto s4 = page.InsertTuple(t4.data(), static_cast<uint16_t>(t4.size()));
    ASSERT_TRUE(s4.has_value());
    EXPECT_EQ(*s4, *s2); // Reused slot
    EXPECT_EQ(page.GetSlotCount(), 3); // Count remains 3

    auto r4 = page.ReadTuple(*s4);
    ASSERT_TRUE(r4.has_value());
    std::string read_str4(r4->begin(), r4->end());
    EXPECT_EQ(read_str4, t4);
}

TEST_F(StorageTest, SlottedPageUpdateInPlaceAndRelocate) {
    char page_data[PAGE_SIZE];
    SlottedPage page(page_data);
    page.Init();

    std::string t1 = "AAAA";
    std::string t2 = "BBBB";

    auto s1 = page.InsertTuple(t1.data(), static_cast<uint16_t>(t1.size()));
    auto s2 = page.InsertTuple(t2.data(), static_cast<uint16_t>(t2.size()));

    // 1. Update in-place (same size)
    std::string t2_new = "CCCC";
    auto up_res = page.UpdateTuple(*s2, t2_new.data(), static_cast<uint16_t>(t2_new.size()));
    ASSERT_TRUE(up_res.has_value());
    
    auto r2 = page.ReadTuple(*s2);
    ASSERT_TRUE(r2.has_value());
    std::string read_str(r2->begin(), r2->end());
    EXPECT_EQ(read_str, t2_new);

    // 2. Update in-place with shrink
    std::string t2_short = "CC";
    up_res = page.UpdateTuple(*s2, t2_short.data(), static_cast<uint16_t>(t2_short.size()));
    ASSERT_TRUE(up_res.has_value());
    
    r2 = page.ReadTuple(*s2);
    ASSERT_TRUE(r2.has_value());
    std::string read_str_short(r2->begin(), r2->end());
    EXPECT_EQ(read_str_short, t2_short);

    // 3. Update with size increase (relocates + defragments)
    std::string t2_long = "HugeUpdateTestForRelocating";
    up_res = page.UpdateTuple(*s2, t2_long.data(), static_cast<uint16_t>(t2_long.size()));
    ASSERT_TRUE(up_res.has_value());

    r2 = page.ReadTuple(*s2);
    ASSERT_TRUE(r2.has_value());
    std::string read_str_long(r2->begin(), r2->end());
    EXPECT_EQ(read_str_long, t2_long);

    // Ensure slot 1 is still slot 1
    EXPECT_EQ(*s2, 1);
}

TEST_F(StorageTest, SlottedPageOutOfSpace) {
    char page_data[PAGE_SIZE];
    SlottedPage page(page_data);
    page.Init();

    // Insert tuples until page is full
    std::string heavy_payload(500, 'X');
    for (int i = 0; i < 8; ++i) {
        auto s = page.InsertTuple(heavy_payload.data(), static_cast<uint16_t>(heavy_payload.size()));
        ASSERT_TRUE(s.has_value());
    }

    // Attempting to insert another large payload should fail
    auto fail_slot = page.InsertTuple(heavy_payload.data(), static_cast<uint16_t>(heavy_payload.size()));
    ASSERT_FALSE(fail_slot.has_value());
}

} // namespace minidb::storage
