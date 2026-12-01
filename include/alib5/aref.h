/**
 * @file aref.h
 * @brief Non-dangling indexed references into containers with single and multi-level access. / 不悬垂的容器索引引用，支持单层与多层访问。
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.5
 * @copyright Copyright(c) 2026
 *
 * @par Original Comment:
 * 不会悬垂的比较安全的容器数据wrapper,Release下单次性能损失为0.3ns
 *
 * @start-date 2025/11/08
 *
 * @note 本文件以 alib6 `alib6.core:ref` 为基准回移（去掉 module 语法、命名空间改回 alib5）：
 *  - 新增 `IndexableContainer` 概念（比旧 `CanAccessItem` 更宽松，旧概念保留）。
 *  - RefWrapper / MultiRefWrapper 补齐 const 重载、`operator*`、隐式引用转换、
 *    `[]` / `()` 穿透、全套比较/算术/位运算穿透与 `write_to_log`。
 *  - 越界检查由 `panic_debug`（NDEBUG 下被移除）升级为 `panic_if`（release 亦生效），
 *    与 alib6 行为一致。
 *  - 导航 API 采用 alib6 命名（next_element / prev_element / advance / offset_element /
 *    parent / child / with_index / set_index / get_indices）；旧命名
 *    （next_ref / prev_ref / advance_ref / offset_ref）作为等价转发保留。
 *  - `operator()` / `operator[]` 与 alib6 一致：透明穿透到被引用元素，
 *    不再承担「层级导航」职责（层级请用 parent() / child() / with_index()）。
 *
 * @start-date 2025/11/08
 *
 * @note Benchmark测试(使用aperf.h)平台plat[3](见SUMMARY.md):
 * @par 单引用：
 * @code {.cpp}
 * std::vector<int> a = {1,2,3};
 * auto& vana_ref = a[0];
 * auto new_ref = ref(a,0);
 * lg(LOG_INFO) << Benchmark([&vana_ref]{
 *     vana_ref = 0;
 * }).run(10'000,10'000) << endlog;
 * lg(LOG_INFO) << Benchmark([&new_ref]{
 *    new_ref = 0;
 * }).run(10'000,10'000) << endlog;
 * @endcode
 * DEBUG:
 *     C++ Ref 1.410609797858342ns
 *     Wrapper 8.927001545089297ns
 * RELEASE:
 *     C++ Ref 1.2750915630022064ns
 *     Wrapper 1.5495357956751832ns
 *
 * @par 多引用
 * @code {.cpp}
 * std::vector<std::vector<int>> a = {
 *     {1,2,3,4},
 *     {5,6,7},
 *     {8,9}
 * };
 * auto& vana_ref = a[0][1];
 * auto new_ref = refs(a,0,1);
 *
 * lg(LOG_INFO) << Benchmark([&vana_ref]{
 *     vana_ref = 0;
 * }).run(10'000,10'000) << endlog;
 * lg(LOG_INFO) << Benchmark([&new_ref]{
 *    new_ref = 0;
 * }).run(10'000,10'000) << endlog;
 * lg(LOG_INFO) << Benchmark([&a]{
 *     a[0][1] = 0;
 * }).run(10'000,10'000) << endlog;
 * @endcode
 * DEBUG:
 *     C++ Ref 1.494575940341747ns
 *     Wrapper 19.85820199479349ns
 *     RawCall 6.377627414622111ns
 * RELEASE:
 *     C++ Ref 1.2744976629619487ns
 *     Wrapper 1.9192375475540757ns
 *     RawCall 1.395340859744465ns
 *
 * @par 结论
 * 更多测试可自行，从结果来看，DEBUG模式下单次cost为8ns左右，RELEASE下为0.4ns左右，对于多引用，性能损失稳定为N*Base
 * 可用且安全
 */
#ifndef ALIB5_AREF
#define ALIB5_AREF
#include <algorithm>
#include <concepts>
#include <limits>
#include <type_traits>
#include <cassert>
#include <utility>
#include <cstddef>
#include <cstdint>
#include <array>
#include <alib5/adebug.h>
#include <alib5/autil.h>

