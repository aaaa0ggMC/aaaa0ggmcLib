/**
 * @file time.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Time formatting and adaptive duration normalization utilities / 时间格式化与耗时自适应换算工具 (接口定义)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

export module alib6.core:time;
import std;
import :types;
import :memory;

namespace pmr = std::pmr;

export namespace alib6::time {

    /**
     * @brief Format current local wall-clock time as "YYYY-MM-DD HH:MM:SS" / 获取当前本地时间的格式化字符串 (YYYY-MM-DD HH:MM:SS)
     * @param mem PMR memory resource for the returned string / 用于分配返回字符串的 PMR 内存资源
     * @return pmr::string Formatted local timestamp / 格式化后的时间字符串
     */
    [[nodiscard]] pmr::string get_time(memory_resource* mem = get_default_resource());

    /**
     * @brief Normalize an elapsed time in milliseconds to an adaptive unit ("s", "ms", "us", "ns") / 对毫秒耗时进行自适应单位归一化换算
     * @param t_ms Elapsed duration in milliseconds / 输入耗时（毫秒）
     * @return std::pair<double, std::string_view> Scaled value and static unit string / 缩放后数值与静态单位视图
     */
    [[nodiscard]] std::pair<double, std::string_view> normalize_elapse(double t_ms) noexcept;

    /**
     * @brief Format integer seconds into a human-readable duration (e.g. "1y 2d 3h 4m 5s") / 格式化秒数为可读持续时间字符串
     * @param total_secs Total duration in seconds (values <= 0 return "0s") / 总秒数（<=0 返回 "0s"）
     * @param mem PMR memory resource for the returned string / 用于分配返回字符串的 PMR 内存资源
     * @return pmr::string Human-readable duration / 可读持续时间字符串
     */
    [[nodiscard]] pmr::string format_duration(i64 total_secs, memory_resource* mem = get_default_resource());

} // namespace alib6::time

export namespace alib6::misc {
    using alib6::time::normalize_elapse;
}
