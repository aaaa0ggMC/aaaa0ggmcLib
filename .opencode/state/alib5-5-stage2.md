# alib5.5 第二阶段（子代理）— 进度与证据

## 目标（上游分配）
1. P1 core 其余分区逐文件对照 alib6 回移：types/concepts/memory/debug/str/defer/time/io/ref/parser/router/sys；
   `cmd` 明确跳过（alib6 用户 WIP，报告记为「已跳过，待用户定稿」）。
2. P4：perf/benchmark 对齐；compact/load_config 对齐（allocator/ignore_missing/Result/错误路径）+ 差异测试。
3. P5：fog 删除 ecs_compat.h，改用 alib5 原生 view()/is_valid()/entity_count()；tests/ecs_test.cc 等价断言；
   fog-android 无需改动（未使用兼容层）；渲染/自发光/shader 一行未改。
4. 全量验收。

## 已完成（alib5 仓库 /home/aaaa0ggmc/Projs/aaaa0ggmcLib）
- [x] types/concepts/memory：`include/alib5/autil.h` 新增 i8..f128/byte/mem_bytes 别名 + 位宽 static_assert、
      `Cast` 概念、`memory_resource` 别名、`get_default_resource()`。
- [x] defer：`misc::DeferManager` 改 PMR deque + allocator 构造 + `clear()`；新增 `alib5::DeferManager` 别名。
- [x] time：新增 `alib5::time::{get_time,normalize_elapse,format_duration}`（修正 hour%60/day%24/year%356 换算，
      非正数返回 "0s"）；`misc::*` 旧接口转发到同一实现。
- [x] str：`trim_left/trim_right`（constexpr）；PMR 重载 `split/to_upper/to_lower/unescape/escape`；
      `StringPool` 默认模板参数；`ext::to_string(v, mem)`；`ext::to_T(v, ErrorWrapper)`（定义在 aerror.h）。
- [x] io：`path_sep`；`FileEntry` allocator 构造；`load_entry/traverse_files` allocator 形参；
      `read_all(path,count,mem)` PMR 重载；`FileEntry::read(count,mem)`；`write_all` 改 `const T&` 且放宽到
      string_view；`TraverseData` allocator 构造 + `try_get_relative` const + `write_to_log`。
- [x] sys：`get_cpu_brand(mem)` PMR 重载；结构体默认初值。
- [x] debug：新增 `PanicFormat`（adebug.h）。**未新增 panic/panicf/vpanicf 函数**（与既有同名宏文本冲突，见报告）。
- [x] aerror.h：`ext::to_T(v, ErrorWrapper)` 定义。
- [x] ref（aref.h 重写）：`IndexableContainer`；RefWrapper/MultiRefWrapper const 重载、`operator*`、
      隐式引用转换、`[]`/`()` 穿透、全套比较/算术穿透、`write_to_log`；alib6 命名导航
      （next_element/prev_element/advance/offset_element/parent/child/with_index/set_index/get_indices）；
      旧命名与 MultiRefWrapper `operator()`/`operator[]` 旧导航语义保留；panic_debug → panic_if；
      MultiRefWrapper 降层拷贝修 copy_n 越界。
- [x] parser：peek/next 未匹配返回 invalid；next_value_bundle 双 invalid + 越界保护；
      commit/sub 未匹配返回 invalid + take_count 夹紧 + parent_index 保护；peek_remains/remains 空保护
      （remains 走 parser 分配器）；parse 空串保护；`Value` 默认构造/explicit bool/write_to_log/as(ew)；
      `Parser::write_to_log`；head() 空 span 返回 invalid；match/operator bool 加 const+noexcept。
- [x] router：match 空 inputs 保护；clear 保留分配器；DispatchResult PMR 化 + allocator 构造 + write_to_log；
      Node::dispatch/rule/Group 改 panic_if；add_route 局部节点改名 root_temp（避免读到未构造对象）；
      Group/{x} 判断加 size>=2；Dispatcher::write_to_log。
- [x] storage：MonoBitSet PMR 化 + allocator 构造 + get_word_count + get_allocator + write_to_log +
      bitwise_and/bitwise_or + MonoticBitSet 别名；FreelistLinearStorage 拷贝构造按 word 数重建位图 +
      const for_each；FuncForEachable 放宽到 (idx,val) 双签名。
