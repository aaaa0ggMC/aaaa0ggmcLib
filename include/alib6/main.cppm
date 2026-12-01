/**
 * @file main.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Top-level umbrella module exporting all alib6 submodules / alib6 主模块聚合导出入口
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

export module alib6;

export import alib6.core;
export import alib6.ecs;
export import alib6.log;
export import alib6.log.prefab;
export import alib6.log.fastfmt;
export import alib6.perf;
export import alib6.table;
export import alib6.data;
export import alib6.algo;
export import alib6.co;
export import alib6.clock;
export import alib6.request;
export import alib6.compact;
