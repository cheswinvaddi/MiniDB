#include "minidb/cache/buffer_pool_manager.h"
#include "minidb/storage/disk_manager.h"
#include "minidb/utils/logger.h"
#include <gtest/gtest.h>
#include <filesystem>
#include <vector>
#include <cstring>
#include <thread>

namespace minidb::cache {

class BufferPoolManagerTest : public ::testing::Test {
protected:
    void SetUp() override {
        minidb::utils::Logger::Initialize();
        db_path_ = "test_bpm.bin";
        std::filesystem::remove(db_path_);
    }

    void TearDown() override {
        std::filesystem::remove(db_path_);
    }

    std::filesystem::path db_path_;
};

TEST_F(BufferPoolManagerTest, BasicTest) {
    auto disk_manager = std::make_unique<storage::DiskManager>(db_path_);
    // Buffer pool of size 3
    auto bpm = std::make_unique<BufferPoolManager>(3, disk_manager.get(), 2);

    page_id_t p0, p1, p2, p3;
    
    // Allocate 3 pages (fills the pool)
    auto *page0 = bpm->NewPage(p0).value();
    auto *page1 = bpm->NewPage(p1).value();
    auto *page2 = bpm->NewPage(p2).value();

    ASSERT_NE(page0, nullptr);
    ASSERT_NE(page1, nullptr);
    ASSERT_NE(page2, nullptr);

    EXPECT_EQ(p0, 1); // 0 is header page
    EXPECT_EQ(p1, 2);
    EXPECT_EQ(p2, 3);

    // Write content to page 0
    std::strcpy(page0->GetData(), "Hello World");

    // Unpin page 0 as dirty
    EXPECT_TRUE(bpm->UnpinPage(p0, true).has_value());
    EXPECT_TRUE(bpm->UnpinPage(p1, false).has_value());
    EXPECT_TRUE(bpm->UnpinPage(p2, false).has_value());

    // Page 0, 1, 2 are unpinned. Page 0 is dirty.
    // Fetch a new page (triggers eviction). Page 0 should be evicted, writing its data to disk.
    auto *page3 = bpm->NewPage(p3).value();
    ASSERT_NE(page3, nullptr);
    EXPECT_EQ(p3, 4);

    // Fetch page 0 again from disk
    auto *page0_re = bpm->FetchPage(p0).value();
    ASSERT_NE(page0_re, nullptr);
    EXPECT_EQ(std::strcmp(page0_re->GetData(), "Hello World"), 0);

    // Unpin page 0 again
    EXPECT_TRUE(bpm->UnpinPage(p0, false).has_value());
    EXPECT_TRUE(bpm->UnpinPage(p3, false).has_value());
}

TEST_F(BufferPoolManagerTest, PinnedEvictionError) {
    auto disk_manager = std::make_unique<storage::DiskManager>(db_path_);
    auto bpm = std::make_unique<BufferPoolManager>(2, disk_manager.get(), 2);

    page_id_t p0, p1, p2;

    // Allocate 2 pages
    auto *page0 = bpm->NewPage(p0).value();
    auto *page1 = bpm->NewPage(p1).value();
    ASSERT_NE(page0, nullptr);
    ASSERT_NE(page1, nullptr);

    // Do NOT unpin page 0 or page 1 (keep them pinned)
    // Attempting to allocate a third page should fail because no frame can be evicted
    auto page2_res = bpm->NewPage(p2);
    ASSERT_FALSE(page2_res.has_value());

    // Unpin page 1
    EXPECT_TRUE(bpm->UnpinPage(p1, false).has_value());

    // Now page 2 can be allocated by evicting page 1
    auto page2_res_new = bpm->NewPage(p2);
    ASSERT_TRUE(page2_res_new.has_value());
    EXPECT_EQ(p2, 3);
}

TEST_F(BufferPoolManagerTest, PageDeletion) {
    auto disk_manager = std::make_unique<storage::DiskManager>(db_path_);
    auto bpm = std::make_unique<BufferPoolManager>(2, disk_manager.get(), 2);

    page_id_t p0;
    auto *page0 = bpm->NewPage(p0).value();
    ASSERT_NE(page0, nullptr);

    // Attempting to delete a pinned page should fail
    auto del_fail = bpm->DeletePage(p0);
    ASSERT_FALSE(del_fail.has_value());

    // Unpin page 0
    EXPECT_TRUE(bpm->UnpinPage(p0, false).has_value());

    // Deleting unpinned page should succeed
    auto del_ok = bpm->DeletePage(p0);
    ASSERT_TRUE(del_ok.has_value());

    // Fetch deleted page should fail (or return blank, but since disk manager deallocated it,
    // reading it yields error or out of bounds)
    auto fetch_del = bpm->FetchPage(p0);
    ASSERT_FALSE(fetch_del.has_value());
}

} // namespace minidb::cache