- [x] ecs：View 增加 Iterator + begin()/end()（alib6 manager.cppm 回移），支持结构化绑定范围 for。
- [x] perf（aperf.h）：`bench()` 入口；`BenchmarkResults(name, mem)` 构造与 PMR 存储；
      `str(mem)` 返回 pmr::string；run(times,repeat,mem)；write_to_log/calculate const；
      `alib5::perf` 命名空间导出；std::formatter 特化。
- [x] compact/load_config.h：T 口味新增「显式四参 + ErrorWrapper」alib6 形状重载（诊断经 ew 上报，
      带 err_config_error 码）；`load_config_from_file` 把 allocator 传入 io::load_entry；
      旧三参 invoke_error 口味保留不变。
- [x] 新增测试：tests/alib5/test_core_{str,time,defer,ref,parser,router,io,sys,storage}.cpp、test_perf.cpp；
      test_compact.cpp 增加 7 例（ew 口味 ×3、ignore_missing、entry 源、adata 源）；
      test_ecs.cpp 增加视图范围 for 迭代用例。

## 已完成（fog 仓库 examples/fog）
- [x] `git rm ecs_compat.h`；app_comp.h 去掉 include。
- [x] 6 个调用点文件 + tests/ecs_test.cc 全部改为 `em.view<...>()` / `em.is_valid(...)` / `em.entity_count()`。
- [x] ecs_test.cc 断言逐条保持等价（intersection/range 引用/复用视图看到新实体/销毁判无效/
      live 计数/代际校验/null 判无效/for_each 语义）。
- [x] fog-android：未使用兼容层，无改动（工作树干净）。

## 验收证据（全部实跑）
- alib5：`xmake build -r -j8` 干净通过；gtest5 **164/164**（基线 92 + 新增 72）；gtest6 **140/140**；test6 通过。
- 回归价值抽验：临时移除 router match 空 inputs 保护 → CoreRouterTest.EmptyInputsMatchIsSafe 核心转储；
  恢复后通过。ref/storage 的越界死亡测试（ASSERT_DEATH）在 release 下真实 abort。
- UL：`./scripts/build -j8` 无 error/warning；`fog --radiance-check`（cwd=assets）PASS 76800 项；
  `fog --editor-check`（cwd=assets）PASS；`python3 -m unittest discover -s examples/fog/tests` 24 OK；
  ave_shape_loader/ave_buffer/ave_prefab/ave_debug_messenger/ave_reflect/ave_event/ave_error/
  fog_camera/fog_ecs 全部 EXIT=0（均在 UL 仓库根目录运行）。
- Android arm64-v8a：build-native.sh EXIT=0，out/arm64-v8a/libfogandroid.so 4.2M，仅系统库依赖。

## 冲突点/偏差（需在最终报告说明）
1. panic/panicf/vpanicf：alib5 用同名宏（AGE 兼容），函数形态会被宏文本展开破坏 → 只回移 PanicFormat。
2. MultiRefWrapper `operator()`/`operator[]`：alib5 旧语义（导航）与 alib6（穿透）冲突 → 保留旧语义，
   alib6 行为改用显式 parent()/child()/with_index()/next_element()...。
3. compact/load_config：T 口味的 ew 形参不能带默认值（会与旧三参口味歧义）→ 采用「显式四参」重载；
   不传 ew 的调用保持 invoke_error 行为。
4. alib5::mem_bytes 采用 alib6 的无符号 size_t（旧全局 ::mem_bytes 保留给 AGE）。
5. io::write_all/read_all 的 ErrorWrapper 形参未加（默认空 ew 会把非致命 IO 错误变成 panic）。
6. FreelistLinearStorage::remove 双重释放：alib6 继续执行，alib5 早退（更安全，测试固化）。
7. `alib5::misc` 是真实命名空间（非 alib6 的别名命名空间），`misc::get_time/format_duration` 保留旧签名。

## 未完成/待用户定稿
- `cmd` 分区：alib6 侧是用户活跃 WIP，明确跳过。
- alib5 文档 docs/index.md 未同步本轮新增 API。
- /usr/local 仍是旧安装；UL 以源码树 + 匹配 build 库构建。
