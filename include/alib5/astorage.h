/**
 * @file astorage.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief 一些奇奇怪怪的数据结构 / Miscellaneous data structures
 * @version 5.0
 * @date 2026-06-20
 *
 * @copyright Copyright (c) 2026
 *
 */
#ifndef ALIB5_ASTORAGE_H
#define ALIB5_ASTORAGE_H

#include <alib5/autil.h>
#include <alib5/adebug.h>
#include <algorithm>
#include <bit>
#include <limits>
#include <optional>
#include <vector>
#include <memory_resource>

namespace alib5::storage {

    //// Concepts ////

    /**
     * @brief Concept requiring a d_cleanup() member invoked right after the storage removes an element.
     */
    template<class T> concept NeedDataCleanup =
        requires(T& t){ t.d_cleanup(); };

    /**
     * @brief Concept requiring a reset(Args...) member usable to reinitialize a stored value.
     */
    template<class T, class... Args> concept CanReset = requires(T & t, Args&&... args) {
        t.reset(std::forward<Args>(args)...);
    };

    /**
     * @brief Concept requiring both reset(Args...) and a matching constructor so reuse can be safe.
     */
    template<class T, class... Args> concept IsResetableComponent = requires(T & t, Args&&... args) {
        t.reset(std::forward<Args>(args)...);
        T(std::forward<Args>(args)...);
    };

    /**
     * @brief Concept constraining foreach-style functors callable with a value reference.
     * @note alib6 parity: 同时支持 `func(T&)` 与 `func(usize index, T&)` 两种签名。
     */
    template<class F, class CompT>
    concept FuncForEachable = requires(F&& f, CompT& c) {
        f(c);
    } || requires(F&& f, usize idx, CompT& c) {
        f(idx, c);
    };

    //// MonoBitSet ////

    /**
     * @brief Monotonically growing bitset backed by a vector of 64-bit words.
     *
     * Supports fast iteration over set/zero bits via countr_zero, and bounds-checked
     * single-bit operations.
     *
     * @note alib6 parity: 底层 mask 改为 `std::pmr::vector`，构造时可注入内存资源；
     * 新增 `get_word_count()` / `get_allocator()` / `write_to_log()`，
     * 以及历史命名别名 `MonoticBitSet`。旧接口（`get_ecount` / `ensure` / `test` 等）全部保留。
     */
    struct ALIB5_API MonoBitSet {
        using store_t = uint64_t;
        static constexpr size_t data_size = sizeof(store_t) * __CHAR_BIT__;
        /// @brief 每个 word 的位数（log2(data_size)） / bits per word exponent
        static constexpr usize shift = 6;
        /// @brief 单个 word 内的位掩码 / bit mask inside one word
        static constexpr usize mask_bits = data_size - 1;

        std::pmr::vector<store_t> mask;

        /// @brief Compute how many store_t words are needed for the given element index.
        static constexpr size_t get_ecount(size_t count) {
            return count / data_size + 1;
        }

        /// @brief alib6 命名：容纳 bit_count 个位所需的 word 数 / words needed for bit_count bits
        [[nodiscard]] static constexpr usize get_word_count(usize bit_count) noexcept {
            return (bit_count + mask_bits) >> shift;
        }

        /// @brief 位图使用的内存资源 / memory resource backing the bitset
        [[nodiscard]] std::pmr::memory_resource* get_allocator() const noexcept {
            return mask.get_allocator().resource();
        }

        /// @brief Ensure the bitset has enough words to address the given element count.
        inline void ensure(size_t count) {
            size_t need = get_ecount(count);
            if (need > mask.size())
                mask.resize(need, 0);
        }

        /// @brief Set the bit at @p pos.
        inline void set(size_t pos) {
            size_t base = pos / data_size;
            if (base >= mask.size()) ensure(pos + 1);
            size_t offset = pos % data_size;
            mask[base] |= (store_t(1) << offset);
        }

        /// @brief Reset (clear) the bit at @p pos.
        inline void reset(size_t pos) {
            // alib6 parity: 越界复位先报警（debug），再安全返回
            panic_debug(get_word_count(pos + 1) > mask.size(), "MonoBitSet::reset out of bounds!");
            size_t base = pos / data_size;
            if (base >= mask.size()) return;
            size_t offset = pos % data_size;
            mask[base] &= ~(store_t(1) << offset);
        }

        /// @brief Read the bit at @p pos.
        inline bool get(size_t pos) const {
            size_t base = pos / data_size;
            if (base >= mask.size()) return false;
            size_t offset = pos % data_size;
            return (mask[base] >> offset) & 0x1;
        }

        /// @brief Alias of get(), kept for alib6 API parity.
        inline bool test(size_t pos) const { return get(pos); }

