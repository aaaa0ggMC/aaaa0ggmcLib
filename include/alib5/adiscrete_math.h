/**
 * @file adiscrete_math.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Discrete-math and number-theory helpers (modular congruence, fast modular exponentiation, integer square root, primality, and prime factorization). / 离散数学与数论辅助工具（模同余、快速幂取模、整数平方根、素数判定与质因数分解）。
 * @version 5.0
 * @date 2026-05-28
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_DISCRETE_MATH_H
#define ALIB5_DISCRETE_MATH_H
#include <type_traits>
#include <string_view>
#include <vector>
#include <cmath>

namespace alib5{

    /**
     * @brief Check whether two integers @p a and @p b are congruent modulo @p m. / 判断两个整数 @p a 与 @p b 在模 @p m 下是否同余。
     *
     * @tparam T Integral type satisfying std::is_integral_v<T>. / 满足 std::is_integral_v<T> 的整数类型。
     * @param m Modulus (must be non-zero). / 模数（不可为 0）。
     * @param a First integer operand. / 第一个整数。
     * @param b Second integer operand. / 第二个整数。
     * @return True if `(a % m) == (b % m)`, false otherwise. / 若 `(a % m) == (b % m)` 则返回 true，否则返回 false。
     */
    template<class T> requires std::is_integral_v<T>
    bool congruence_modulo(const T & m,const T & a,const T & b){
        return (a % m) == (b % m);
    }

    /**
     * @brief Check whether two arbitrary-length decimal digit strings @p sa and @p sb are congruent modulo @p m. / 判断两个十进制大整数字符串在模 @p m 下是否同余。
     *
     * @tparam T String-like type convertible to std::string_view. / 可转换为 std::string_view 的字符串类型。
     * @tparam MT Integral modulus type. / 整数模数类型。
     * @param m Modulus (must be positive and small enough that `10 * m` does not overflow `MT`). / 正模数（需确保 `10 * m` 不溢出 `MT`）。
     * @param sa First non-negative decimal digit string (only ASCII '0'..'9' expected). / 第一个非负十进制数字串（仅含 '0'..'9'）。
     * @param sb Second non-negative decimal digit string (only ASCII '0'..'9' expected). / 第二个非负十进制数字串（仅含 '0'..'9'）。
     * @return True if `sa ≡ sb (mod m)`, false otherwise. / 若同余返回 true，否则返回 false。
     */
    template<class T,class MT> 
#ifdef __cpp_lib_concepts
    requires std::is_convertible_v< T, std::string_view> && std::is_integral_v<MT>
#endif
    bool congruence_modulo(const MT & m,const T & sa,const T & sb){
        std::string_view a = sa;
        std::string_view b = sb;

        MT remainder_a {};
        MT remainder_b {};

        for(auto ch : a){
            remainder_a = (remainder_a * 10 + (ch - '0'));
            if(remainder_a >= m) remainder_a %= m;
        }

        for(auto ch : b){
            remainder_b = (remainder_b * 10 + (ch - '0'));
            if(remainder_b >= m) remainder_b %= m;
        }
    
        return remainder_a == remainder_b;
    }

    /**
     * @brief Compute `(base^power) % modulo` via binary exponentiation. / 使用二进制快速幂计算 `(base^power) % modulo`。
     *
     * @tparam T Integral type. / 整数类型。
     * @param base Base value. / 底数。
     * @param power Non-negative exponent. / 非负指数。
     * @param modulo Positive modulus (must be non-zero). / 正模数（不可为 0）。
     * @return Result of `(base^power) % modulo`. / 返回取模后的幂结果。
     */
    template<class T>
#ifdef __cpp_lib_concepts
    requires std::is_integral_v<T>
#endif
    T fast_pow_modulo(T base,T power,T modulo){
        T result = 1 % modulo;
        base %= modulo;
        while(power > 0){
            if(power & 1)
                result = (result * base) % modulo;
            base = (base * base) % modulo;
            power >>= 1;
        }
        return result;
    }

    /**
     * @brief Compute the floor integer square root of @p n using Newton's method. / 使用牛顿迭代法计算 @p n 的向下取整整数平方根。
     *
     * @param n Input integer. / 输入整数。
     * @return `floor(sqrt(n))` for `n >= 0`, or `-1` when `n < 0`. / 当 `n >= 0` 时返回 `floor(sqrt(n))`；当 `n < 0` 时返回 `-1`。
     */
    inline long long isqrt(long long n) {
        if (n <= 0) return n == 0 ? 0 : -1;
        if (n == 1) return 1;
        long long x = n;
        long long y = (x + n / x) >> 1;
        while (y < x) {
            x = y;
            y = (x + n / x) >> 1;
        }
        return x;
    }
    
    /**
     * @brief Trial-division primality test up to `isqrt(n)`. / 基于 `isqrt(n)` 试除法的素数判定。
     *
     * @tparam T Integral type. / 整数类型。
     * @param n Integer to test. / 待判定的整数。
     * @return True if @p n is prime, false otherwise (`n <= 1` returns false). / 若 @p n 为素数返回 true，否则返回 false（`n <= 1` 返回 false）。
     */
    template<class T>
#ifdef __cpp_lib_concepts
    requires std::is_integral_v<T>
#endif
    bool is_prime(T n){
        if(n <= 1)return false;
        else if(n == 2)return true;

        T boundary = static_cast<T>(isqrt(static_cast<long long>(n)));
        if(boundary < 2)boundary = 2;
        for(T a = 2;a <= boundary;++a){
            if(n % a == 0)return false;
        }
        return true;
    }

    /**
     * @brief Prime factor entry `(base^power)` returned by split_number(). / split_number() 返回的质因数幂次项 `(base^power)`。
     */
    struct SplitInfo{
        /// @brief Prime factor base. / 质因数底数。
        long long base {};
        /// @brief Exponent of the prime factor. / 该质因数的幂次。
        long long power {};
    };

    /**
     * @brief Factorize positive integer @p n into `(prime, exponent)` pairs. / 将正整数 @p n 分解为 `(质因数, 幂次)` 列表。
     *
     * @tparam T Integral type. / 整数类型。
     * @param n Positive integer to factorize (`n >= 1`). / 待分解的正整数（`n >= 1`）。
     * @return std::vector<SplitInfo> containing prime factors in ascending order. / 按底数升序排列的质因数幂次列表。
     * @note Allocates via standard `std::vector` (non-PMR). / 使用标准 `std::vector` 分配内存（非 PMR）。
     */
    template<class T>
#ifdef __cpp_lib_concepts
    requires std::is_integral_v<T>
#endif
    std::vector<SplitInfo> split_number(T n){
        std::vector<SplitInfo> info;

        auto deal = [&](T base){
            T pow = 0;
            while(n % base == 0){
                ++pow;
                n /= base;
            }
            return pow;
        };
        if(n % 2 == 0){
            info.emplace_back(
                2,
                deal(2)
            );
        }

        for(size_t i = 3;i <= n;i += 2){
            if(n % i == 0 && is_prime(i)){
                info.emplace_back(
                    i,
                    deal(i)
                );
            }
        }

        return info;
    }

};


#endif