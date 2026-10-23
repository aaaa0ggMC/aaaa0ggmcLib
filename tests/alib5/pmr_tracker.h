/**
 * @file pmr_tracker.h
 * @brief PMR 内存池追踪器，用于单测中检测内存分配路由与内存泄漏 (ALib5)
 */
#pragma once
#include <gtest/gtest.h>
#include <memory_resource>
#include <cstddef>

namespace alib5::test {

    /**
     * @brief 统计型 PMR 内存资源，用于精确验证内存是否走入指定内存池及析构时是否彻底归还
     */
    class CountingMemoryResource : public std::pmr::memory_resource {
    private:
        std::pmr::memory_resource* upstream_{std::pmr::get_default_resource()};
        std::size_t allocated_bytes_{0};
        std::size_t deallocated_bytes_{0};
        std::size_t allocation_count_{0};
        std::size_t deallocation_count_{0};

    public:
        explicit CountingMemoryResource(std::pmr::memory_resource* upstream = std::pmr::get_default_resource())
            : upstream_(upstream) {}

        [[nodiscard]] std::size_t allocated_bytes() const noexcept { return allocated_bytes_; }
        [[nodiscard]] std::size_t deallocated_bytes() const noexcept { return deallocated_bytes_; }
        [[nodiscard]] std::size_t allocation_count() const noexcept { return allocation_count_; }
        [[nodiscard]] std::size_t deallocation_count() const noexcept { return deallocation_count_; }
        [[nodiscard]] std::size_t live_bytes() const noexcept { return allocated_bytes_ - deallocated_bytes_; }
        [[nodiscard]] bool has_leak() const noexcept { return allocated_bytes_ != deallocated_bytes_; }

    protected:
        void* do_allocate(std::size_t bytes, std::size_t alignment) override {
            allocated_bytes_ += bytes;
            ++allocation_count_;
            return upstream_->allocate(bytes, alignment);
        }

        void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
            deallocated_bytes_ += bytes;
            ++deallocation_count_;
            upstream_->deallocate(p, bytes, alignment);
        }

        bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
            return this == &other;
        }
    };

} // namespace alib5::test