namespace alib5{
    /// @brief Concept requiring container @p T expose operator[], size(), empty(), value_type, and reference.
    template<class T> concept CanAccessItem = requires(T&t){
        { t[0] } -> std::same_as<typename T::reference>;
        t.size();
        t.empty();
        typename T::value_type;
        typename T::reference;
    };

    /**
     * @brief 判定是否为支持随机索引、大小查询的容器概念（alib6 `IndexableContainer` 回移）。
     * @details 比 CanAccessItem 更宽松：不要求 `reference` 成员类型，只要 `t[i]` 是合法表达式。
     */
    template<class T>
    concept IndexableContainer = requires(T& t, usize i) {
        t[i];
        t.size();
        t.empty();
        typename T::value_type;
    };

    /// @brief Concept constraining to integer-like index types accepted by RefWrapper indexing.
    template<class T> concept IsNumber =
        std::is_same_v<T,std::size_t> ||
        std::is_same_v<T,int> ||
        std::is_same_v<T,long> ||
        std::is_same_v<T,unsigned int> ||
        std::is_same_v<T,unsigned long> ||
        std::is_same_v<T,short> ||
        std::is_same_v<T,unsigned short>;


    /**
     * @brief Index-based wrapper referencing one slot of a container; survives container moves, debug-bounded.
     *
     * @par Original Comment:
     * 通过持有index从而保证一定的安全性，Release优化后仅仅多出0.3ns(5.7Ghz电脑)的解引用时长
     *
     * @tparam Cont
     */
    template<IndexableContainer Cont> struct RefWrapper{
        using BaseType = typename Cont::value_type;
        /// @brief Pointer to the owning container; caller must keep it alive. 容器的引用，所以你需要保证至少容器是存在的，嵌套容器就可能不太支持了
        ///
        /// @par Original Comment:
        /// 容器的引用，所以你需要保证至少容器是存在的，嵌套容器就可能不太支持了
        /// 不行了，受不了了，准备改成指针
        Cont * cont { nullptr };
        /// @brief Current index into the container; max size_t means unset. index
        std::size_t index { std::numeric_limits<size_t>::max() };

        /// @brief True when the current index still points to a live element. 确认现在是否还存在数据
        [[nodiscard]] inline bool has_data() const noexcept {
            return cont && index < cont->size();
        }

        /// @brief True when cont is non-null and the index is in range. 综合确认是否有效
        [[nodiscard]] inline bool valid() const noexcept {
            return has_data();
        }

        /// @brief Return a reference to the element, with release-safe bounds checks. 获取当前的引用
        [[nodiscard]] inline decltype(auto) get() {
            panic_if(!cont, "RefWrapper: root container pointer is null!");
            panic_if(index >= cont->size(), "RefWrapper: index out of bounds!");
            return (*cont)[index];
        }

        /// @brief const 版本 / const overload
        [[nodiscard]] inline decltype(auto) get() const {
            panic_if(!cont, "RefWrapper: root container pointer is null!");
            panic_if(index >= cont->size(), "RefWrapper: index out of bounds!");
            return (*cont)[index];
        }

        /// @brief Return a pointer to the element, with release-safe bounds checks.
        [[nodiscard]] inline auto* ptr() {
            return std::addressof(get());
        }

        /// @brief const 版本 / const overload
        [[nodiscard]] inline const auto* ptr() const {
            return std::addressof(get());
        }

        /// @brief Pointer access to the referenced element. 访问应用内部
        inline auto* operator->(){
            return &(get());
        }

        /// @brief const 版本 / const overload
        inline const auto* operator->() const {
            return &(get());
        }

        // ==================== 解引用与原生引用穿透 (alib6 回移) ====================
        /// @brief 解引用穿透 / dereference pass-through
        inline decltype(auto) operator*() { return get(); }
        /// @brief const 版本 / const overload
        inline decltype(auto) operator*() const { return get(); }

        /// @brief 隐式转换为被引用元素 / implicit conversion to the referenced element
        inline operator decltype(std::declval<Cont&>()[0])() { return get(); }
        /// @brief const 版本 / const overload
        inline operator decltype(std::declval<const Cont&>()[0])() const { return get(); }

        /// @brief 下标 [] 穿透 / subscript pass-through
        template<class... Args>
        inline decltype(auto) operator[](Args&&... args)
            requires requires { get()[std::forward<Args>(args)...]; }
        {
            return get()[std::forward<Args>(args)...];
        }

        /// @brief const 版本 / const overload
        template<class... Args>
        inline decltype(auto) operator[](Args&&... args) const
            requires requires { get()[std::forward<Args>(args)...]; }
        {
            return get()[std::forward<Args>(args)...];
        }

        /// @brief 调用 () 穿透 / call pass-through
        template<class... Args>
        inline decltype(auto) operator()(Args&&... args)
            requires requires { get()(std::forward<Args>(args)...); }
        {
            return get()(std::forward<Args>(args)...);
        }

        /// @brief const 版本 / const overload
        template<class... Args>
        inline decltype(auto) operator()(Args&&... args) const
            requires requires { get()(std::forward<Args>(args)...); }
        {
            return get()(std::forward<Args>(args)...);
        }

        // ==================== 赋值、算术与比较操作符穿透 ====================
        template<class U>
        inline decltype(auto) operator=(U&& val)
            requires (!std::same_as<std::remove_cvref_t<U>, RefWrapper> &&
                      requires { get() = std::forward<U>(val); })
        {
            return get() = std::forward<U>(val);
        }

        #define ALIB5_DEFINE_REF_CONST_OP(op) \
            template<class U> \
                requires (!std::same_as<std::remove_cvref_t<U>, RefWrapper> && \
                          requires(const RefWrapper& self, U&& v) { self.get() op std::forward<U>(v); }) \
            inline auto operator op(U&& val) const { \
                return get() op std::forward<U>(val); \
            }

        #define ALIB5_DEFINE_REF_MUT_OP(op) \
            template<class U> \
            inline decltype(auto) operator op(U&& val) \
                requires requires { get() op std::forward<U>(val); } \
            { \
                return get() op std::forward<U>(val); \
            }

        ALIB5_DEFINE_REF_CONST_OP(==);
        ALIB5_DEFINE_REF_CONST_OP(<=>);

        ALIB5_DEFINE_REF_MUT_OP(+=);
        ALIB5_DEFINE_REF_MUT_OP(-=);
        ALIB5_DEFINE_REF_MUT_OP(*=);
        ALIB5_DEFINE_REF_MUT_OP(/=);
        ALIB5_DEFINE_REF_MUT_OP(%=);
        ALIB5_DEFINE_REF_MUT_OP(&=);
        ALIB5_DEFINE_REF_MUT_OP(|=);
        ALIB5_DEFINE_REF_MUT_OP(^=);
        ALIB5_DEFINE_REF_MUT_OP(<<=);
        ALIB5_DEFINE_REF_MUT_OP(>>=);

        ALIB5_DEFINE_REF_CONST_OP(+);
        ALIB5_DEFINE_REF_CONST_OP(-);
        ALIB5_DEFINE_REF_CONST_OP(*);
        ALIB5_DEFINE_REF_CONST_OP(/);
        ALIB5_DEFINE_REF_CONST_OP(%);

        ALIB5_DEFINE_REF_CONST_OP(&);
        ALIB5_DEFINE_REF_CONST_OP(|);
        ALIB5_DEFINE_REF_CONST_OP(^);
        ALIB5_DEFINE_REF_CONST_OP(<<);
        ALIB5_DEFINE_REF_CONST_OP(>>);

        #undef ALIB5_DEFINE_REF_CONST_OP
        #undef ALIB5_DEFINE_REF_MUT_OP
        /// @brief Pre-increment the referenced value.
        inline decltype(auto) operator++()    requires requires { ++get(); } { return ++get(); }
        /// @brief Post-increment the referenced value.
        inline auto           operator++(int) requires requires { get()++; } { return get()++; }
        /// @brief Pre-decrement the referenced value.
        inline decltype(auto) operator--()    requires requires { --get(); } { return --get(); }
        /// @brief Post-decrement the referenced value.
        inline auto           operator--(int) requires requires { get()--; } { return get()--; }

        /// @brief 写入日志目标 / write into a log-like target
        template<class Target>
        void write_to_log(Target& target) const {
            if constexpr (requires(const BaseType& val, Target& tg) { val.write_to_log(tg); }) {
                get().write_to_log(target);
            } else if constexpr (std::formattable<BaseType, char>) {
                std::format_to(std::back_inserter(target), "{}", get());
            } else {
                std::format_to(std::back_inserter(target), "RefWrapper(index={}, ptr={})", get_index(), static_cast<const void*>(ptr()));
            }
        }

        // ==================== 显式索引偏移与导航 API (alib6 命名) ====================
        /// @brief Advance the index by one and return *this.
        inline RefWrapper& next_element() { return set_index(index + 1); }

        /// @brief Step the index back by one and return *this.
        inline RefWrapper& prev_element() { return set_index(index - 1); }

        /// @brief Shift the index by @p offset and return *this.
        inline RefWrapper& advance(isize offset) { return set_index(static_cast<usize>(static_cast<isize>(index) + offset)); }

        /// @brief Return a new wrapper pointing @p offset slots away from this one.
        [[nodiscard]] inline RefWrapper offset_element(isize offset) const {
            auto t = *this;
            t.set_index(static_cast<usize>(static_cast<isize>(index) + offset));
            return t;
        }

        /// @brief Set the index with release-safe bounds checks; returns *this for chaining.
        inline RefWrapper<Cont>& set_index(size_t index){
            panic_if(!cont, "RefWrapper: root container pointer is null!");
            panic_if(index >= cont->size(), "RefWrapper: index out of bounds!");
            this->index = index;
            return *this;
        }

        /// @brief Return the current index.
        [[nodiscard]] inline size_t get_index() const noexcept {
            return index;
        }

        //// 旧命名保留（AGE 等既有消费者） ////
        /// @brief 旧命名，等价 next_element() / legacy alias
        inline RefWrapper& next_ref() { return next_element(); }
        /// @brief 旧命名，等价 prev_element() / legacy alias
        inline RefWrapper& prev_ref() { return prev_element(); }
        /// @brief 旧命名，等价 advance() / legacy alias
        inline RefWrapper& advance_ref(int offset) { return advance(offset); }
        /// @brief 旧命名，等价 offset_element() / legacy alias
        [[nodiscard]] inline RefWrapper offset_ref(int offset) const { return offset_element(offset); }
    };

