#include "minidb/storage/disk_manager.h"
#include "minidb/utils/logger.h"
#include <benchmark/benchmark.h>
#include <filesystem>
#include <cstring>
#include <vector>

namespace minidb::storage::benchmark_test {

static void BM_DiskManagerWrite(benchmark::State& state) {
    minidb::utils::Logger::Initialize();
    std::filesystem::path test_db = "benchmark_write_db.bin";
    std::filesystem::remove(test_db);

    {
        DiskManager dm(test_db);
        std::vector<page_id_t> pages;
        char buffer[PAGE_SIZE];
        std::memset(buffer, 'B', PAGE_SIZE);

        for (auto _ : state) {
            auto page_id_res = dm.AllocatePage();
            if (page_id_res.has_value()) {
                pages.push_back(*page_id_res);
                auto write_res = dm.WritePage(*page_id_res, buffer);
                benchmark::DoNotOptimize(write_res);
            }
        }
    }
    std::filesystem::remove(test_db);
}
BENCHMARK(BM_DiskManagerWrite);

static void BM_DiskManagerRead(benchmark::State& state) {
    minidb::utils::Logger::Initialize();
    std::filesystem::path test_db = "benchmark_read_db.bin";
    std::filesystem::remove(test_db);

    {
        DiskManager dm(test_db);
        std::vector<page_id_t> pages;
        char buffer[PAGE_SIZE];
        std::memset(buffer, 'A', PAGE_SIZE);

        // Pre-allocate and pre-write pages
        for (int i = 0; i < 1000; ++i) {
            auto page_id_res = dm.AllocatePage();
            if (page_id_res.has_value()) {
                pages.push_back(*page_id_res);
                dm.WritePage(*page_id_res, buffer);
            }
        }

        size_t idx = 0;
        for (auto _ : state) {
            auto read_res = dm.ReadPage(pages[idx % pages.size()], buffer);
            benchmark::DoNotOptimize(read_res);
            idx++;
        }
    }
    std::filesystem::remove(test_db);
}
BENCHMARK(BM_DiskManagerRead);

} // namespace minidb::storage::benchmark_test

BENCHMARK_MAIN();
