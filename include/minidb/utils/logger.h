#pragma once

#include <memory>
#include <spdlog/spdlog.h>

namespace minidb::utils {

class Logger {
public:
    static void Initialize(const std::string &log_file = "");
    static std::shared_ptr<spdlog::logger> Get();

private:
    static std::shared_ptr<spdlog::logger> logger_;
};

} // namespace minidb::utils

#define LOG_TRACE(...) SPDLOG_LOGGER_TRACE(::minidb::utils::Logger::Get(), __VA_ARGS__)
#define LOG_DEBUG(...) SPDLOG_LOGGER_DEBUG(::minidb::utils::Logger::Get(), __VA_ARGS__)
#define LOG_INFO(...)  SPDLOG_LOGGER_INFO(::minidb::utils::Logger::Get(), __VA_ARGS__)
#define LOG_WARN(...)  SPDLOG_LOGGER_WARN(::minidb::utils::Logger::Get(), __VA_ARGS__)
#define LOG_ERROR(...) SPDLOG_LOGGER_ERROR(::minidb::utils::Logger::Get(), __VA_ARGS__)