    /// @brief Build a single-level RefWrapper for @p cont at @p index, with release-safe bounds check.
    template<IndexableContainer Cont> auto
        ref(Cont & cont,size_t index){
        panic_if(index >= cont.size(),"ref: index out of bounds!");
        return RefWrapper<Cont>{ &cont , index};
    }

    /**
     * @brief Multi-layer reference holding a pointer to the root container and one index per level.
     *
     * @par Original Comment:
     * 多层引用容器。
     * 用于在嵌套容器（如 vector<vector<T>>）中安全地引用多层元素，
     * 不会悬垂，但要求原始容器的生命周期有效。
     *
     * @tparam Cont 容器类型
     * @tparam N 访问层数
     */
    template<IndexableContainer Cont,size_t N> struct MultiRefWrapper{
        using value_type = Cont::value_type;
        /// @brief Pointer to the root container; caller must keep it alive. 底层容器，需要保证不悬垂
        Cont * cont { nullptr };
        /// @brief Per-level indices into nested containers. 存储索引的数组
        std::array<size_t,N> indices {};
    private:

        /// @brief Recursively walk indices, returning a reference to the innermost element. 递归获取对象，每次都会进行一次检查
        template<class CurrentCont,size_t Depth = 0>
            decltype(auto) get_raw(CurrentCont & ucont){
            panic_if(indices[Depth] >= ucont.size(), "MultiRefWrapper: index out of bounds at current depth!");
            // 到达索引最内层，由于set_indices已经保证层数匹配
            if constexpr(Depth == N-1){
                return ucont[indices[Depth]];
            }else return get_raw<std::remove_cvref_t<decltype(ucont[indices[Depth]])>,Depth+1>(ucont[indices[Depth]]);
        }

        /// @brief const 版本 / const overload
        template<class CurrentCont,size_t Depth = 0>
            decltype(auto) get_raw(const CurrentCont & ucont) const {
            panic_if(indices[Depth] >= ucont.size(), "MultiRefWrapper: index out of bounds at current depth!");
            if constexpr(Depth == N-1){
                return ucont[indices[Depth]];
            }else return get_raw<std::remove_cvref_t<decltype(ucont[indices[Depth]])>,Depth+1>(ucont[indices[Depth]]);
        }

        /// @brief Base case: assign the final index. 最后一层调用
        template<class CurrentCont,size_t Depth = 0,std::integral Arg> void
            set_indices_raw(CurrentCont& c,Arg&& index){
            panic_if(static_cast<usize>(index) >= c.size(), "MultiRefWrapper: index out of bounds at current depth!");
            indices[Depth] = static_cast<usize>(index);
        }

        /// @brief Recursive step: assign each index with bounds checks against the matching level. 递归设置索引 每次都会进行一次检查
        template<class CurrentCont,size_t Depth = 0,std::integral Arg,std::integral... Args> void
            set_indices_raw(CurrentCont & c,Arg&& index,Args&&... iss){
            panic_if(static_cast<usize>(index) >= c.size(), "MultiRefWrapper: index out of bounds at current depth!");
            indices[Depth] = static_cast<usize>(index);
            set_indices_raw<std::remove_cvref_t<decltype(c[index])>,Depth+1,Args...>(c[index],std::forward<Args>(iss)...); // 递归检测
        }

    public:
        /// @brief Down-cast a deeper MultiRefWrapper, copying its leading indices. 往上面走一层
        template<size_t N2> MultiRefWrapper(const MultiRefWrapper<Cont,N2> & c1) requires (N2 >= N):cont(c1.cont){
            std::copy_n(c1.indices.begin(),N,indices.begin());
        }

        /// @brief Up-cast by appending one more index to a shallower MultiRefWrapper. 往下走一层
        template<size_t dummy> MultiRefWrapper(const MultiRefWrapper<Cont,dummy> & c1,size_t index) requires (N == dummy+1):cont(c1.cont){
            std::copy_n(c1.indices.begin(),dummy,indices.begin());

            panic_if(index >= c1.get().size(),"MultiRefWrapper: index out of bounds at current depth!");
            indices[N-1] = index;
        }

        /// @brief Construct a multi-level reference over @p c at the given indices. 构造引用对象
        template<std::integral... Args> inline MultiRefWrapper(Cont & c,Args&&... val):cont(&c){
            set_indices(std::forward<Args>(val)...);
        }

        /// @brief Return a reference to the innermost addressed element. 获取内存对象
        [[nodiscard]] inline decltype(auto) get(){
            panic_if(!cont, "MultiRefWrapper: root container pointer is null!");
            return get_raw<Cont,0>(*cont);
        }

        /// @brief const 版本 / const overload
        [[nodiscard]] inline decltype(auto) get() const {
            panic_if(!cont, "MultiRefWrapper: root container pointer is null!");
            return get_raw<Cont,0>(*cont);
        }

        /// @brief Re-assign all indices, with per-level bounds checks. 设置索引
        template<std::integral... Args> inline void
            set_indices(Args&&... iss){
            panic_if(!cont, "MultiRefWrapper: root container pointer is null!");
            set_indices_raw<Cont,0,Args...>(*cont,std::forward<Args>(iss)...); // 递归检测
        }

        /// @brief 解引用穿透 / dereference pass-through
        [[nodiscard]] inline decltype(auto) operator*() { return get(); }
        /// @brief const 版本 / const overload
        [[nodiscard]] inline decltype(auto) operator*() const { return get(); }

        /// @brief Pointer access to the innermost element. 获取当前对象
        inline auto* operator->(){
            return &get();
        }

        /// @brief const 版本 / const overload
        inline const auto* operator->() const {
            return &get();
        }

        /// @brief 隐式转换为被引用元素 / implicit conversion to the innermost element
        inline operator decltype(auto)() { return get(); }
        /// @brief const 版本 / const overload
        inline operator decltype(auto)() const { return get(); }

        // ==================== 显式层级与索引导航 API (alib6 命名) ====================
        /// @brief 向上回溯一层父容器引用 / one level up
        [[nodiscard]] inline auto parent() const requires (N > 1) {
            return MultiRefWrapper<Cont,N-1>(*this);
        }

        /// @brief 向下深入一层子容器引用 / one level down
        [[nodiscard]] inline auto child(size_t next_index) const {
            return MultiRefWrapper<Cont,N+1>(*this,next_index);
        }

        /// @brief 返回替换最内层索引的新引用对象 / copy with a new innermost index
        [[nodiscard]] inline auto with_index(size_t index) const {
            MultiRefWrapper<Cont,N> ret(*this);
            ret.set_index(index);
            return ret;
        }

        /// @brief 步进当前最内层索引 (+1) / step innermost index
        inline MultiRefWrapper& next_element() {
            return set_index(indices[N-1] + 1);
        }

        /// @brief 步退当前最内层索引 (-1) / step back innermost index
        inline MultiRefWrapper& prev_element() {
            return set_index(indices[N-1] - 1);
        }

        /// @brief 偏移当前最内层索引 (+offset) / shift innermost index
        inline MultiRefWrapper& advance(isize offset) {
            return set_index(static_cast<usize>(static_cast<isize>(indices[N-1]) + offset));
        }

        /// @brief 返回偏移当前最内层索引后的新引用对象 / shifted copy
        [[nodiscard]] inline MultiRefWrapper offset_element(isize offset) const {
            auto t = *this;
            t.set_index(static_cast<usize>(static_cast<isize>(indices[N-1]) + offset));
            return t;
        }

        /// @brief 设置最内层索引（带越界校验） / set innermost index
        inline MultiRefWrapper& set_index(size_t new_index) {
            const size_t old = indices[N-1];
            indices[N-1] = new_index;
            try {
                (void)get(); // 触发越界断言校验
            } catch (...) {
                indices[N-1] = old;
                throw;
            }
            return *this;
        }

        /// @brief 当前最内层索引 / innermost index
        [[nodiscard]] inline size_t get_index() const noexcept {
            return indices[N-1];
        }

        /// @brief 全部层级的索引数组 / all per-level indices
        [[nodiscard]] inline const std::array<size_t,N>& get_indices() const noexcept {
            return indices;
        }

        // ==================== 下标 [] 与调用 () 透明穿透（alib6 语义） ====================
        /// @brief 穿透到被引用元素的 operator[] / transparent pass-through to the element
        template<class... Args>
        inline decltype(auto) operator[](Args&&... args)
            requires requires { get()[std::forward<Args>(args)...]; }
        {
            return get()[std::forward<Args>(args)...];
        }

        /// @brief const 版本 / const overload
        template<class... Args>
        inline decltype(auto) operator[](Args&&... args) const
            requires requires { get()[std::forward<Args>(args)...]; }
        {
            return get()[std::forward<Args>(args)...];
        }

        /// @brief 穿透到被引用元素的 operator() / transparent pass-through call
        template<class... Args>
        inline decltype(auto) operator()(Args&&... args)
            requires requires { get()(std::forward<Args>(args)...); }
        {
            return get()(std::forward<Args>(args)...);
        }

        /// @brief const 版本 / const overload
        template<class... Args>
        inline decltype(auto) operator()(Args&&... args) const
            requires requires { get()(std::forward<Args>(args)...); }
        {
            return get()(std::forward<Args>(args)...);
        }

        /// @brief Assign to the innermost element.
        ///
        /// @par Original Comment:
        /// 尝试调用引用的赋值
        template<class U> inline auto operator=(U&& val)
            -> decltype(get() = std::forward<U>(val))
        {
            return get() = std::forward<U>(val);
        }

        /// @brief 写入日志目标 / write into a log-like target
        template<class Target>
        void write_to_log(Target& target) const {
            using ref_t = decltype(std::declval<const MultiRefWrapper>().get());
            using val_t = std::remove_cvref_t<ref_t>;
            if constexpr (requires(const val_t& val, Target& tg) { val.write_to_log(tg); }) {
                get().write_to_log(target);
            } else if constexpr (std::formattable<val_t, char>) {
                std::format_to(std::back_inserter(target), "{}", get());
            } else {
                std::format_to(std::back_inserter(target), "MultiRefWrapper(ptr={})", static_cast<const void*>(std::addressof(get())));
            }
        }
    };

    /// @brief Build a MultiRefWrapper over @p cont with one index per nested level. 获取多层container的引用
    template<IndexableContainer Cont,std::integral... Args> auto
        refs(Cont & cont,Args&&... indices){
        return MultiRefWrapper<Cont,sizeof...(Args)>(cont,std::forward<Args>(indices)...);
    }
}

#endif
