#include "minidb/cache/buffer_pool_manager.h"
#include "minidb/storage/disk_manager.h"
#include "minidb/utils/logger.h"
#include <benchmark/benchmark.h>
#include <filesystem>
#include <vector>

namespace minidb::cache::benchmark_test {

static void BM_BpmCacheHit(benchmark::State& state) {
    minidb::utils::Logger::Initialize();
    std::filesystem::path test_db = "benchmark_bpm.bin";
    std::filesystem::remove(test_db);

    {
        auto dm = std::make_unique<storage::DiskManager>(test_db);
        auto bpm = std::make_unique<BufferPoolManager>(100, dm.get(), 2);

        page_id_t pid;
        // Allocate a page
        bpm->NewPage(pid);
        bpm->UnpinPage(pid, false);

        // Benchmark fetching the same cached page repeatedly (100% cache hit)
        for (auto _ : state) {
            auto page_res = bpm->FetchPage(pid);
            benchmark::DoNotOptimize(page_res);
            bpm->UnpinPage(pid, false);
        }
    }
    std::filesystem::remove(test_db);
}
BENCHMARK(BM_BpmCacheHit);

static void BM_BpmCacheMissWithEviction(benchmark::State& state) {
    minidb::utils::Logger::Initialize();
    std::filesystem::path test_db = "benchmark_bpm_miss.bin";
    std::filesystem::remove(test_db);

    {
        auto dm = std::make_unique<storage::DiskManager>(test_db);
        // Small buffer pool (10 frames) to force constant evictions
        auto bpm = std::make_unique<BufferPoolManager>(10, dm.get(), 2);

        std::vector<page_id_t> pids;
        for (int i = 0; i < 50; ++i) {
            page_id_t pid;
            bpm->NewPage(pid);
            bpm->UnpinPage(pid, false);
            pids.push_back(pid);
        }

        size_t idx = 0;
        for (auto _ : state) {
            // Cyclically fetch 50 pages into 10 frames (100% cache misses causing eviction)
            page_id_t pid = pids[idx % pids.size()];
            auto page_res = bpm->FetchPage(pid);
            benchmark::DoNotOptimize(page_res);
            bpm->UnpinPage(pid, false);
            idx++;
        }
    }
    std::filesystem::remove(test_db);
}
BENCHMARK(BM_BpmCacheMissWithEviction);

} // namespace minidb::cache::benchmark_test

BENCHMARK_MAIN();
