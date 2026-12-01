/**
 * @file search.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Aggregate header for string/sequence search algorithms (plain, KMP). / 基础搜索算法聚合头（包含朴素匹配与 KMP）。
 * @version 5.0
 * @date 2026-07-16
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SEARCH
#define ALIB5_AALGO_SEARCH

#define ALIB5_SEARCH_BASE(X) <alib5/algorithm/searches/X>

/// 朴素匹配
#include ALIB5_SEARCH_BASE(plain.h)
/// KMP
#include ALIB5_SEARCH_BASE(kmp.h)

#undef ALIB5_SEARCH_BASE

#endif