#include "minidb/cache/replacer.h"
#include <gtest/gtest.h>
#include <expected>
#include <string>

namespace minidb::cache {

TEST(ReplacerTest, LRUKBasicTest) {
    LRUKReplacer replacer(7, 2);

    // Initial state
    EXPECT_EQ(replacer.Size(), 0);

    // Record accesses for frames
    replacer.RecordAccess(1);
    replacer.RecordAccess(2);
    replacer.RecordAccess(3);
    replacer.RecordAccess(4);

    // Marks frames as evictable
    replacer.SetEvictable(1, true);
    replacer.SetEvictable(2, true);
    replacer.SetEvictable(3, true);
    replacer.SetEvictable(4, false); // 4 is not evictable (pinned)

    EXPECT_EQ(replacer.Size(), 3);

    // Perform eviction. Frames 1, 2, 3 all have fewer than 2 accesses (size 1 < K=2).
    // They are evicted in FIFO order of their first access (1, 2, then 3).
    auto evict1 = replacer.Evict();
    ASSERT_TRUE(evict1.has_value());
    EXPECT_EQ(*evict1, 1);

    auto evict2 = replacer.Evict();
    ASSERT_TRUE(evict2.has_value());
    EXPECT_EQ(*evict2, 2);

    EXPECT_EQ(replacer.Size(), 1); // Only frame 3 is left evictable
}

TEST(ReplacerTest, LRUKDistanceTest) {
    LRUKReplacer replacer(7, 2);

    // Access sequences
    replacer.RecordAccess(1); // t=1
    replacer.RecordAccess(2); // t=2
    replacer.RecordAccess(3); // t=3
    replacer.RecordAccess(4); // t=4

    replacer.RecordAccess(1); // t=5. Frame 1 history: [1, 5]
    replacer.RecordAccess(2); // t=6. Frame 2 history: [2, 6]
    replacer.RecordAccess(3); // t=7. Frame 3 history: [3, 7]

    // Set evictable
    replacer.SetEvictable(1, true);
    replacer.SetEvictable(2, true);
    replacer.SetEvictable(3, true);
    replacer.SetEvictable(4, true); // Frame 4 history: [4] (infinite distance)

    // Inf distance frame (4) must be evicted first
    auto evict1 = replacer.Evict();
    ASSERT_TRUE(evict1.has_value());
    EXPECT_EQ(*evict1, 4);

    // Remaining: 1, 2, 3 (all finite distance)
    // 1 has k-th previous access at t=1 (k-dist: now - 1)
    // 2 has k-th previous access at t=2 (k-dist: now - 2)
    // 3 has k-th previous access at t=3 (k-dist: now - 3)
    // Evict frame with LARGEST backward k-distance, which is the smallest timestamp: Frame 1 (t=1).
    auto evict2 = replacer.Evict();
    ASSERT_TRUE(evict2.has_value());
    EXPECT_EQ(*evict2, 1);

    auto evict3 = replacer.Evict();
    ASSERT_TRUE(evict3.has_value());
    EXPECT_EQ(*evict3, 2);

    auto evict4 = replacer.Evict();
    ASSERT_TRUE(evict4.has_value());
    EXPECT_EQ(*evict4, 3);

    EXPECT_EQ(replacer.Size(), 0);
}

} // namespace minidb::cache
