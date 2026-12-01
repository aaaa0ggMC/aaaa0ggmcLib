#include <iostream>
#include <vector>
#include <random>
#include <cmath>
#include <string>
#include <string_view>
#include <algorithm>
#include <chrono>
#include <format>
#include <thread>
#include <print>
#include <memory_resource>
#include <array>
#include <cstddef>

import alib6;

using namespace alib6;

namespace {

    // 简易分配统计型内存资源，用于基准测试统计 PMR 分配次数与字节数
    struct BenchCountingResource : std::pmr::memory_resource {
        std::pmr::memory_resource* upstream;
        std::size_t alloc_count{0};
        std::size_t alloc_bytes{0};

        explicit BenchCountingResource(std::pmr::memory_resource* up = std::pmr::get_default_resource())
            : upstream(up) {}

        void reset_stats() noexcept {
            alloc_count = 0;
            alloc_bytes = 0;
        }

    protected:
        void* do_allocate(std::size_t bytes, std::size_t alignment) override {
            ++alloc_count;
            alloc_bytes += bytes;
            return upstream->allocate(bytes, alignment);
        }
        void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
            upstream->deallocate(p, bytes, alignment);
        }
        bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
            return this == &other;
        }
    };

    double calculate_r2(const std::vector<double>& x, const std::vector<double>& y) {
        if (x.size() != y.size() || x.empty()) return 0.0;
        std::size_t n = x.size();
        double sum_x = 0, sum_y = 0, sum_xy = 0, sum_xx = 0, sum_yy = 0;
        for (std::size_t i = 0; i < n; ++i) {
            sum_x += x[i];
            sum_y += y[i];
            sum_xy += x[i] * y[i];
            sum_xx += x[i] * x[i];
            sum_yy += y[i] * y[i];
        }
        double numerator = (n * sum_xy - sum_x * sum_y);
        double denominator = (n * sum_xx - sum_x * sum_x) * (n * sum_yy - sum_y * sum_y);
        if (denominator <= 0.0) return 0.0;
        return (numerator * numerator) / denominator;
    }

    double calculate_slope(const std::vector<double>& x, const std::vector<double>& y) {
        if (x.size() != y.size() || x.size() < 2) return 0.0;
        std::size_t n = x.size();
        double sum_x = 0, sum_y = 0, sum_xy = 0, sum_xx = 0;
        for (std::size_t i = 0; i < n; ++i) {
            sum_x += x[i];
            sum_y += y[i];
            sum_xy += x[i] * y[i];
            sum_xx += x[i] * x[i];
        }
        double denominator = (n * sum_xx - sum_x * sum_x);
        if (denominator == 0.0) return 0.0;
        return (n * sum_xy - sum_x * sum_y) / denominator;
    }

    struct ModelResult {
        std::string model_name;
        double r_squared;
        bool operator<(const ModelResult& other) const {
            return r_squared > other.r_squared;
        }
    };

    template<class SortFn>
    void benchmark_sort_algo(std::string_view name, SortFn&& fn, std::size_t max_exp, std::size_t datasets = 3, std::size_t repeats = 3) {
        std::println("\n==========================================");
        std::println("[Benchmark: {}] Max Scale 2^{}, Datasets={}, Repeats={}", name, max_exp, datasets, repeats);
        std::println("==========================================");

        std::vector<double> sizes;
        std::vector<double> times_ms;
        std::mt19937_64 rng(20261127ULL);

        for (std::size_t exp = 1; exp <= max_exp; ++exp) {
            std::size_t n = 1ULL << exp;
            double sum_duration = 0.0;

            for (std::size_t d = 0; d < datasets; ++d) {
                std::vector<int> sample(n);
                std::uniform_int_distribution<int> dist(-1000000, 1000000);
                for (auto& x : sample) x = dist(rng);

                for (std::size_t r = 0; r < repeats; ++r) {
                    auto copy_vec = sample;
                    Clock clk;
                    fn(copy_vec);
                    sum_duration += clk.get_all();
                    perf::do_not_optimize(copy_vec.data());
                    perf::clobber_memory();
                }
            }

            double avg_ms = sum_duration / (datasets * repeats);
            sizes.push_back(static_cast<double>(n));
            times_ms.push_back(avg_ms);
            std::println("  Scale 2^{:<2} (N={:<7}): {:>10.4f} ms", exp, n, avg_ms);
        }

        std::vector<double> model_n, model_n_logn, model_n2, model_n3, model_logn;
        std::vector<double> log_sizes, log_times;

        for (std::size_t i = 0; i < sizes.size(); ++i) {
            double n = sizes[i];
            double t = std::max(times_ms[i], 1e-6);
            model_n.push_back(n);
            model_n_logn.push_back(n * std::log2(n));
            model_n2.push_back(n * n);
            model_n3.push_back(n * n * n);
            model_logn.push_back(std::log2(n));
            log_sizes.push_back(std::log(n));
            log_times.push_back(std::log(t));
        }

        std::vector<ModelResult> models = {
            {"O(N)", calculate_r2(model_n, times_ms)},
            {"O(N log N)", calculate_r2(model_n_logn, times_ms)},
            {"O(N^2)", calculate_r2(model_n2, times_ms)},
            {"O(N^3)", calculate_r2(model_n3, times_ms)},
            {"O(log N)", calculate_r2(model_logn, times_ms)},
        };
        std::sort(models.begin(), models.end());
        double power_a = calculate_slope(log_sizes, log_times);

        Table tbl(TableConfig::unicode_box());
        tbl[0][0] = "Model"; tbl[0][1] = "R^2";
        for (std::size_t i = 0; i < models.size(); ++i) {
            tbl[i + 1][0] = models[i].model_name;
            tbl[i + 1][1] = std::format("{:.6f}", models[i].r_squared);
        }
        tbl[models.size() + 1][0] = "N^a (Power-law)";
        tbl[models.size() + 1][1] = std::format("{:.4f}", power_a);
        tbl[models.size() + 2][0] = "Estimated Model";
        tbl[models.size() + 2][1] = models.front().model_name;
        std::println("拟合评估结果:\n{}", tbl);
    }

    void run_core_benchmarks() {
        std::println("\n=================================================================");
        std::println("                 [维度 A-1] alib6.core 基础组件基准               ");
        std::println("=================================================================");

        std::pmr::unsynchronized_pool_resource pool;

        // 1. ext::to_string vs std::to_string
        {
            double val_d = 1234567890.12345;
            i64 val_i = 9876543210LL;
            auto r_ext_d = Benchmark([&] {
                auto s = ext::to_string(val_d, &pool);
                perf::do_not_optimize(s);
            }).run(10000, 100).name("ext::to_string(double, pool)");
            auto r_std_d = Benchmark([&] {
                auto s = std::to_string(val_d);
                perf::do_not_optimize(s);
            }).run(10000, 100).name("std::to_string(double)");
            auto r_ext_i = Benchmark([&] {
                auto s = ext::to_string(val_i, &pool);
                perf::do_not_optimize(s);
            }).run(10000, 100).name("ext::to_string(i64, pool)");
            auto r_std_i = Benchmark([&] {
                auto s = std::to_string(val_i);
                perf::do_not_optimize(s);
            }).run(10000, 100).name("std::to_string(i64)");

            std::println("{}\n{}\n{}\n{}", r_ext_d, r_std_d, r_ext_i, r_std_i);
        }

        // 2. str::split / escape / unescape
        {
            std::string_view csv = "alpha,beta,gamma,delta,epsilon,zeta,eta,theta";
            std::string_view raw = "Hello\\nWorld\\t\\\"Quote\\\"\\\\Path/To/File";
            auto r_split = Benchmark([&] {
                auto parts = str::split(csv, ',', &pool);
                perf::do_not_optimize(parts.size());
            }).run(10000, 50).name("str::split(8 tokens, pool)");
            auto r_unescape = Benchmark([&] {
                auto out = str::unescape(raw, &pool);
                perf::do_not_optimize(out);
            }).run(10000, 50).name("str::unescape(pool)");
            std::println("{}\n{}", r_split, r_unescape);
        }

        // 3. MonoBitSet & FreelistLinearStorage
        {
            storage::MonoBitSet bs(4096, &pool);
            for (usize i = 0; i < 4096; i += 3) bs.set(i);

            auto r_find1 = Benchmark([&] {
                usize cnt = 0;
                bs.for_each_1([&](usize idx) {
                    cnt += idx;
                }, 4096);
                perf::do_not_optimize(cnt);
            }).run(5000, 50).name("MonoBitSet::for_each_1 (4096 bits, 1/3 dense)");

            storage::FreelistLinearStorage<int> fl(1024, &pool);
            for (int i = 0; i < 1000; ++i) fl.next(i);
            auto r_fl = Benchmark([&] {
                i64 sum = 0;
                fl.for_each([&](int& v) { sum += v; });
                perf::do_not_optimize(sum);
            }).run(5000, 50).name("FreelistLinearStorage::for_each (1000 ints)");

            std::println("{}\n{}", r_find1, r_fl);
        }

        // 4. RefWrapper vs Raw vector access
        {
            std::vector<int> vec(100, 42);
            auto r = alib6::ref(vec, 50);
            int& raw_ref = vec[50];
            auto r_ref = Benchmark([&] {
                *r += 1;
                perf::do_not_optimize(*r);
            }).run(100000, 50).name("RefWrapper<vector<int>> increment");
            auto r_raw = Benchmark([&] {
                raw_ref += 1;
                perf::do_not_optimize(raw_ref);
            }).run(100000, 50).name("Raw int& increment");
            std::println("{}\n{}", r_ref, r_raw);
        }
    }

    void run_data_benchmarks() {
        std::println("\n=================================================================");
        std::println("                 [维度 A-2] alib6.data 数据处理基准               ");
        std::println("=================================================================");

        std::pmr::unsynchronized_pool_resource pool;

        // 1. AData 路径访问与 jump_ptr
        {
            AData doc(&pool);
            doc["service"] = "AuthCluster";
            doc["metrics"]["limits"]["cpu"] = 4.0;
            doc["nodes"][0] = 100;

            auto r_single = Benchmark([&] {
                auto sv = doc["service"].value().transform<std::string_view>();
                perf::do_not_optimize(sv);
            }).run(10000, 100).name("AData Single-Level Access");

            auto r_multi = Benchmark([&] {
                auto d = doc["metrics"]["limits"]["cpu"].value().transform<double>();
                perf::do_not_optimize(d);
            }).run(10000, 100).name("AData 3-Level Nested Access");

            auto r_jump = Benchmark([&] {
                auto* ptr = doc.jump_ptr("/metrics/limits/cpu");
                perf::do_not_optimize(ptr);
            }).run(5000, 50).name("AData jump_ptr(\"/metrics/limits/cpu\")");

            std::println("{}\n{}\n{}", r_single, r_multi, r_jump);
        }

        // 2. JSON / TOML / Flat 解析与转储
        {
            std::string json_str = R"({"name":"alib6","port":8080,"active":true,"workers":["w1","w2","w3"],"sub":{"key":42,"ratio":3.14}})";
            std::string toml_str = "name = \"alib6\"\nport = 8080\nactive = true\nworkers = [\"w1\", \"w2\", \"w3\"]\n[sub]\nkey = 42\nratio = 3.14\n";
            AData parsed(&pool);

            auto r_json_parse = Benchmark([&] {
                parsed.load_from_memory(json_str, data::JSON{});
                perf::do_not_optimize(parsed.get_type());
            }).run(5000, 50).name("AData JSON Parse (pool)");

            auto r_json_dump = Benchmark([&] {
                auto out = parsed.str(data::JSON{});
                perf::do_not_optimize(out);
            }).run(5000, 50).name("AData JSON Dump (pool)");

            auto r_toml_parse = Benchmark([&] {
                parsed.load_from_memory(toml_str, data::TOML{});
                perf::do_not_optimize(parsed.get_type());
            }).run(2000, 30).name("AData TOML Parse (pool)");

            auto r_toml_dump = Benchmark([&] {
                auto out = parsed.str(data::TOML{});
                perf::do_not_optimize(out);
            }).run(2000, 30).name("AData TOML Dump (pool)");

            auto r_flat_dump = Benchmark([&] {
                auto out = parsed.str(data::Flat{});
                perf::do_not_optimize(out);
            }).run(5000, 50).name("AData Flat Dump (pool)");

            std::println("{}\n{}\n{}\n{}\n{}", r_json_parse, r_json_dump, r_toml_parse, r_toml_dump, r_flat_dump);
        }

        // 3. Translator vs FlattenTranslator
        {
            Translator tr(&pool);
            tr.load_from_memory(R"({
                "id": "zh_cn",
                "title": "简体中文",
                "server": { "ready": "就绪", "start": "服务 {} 端口 {}" }
            })");
            auto flat_jsonp = tr.flatten_jsonp("", 1024, &pool);
            auto flat_dots = tr.flatten_dots("", 1024, &pool);

            auto r_tr_raw = Benchmark([&] {
                auto sv = tr.get_key_value("/server/ready");
                perf::do_not_optimize(sv);
            }).run(10000, 50).name("Translator::get_key_value(\"/server/ready\")");

            auto r_tr_flat_jp = Benchmark([&] {
                auto sv = flat_jsonp->get_key_value("/server/ready");
                perf::do_not_optimize(sv);
            }).run(50000, 50).name("FlattenTranslator(JsonP)::get_key_value");

            auto r_tr_flat_dt = Benchmark([&] {
                auto sv = flat_dots->get_key_value("server.ready");
                perf::do_not_optimize(sv);
            }).run(50000, 50).name("FlattenTranslator(Dots)::get_key_value");

            std::println("{}\n{}\n{}", r_tr_raw, r_tr_flat_jp, r_tr_flat_dt);
        }
    }

    void run_ecs_benchmarks() {
        std::println("\n=================================================================");
        std::println("                  [维度 A-3] alib6.ecs 多场景基准                 ");
        std::println("=================================================================");

        std::pmr::unsynchronized_pool_resource pool;
        struct Pos { float x{1.0f}, y{2.0f}; };
        struct Vel { float vx{0.1f}, vy{0.2f}; };

        // 1. 10k 实体密集 2-组件 View
        {
            ecs::EntityManager em(10000, 10000, &pool);
            for (int i = 0; i < 10000; ++i) {
                auto e = em.create_entity();
                em.add_component<Pos>(e, Pos{});
                em.add_component<Vel>(e, Vel{});
            }
            auto r_dense = Benchmark([&] {
                auto v = em.view<Pos, Vel>();
                v.for_each([](ecs::Entity, Pos& p, Vel& vel) {
                    p.x += vel.vx;
                    p.y += vel.vy;
                });
                perf::do_not_optimize(em.entity_count());
            }).run(500, 40).name("ECS 10k Dense 2-Component View::for_each");
            std::println("{}", r_dense);
        }

        // 2. 50k Pos + 1k Vel 非对称稀疏 View (验证驱动池选择与迭代速度)
        {
            ecs::EntityManager em(50000, 50000, &pool);
            for (int i = 0; i < 50000; ++i) {
                auto e = em.create_entity();
                em.add_component<Pos>(e, Pos{});
                if (i % 50 == 0) {
                    em.add_component<Vel>(e, Vel{});
                }
            }
            auto r_sparse_for_each = Benchmark([&] {
                auto v = em.view<Pos, Vel>();
                v.for_each([](ecs::Entity, Pos& p, Vel& vel) {
                    p.x += vel.vx;
                    p.y += vel.vy;
                });
                perf::do_not_optimize(em.entity_count());
            }).run(1000, 40).name("ECS 50k Pos + 1k Vel Sparse View::for_each");

            auto r_sparse_range = Benchmark([&] {
                auto v = em.view<Pos, Vel>();
                float sum = 0.0f;
                for (auto [e, p, vel] : v) {
                    p.x += vel.vx;
                    sum += p.x;
                }
                perf::do_not_optimize(sum);
            }).run(500, 30).name("ECS 50k Pos + 1k Vel View range-for (begin/end)");

            std::println("{}\n{}", r_sparse_for_each, r_sparse_range);
        }
    }

    void run_log_benchmarks() {
        std::println("\n=================================================================");
        std::println("                 [维度 A-4] alib6.log 吞吐量基准                  ");
        std::println("=================================================================");

        using namespace alib6::log;
        struct NullTarget : public LogTarget {
            void write(LogMsg&) override {}
        };

        // 1. 同步直写模式
        {
            Logger sync_logger(LoggerConfig{.consumer_count = 0});
            sync_logger.append_mod<NullTarget>("null");
            LogFactory lg_sync(sync_logger, "SyncWorker");

            auto r_sync = Benchmark([&] {
                lg_sync << "Worker " << 100 << " status: " << true << endlog;
            }).run(5000, 50).name("Logger Sync Direct (2 args)");
            std::println("{}", r_sync);
        }

        // 2. 异步单消费者 + Filter 快照开销测试
        {
            Logger async_logger(LoggerConfig{.consumer_count = 1});
            async_logger.append_mod<NullTarget>("null");
            LogFactory lg_async(async_logger, "AsyncWorker");

            auto r_async = Benchmark([&] {
                lg_async << "Worker " << 100 << " status: " << true << endlog;
            }).run(5000, 50).name("Logger Async 1P1C (No Filter)");
            async_logger.flush();

            async_logger.append_mod<lof::MinLevelFilter>("min_lvl", LogLevel::Info);
            auto r_filtered_pass = Benchmark([&] {
                lg_async(LogLevel::Info) << "Worker " << 100 << " status: " << true << endlog;
            }).run(5000, 50).name("Logger Async 1P1C (With MinLevelFilter Pass)");
            auto r_filtered_drop = Benchmark([&] {
                lg_async(LogLevel::Debug) << "Dropped " << 100 << endlog;
            }).run(10000, 50).name("Logger Async 1P1C (With MinLevelFilter Drop)");
            async_logger.flush();

            std::println("{}\n{}\n{}", r_async, r_filtered_pass, r_filtered_drop);
        }

        // 3. 异步 4 生产者 -> 2 消费者高并发吞吐
        {
            Logger multi_logger(LoggerConfig{.consumer_count = 2});
            multi_logger.append_mod<NullTarget>("null");
            multi_logger.append_mod<lof::MinLevelFilter>("min_lvl", LogLevel::Info);

            constexpr int thread_count = 4;
            constexpr int logs_per_thread = 100000;
            auto start_tp = std::chrono::high_resolution_clock::now();

            {
                std::vector<std::jthread> workers;
                workers.reserve(thread_count);
                for (int t = 0; t < thread_count; ++t) {
                    workers.emplace_back([&, t] {
                        LogFactory lg(multi_logger, "MultiWorker");
                        for (int i = 0; i < logs_per_thread; ++i) {
                            lg << "Worker #" << t << " event: " << i << endlog;
                        }
                    });
                }
            }
            multi_logger.flush();

            auto end_tp = std::chrono::high_resolution_clock::now();
            auto total_time_ms = std::chrono::duration<double, std::milli>(end_tp - start_tp).count();
            int total_logs = thread_count * logs_per_thread;
            double ops = (total_logs / total_time_ms) * 1000.0;

            std::println("-----------------------");
            std::println("Logger Async 4P->2C (With MinLevelFilter)");
            std::println("Total Logs       : {}", total_logs);
            std::println("Total Time       : {:.2f} ms", total_time_ms);
            std::println("Throughput       : {:.2f} logs/sec ({:.2f} ns/log)", ops, (total_time_ms * 1e6) / total_logs);
            std::println("--------------------------------");
        }
    }

    void run_table_benchmarks() {
        std::println("\n=================================================================");
        std::println("                [维度 A-5] alib6.table 排版渲染基准               ");
        std::println("=================================================================");

        std::pmr::unsynchronized_pool_resource pool;

        // 1. 小型表格 (5x4)
        Table small_tbl(TableConfig::unicode_rounded(), &pool);
        for (u32 r = 0; r < 5; ++r) {
            for (u32 c = 0; c < 4; ++c) {
                small_tbl[r][c] = std::format("Cell-{}-{}", r, c);
            }
        }
        auto r_small = Benchmark([&] {
            auto out = small_tbl.str(&pool);
            perf::do_not_optimize(out);
        }).run(2000, 30).name("Table 5x4 Render (pool)");

        // 2. 中型多语言表格 (50x6 含中文与多行)
        Table medium_tbl(TableConfig::unicode_rounded(), &pool);
        for (u32 r = 0; r < 50; ++r) {
            medium_tbl[r][0] = std::format("模块_{}", r);
            medium_tbl[r][1] = "多行数据行1\n多行数据行2";
            medium_tbl[r][2] = "123.456ms";
            medium_tbl[r][3] = "状态正常 ✓";
            medium_tbl[r][4] = "alib6.table";
            medium_tbl[r][5] = std::format("{}", r * 1024);
        }
        auto r_medium = Benchmark([&] {
            auto out = medium_tbl.str(&pool);
            perf::do_not_optimize(out);
        }).run(300, 20).name("Table 50x6 CJK Multiline Render (pool)");

        std::println("{}\n{}", r_small, r_medium);
    }

    void run_algo_benchmarks() {
        std::println("\n=================================================================");
        std::println("          [维度 A-6] alib6.algo 排序复杂度与搜索基准              ");
        std::println("=================================================================");

        benchmark_sort_algo("bubble_sort (冒泡排序)", [](auto& v) { algo::bubble_sort(v); }, 12);
        benchmark_sort_algo("cocktail_sort (鸡尾酒排序)", [](auto& v) { algo::cocktail_sort(v); }, 12);
        benchmark_sort_algo("gnome_sort (地精排序)", [](auto& v) { algo::gnome_sort(v); }, 12);
        benchmark_sort_algo("insertion_sort (插入排序)", [](auto& v) { algo::insertion_sort(v); }, 12);
        benchmark_sort_algo("odd_even_sort (奇偶排序)", [](auto& v) { algo::odd_even_sort(v); }, 12);
        benchmark_sort_algo("selection_sort (选择排序)", [](auto& v) { algo::selection_sort(v); }, 12);

        benchmark_sort_algo("comb_sort (梳排序)", [](auto& v) { algo::comb_sort(v); }, 18);
        benchmark_sort_algo("shell_sort (希尔排序)", [](auto& v) { algo::shell_sort(v); }, 18);
        benchmark_sort_algo("quick_sort<Lomuto>", [](auto& v) { algo::quick_sort<algo::PartitionLomuto>(v.begin(), v.end()); }, 18);
        benchmark_sort_algo("quick_sort<Hoare>", [](auto& v) { algo::quick_sort<algo::PartitionHoare>(v.begin(), v.end()); }, 18);
        benchmark_sort_algo("quick_sort<MedianThree>", [](auto& v) { algo::quick_sort<algo::PartitionMedianThree>(v.begin(), v.end()); }, 18);
        benchmark_sort_algo("std::sort (内省排序)", [](auto& v) { std::sort(v.begin(), v.end()); }, 18);

        // 搜索算法 (全部加 do_not_optimize 防止 DCE)
        {
            std::string long_text(1024 * 1024, 'a');
            long_text[800000] = 'b';
            long_text[800001] = 'c';
            std::string pattern = "abc";

            algo::KmpContext kmp_ctx(pattern);
            auto r_kmp_ctx = Benchmark([&] {
                auto idx = algo::kmp_search(long_text, kmp_ctx);
                perf::do_not_optimize(idx);
            }).run(200, 20).name("KMP Search with Precomputed KmpContext (1MB)");

            auto r_kmp = Benchmark([&] {
                auto idx = algo::kmp_search(long_text, pattern);
                perf::do_not_optimize(idx);
            }).run(200, 20).name("KMP Search On-the-Fly (1MB)");

            auto r_plain = Benchmark([&] {
                auto idx = algo::plain_search(long_text, pattern);
                perf::do_not_optimize(idx);
            }).run(200, 20).name("Plain Search (1MB)");

            std::string adv_text(100000, 'a');
            std::string adv_pat(200, 'a');
            adv_pat.push_back('b');

            algo::KmpContext adv_ctx(adv_pat);
            auto r_kmp_adv = Benchmark([&] {
                auto idx = algo::kmp_search(adv_text, adv_ctx);
                perf::do_not_optimize(idx);
            }).run(500, 20).name("KMP Search with KmpContext (Adversarial 100k)");

            auto r_plain_adv = Benchmark([&] {
                auto idx = algo::plain_search(adv_text, adv_pat);
                perf::do_not_optimize(idx);
            }).run(500, 20).name("Plain Search (Adversarial 100k)");

            std::println("{}\n{}\n{}\n{}\n{}", r_kmp_ctx, r_kmp, r_plain, r_kmp_adv, r_plain_adv);
        }
    }

    void run_pmr_benchmarks() {
        std::println("\n=================================================================");
        std::println("            [维度 B] PMR 内存分配器横向对比与分配画像              ");
        std::println("=================================================================");

        std::string sample_json = R"({
            "service":"cluster-alpha","version":6,"enabled":true,
            "nodes":["n1","n2","n3","n4","n5","n6","n7","n8"],
            "limits":{"cpu":4.5,"mem_mb":8192,"tags":{"env":"prod","zone":"cn-east"}}
        })";

        auto bench_with_resource = [&](std::string_view label, auto&& run_fn) {
            auto r = Benchmark([&] {
                run_fn();
            }).run(1000, 30).name(label);
            std::println("{}", r);
        };

        // 统计单次迭代的分配次数与字节数
        {
            BenchCountingResource counter(std::pmr::new_delete_resource());
            {
                AData doc(&counter);
                doc.load_from_memory(sample_json, data::JSON{});
                auto s = doc.str(data::JSON{});
                perf::do_not_optimize(s);
            }
            std::println("[PMR 画像] AData JSON Parse+Dump 单次迭代: alloc_count={}, alloc_bytes={} B",
                counter.alloc_count, counter.alloc_bytes);
        }

        bench_with_resource("AData JSON Parse+Dump [new_delete_resource]", [&] {
            AData doc(std::pmr::new_delete_resource());
            doc.load_from_memory(sample_json, data::JSON{});
            auto s = doc.str(data::JSON{});
            perf::do_not_optimize(s);
        });

        bench_with_resource("AData JSON Parse+Dump [unsynchronized_pool]", [&] {
            std::pmr::unsynchronized_pool_resource pool;
            AData doc(&pool);
            doc.load_from_memory(sample_json, data::JSON{});
            auto s = doc.str(data::JSON{});
            perf::do_not_optimize(s);
        });

        bench_with_resource("AData JSON Parse+Dump [monotonic_buffer 64KB]", [&] {
            std::array<std::byte, 65536> stack_buf;
            std::pmr::monotonic_buffer_resource mono(stack_buf.data(), stack_buf.size(), std::pmr::null_memory_resource());
            AData doc(&mono);
            doc.load_from_memory(sample_json, data::JSON{});
            auto s = doc.str(data::JSON{});
            perf::do_not_optimize(s);
        });

        // Table 渲染 PMR 画像
        {
            std::pmr::unsynchronized_pool_resource setup_pool;
            Table tbl(TableConfig::unicode_rounded(), &setup_pool);
            for (u32 r = 0; r < 10; ++r)
                for (u32 c = 0; c < 4; ++c)
                    tbl[r][c] = std::format("Row{}_Col{}", r, c);

            BenchCountingResource counter(std::pmr::new_delete_resource());
            auto out = tbl.str(&counter);
            perf::do_not_optimize(out);
            std::println("[PMR 画像] Table 10x4 Render 单次迭代: alloc_count={}, alloc_bytes={} B",
                counter.alloc_count, counter.alloc_bytes);
        }
    }

    void run_request_benchmarks() {
        std::println("\n=================================================================");
        std::println("             [维度 A-7] alib6.request 批量调度性能基准             ");
        std::println("=================================================================");

        struct BenchCtx {
            std::size_t sum{0};
            std::size_t logs{0};
        };
        struct BenchAdd {
            std::size_t val;
            void handle_request(BenchCtx& ctx) const { ctx.sum += val; }
        };
        struct BenchLog {
            std::string_view tag;
            void handle_request(BenchCtx& ctx) const {
                if (!tag.empty()) ++ctx.logs;
            }
        };

        // 1. 64 请求批量 push + process_batch 吞吐
        {
            std::pmr::unsynchronized_pool_resource pool;
            RequestManager<BenchCtx, BenchAdd, BenchLog> mgr(&pool);
            BenchCtx ctx;

            auto r_batch = Benchmark([&] {
                for (int i = 0; i < 48; ++i) mgr.push_request<BenchAdd>(static_cast<std::size_t>(i));
                for (int i = 0; i < 16; ++i) mgr.push_request<BenchLog>("tick");
                while (mgr.process_batch(ctx) > 0) {}
                perf::do_not_optimize(ctx.sum);
            }).run(1000, 30).name("RequestManager 64-msg Push+process_batch (pool)");
            std::println("{}", r_batch);

            BenchCountingResource counter(std::pmr::new_delete_resource());
            RequestManager<BenchCtx, BenchAdd, BenchLog> mgr_pmr(&counter);
            for (int i = 0; i < 64; ++i) mgr_pmr.push_request<BenchAdd>(1);
            while (mgr_pmr.process_batch(ctx) > 0) {}
            std::println("[PMR 画像] RequestManager 64 条请求首发批处理: alloc_count={}, alloc_bytes={} B",
                counter.alloc_count, counter.alloc_bytes);
        }

        // 2. Concurrent 2P -> 1C handle_request + stop()
        {
            std::pmr::synchronized_pool_resource pool;
            RequestManager<BenchCtx, BenchAdd, BenchLog> mgr(&pool);
            BenchCtx ctx;
            constexpr int reqs_per_thread = 50000;

            auto start_tp = std::chrono::high_resolution_clock::now();
            std::jthread consumer([&] {
                mgr.handle_request(ctx);
            });
            {
                std::vector<std::jthread> producers;
                producers.reserve(2);
                for (int t = 0; t < 2; ++t) {
                    producers.emplace_back([&] {
                        for (int i = 1; i <= reqs_per_thread; ++i) {
                            mgr.push_request<BenchAdd>(static_cast<std::size_t>(i));
                        }
                    });
                }
            }
            mgr.stop();
            consumer.join();
            auto end_tp = std::chrono::high_resolution_clock::now();

            double ms = std::chrono::duration<double, std::milli>(end_tp - start_tp).count();
            int total = 2 * reqs_per_thread;
            double ops = (total / ms) * 1000.0;
            std::println("-----------------------");
            std::println("RequestManager Concurrent 2P->1C handle_request");
            std::println("Total Requests   : {} (sum={})", total, ctx.sum);
            std::println("Total Time       : {:.2f} ms", ms);
            std::println("Throughput       : {:.2f} reqs/sec ({:.2f} ns/req)", ops, (ms * 1e6) / total);
            std::println("--------------------------------");
        }
    }

} // namespace

int main(int argc, char** argv) {
    std::string_view section = "all";
    if (argc >= 3 && std::string_view(argv[1]) == "--section") {
        section = argv[2];
    } else if (argc >= 2) {
        section = argv[1];
    }

    std::println("=================================================================");
    std::println("       alib6 多维度性能基准测试与复杂度评测 (section: {})        ", section);
    std::println("=================================================================");

    auto should_run = [&](std::string_view s) {
        return section == "all" || section == s;
    };

    if (should_run("core")) run_core_benchmarks();
    if (should_run("data")) run_data_benchmarks();
    if (should_run("ecs")) run_ecs_benchmarks();
    if (should_run("log")) run_log_benchmarks();
    if (should_run("table")) run_table_benchmarks();
    if (should_run("pmr")) run_pmr_benchmarks();
    if (should_run("algo")) run_algo_benchmarks();
    if (should_run("request")) run_request_benchmarks();

    std::println("\n=== Benchmarks Completed Successfully! ===");
    return 0;
}