        /// @brief Count the bits set to 1 (hardware popcount).
        inline size_t count_1() const {
            size_t total = 0;
            for (auto word : mask) total += static_cast<size_t>(std::popcount(word));
            return total;
        }

        /// @brief Count the bits set to 0 within the first @p total_bits positions.
        inline size_t count_0(size_t total_bits) const {
            if (total_bits == 0) return 0;
            size_t ones = count_1();
            return total_bits > ones ? total_bits - ones : 0;
        }

        /// @brief Find the first set bit at or after @p start_pos (nullopt when none).
        inline std::optional<size_t> find_next_1(size_t start_pos) const {
            size_t word_idx = start_pos / data_size;
            if (word_idx >= mask.size()) return std::nullopt;

            size_t offset = start_pos % data_size;
            store_t current_word = mask[word_idx] & (~store_t(0) << offset);

            while (true) {
                if (current_word) {
                    return word_idx * data_size + static_cast<size_t>(std::countr_zero(current_word));
                }
                ++word_idx;
                if (word_idx >= mask.size()) break;
                current_word = mask[word_idx];
            }
            return std::nullopt;
        }

        /// @brief Find the first zero bit at or after @p start_pos, bounded by @p max_elements.
        inline std::optional<size_t> find_next_0(size_t start_pos, size_t max_elements) const {
            if (start_pos >= max_elements) return std::nullopt;
            size_t word_idx = start_pos / data_size;
            if (word_idx >= mask.size()) return std::nullopt;

            size_t offset = start_pos % data_size;
            store_t current_word = (~mask[word_idx]) & (~store_t(0) << offset);

            while (true) {
                if (current_word) {
                    size_t pos = word_idx * data_size + static_cast<size_t>(std::countr_zero(current_word));
                    if (pos < max_elements) return pos;
                    return std::nullopt;
                }
                ++word_idx;
                if (word_idx >= mask.size() || word_idx * data_size >= max_elements) break;
                current_word = ~mask[word_idx];
            }
            return std::nullopt;
        }

        /// @brief Walk every bit (0 and 1) up to @p max_elements, calling func(index, bit_value).
        inline void for_each_all(auto&& func, size_t max_elements = SIZE_MAX) const {
            size_t cursor = 0;
            for (auto word : mask) {
                for (unsigned i = 0; i < data_size; ++i) {
                    if (cursor >= max_elements) return;
                    func(cursor, (word >> i) & 0x1);
                    ++cursor;
                }
            }
        }

        /// @brief Walk only set bits via countr_zero, calling func(position).
        inline void for_each_1(auto&& func, size_t max_elements = SIZE_MAX) const {
            size_t base = 0;
            for (auto word : mask) {
                if (!word) { base += data_size; continue; }
                auto w = word;
                while (w) {
                    size_t offset = std::countr_zero(w);
                    size_t pos = base + offset;
                    if (pos >= max_elements) return;
                    func(pos);
                    w &= w - 1;  // clear lowest set bit
                }
                base += data_size;
            }
        }

        /// @brief Walk only zero bits (i.e. ~mask) via countr_zero, calling func(position).
        inline void for_each_0(auto&& func, size_t max_elements = SIZE_MAX) const {
            size_t base = 0;
            for (auto word : mask) {
                auto inverted = ~word;
                if (!inverted) { base += data_size; continue; }
                while (inverted) {
                    size_t offset = std::countr_zero(inverted);
                    size_t pos = base + offset;
                    if (pos >= max_elements) return;
                    func(pos);
                    inverted &= inverted - 1;
                }
                base += data_size;
            }
        }

        /// @brief Fill every word with all-ones (@p val=true) or all-zeros (@p val=false).
        inline void fill(bool val = false) {
            store_t fill_val = val ? std::numeric_limits<store_t>::max() : 0;
            std::fill(mask.begin(), mask.end(), fill_val);
        }

        /// @brief Check if the bitset has no set bits up to the populated range.
        inline bool none() const {
            for (auto word : mask)
                if (word) return false;
            return true;
        }

        /// @brief 写入日志目标 / write into a log-like target
        template<class Target>
        void write_to_log(Target& target) const {
            std::format_to(std::back_inserter(target), "MonoBitSet(ones={})", count_1());
        }

        /// @brief SIMD 向量化并行位与运算（alib6 parity）
        MonoBitSet& bitwise_and(const MonoBitSet& other) {
            usize min_sz = std::min(mask.size(), other.mask.size());
            for (usize i = 0; i < min_sz; ++i) {
                mask[i] &= other.mask[i];
            }
            if (mask.size() > min_sz) {
                std::fill(mask.begin() + min_sz, mask.end(), 0);
            }
            return *this;
        }

