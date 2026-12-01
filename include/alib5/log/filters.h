/**
 * @file filters.h
 * @brief Log filtering modules; currently provides `CustomLevelBlocker` for level-based filtering. / 日志过滤模块，提供基于日志级别的自定义过滤器 `CustomLevelBlocker`。
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @version 5.0
 * @date 2026/12/01
 *
 * @copyright Copyright(c)2025 aaaa0ggmc
 *
 * @start-date 2025/11/27
 */
#ifndef ALOG2_PREFAB_TARGETS
#define ALOG2_PREFAB_TARGETS
#include <alib5/log/kernel.h>
#include <alib5/adebug.h>
#include <functional>

namespace alib5::lof{

    /**
     * @brief Filter that delegates keep/drop decisions to a user-supplied predicate on the level id.
     * @par Original Comment:
     * (implicit) CustomLevelBlocker
     */
    struct ALIB5_API CustomLevelBlocker : public LogFilter{
        /**
         * @brief User-supplied predicate type deciding whether a level should be kept.
         * @par Original Comment:
         * 用户自定义的判断函数
         */
        using CustomFN = std::function<bool(int)>;

        /// @brief User-supplied predicate. / 用户定义的
        CustomFN should_keep;

        /**
         * @brief Initializes the blocker; the predicate must not be null in theory.
         * @par Original Comment:
         * 初始化，理论上要求传入的不能为NULL
         */
        CustomLevelBlocker(CustomFN ishould_keep)
        :should_keep(std::move(ishould_keep)){
            panic_debug(!should_keep,"The function you passed shouldn't be null!");
            if(!should_keep){
                // 搞一个默认函数，并且禁用当前Filter
                should_keep = [](int){return true;};
                toggle(false);
            }
        }

        /**
         * @brief Pre-filter: asks the user predicate whether to keep this level.
         * @par Original Comment:
         * (implicit) pre_filter
         */
        inline bool pre_filter(
            int level,
            std::string_view raw_message,
            const LogMsgConfig & cfg) override
        {
            return should_keep(level);
        }
    };

}

#endif
