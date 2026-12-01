/**
 * @file standard_math.h
 * @brief Standard arithmetic operators and context factory for the evaluation engine.
 * 为求值引擎提供加减乘除四则运算符与上下文/执行器工厂。
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef ALIB5_AEVAL_SMATH
#define ALIB5_AEVAL_SMATH
#include <alib5/eval/kernel.h>

/// @brief Macro generating the four arithmetic operators (+, -, *, /) with ids 1..4.
#define X_OPS\
    GEN_OP("+", += , + , 1);\
    GEN_OP("-", -= , - , 2);\
    GEN_OP("*", *= , * , 3);\
    GEN_OP("/", /= , / , 4);\



namespace alib5::eval::math{
    /**
     * @brief Construct an empty evaluation context for the given value type. / 为给定值类型构造空的求值上下文。
     *
     * The caller must ensure the value type supports the common arithmetic
     * operations registered later by get_executor.
     *
     * @par Original Comment:
     * 这里你需要自行保证value type支持常见的数学操作
     *
     * @tparam ValueType Numeric value type satisfying IsValueType (defaults to `double`). / 满足 `IsValueType` 的数值类型（默认 `double`）。
     * @param allocator PMR memory resource used by the context (defaults to `ALIB5_DEFAULT_MEMORY_RESOURCE`). / 上下文使用的 PMR 内存资源。
     * @return A new Context bound to the given allocator. / 绑定到指定分配器的新 Context。
     */
    template<IsValueType ValueType = double >
    inline Context<ValueType> get_context(std::pmr::memory_resource * allocator = ALIB5_DEFAULT_MEMORY_RESOURCE){
        Context<ValueType> ctx(allocator);
        return ctx;
    }

    /**
     * @brief Build an executor preloaded with `+`, `-`, `*`, `/` operators and swap/append policies. / 构建预注册四则运算符（`+`、`-`、`*`、`/`）及其交换/追加策略的执行器。
     *
     * Registers reduction operators for the four arithmetic operations then tunes
     * their swap strategies and appendability (commutative ops fully swappable
     * and appendable; non-commutative ops keep the first operand fixed and are
     * not appendable).
     *
     * @par Original Comment:
     * 进行一些额外设置
     *
     * @tparam ValueType Numeric value type satisfying IsValueType (defaults to `double`). / 满足 `IsValueType` 的数值类型（默认 `double`）。
     * @param ctx Context the executor will be bound to (must outlive the returned Executor). / 执行器绑定的上下文（生命周期需覆盖返回的 Executor）。
     * @return An Executor configured with standard arithmetic operators. / 已配置四则运算符的执行器。
     */
    template<IsValueType ValueType = double >
    inline Executor<ValueType> get_executor(Context<ValueType> & ctx){
        Executor<ValueType> exec(ctx);

        #define GEN_OP(S,ROP,OP,ID) \
        exec.emplace_operator(S,\
            [](std::span<ValueType> vals,ValueType & output){\
                if(vals.size()) [[likely]] {\
                    output = vals[0];\
                    for(ValueType & v : vals.subspan(1)){\
                        output ROP v;\
                    }\
                }\
            }\
        );

        X_OPS;

        #undef GEN_OP

        // 进行一些额外设置
        (*ctx.get_op_data("+"))
            ->swappable(SwapStrategy::Full)
            .appendable();
        (*ctx.get_op_data("-"))
            ->swappable(SwapStrategy::ExceptFirst)
            .appendable(false);
        (*ctx.get_op_data("*"))
            ->swappable(SwapStrategy::Full)
            .appendable();
        (*ctx.get_op_data("/"))
            ->swappable(SwapStrategy::ExceptFirst)
            .appendable(false);
        return exec;
    }

    /**
     * @brief Generate binary operators (`+`, `-`, `*`, `/`) combining two Symbols into an Expression. / 生成将两个 Symbol 组合为 Expression 的二元算术运算符（`+`、`-`、`*`、`/`）。
     *
     * @par Original Comment:
     * 这个是两个symbol产生expression
     */
    #define GEN_OP(S,ROP,OP,ID)\
    template<class ValueType>\
    Expression<ValueType> operator OP (const Symbol<ValueType> & a,const Symbol<ValueType> & b){\
        [[unlikely]] panic_if(a.ctx != b.ctx,"Context not match!");\
        return GenExpression(*a.ctx, {a} , {b} , ID );\
    }

    X_OPS;

    #undef GEN_OP

    /**
     * @brief Generate operators appending a Symbol or a convertible literal value to an Expression. / 生成向 Expression 右侧追加 Symbol 或可转换数值的算术运算符。
     *
     * @par Original Comment:
     * 这个是expression和symbol直接接入数值到expression后面
     */
    #define GEN_OP(S,ROP,OP,ID) \
    template<class ValueType>\
    Expression<ValueType> operator OP (Expression<ValueType> a,const Symbol<ValueType> & b){\
        [[unlikely]] panic_if(&(a.ctx) != b.ctx,"Context not match!");\
        a.add({ b },ID);\
        return a;\
    }\
    template<class ValueType, std::convertible_to<ValueType> InValueType>\
    Expression<ValueType> operator OP (Expression<ValueType> a,const InValueType & b){\
        a.add({ (ValueType)b },ID);\
        return a;\
    }

    X_OPS;

    #undef GEN_OP

    /**
     * @brief Generate operators prepending a Symbol or a convertible literal value to an Expression. / 生成向 Expression 左侧前置 Symbol 或可转换数值的算术运算符。
     *
     * @par Original Comment:
     * 反过来也是直接操作?
     */
    #define GEN_OP(S,ROP,OP,ID) \
    template<class ValueType>\
    Expression<ValueType> operator OP (const Symbol<ValueType> & b,Expression<ValueType> a){\
        [[unlikely]] panic_if(&(a.ctx) != b.ctx,"Context not match!");\
        a.add({ b },ID,false);\
        return a;\
    }\
    template<class ValueType, std::convertible_to<ValueType> InValueType>\
    Expression<ValueType> operator OP (const InValueType & b,Expression<ValueType> a){\
        a.add({ (ValueType)b },ID,false);\
        return a;\
    }

    X_OPS;

    #undef GEN_OP

    /**
     * @brief Generate operators merging two Expressions via the arithmetic operation. / 生成合并两个 Expression 的二元算术运算符。
     *
     * Both expressions share the same context cacheline, so the merge mutates the
     * surviving expression in place.
     *
     * @par Original Comment:
     * 接下来便是比较复杂的Expression之间的合并了,因为两个实际上用到的是同一个cacheline,因此似乎无法避免递归修改另一个对象的cacheline?
     */
    #define GEN_OP(S,ROP,OP,ID)\
    template<class ValueType>\
    Expression<ValueType> operator OP (Expression<ValueType> lhs,const Expression<ValueType> & rhs){\
        [[unlikely]] panic_if(&(lhs.ctx) != &(rhs.ctx),"Context not match!");\
        lhs.merge(rhs,ID);\
        return lhs;\
    }

    X_OPS;

    #undef GEN_OP
};

#undef X_OPS

#endif