        /// @brief SIMD 向量化并行位或运算（alib6 parity）
        MonoBitSet& bitwise_or(const MonoBitSet& other) {
            if (other.mask.size() > mask.size()) {
                mask.resize(other.mask.size(), 0);
            }
            for (usize i = 0; i < other.mask.size(); ++i) {
                mask[i] |= other.mask[i];
            }
            return *this;
        }

        /// @brief alib6 parity: 构造时可注入内存资源 / allocator-aware construction
        explicit MonoBitSet(size_t elements = 0, std::pmr::memory_resource* mem = std::pmr::get_default_resource())
            : mask(mem) {
            ensure(elements);
        }
    };

    /// @brief 历史命名别名兼容 / legacy name alias (alib6 parity)
    using MonoticBitSet = MonoBitSet;

    //// FreelistLinearStorage ////

    /**
     * @brief Linear storage combining a vector, a free list, and a monotonic bitset for slot availability.
     *
     * @tparam T        Stored value type.
     * @tparam Internal Backing container type (default: pmr::vector<T>).
     *
     * When reusing a freed slot, reset(Args...) is preferred over destruct+construct if available.
     */
    template<class T, class Internal = std::pmr::vector<T>>
    struct ALIB5_API FreelistLinearStorage {
        Internal data;
        std::pmr::vector<size_t> free_elements;
        MonoBitSet available_bits;  ///< 1 = slot is free

        using reference = T&;
        using const_reference = const T&;
        using value_type = T;

        //// Capacity & access ////

        inline auto reserve(size_t sz) { return data.reserve(sz); }
        inline size_t size() const { return data.size(); }
        inline size_t capacity() const { return data.capacity(); }
        inline bool empty() const { return data.empty(); }

        /**
         * @brief Number of slots currently holding live elements (total slots minus free slots).
         *
         * alib6 parity: `occupied_count()` is derived from `data.size() - free_elements.size()`,
         * so it stays correct after slot reuse instead of relying on bitset popcount.
         */
        inline size_t occupied_count() const {
            return data.size() >= free_elements.size() ? data.size() - free_elements.size() : 0;
        }

        /// @brief Number of slots currently sitting on the free list.
        inline size_t free_count() const { return free_elements.size(); }

        /// @brief Check whether the slot at @p index is occupied (not free).
        inline bool is_occupied(size_t index) const {
            return index < data.size() && !available_bits.get(index);
        }

        /// @brief Check whether the slot at @p index is free.
        inline bool is_free(size_t index) const {
            return index < data.size() && available_bits.get(index);
        }

        inline reference operator[](size_t index) {
            if constexpr (requires { data.find(index); }) {
                auto it = data.find(index);
                panic_if(it == data.end(), "FreelistLinearStorage::[] out of bounds!");
                return it->second;
            } else {
                return data[index];
            }
        }

        inline const_reference operator[](size_t index) const {
            if constexpr (requires { data.find(index); }) {
                auto it = data.find(index);
                panic_if(it == data.end(), "FreelistLinearStorage::[] out of bounds!");
                return it->second;
            } else {
                return data[index];
            }
        }

        //// Lifecycle ////

        /**
         * @brief Drop every element, releasing the storage back to its initial state.
         *
         * Mirrors alib6 `FreelistLinearStorage::clear()`: elements that declare
         * `d_cleanup()` get the hook invoked before the backing container is wiped,
         * otherwise user-side auxiliary resources would silently leak.
         */
        inline void clear() {
            if constexpr (NeedDataCleanup<T>) {
                for_each([&](T& item) { item.d_cleanup(); });
            }
            data.clear();
            available_bits.mask.clear();
            free_elements.clear();
        }

        inline FreelistLinearStorage(
            size_t reserve_size = 0,
            std::pmr::memory_resource* mr_data = std::pmr::get_default_resource(),
            std::pmr::memory_resource* mr_free = std::pmr::get_default_resource()
        ) : data(mr_data), free_elements(mr_free), available_bits(reserve_size, mr_data) {
            data.reserve(reserve_size);
        }

        inline FreelistLinearStorage(const FreelistLinearStorage& other, std::pmr::memory_resource* mr)
            : data(other.data, mr), free_elements(other.free_elements, mr)
            // alib6 parity: 按 word 数重建容量后再整体拷贝，避免 pmr 位图错配
            , available_bits(other.available_bits.mask.size() * MonoBitSet::data_size, mr) {
            available_bits = other.available_bits;
        }

        inline FreelistLinearStorage(FreelistLinearStorage&& other) ALIB5_NOEXCEPT
            : data(std::move(other.data))
            , free_elements(std::move(other.free_elements))
            , available_bits(std::move(other.available_bits)) {}

        inline FreelistLinearStorage(FreelistLinearStorage&& other, std::pmr::memory_resource* mr)
            : data(std::move(other.data), mr)
            , free_elements(std::move(other.free_elements), mr)
            , available_bits(std::move(other.available_bits)) {}

