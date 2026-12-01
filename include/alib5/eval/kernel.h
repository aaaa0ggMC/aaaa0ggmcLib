/**
 * @file kernel.h
 * @brief Deferred expression-graph builder and evaluator with symbols, operators, cachelines, and an executor. / 延迟求值表达式计算引擎，提供符号、运算符、缓存行与执行器。
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef ALIB5_AEVAL_KERNEL
#define ALIB5_AEVAL_KERNEL
#include <alib5/autil.h>
#include <alib5/adebug.h>

namespace alib5::eval{
    /// @brief Extra cacheline slots reserved beyond current size for debug auto-expansion bounds checks. / 自动扩容的 cacheline 预留余量。
    constexpr uint32_t conf_cacheline_auto_expand = 4;

    /**
     * @brief Concept constraining value types that are default-constructible and copy/move assignable. / 约束可用于表达式求值的值类型：需支持默认构造、拷贝赋值与移动赋值。
     * @tparam T Candidate value type. / 待检测值类型。
     */
    template<class T>
    concept IsValueType = requires(T & b,T & v){
        T();
        b = v;
        b = std::move(v);
    };

    /**
     * @brief Enumeration describing how operand order may be re-associated when building operations. / 描述构建表达式时操作数重排/交换策略的枚举。
     */
    enum class SwapStrategy{
        NotSwappable,      ///< Operands cannot be reordered (e.g. non-commutative ops). / 整体不可交换。
        Full,              ///< All operands are commutative and freely reorderable (e.g. `a + b + c`). / 整体可自由交换（如 `a + b + c`）。
        ExceptFirst,       ///< All operands except the first may be reordered (e.g. `a - b - c`). / 除首个操作数外其余可交换（如 `a - b - c`）。
    };

    /**
     * @brief Metadata describing a registered operator's name and reordering/appendability behavior. / 已注册运算符的元数据，记录名称、可追加性与交换策略。
     */
    struct OpData{
        /// @brief Interned operator name view. / 池化后的运算符名称视图。
        std::string_view name;
        /// @brief Whether repeated invocations of the same op can append operands into one Operation. / 相同运算符是否可合并追加操作数。
        bool m_appendable { false };
        /// @brief Operand swap strategy. / 操作数交换策略。
        SwapStrategy m_swappable { SwapStrategy::NotSwappable };

        /**
         * @brief Set operand swap strategy and return `*this` for chaining. / 设置可交换策略并返回 `*this` 以便链式调用。
         * @param v New swap strategy (defaults to `SwapStrategy::Full`). / 新的交换策略。
         * @return Reference to `*this`. / 返回 `*this`。
         */
        OpData& swappable(SwapStrategy v = SwapStrategy::Full){ m_swappable = v; return *this; }
        /**
         * @brief Set whether operands can be appended to the same Operation and return `*this`. / 设置是否可合并追加操作数并返回 `*this`。
         * @param v Appendability flag (defaults to `true`). / 是否可追加标志。
         * @return Reference to `*this`. / 返回 `*this`。
         */
        OpData& appendable(bool v = true){ m_appendable = v; return *this; }

        /// @brief Return whether the operator is appendable. / 返回该运算符是否可追加。
        bool is_appendable(){
            return m_appendable;
        }
        /// @brief Return the configured swap strategy. / 返回当前配置的交换策略。
        SwapStrategy is_swappable(){
            return m_swappable;
        }

        /**
         * @brief Construct an OpData with the given interned name. / 使用给定池化名称构造 OpData。
         * @param name Interned operator name view. / 运算符名称视图。
         * @param allocator PMR memory resource pointer (reserved for allocator-aware extension). / PMR 内存资源指针（预留）。
         */
        OpData(std::string_view name,std::pmr::memory_resource * allocator)
        :name(name){}
    };

    /**
     * @brief Storage for a named symbol value held inside a Context. / Context 内部持有的具名符号值存储单元。
     * @tparam ValueType Numeric/value type satisfying `IsValueType`. / 满足 `IsValueType` 的值类型。
     */
    template<IsValueType ValueType>
    struct SymbolData{
        /// @brief Interned symbol name view. / 池化后的符号名称视图。
        std::string_view name;
        /// @brief Current runtime value of the symbol. / 符号当前运行时数值。
        ValueType value { ValueType() };

        /**
         * @brief Construct a SymbolData with the given interned name. / 使用给定池化名称构造 SymbolData。
         * @param name Interned symbol name view. / 符号名称视图。
         * @param allocator PMR memory resource pointer (reserved for allocator-aware extension). / PMR 内存资源指针（预留）。
         */
        SymbolData(std::string_view name,std::pmr::memory_resource * allocator)
        :name(name){}
    };

    /**
     * @brief Context owning the string pool, symbol table, and operator metadata table for expression construction. / 表达式求值上下文，持有字符串池、符号表与运算符元数据表。
     *
     * @tparam ValueType Value type stored in symbols (defaults to `double`). / 符号存储的值类型（默认 `double`）。
     * @note PMR & lifetime: `allocator` is routed to `pool`, `symbol_strings`, and `symbol_rev_mapper` (note that `ops` and `op_rev_mapper` currently use the default PMR resource). Symbols and Expressions hold raw pointers/references to this `Context`, so `Context` must outlive all derived handles. Not thread-safe for concurrent mutation. / PMR 与生命周期：`allocator` 用于 `pool`、`symbol_strings` 与 `symbol_rev_mapper`（`ops` 与 `op_rev_mapper` 当前使用默认 PMR 资源）；`Symbol` 与 `Expression` 持有本对象的指针/引用，调用方需保证 `Context` 生命周期覆盖所有派生句柄；并发修改非线程安全。
     * @par Original Comment:
     * symbol走这个没啥问题,不过op我觉得可能不太建议走这个?
     */
    template<
        IsValueType ValueType = double
    >
    struct ALIB5_API Context{
        using TSymbolData = SymbolData<ValueType>;
    private:
        /// @brief PMR memory resource passed at construction. / 构造时注入的 PMR 内存资源。
        std::pmr::memory_resource * allocator;

        /// @brief String pool interning symbol and operator names. / 用于驻留符号与运算符名称的字符串常量池。
        alib5::str::StringPool<std::pmr::string> pool;

        // --- Symbols ---
        // 记录symbol到底是什么,我就简单地使用string表示了
        // 其实symbol是连续分配的,本质上也没有啥
        /// @brief Contiguous symbol storage indexed by `(id - 1)`. / 符号数据表（按 `id - 1` 索引）。
        std::pmr::vector<
            TSymbolData
        > symbol_strings;
        // 反向查询
        /// @brief Reverse map from symbol name to 1-based symbol id. / 符号名到 1-based 符号 id 的反向映射。
        std::pmr::unordered_map<
            std::string_view,
            uint64_t
        > symbol_rev_mapper;

        // --- Ops ---
        /// @brief Contiguous operator metadata storage indexed by `(id - 1)`. / 运算符元数据表（按 `id - 1` 索引）。
        std::pmr::vector<
            OpData
        > ops;
        // 反向查询
        /// @brief Reverse map from operator name to 1-based operator id. / 运算符名到 1-based 运算符 id 的反向映射。
        std::pmr::unordered_map<
            std::string_view,
            uint64_t
        > op_rev_mapper;

    public:
        /**
         * @brief Construct a Context bound to @p allocator. / 构造绑定到 @p allocator 的求值上下文。
         * @param allocator PMR memory resource (defaults to `ALIB5_DEFAULT_MEMORY_RESOURCE`). / PMR 内存资源。
         */
        Context(std::pmr::memory_resource * allocator = ALIB5_DEFAULT_MEMORY_RESOURCE)
        :allocator(allocator)
        ,pool(allocator)
        ,symbol_strings(allocator)
        ,symbol_rev_mapper(allocator){}

        /// @brief Return the PMR memory resource configured on this Context. / 获取本 Context 配置的 PMR 内存资源。
        auto get_allocator() const { return allocator; }

        // 其实这个就是保证一个唯一性
        /// @note 注意id是从1开始的但是内存中存储是从0开始的
        /**
         * @brief Register a symbol by name (or return the existing entry) and return its `(interned_name, 1-based_id)` pair. / 按名称注册符号（若已存在则直接返回），返回 `(驻留名称, 1-based_id)`。
         * @param name Symbol name to register or look up. / 待注册或查找的符号名称。
         * @return Pair of interned name view and 1-based symbol id. / 驻留名称视图与从 1 开始的符号 id。
         */
        std::pair<
            std::string_view,
            uint64_t
        > emplace_symbol(std::string_view name){
            auto it = symbol_rev_mapper.find(name);
            if(it != symbol_rev_mapper.end())
                return *it;
            std::string_view id = std::string_view(symbol_strings.emplace_back(
                TSymbolData(pool.get(name),allocator)
            ).name);
            symbol_rev_mapper.emplace(
                id,
                symbol_strings.size()
            );
            // 这个就说明从1开始了
            return {id,symbol_strings.size()};
        }

        /// @note 同emplace_symbol
        /// 这里需要强制指定op执行的是什么function
        /**
         * @brief Register an operator by name (or return the existing entry) and return its `(interned_name, 1-based_id)` pair. / 按名称注册运算符（若已存在则直接返回），返回 `(驻留名称, 1-based_id)`。
         * @param name Operator name to register or look up. / 待注册或查找的运算符名称。
         * @return Pair of interned name view and 1-based operator id. / 驻留名称视图与从 1 开始的运算符 id。
         */
        std::pair<
            std::string_view,
            uint64_t
        > emplace_op(std::string_view name){
            auto it = op_rev_mapper.find(name);
            if(it != op_rev_mapper.end())
                return *it;
            std::string_view id = std::string_view(ops.emplace_back(
                OpData(pool.get(name),allocator)
            ).name);
            op_rev_mapper.emplace(
                id,
                ops.size()
            );
            // 这个就说明从1开始了
            return {id,ops.size()};
        }

        /// @brief Mutable symbol lookup by 1-based @p id (panics if out of range). / 按 1-based @p id 获取可变符号数据（越界触发 panic）。
        TSymbolData& get_symbol_data(uint64_t id){ return const_cast<TSymbolData&>(((const Context&)(*this)).get_symbol_data(id)); }
        /**
         * @brief Read-only symbol lookup by 1-based @p id (panics if out of range). / 按 1-based @p id 获取只读符号数据（越界触发 panic）。
         * @param id 1-based symbol identifier. / 从 1 开始的符号 id。
         * @return Const reference to the symbol's storage. / 符号存储的只读引用。
         */
        const TSymbolData& get_symbol_data(uint64_t id) const {
            [[unlikely]] panicf_if(
                id == 0 || id > symbol_strings.size(),
                "Index out of bounds!Expected [1,{}],but received {}.",
                symbol_strings.size(),
                id
            );
            return symbol_strings[id - 1];
        }

        /// @brief Mutable symbol lookup by name @p id. / 按名称获取可选的可变符号数据指针。
        /// @param id Symbol name. / 符号名称。
        /// @return Pointer to SymbolData if found, otherwise `std::nullopt`. / 找到返回指针，否则返回 `std::nullopt`。
        std::optional<TSymbolData*> get_symbol_data(std::string_view id){
            auto v = ((const Context&)(*this)).get_symbol_data(id);
            if(v)return const_cast<TSymbolData*>(*v);
            else return std::nullopt;
        }
        /// @brief Read-only symbol lookup by name @p id. / 按名称获取可选的只读符号数据指针。
        /// @param id Symbol name. / 符号名称。
        /// @return Const pointer to SymbolData if found, otherwise `std::nullopt`. / 找到返回只读指针，否则返回 `std::nullopt`。
        std::optional<const TSymbolData*> get_symbol_data(std::string_view id) const {
            if(auto it = symbol_rev_mapper.find(id);it != symbol_rev_mapper.end()){
                return &symbol_strings[it->second - 1];
            }
            return std::nullopt;
        }

        /// @brief Mutable operator metadata lookup by 1-based @p id (panics if out of range). / 按 1-based @p id 获取可变运算符元数据（越界触发 panic）。
        OpData& get_op_data(uint64_t id){ return const_cast<OpData&>(((const Context&)(*this)).get_op_data(id)); }
        /// @brief Read-only operator metadata lookup by 1-based @p id (panics if out of range). / 按 1-based @p id 获取只读运算符元数据（越界触发 panic）。
        /// @param id 1-based operator identifier. / 从 1 开始的运算符 id。
        /// @return Const reference to OpData. / OpData 只读引用。
        const OpData& get_op_data(uint64_t id) const {
            [[unlikely]] panicf_if(
                id == 0 || id > ops.size(),
                "Index out of bounds!Expected [1,{}],but received {}.",
                ops.size(),
                id
            );
            return ops[id - 1];
        }

        /// @brief Mutable operator metadata lookup by name @p id. / 按名称获取可选的可变运算符元数据指针。
        /// @param id Operator name. / 运算符名称。
        /// @return Pointer to OpData if found, otherwise `std::nullopt`. / 找到返回指针，否则返回 `std::nullopt`。
        std::optional<OpData*> get_op_data(std::string_view id){
            auto v = ((const Context&)(*this)).get_op_data(id);
            if(v)return const_cast<OpData*>(*v);
            else return std::nullopt;
        }
        /// @brief Read-only operator metadata lookup by name @p id. / 按名称获取可选的只读运算符元数据指针。
        /// @param id Operator name. / 运算符名称。
        /// @return Const pointer to OpData if found, otherwise `std::nullopt`. / 找到返回只读指针，否则返回 `std::nullopt`。
        std::optional<const OpData*> get_op_data(std::string_view id) const {
            if(auto it = op_rev_mapper.find(id);it != op_rev_mapper.end()){
                return &ops[it->second - 1];
            }
            return std::nullopt;
        }
    };

    // 是整个操作里的值,包括变量,常量(数值的话另说)
    /**
     * @brief Lightweight handle referencing a named symbol inside a Context, supporting direct value reads/writes. / 绑定到 Context 的具名符号轻量句柄，支持直接读写底层数值。
     * @tparam ValueType Value type satisfying `IsValueType` (defaults to `double`). / 满足 `IsValueType` 的值类型（默认 `double`）。
     * @note Lifetime: holds a non-owning pointer to @ref ctx; `ctx` must remain alive while this handle is used. / 生命周期：持有 @ref ctx 的非拥有指针，使用期间必须保证 `ctx` 存活。
     */
    template<IsValueType ValueType = double >
    struct Symbol{
        using TContext = Context<ValueType>;

        /// @brief Non-owning pointer to the owning Context. / 所属 Context 的非拥有指针。
        TContext * ctx;
        // --- Symbol ID ---
        /// @brief 1-based symbol identifier in @ref ctx. / @ref ctx 中从 1 开始的符号 id。
        uint64_t id;

        /**
         * @brief Register @p name in @p ctx (or reuse existing id) and bind this Symbol handle. / 在 @p ctx 中注册（或复用）名称 @p name 并绑定本 Symbol 句柄。
         * @param name Symbol name. / 符号名称。
         * @param ctx Owning evaluation Context. / 所属求值上下文。
         */
        Symbol(std::string_view name,TContext & ctx)
        :ctx(&ctx){
            auto i = ctx.emplace_symbol(name);
            this->id = i.second;
        }

        /// @brief Return the interned symbol name. / 返回驻留的符号名称。
        std::string_view get_name() const {
            return ctx->get_symbol_data(id).name;
        }

        /// @brief Mutable access to the symbol's current value. / 获取符号当前值的可变引用。
        ValueType& operator()(){
            return ctx->get_symbol_data(id).value;
        }

        /// @brief Read-only access to the symbol's current value. / 获取符号当前值的只读引用。
        const ValueType& operator()() const {
            return ctx->get_symbol_data(id).value;
        }

        Symbol(const Symbol&) = default;
        Symbol(Symbol&&) = default;
        Symbol& operator=(const Symbol&) = default;
        Symbol& operator=(Symbol&&) = default;

        /**
         * @brief Assign a new value to the symbol's storage inside @ref ctx. / 为符号在 @ref ctx 中的存储赋新值。
         * @tparam U Value type assignable to `ValueType` (excluding `Symbol`). / 可赋值给 `ValueType` 的类型（排除 `Symbol`）。
         * @param val Value to store. / 待写入的数值。
         * @return Reference to `*this`. / 返回 `*this`。
         */
        template<class U>
        requires (!std::derived_from<std::decay_t<U>, Symbol<ValueType>>)
        Symbol& operator=(U && val){
            ctx->get_symbol_data(id).value = std::forward<U>(val);
            return *this;
        }
    };
    // 便利函数,说实话这个模板函数如果我转发的话代码量还大了点
    /**
     * @brief Convenience factory creating a `std::tuple` of `Symbol<T>` handles registered in @p ctx. / 便捷工厂函数，在 @p ctx 中批量注册符号并返回 `std::tuple<Symbol<T>...>`。
     * @tparam T Value type (defaults to `double`). / 值类型（默认 `double`）。
     * @tparam Ts String-like name types satisfying `IsStringLike`. / 满足 `IsStringLike` 的名称类型包。
     * @param ctx Owning Context. / 所属上下文。
     * @param symbols Symbol names to register. / 待注册的符号名称列表。
     * @return `std::tuple` of constructed Symbol handles. / 构造好的 Symbol 句柄元组。
     */
    template<IsValueType T = double ,IsStringLike... Ts>
    auto Symbols(Context<T> & ctx,Ts&&... symbols){
        return std::make_tuple(
            Symbol<T>(std::string_view(std::forward<Ts>(symbols)),ctx)...
        );
    }

    /**
     * @brief Scratchpad cacheline storing intermediate slot values during expression execution. / 表达式执行期间用于存放中间计算结果的缓存行。
     * @tparam ValueType Value type satisfying `IsValueType` (defaults to `double`). / 满足 `IsValueType` 的值类型（默认 `double`）。
     * @note PMR: `values` and `input` use the default PMR memory resource. / PMR：`values` 与 `input` 当前使用默认 PMR 内存资源。
     */
    template<IsValueType ValueType = double >
    struct CacheLine{
        using TContext = Context<ValueType>;
        /// @brief Reference to the owning Context. / 所属 Context 的引用。
        TContext & ctx;
        /// @brief Indexed intermediate result slots. / 按索引存放的中间计算槽位。
        std::pmr::vector<ValueType> values;
        /// @brief Staging operand buffer populated before each operator invocation. / 每次调用运算符前填充的输入操作数暂存区。
        std::pmr::vector<ValueType> input;

        /**
         * @brief Construct a CacheLine bound to @p ctx. / 构造绑定到 @p ctx 的缓存行。
         * @param ctx Owning Context. / 所属上下文。
         */
        CacheLine(TContext & ctx)
        :ctx(ctx){}

        /**
         * @brief Access intermediate slot @p index, auto-expanding with default-constructed values when needed. / 访问缓存槽位 @p index，必要时使用默认值自动扩容。
         * @param index Zero-based slot index. / 从 0 开始的槽位索引。
         * @return Mutable reference to the slot value. / 槽位值的可变引用。
         */
        ValueType& operator[](size_t index){
            [[unlikely]] panicf_debug(
                index >= values.size() + conf_cacheline_auto_expand,
                "Index of of bounds!Required [0,{}) ,received {}.",
                values.size() + conf_cacheline_auto_expand,
                index
            );
            if(index >= values.size()) [[unlikely]] {
                values.resize(index + 1, ValueType() );
            }
            return values[index];
        }
    };

    /**
     * @brief Zero-based index referencing an intermediate slot inside a CacheLine. / 指向 CacheLine 中间槽位的从 0 开始的索引标签。
     */
    struct OCacheline{
        /// @brief Zero-based cacheline slot index (distinct from 1-based symbol/op ids). / 从 0 开始的缓存行槽位索引。
        uint64_t index; // 不是id,这个从0开始
    };

    /**
     * @brief Operand variant representing a `Symbol`, a `CacheLine` slot (`OCacheline`), or an inline literal `ValueType`. / 操作数变体，可表示符号 `Symbol`、缓存槽位 `OCacheline` 或内联字面量 `ValueType`。
     * @tparam ValueType Value type satisfying `IsValueType` (defaults to `double`). / 满足 `IsValueType` 的值类型。
     */
    template<IsValueType ValueType = double >
    struct OOpTarget{
        /// @brief Variant holding the operand source. / 保存操作数来源的变体。
        std::variant<
            Symbol<ValueType>,
            OCacheline,
            ValueType
        > data;
    };

    /**
     * @brief Operator reference storing its 1-based operator id. / 引用已注册运算符的轻量包装（持有 1-based 运算符 id）。
     */
    struct OOp{
        /// @brief 1-based operator id in Context. / Context 中的 1-based 运算符 id。
        uint64_t id;
    };

    /**
     * @brief Single bytecode-like operation: input operand list, operator id, and destination cacheline slot. / 单条求值指令，记录输入操作数列表、目标运算符与输出缓存槽位索引。
     * @tparam ValueType Value type satisfying `IsValueType` (defaults to `double`). / 满足 `IsValueType` 的值类型。
     */
    template<IsValueType ValueType = double >
    struct Operation{
        using TSymbol = Symbol<ValueType>;

        // 实际上可以接受一堆op_targets吧
        // 反正至少有一个,因此直接使用左侧的context不就行了?
        // 默认的计算结果都写回cacheline0号位置?
        /// @brief Ordered list of input operand targets. / 有序输入操作数列表。
        std::pmr::vector<OOpTarget<ValueType>> targets;
        /// @brief Operator to invoke on @ref targets. / 待调用的运算符。
        OOp op;
        /// @brief Destination cacheline slot index (defaults to 0). / 结果写入的缓存槽位索引（默认 0）。
        uint32_t output_index { 0 }; // 写入的位置,默认都是0,显然是可以调整的

        /**
         * @brief Construct an empty Operation using @p allocator for its target vector. / 使用 @p allocator 构造空 Operation。
         * @param allocator PMR memory resource for `targets` (defaults to `ALIB5_DEFAULT_MEMORY_RESOURCE`). / 用于 `targets` 的 PMR 内存资源。
         */
        Operation(std::pmr::memory_resource * allocator = ALIB5_DEFAULT_MEMORY_RESOURCE)
        :targets(allocator){}
    };

    /**
     * @brief Compiled sequence of Operations bound to a Context and its intermediate cacheline slots. / 绑定到 Context 的操作序列表达式，记录执行步骤与中间缓存槽位分配。
     * @tparam ValueType Value type satisfying `IsValueType` (defaults to `double`). / 满足 `IsValueType` 的值类型。
     * @note Lifetime: holds a reference to `ctx`, which must outlive this Expression. / 生命周期：持有 `ctx` 的引用，调用方需保证 `ctx` 存活。
     */
    template<IsValueType ValueType = double >
    struct ALIB5_API Expression{
        using TContext = Context<ValueType>;
        using TOperation = Operation<ValueType>;
        /// @brief Owning Context reference. / 所属 Context 引用。
        TContext & ctx;
        /// @brief Ordered operation sequence executed by Executor. / 由 Executor 按序执行的操作列表。
        std::pmr::vector<TOperation> operations;
        /// @brief Highest cacheline slot index allocated across merged sub-expressions. / 已合并子表达式占用的最大 cacheline 槽位索引。
        uint64_t child_cacheline_index = 0;

        /**
         * @brief Copy-merge another expression @p val into this expression using operator @p id, offsetting its cacheline indices. / 拷贝合并另一个表达式 @p val，重映射其 cacheline 索引并通过运算符 @p id 连接。
         * @param val Source expression to copy and merge (must share the same `ctx`). / 待合并的源表达式（需共享同一 `ctx`）。
         * @param id 1-based operator id combining the two sub-expressions. / 连接两个子表达式的 1-based 运算符 id。
         * @param add_after If true, evaluate `this <op> val`; if false, `val <op> this`. / 若为 true 表示 `this <op> val`，否则为 `val <op> this`。
         */
        void merge(
            const Expression<ValueType> & val,
            size_t id,
            bool add_after = true
        ){
            Expression<ValueType> v = val;
            merge(std::move(v),id,add_after);
        }

        /**
         * @brief Move-merge another expression @p val into this expression, relocating its cacheline slots past `child_cacheline_index`. / 移动合并另一个表达式 @p val，将其 cacheline 索引重定位后追加到操作序列。
         * @param val Rvalue source expression whose operations are moved in. / 待移入的右值源表达式。
         * @param id 1-based operator id combining the two sub-expressions. / 连接两个子表达式的 1-based 运算符 id。
         * @param add_after If true, evaluate `this <op> val`; if false, `val <op> this`. / 若为 true 表示 `this <op> val`，否则为 `val <op> this`。
         */
        void merge(
            Expression<ValueType> && val,
            size_t id,
            bool add_after = true
        ){
            uint64_t begin_index = child_cacheline_index + 1;
            uint64_t max_index = 0;
            for(Operation<ValueType> & op : val.operations){
                op.output_index += begin_index;
                if(op.output_index > max_index)max_index = op.output_index;

                for(OOpTarget<ValueType> & target : op.targets){
                    std::visit([&](auto & val){
                        using T = std::decay_t<decltype(val)>;
                        if constexpr(std::is_same_v<T,Symbol<ValueType>>){
                            // do nothing
                        }else if constexpr(std::is_same_v<T,OCacheline>){
                            val.index += begin_index;
                            if(val.index > max_index)max_index = val.index;
                        }else if constexpr(std::is_same_v<T,ValueType>){
                            // do nothing
                        }else {
                            static_assert(std::is_same_v<T,Symbol<ValueType>>,"Implement this!");
                        }
                    },target.data);
                }
            }
            child_cacheline_index = std::max(child_cacheline_index, max_index);
            this->operations.insert(
                this->operations.end(),
                std::make_move_iterator(val.operations.begin()),
                std::make_move_iterator(val.operations.end())
            );

            // 把最后的数据写入0中
            add({OCacheline{ begin_index }},id,add_after);
        }

        /**
         * @brief Append (or prepend) an operand target @p a using operator @p id, coalescing into the trailing Operation when `is_appendable()`. / 使用运算符 @p id 追加或前置操作数 @p a；若尾部同运算符支持 `is_appendable()` 则就地合并。
         * @param a Operand target to attach. / 待加入的操作数。
         * @param id 1-based operator id. / 1-based 运算符 id。
         * @param add_after If true, append @p a on the right; if false, prepend @p a on the left. / 为 true 时作为右操作数追加，为 false 时作为左操作数前置。
         */
        void add(
            OOpTarget<ValueType> a,
            size_t id,
            bool add_after = true
        ){
            // 这里引入简单的处理,如果前一个为相同id的op并且appendable那么进行合并
            if(!operations.empty() &&
               operations.back().op.id == id &&
               ctx.get_op_data(id).is_appendable()
            ){
                if(add_after){
                    operations.back().targets.emplace_back(
                        std::move(a)
                    );
                }else{
                    auto & t = operations.back().targets;
                    t.insert(
                        t.begin(),
                        std::move(a)
                    );
                }
            }else{
                Operation<ValueType> op(ctx.get_allocator());
                op.output_index = 0;
                if(add_after){
                    op.targets.emplace_back(
                        OCacheline{ 0 }
                    );
                    op.targets.emplace_back(std::move(a));
                }else{
                    op.targets.emplace_back(std::move(a));
                    op.targets.emplace_back(
                        OCacheline{ 0 }
                    );
                }
                op.op.id = id;

                operations.emplace_back(
                    std::move(op)
                );
            }
        }

        /**
         * @brief Construct an empty Expression bound to @p ctx. / 构造绑定到 @p ctx 的空表达式。
         * @param ctx Owning Context. / 所属上下文。
         */
        Expression(TContext & ctx)
        :ctx(ctx){}

        // 输出指令集合
        /**
         * @brief Stream a human-readable dump of all operations into a streamed logging context. / 将指令序列以可读格式写入流式日志上下文。
         * @tparam TStreamedContext Streamed context type supporting `<<`. / 支持 `<<` 运算符的流式上下文类型。
         * @param ctx Target streamed context (rvalue). / 目标流式上下文（右值）。
         * @return Forwarded streamed context. / 转发后的流式上下文。
         */
        template<class TStreamedContext>
        TStreamedContext&& self_forward(TStreamedContext && ctx){
            for(const TOperation & op : operations){
                std::move(ctx)
                << this->ctx.get_op_data(op.op.id).name
                << " ";
                for(size_t i = 0;i < op.targets.size();++i){
                    std::visit([&](auto & val){
                        using T = std::decay_t<decltype(val)>;
                        if constexpr(std::is_same_v<T,Symbol<ValueType>>){
                            const Symbol<ValueType> & s = val;
                            std::move(ctx) << "\""
                            << s.get_name()
                            << "\"";
                        }else if constexpr(std::is_same_v<T,OCacheline>){
                            const OCacheline & s = val;
                            std::move(ctx) << "c" << s.index;
                        }else if constexpr (std::is_same_v<T,ValueType>){
                            std::move(ctx) << val;
                        }else {
                            static_assert(std::is_same_v<T,Symbol<ValueType>>,"Implement this!");
                        }
                    },op.targets[i].data);
                    if(i + 1 != op.targets.size())std::move(ctx) << ",";
                }

                std::move(ctx) << " -> " << "c" << op.output_index << "\n";
            }
            return std::move(ctx);
        }
    };

    /// 一些生成expression的辅助函数
    /**
     * @brief Build a two-operand Expression invoking operator @p id and writing to cacheline slot 0. / 构造由两个操作数与运算符 @p id 组成的表达式（结果写入缓存槽位 0）。
     * @tparam ValueType Value type (defaults to `double`). / 值类型（默认 `double`）。
     * @param ctx Owning Context. / 所属上下文。
     * @param a Left operand target. / 左操作数。
     * @param b Right operand target. / 右操作数。
     * @param id 1-based operator id. / 1-based 运算符 id。
     * @return Newly constructed Expression. / 新构造的 Expression。
     */
    template<class ValueType = double >
    Expression<ValueType> GenExpression(
        Context<ValueType> & ctx,
        OOpTarget<ValueType> a,
        OOpTarget<ValueType> b,
        size_t id
    ){
        Expression<ValueType> exp(ctx);
        Operation<ValueType> op(ctx.get_allocator());
        op.output_index = 0;
        op.targets.emplace_back(std::move(a));
        op.targets.emplace_back(std::move(b));
        op.op.id = id;

        exp.operations.emplace_back(
            std::move(op)
        );
        return exp;
    }

    /**
     * @brief Storage for a symbol's discrete value range used during dimensional evaluation. / 维度求值使用的符号离散取值范围。
     * @tparam ValueType Value type satisfying `IsValueType`. / 满足 `IsValueType` 的值类型。
     */
    template<IsValueType ValueType>
    struct RangeInfo{
        /// @brief Target symbol handle. / 关联的符号句柄。
        Symbol<ValueType> symbol;
        /// @brief Discrete candidate values for the symbol. / 符号的离散候选取值列表。
        std::pmr::vector<ValueType> values;

        /**
         * @brief Construct a RangeInfo using @p alloc for @ref values. / 使用 @p alloc 构造 RangeInfo。
         * @param alloc PMR memory resource for `values`. / 用于 `values` 的 PMR 内存资源。
         */
        RangeInfo(std::pmr::memory_resource * alloc):values(alloc){}
    };

    /**
     * @brief Multi-dimensional value table produced by ranging an Expression over several symbols. / 对多个符号进行范围展开求值得到的多维结果表。
     * @tparam ValueType Value type satisfying `IsValueType`. / 满足 `IsValueType` 的值类型。
     * @note WIP: `when()` is currently an empty placeholder stub. / 未完成占位：`when()` 当前为空实现占位。
     */
    template<IsValueType ValueType>
    struct DimensionalValue{
        /// @brief Number of ranged dimensions. / 维度数量。
        size_t dimension_count;
        /// @brief Map from symbol name to dimension index. / 符号名到维度下标的映射。
        std::pmr::unordered_map<
            std::string_view,
            size_t
        > dimension_names; // 从symbol name到dimension_lengths的映射
        /// @brief Per-dimension range descriptors. / 各维度的取值描述。
        std::pmr::vector<RangeInfo<ValueType>> dim_infos;
        /// @brief Flattened result values across the Cartesian grid. / 笛卡尔网格展平后的结果值。
        std::pmr::vector<ValueType> values;

        /// @brief Placeholder slice filter type returned by when(). / when() 返回的占位过滤类型。
        struct When{

        };

        /**
         * @brief Placeholder API for filtering results by a symbol/value pair (WIP). / 按指定符号与取值过滤结果的占位接口（尚未实现）。
         * @param symbol Target symbol. / 目标符号。
         * @param value Filter value. / 过滤值。
         * @return Empty When placeholder. / 空 When 占位对象。
         */
        When when(const Symbol<ValueType> & symbol,const ValueType & value){

        }

        /**
         * @brief Construct a DimensionalValue from dimension count, names, range descriptors, and allocator. / 根据维度数、名称、范围描述与分配器构造 DimensionalValue。
         * @param dc Number of dimensions. / 维度数量。
         * @param dim_names Span of dimension names. / 维度名称切片。
         * @param dim_infos Span of per-dimension RangeInfo entries. / 各维度 RangeInfo 切片。
         * @param alloc PMR memory resource for `dimension_names` and `values`. / 用于 `dimension_names` 与 `values` 的 PMR 内存资源。
         */
        DimensionalValue(
            size_t dc,
            std::span<std::string_view> dim_names,
            std::span<RangeInfo<ValueType>> dim_infos,
            std::pmr::memory_resource * alloc
        )
        :dimension_count(dc)
        ,dimension_names(alloc)
        ,values(alloc){
            if(dim_infos.size()){
                size_t value_buffer_size = 1;
                this->dim_infos.insert(this->dim_infos.begin(),dim_infos.begin(),dim_infos.end());
                for(size_t i = 0;i < dim_infos.size();++i){
                    dimension_names.emplace(
                        dim_infos[i].symbol.get_name(),
                        i
                    );
                    value_buffer_size *= dim_infos[i].values.size();
                }
            }
        }
    };

    /**
     * @brief Executor that binds operator callables to a Context and evaluates compiled Expressions. / 表达式执行器，将运算符实现绑定到 Context 并执行 Expression。
     * @tparam ValueType Value type satisfying `IsValueType` (defaults to `double`). / 满足 `IsValueType` 的值类型（默认 `double`）。
     * @note Lifetime & thread safety: holds a reference to @ref ctx; `execute(const TExpression&)` allocates a fresh `CacheLine` per call, whereas `execute(const TExpression&, TCacheLine&)` reuses a caller-supplied scratchpad. / 生命周期与线程安全：持有 @ref ctx 引用；单参 `execute` 每次创建独立 `CacheLine`，双参重载可复用调用方提供的 `CacheLine`。
     */
    template<IsValueType ValueType = double >
    struct ALIB5_API Executor{
        using TContext = Context<ValueType>;
        using TSymbol = Symbol<ValueType>;
        using TCacheLine = CacheLine<ValueType>;
        using TOperation = Operation<ValueType>;
        using TExpression = Expression<ValueType>;
        using OpFunc = std::move_only_function<
            void(
                std::span<ValueType> input,
                ValueType & output
            )
        >;
        /// @brief Owning Context reference. / 所属 Context 引用。
        TContext & ctx;

        /**
         * @brief Internal record storing the callable implementing an operator. / 保存单个运算符执行回调的内部记录。
         */
        struct OpData{
            /// @brief Operator evaluation callable receiving `(input_span, output_ref)`. / 运算符执行回调，接收 `(input_span, output_ref)`。
            OpFunc func;
        };

        /// @brief Map from 1-based operator id to its registered callable. / 1-based 运算符 id 到执行回调的映射。
        std::pmr::unordered_map<
            uint64_t,
            OpData
        > funcs;

        /**
         * @brief Construct an Executor bound to @p ctx. / 构造绑定到 @p ctx 的执行器。
         * @param ctx Owning Context. / 所属上下文。
         */
        Executor(TContext & ctx)
        :ctx(ctx){}

        /**
         * @brief Register (or overwrite) an operator implementation under @p name in `ctx`. / 在 `ctx` 中注册（或覆盖）名为 @p name 的运算符实现。
         * @param name Operator name. / 运算符名称。
         * @param fn Callable implementing `void(std::span<ValueType> input, ValueType& output)`. / 运算符实现回调。
         */
        void emplace_operator(std::string_view name,OpFunc fn){
            OpData & data = funcs[ctx.emplace_op(name).second];
            data.func = std::move(fn);
        }

        /**
         * @brief Evaluate @p exp using a temporary CacheLine and return the final value. / 使用临时 CacheLine 求值表达式 @p exp 并返回最终结果。
         * @param exp Expression to evaluate. / 待求值的表达式。
         * @return Computed `ValueType` result. / 计算结果。
         */
        auto execute(const TExpression & exp){
            CacheLine cache(ctx);
            return execute(exp,cache);
        }

        /// 进行范围求值
        /**
         * @brief Helper tracking per-symbol ranges for multi-dimensional evaluation (WIP). / 多维范围求值辅助器（开发中，部分方法尚未完成）。
         */
        struct Range{
        private:
            /// @brief Owning Executor reference. / 所属 Executor 引用。
            Executor & exec;
            /// @brief Per-symbol range descriptors allocated from `exec.ctx.get_allocator()`. / 基于 `exec.ctx.get_allocator()` 的各符号范围描述。
            std::pmr::unordered_map<std::string_view,RangeInfo<ValueType>>
                ranges_info;
        public:
            /**
             * @brief Construct a Range bound to @p exec. / 构造绑定到 @p exec 的范围求值器。
             * @param exec Owning Executor. / 所属执行器。
             */
            Range(Executor & exec)
            :exec(exec)
            ,ranges_info(exec.ctx.get_allocator()){}

            /**
             * @brief Associate a symbol with a discrete span of values (WIP). / 为符号绑定离散候选值序列（未完成）。
             * @param symbol Target symbol. / 目标符号。
             * @param values Span of candidate values. / 候选值切片。
             * @return Reference to `*this`. / 返回 `*this`。
             */
            Range& discrete(const TSymbol & symbol,std::span<ValueType> values){
                RangeInfo<ValueType> & info = ranges_info.try_emplace(
                    symbol.get_name(),
                    RangeInfo<ValueType>(exec.ctx.get_allocator())
                ).first->second;
                info.values.clear();
                info.values.assign(info.values.begin().values.begin(),values.end());
            }

            /**
             * @brief Generate range values for a symbol via a user-supplied stepping function (WIP). / 通过步进生成器为符号生成候选值序列（未完成）。
             * @tparam NextValueFn Stepping predicate type. / 步进生成回调类型。
             * @param symbol Target symbol. / 目标符号。
             * @param begin Initial value. / 起始值。
             * @param end Upper/terminal bound passed to @p next_value. / 传递给 @p next_value 的终止边界。
             * @param next_value Callable `(ValueType& out, const ValueType& prev, const ValueType& end) -> bool`. / 步进回调。
             * @return Reference to `*this`. / 返回 `*this`。
             */
            template<class NextValueFn>
            Range& range(const TSymbol & symbol,ValueType begin,ValueType end,NextValueFn && next_value){
                RangeInfo<ValueType> & info = ranges_info.try_emplace(
                    symbol.get_name(),
                    RangeInfo<ValueType>(exec.ctx.get_allocator())
                ).first->second;
                info.values.clear();
                info.values.emplace_back(begin);
                ValueType v {};
                while((bool)next_value(v,info.values.back(),end)){
                    info.values.emplace_back(std::move(v));
                    v = ValueType();
                }
            }

            /// @brief Evaluate @p exp over the registered ranges using a fresh CacheLine (WIP). / 使用新 CacheLine 在已注册范围上求值 @p exp（未完成）。
            DimensionalValue<ValueType> execute(Expression<ValueType> & exp){
                TCacheLine cache(exec.ctx);
                return execute(exp,cache);
            }

            /**
             * @brief Evaluate @p exp over the registered ranges using the provided @p cache (WIP). / 使用指定 @p cache 在已注册范围上求值 @p exp（未完成）。
             * @param exp Expression to evaluate. / 待求值表达式。
             * @param cache Reusable CacheLine scratchpad. / 可复用缓存行。
             * @return DimensionalValue grid of results. / 多维求值结果表。
             */
            DimensionalValue<ValueType> execute(Expression<ValueType> & exp,TCacheLine & cache){
                DimensionalValue<ValueType> values(
                    ranges_info.size()
                );
            }
        };


        // 简单signal一下
        /**
         * @brief Execute @p exp against the caller-provided @p cache and return the final output slot value. / 使用调用方提供的 @p cache 顺序执行 @p exp 并返回最终输出槽位的值。
         * @param exp Expression to evaluate (panics if an operator id has no registered implementation). / 待求值表达式（若运算符未注册实现则触发 panic）。
         * @param cache Reusable CacheLine scratchpad resized to `exp.child_cacheline_index + 1`. / 可复用缓存行，执行前会重设大小为 `exp.child_cacheline_index + 1`。
         * @return Value stored in the output slot of the last executed Operation (or default slot 0 if empty). / 最后一条指令输出槽位的结果值。
         */
        ValueType execute(const TExpression& exp,TCacheLine & cache){
            size_t latest = 0;

            cache.values.clear();
            cache.values.resize(exp.child_cacheline_index + 1 , ValueType() );
            // 先就是简单的执行吧
            for(const TOperation& op : exp.operations){
                auto it = funcs.find(op.op.id);
                if(it == funcs.end()){
                    // 先panic吧
                    panic("Invalid sequence.");
                }

                // 构建input
                cache.input.clear();
                for(const OOpTarget<ValueType> & t : op.targets){
                    std::visit([&](auto & val){
                        using T = std::decay_t<decltype(val)>;
                        if constexpr(std::is_same_v<T,TSymbol>){
                            cache.input.emplace_back(
                                ctx.get_symbol_data(val.id).value
                            );
                        }else if constexpr (std::is_same_v<T,OCacheline>){
                            cache.input.emplace_back(
                                /// 其实自动扩容逻辑还需要考虑一下
                                /// 因为未来可能会有运算重排导致比较大的cache先用上
                                /// 因此这里反而会出错
                                cache[val.index]
                            );
                        }else if constexpr (std::is_same_v<T,ValueType>){
                            cache.input.emplace_back(
                                val
                            );
                        }else {
                            static_assert(std::is_same_v<T,Symbol<ValueType>>,"Implement this!");
                        }
                    },t.data);
                }
                (it->second).func(cache.input,cache[op.output_index]);
                latest = op.output_index;
            }

            return cache[latest];
        }
    };
};


#endif