        FreelistLinearStorage& operator=(const FreelistLinearStorage& other) {
            if (this == &other) [[unlikely]] return *this;
            data = other.data;
            free_elements = other.free_elements;
            available_bits = other.available_bits;
            return *this;
        }

        FreelistLinearStorage& operator=(FreelistLinearStorage&& other) ALIB5_NOEXCEPT {
            if (this == &other) [[unlikely]] return *this;
            data = std::move(other.data);
            free_elements = std::move(other.free_elements);
            available_bits = std::move(other.available_bits);
            return *this;
        }

        //// Iteration ////

        /**
         * @brief Call func on every occupied slot.
         *
         * Uses MonoBitSet::for_each_0 because available_bits marks free slots as 1,
         * so occupied slots are the zero bits. Supports both `func(T&)` and
         * `func(usize index, T&)` signatures (alib6 parity).
         */
        template<FuncForEachable<T> F>
        void for_each(F&& func) {
            available_bits.for_each_0([&](size_t pos) {
                if (pos >= size()) return;
                if constexpr (requires { func(pos, (*this)[pos]); }) {
                    func(pos, (*this)[pos]);
                } else {
                    func((*this)[pos]);
                }
            }, size());
        }

        /// @brief const 版本 / const overload (alib6 parity)
        template<FuncForEachable<T> F>
        void for_each(F&& func) const {
            available_bits.for_each_0([&](size_t pos) {
                if (pos >= size()) return;
                if constexpr (requires { func(pos, (*this)[pos]); }) {
                    func(pos, (*this)[pos]);
                } else {
                    func((*this)[pos]);
                }
            }, size());
        }

        //// Element insertion ////

        /// @brief Append a new element (no slot reuse). Returns a reference to it.
        template<class... Ts>
        inline T& next(Ts&&... args) {
            available_bits.ensure(data.size() + 1);
            if constexpr (requires { data.emplace_back(std::forward<Ts>(args)...); }) {
                return data.emplace_back(std::forward<Ts>(args)...);
            } else if constexpr (requires { data.emplace(std::forward<Ts>(args)...).first; }) {
                return data.emplace(data.size(), std::forward<Ts>(args)...).first->second;
            } else {
                static_assert(requires { data.emplace_back(std::forward<Ts>(args)...); }, "Unsupported container type");
            }
        }

        /// @brief Reuse the next free slot. Caller must guarantee a free slot exists.
        template<class... Ts>
        inline T& next_free(Ts&&... args) {
            size_t unused = 0;
            return next_free_with_index(unused, std::forward<Ts>(args)...);
        }

        /// @brief Reuse the next free slot, writing the reused index to @p out_index.
        template<class... Ts>
        inline T& next_free_with_index(size_t& out_index, Ts&&... args) {
            panic_debug(free_elements.empty(), "No free elements in storage!");
            size_t index = free_elements.back();
            available_bits.reset(index);
            free_elements.pop_back();
            out_index = index;

            T& ref = (*this)[index];
            if constexpr (CanReset<T, Ts...>) {
                ref.reset(std::forward<Ts>(args)...);
            } else {
                ref.~T();
                new (&ref) T(std::forward<Ts>(args)...);
            }
            return ref;
        }

        //// Element removal ////

        /**
         * @brief Mark the slot at @p index as free, invoking d_cleanup() if present.
         *
         * @note alib6 parity: the bounds check is a release-safe `panic_if`, not a
         * `panic_debug` that compiles away under NDEBUG. An out-of-range index used to
         * read `available_bits.get(index)` past the bitset words (UB) and then push a
         * bogus entry onto the free list.
         */
        inline void remove(size_t index) {
            panic_if(index >= data.size(), "FreelistLinearStorage::remove index out of bounds!");
            if (available_bits.get(index)) {
                panic_debug(true, "Double free in storage at index!");
                return;
            }
            if constexpr (NeedDataCleanup<T>) {
                (*this)[index].d_cleanup();
            }
            available_bits.set(index);
            free_elements.push_back(index);
        }

        //// Combined try_next ////

        /// @brief Obtain an element: reuse a free slot if any, otherwise append.
        template<class... Ts>
        inline T& try_next(bool& is_new, Ts&&... args) {
            size_t unused = 0;
            return try_next_with_index(is_new, unused, std::forward<Ts>(args)...);
        }

        /// @brief Obtain an element with the slot index reported.
        template<class... Ts>
        inline T& try_next_with_index(bool& is_new, size_t& out_index, Ts&&... args) {
            if (free_elements.empty()) {
                is_new = true;
                out_index = data.size();
                return next(std::forward<Ts>(args)...);
            } else {
                is_new = false;
                return next_free_with_index(out_index, std::forward<Ts>(args)...);
            }
        }
    };

} // namespace alib5::storage

#endif
