#include <alib5/aalgorithm.h>
#include <alib5/aclock.h>
#include <alib5/adata.h>
#include <alib5/aecs.h>
#include <alib5/alogger.h>
#include <alib5/aperf.h>
#include <alib5/aref.h>
#include <alib5/arequest.h>
#include <alib5/astorage.h>
#include <alib5/atable.h>
#include <alib5/atranslator.h>
#include <alib5/autil.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory_resource>
#include <print>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace alib5;

namespace {

    struct BenchCountingResource : std::pmr::memory_resource {
        std::pmr::memory_resource* upstream;
        std::size_t alloc_count{0};
        std::size_t alloc_bytes{0};

        explicit BenchCountingResource(std::pmr::memory_resource* up = std::pmr::get_default_resource())
            : upstream(up) {}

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

        table::Table tbl(table::TableConfig::unicode_box());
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
        std::println("                 [维度 A-1] alib5 core 基础组件基准               ");
        std::println("=================================================================");

        std::pmr::unsynchronized_pool_resource pool;

        // 1. ext::to_string vs std::to_string
        {
            double val_d = 1234567890.12345;
            int64_t val_i = 9876543210LL;
            auto r_ext_d = bench("ext::to_string(double, pool)", 10000, 100, [&] {
                auto s = ext::to_string(val_d, &pool);
                perf::do_not_optimize(s);
            });
            auto r_std_d = bench("std::to_string(double)", 10000, 100, [&] {
                auto s = std::to_string(val_d);
                perf::do_not_optimize(s);
            });
            auto r_ext_i = bench("ext::to_string(i64, pool)", 10000, 100, [&] {
                auto s = ext::to_string(val_i, &pool);
                perf::do_not_optimize(s);
            });
            auto r_std_i = bench("std::to_string(i64)", 10000, 100, [&] {
                auto s = std::to_string(val_i);
                perf::do_not_optimize(s);
            });
            std::println("{}\n{}\n{}\n{}", r_ext_d, r_std_d, r_ext_i, r_std_i);
        }

        // 2. str::split / str::unescape
        {
            std::string_view csv = "alpha,beta,gamma,delta,epsilon,zeta,eta,theta";
            std::string_view raw = "Hello\\nWorld\\t\\\"Quote\\\"\\\\Path/To/File";
            auto r_split = bench("str::split(8 tokens, pool)", 10000, 50, [&] {
                auto parts = str::split(csv, ',', &pool);
                perf::do_not_optimize(parts.size());
            });
            auto r_unescape = bench("str::unescape(pool)", 10000, 50, [&] {
                auto out = str::unescape(raw, &pool);
                perf::do_not_optimize(out);
            });
            std::println("{}\n{}", r_split, r_unescape);
        }

        // 3. MonoBitSet & FreelistLinearStorage
        {
            storage::MonoBitSet bs(4096, &pool);
            for (std::size_t i = 0; i < 4096; i += 3) bs.set(i);

            auto r_find1 = bench("MonoBitSet::for_each_1 (4096 bits, 1/3 dense)", 5000, 50, [&] {
                std::size_t cnt = 0;
                bs.for_each_1([&](std::size_t idx) {
                    cnt += idx;
                }, 4096);
                perf::do_not_optimize(cnt);
            });

            storage::FreelistLinearStorage<int> fl(1024, &pool, &pool);
            for (int i = 0; i < 1000; ++i) fl.next(i);
            auto r_fl = bench("FreelistLinearStorage::for_each (1000 ints)", 5000, 50, [&] {
                int64_t sum = 0;
                fl.for_each([&](int& v) { sum += v; });
                perf::do_not_optimize(sum);
            });

            std::println("{}\n{}", r_find1, r_fl);
        }

        // 4. RefWrapper vs Raw vector access
        {
            std::vector<int> vec(100, 42);
            auto r = alib5::ref(vec, 50);
            int& raw_ref = vec[50];
            auto r_ref = bench("RefWrapper<vector<int>> increment", 100000, 50, [&] {
                *r += 1;
                perf::do_not_optimize(*r);
            });
            auto r_raw = bench("Raw int& increment", 100000, 50, [&] {
                raw_ref += 1;
                perf::do_not_optimize(raw_ref);
            });
            std::println("{}\n{}", r_ref, r_raw);
        }
    }

    void run_data_benchmarks() {
        std::println("\n=================================================================");
        std::println("                 [维度 A-2] alib5 data 数据处理基准               ");
        std::println("=================================================================");

        std::pmr::unsynchronized_pool_resource pool;

        // 1. AData 路径访问与 jump_ptr
        {
            AData doc(&pool);
            doc["service"] = "AuthCluster";
            doc["metrics"]["limits"]["cpu"] = 4.0;
            doc["nodes"][0] = 100;

            auto r_single = bench("AData Single-Level Access", 10000, 100, [&] {
                auto sv = doc["service"].value().transform<std::string_view>();
                perf::do_not_optimize(sv);
            });

            auto r_multi = bench("AData 3-Level Nested Access", 10000, 100, [&] {
                auto d = doc["metrics"]["limits"]["cpu"].value().transform<double>();
                perf::do_not_optimize(d);
            });

            auto r_jump = bench("AData jump_ptr(\"/metrics/limits/cpu\")", 5000, 50, [&] {
                auto* ptr = doc.jump_ptr("/metrics/limits/cpu");
                perf::do_not_optimize(ptr);
            });

            std::println("{}\n{}\n{}", r_single, r_multi, r_jump);
        }

        // 2. JSON / TOML / Flat 解析与转储
        {
            std::string json_str = R"({"name":"alib5","port":8080,"active":true,"workers":["w1","w2","w3"],"sub":{"key":42,"ratio":3.14}})";
            std::string toml_str = "name = \"alib5\"\nport = 8080\nactive = true\nworkers = [\"w1\", \"w2\", \"w3\"]\n[sub]\nkey = 42\nratio = 3.14\n";
            AData parsed(&pool);

            auto r_json_parse = bench("AData JSON Parse (pool)", 5000, 50, [&] {
                parsed.load_from_memory(json_str, data::JSON{});
                perf::do_not_optimize(parsed.get_type());
            });

            auto r_json_dump = bench("AData JSON Dump (pool)", 5000, 50, [&] {
                auto out = parsed.str(data::JSON{});
                perf::do_not_optimize(out);
            });

            auto r_toml_parse = bench("AData TOML Parse (pool)", 2000, 30, [&] {
                parsed.load_from_memory(toml_str, data::TOML{});
                perf::do_not_optimize(parsed.get_type());
            });

            auto r_toml_dump = bench("AData TOML Dump (pool)", 2000, 30, [&] {
                auto out = parsed.str(data::TOML{});
                perf::do_not_optimize(out);
            });

            auto r_flat_dump = bench("AData Flat Dump (pool)", 5000, 50, [&] {
                auto out = parsed.str(data::Flat{});
                perf::do_not_optimize(out);
            });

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

            auto r_tr_raw = bench("Translator::get_key_value(\"/server/ready\")", 10000, 50, [&] {
                auto sv = tr.get_key_value("/server/ready");
                perf::do_not_optimize(sv);
            });

            auto r_tr_flat_jp = bench("FlattenTranslator(JsonP)::get_key_value", 50000, 50, [&] {
                auto sv = flat_jsonp->get_key_value("/server/ready");
                perf::do_not_optimize(sv);
            });

            auto r_tr_flat_dt = bench("FlattenTranslator(Dots)::get_key_value", 50000, 50, [&] {
                auto sv = flat_dots->get_key_value("server.ready");
                perf::do_not_optimize(sv);
            });

            std::println("{}\n{}\n{}", r_tr_raw, r_tr_flat_jp, r_tr_flat_dt);
        }
    }

    void run_ecs_benchmarks() {
        std::println("\n=================================================================");
        std::println("                  [维度 A-3] alib5 ecs 多场景基准                 ");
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
            auto r_dense = bench("ECS 10k Dense 2-Component View::for_each", 500, 40, [&] {
                auto v = em.view<Pos, Vel>();
                v.for_each([](ecs::Entity, Pos& p, Vel& vel) {
                    p.x += vel.vx;
                    p.y += vel.vy;
                });
                perf::do_not_optimize(em.entity_count());
            });
            std::println("{}", r_dense);
        }

        // 2. 50k Pos + 1k Vel 非对称稀疏 View
        {
            ecs::EntityManager em(50000, 50000, &pool);
            for (int i = 0; i < 50000; ++i) {
                auto e = em.create_entity();
                em.add_component<Pos>(e, Pos{});
                if (i % 50 == 0) {
                    em.add_component<Vel>(e, Vel{});
                }
            }
            auto r_sparse_for_each = bench("ECS 50k Pos + 1k Vel Sparse View::for_each", 1000, 40, [&] {
                auto v = em.view<Pos, Vel>();
                v.for_each([](ecs::Entity, Pos& p, Vel& vel) {
                    p.x += vel.vx;
                    p.y += vel.vy;
                });
                perf::do_not_optimize(em.entity_count());
            });

            auto r_sparse_range = bench("ECS 50k Pos + 1k Vel View range-for (begin/end)", 500, 30, [&] {
                auto v = em.view<Pos, Vel>();
                float sum = 0.0f;
                for (auto [e, p, vel] : v) {
                    p.x += vel.vx;
                    sum += p.x;
                }
                perf::do_not_optimize(sum);
            });

            std::println("{}\n{}", r_sparse_for_each, r_sparse_range);
        }
    }

    void run_log_benchmarks() {
        std::println("\n=================================================================");
        std::println("                 [维度 A-4] alib5 log 吞吐量基准                  ");
        std::println("=================================================================");

        struct NullTarget : public LogTarget {
            void write(LogMsg&) override {}
        };

        // 1. 同步直写模式
        {
            LoggerConfig cfg;
            cfg.consumer_count = 0;
            Logger sync_logger(cfg);
            sync_logger.append_mod<NullTarget>("null");
            LogFactory lg_sync(sync_logger, "SyncWorker");

            auto r_sync = bench("Logger Sync Direct (2 args)", 5000, 50, [&] {
                lg_sync << "Worker " << 100 << " status: " << true << endlog;
            });
            std::println("{}", r_sync);
        }

        // 2. 异步单消费者 + Filter 快照开销测试
        {
            LoggerConfig cfg;
            cfg.consumer_count = 1;
            Logger async_logger(cfg);
            async_logger.append_mod<NullTarget>("null");
            LogFactory lg_async(async_logger, "AsyncWorker");

            auto r_async = bench("Logger Async 1P1C (No Filter)", 5000, 50, [&] {
                lg_async << "Worker " << 100 << " status: " << true << endlog;
            });
            async_logger.flush();

            async_logger.append_mod<lof::CustomLevelBlocker>("min_lvl", [](int lv) {
                return lv >= static_cast<int>(Severity::Info);
            });
            auto r_filtered_pass = bench("Logger Async 1P1C (With CustomLevelBlocker Pass)", 5000, 50, [&] {
                lg_async(Severity::Info) << "Worker " << 100 << " status: " << true << endlog;
            });
            auto r_filtered_drop = bench("Logger Async 1P1C (With CustomLevelBlocker Drop)", 10000, 50, [&] {
                lg_async(Severity::Debug) << "Dropped " << 100 << endlog;
            });
            async_logger.flush();

            std::println("{}\n{}\n{}", r_async, r_filtered_pass, r_filtered_drop);
        }

        // 3. 异步 4 生产者 -> 2 消费者高并发吞吐
        {
            LoggerConfig cfg;
            cfg.consumer_count = 2;
            Logger multi_logger(cfg);
            multi_logger.append_mod<NullTarget>("null");
            multi_logger.append_mod<lof::CustomLevelBlocker>("min_lvl", [](int lv) {
                return lv >= static_cast<int>(Severity::Info);
            });

            constexpr int thread_count = 4;
            constexpr int logs_per_thread = 100000;
            auto start_tp = std::chrono::high_resolution_clock::now();

            {
                std::vector<std::jthread> workers;
                workers.reserve(thread_count);
                for (int t = 0; t < thread_count; ++t) {
                    workers.emplace_back([&, t] {
                        LogFactory lg(multi_logger, "MultiWorker", static_cast<int>(Severity::Info));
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
            std::println("Logger Async 4P->2C (With CustomLevelBlocker)");
            std::println("Total Logs       : {}", total_logs);
            std::println("Total Time       : {:.2f} ms", total_time_ms);
            std::println("Throughput       : {:.2f} logs/sec ({:.2f} ns/log)", ops, (total_time_ms * 1e6) / total_logs);
            std::println("--------------------------------");
        }
    }

    void run_table_benchmarks() {
        std::println("\n=================================================================");
        std::println("                [维度 A-5] alib5 table 排版渲染基准               ");
        std::println("=================================================================");

        std::pmr::unsynchronized_pool_resource pool;

        table::Table small_tbl(table::TableConfig::unicode_rounded(), &pool);
        for (uint32_t r = 0; r < 5; ++r) {
            for (uint32_t c = 0; c < 4; ++c) {
                small_tbl[r][c] = std::format("Cell-{}-{}", r, c);
            }
        }
        auto r_small = bench("Table 5x4 Render (pool)", 2000, 30, [&] {
            auto out = small_tbl.str(&pool);
            perf::do_not_optimize(out);
        });

        table::Table medium_tbl(table::TableConfig::unicode_rounded(), &pool);
        for (uint32_t r = 0; r < 50; ++r) {
            medium_tbl[r][0] = std::format("模块_{}", r);
            medium_tbl[r][1] = "多行数据行1\n多行数据行2";
            medium_tbl[r][2] = "123.456ms";
            medium_tbl[r][3] = "状态正常 ✓";
            medium_tbl[r][4] = "alib5.table";
            medium_tbl[r][5] = std::format("{}", r * 1024);
        }
        auto r_medium = bench("Table 50x6 CJK Multiline Render (pool)", 300, 20, [&] {
            auto out = medium_tbl.str(&pool);
            perf::do_not_optimize(out);
        });

        std::println("{}\n{}", r_small, r_medium);
    }

    void run_algo_benchmarks() {
        std::println("\n=================================================================");
        std::println("          [维度 A-6] alib5 algorithm 排序与搜索基准               ");
        std::println("=================================================================");

        namespace s = alib5::algo::sort;
        namespace se = alib5::algo::search;

        benchmark_sort_algo("bubble (冒泡排序)", [](auto& v) { s::bubble(v.begin(), v.end(), std::less<>{}); }, 12);
        benchmark_sort_algo("cocktail (鸡尾酒排序)", [](auto& v) { s::cocktail(v.begin(), v.end(), std::less<>{}); }, 12);
        benchmark_sort_algo("gnome (地精排序)", [](auto& v) { s::gnome(v.begin(), v.end(), std::less<>{}); }, 12);
        benchmark_sort_algo("insertion (插入排序)", [](auto& v) { s::insertion(v.begin(), v.end(), std::less<>{}); }, 12);
        benchmark_sort_algo("odd_even (奇偶排序)", [](auto& v) { s::odd_even(v.begin(), v.end(), std::less<>{}); }, 12);
        benchmark_sort_algo("selection (选择排序)", [](auto& v) { s::selection(v.begin(), v.end(), std::less<>{}); }, 12);

        benchmark_sort_algo("comb (梳排序)", [](auto& v) { s::comb(v.begin(), v.end(), std::less<>{}); }, 18);
        benchmark_sort_algo("shell (希尔排序)", [](auto& v) { s::shell(v.begin(), v.end(), std::less<>{}); }, 18);
        benchmark_sort_algo("quick<Lomuto>", [](auto& v) { s::quick<s::PartitionLomuto>(v.begin(), v.end(), std::less<>{}); }, 18);
        benchmark_sort_algo("quick<Hoare>", [](auto& v) { s::quick<s::PartitionHoare>(v.begin(), v.end(), std::less<>{}); }, 18);
        benchmark_sort_algo("quick<MedianThree>", [](auto& v) { s::quick<s::PartitionMedianThree>(v.begin(), v.end(), std::less<>{}); }, 18);
        benchmark_sort_algo("std::sort (内省排序)", [](auto& v) { std::sort(v.begin(), v.end()); }, 18);

        // 搜索算法
        {
            std::string long_text(1024 * 1024, 'a');
            long_text[800000] = 'b';
            long_text[800001] = 'c';
            std::string pattern = "abc";

            se::KmpContext<std::string::const_iterator> kmp_ctx(pattern.begin(), pattern.end());
            auto r_kmp_ctx = bench("KMP Search with Precomputed KmpContext (1MB)", 200, 20, [&] {
                auto it = se::kmp(long_text.begin(), long_text.end(), kmp_ctx);
                perf::do_not_optimize(it);
            });

            auto r_kmp = bench("KMP Search On-the-Fly (1MB)", 200, 20, [&] {
                auto it = se::kmp(long_text.begin(), long_text.end(), pattern.begin(), pattern.end());
                perf::do_not_optimize(it);
            });

            auto r_plain = bench("Plain Search (1MB)", 200, 20, [&] {
                auto it = se::plain_pattern(long_text.begin(), long_text.end(), pattern.begin(), pattern.end());
                perf::do_not_optimize(it);
            });

            std::string adv_text(100000, 'a');
            std::string adv_pat(200, 'a');
            adv_pat.push_back('b');

            se::KmpContext<std::string::const_iterator> adv_ctx(adv_pat.begin(), adv_pat.end());
            auto r_kmp_adv = bench("KMP Search with KmpContext (Adversarial 100k)", 500, 20, [&] {
                auto it = se::kmp(adv_text.begin(), adv_text.end(), adv_ctx);
                perf::do_not_optimize(it);
            });

            auto r_plain_adv = bench("Plain Search (Adversarial 100k)", 500, 20, [&] {
                auto it = se::plain_pattern(adv_text.begin(), adv_text.end(), adv_pat.begin(), adv_pat.end());
                perf::do_not_optimize(it);
            });

            std::println("{}\n{}\n{}\n{}\n{}", r_kmp_ctx, r_kmp, r_plain, r_kmp_adv, r_plain_adv);
        }
    }

    void run_pmr_benchmarks() {
        std::println("\n=================================================================");
        std::println("            [维度 B] PMR 内存分配器横向对比与分配画像              ");
        std::println("=================================================================");

        std::string sample_json = R"({
            "service":"cluster-alpha","version":5,"enabled":true,
            "nodes":["n1","n2","n3","n4","n5","n6","n7","n8"],
            "limits":{"cpu":4.5,"mem_mb":8192,"tags":{"env":"prod","zone":"cn-east"}}
        })";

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

        auto r_new = bench("AData JSON Parse+Dump [new_delete_resource]", 1000, 30, [&] {
            AData doc(std::pmr::new_delete_resource());
            doc.load_from_memory(sample_json, data::JSON{});
            auto s = doc.str(data::JSON{});
            perf::do_not_optimize(s);
        });

        auto r_pool = bench("AData JSON Parse+Dump [unsynchronized_pool]", 1000, 30, [&] {
            std::pmr::unsynchronized_pool_resource pool;
            AData doc(&pool);
            doc.load_from_memory(sample_json, data::JSON{});
            auto s = doc.str(data::JSON{});
            perf::do_not_optimize(s);
        });

        auto r_mono = bench("AData JSON Parse+Dump [monotonic_buffer 64KB]", 1000, 30, [&] {
            std::array<std::byte, 65536> stack_buf;
            std::pmr::monotonic_buffer_resource mono(stack_buf.data(), stack_buf.size(), std::pmr::null_memory_resource());
            AData doc(&mono);
            doc.load_from_memory(sample_json, data::JSON{});
            auto s = doc.str(data::JSON{});
            perf::do_not_optimize(s);
        });

        std::println("{}\n{}\n{}", r_new, r_pool, r_mono);

        {
            std::pmr::unsynchronized_pool_resource setup_pool;
            table::Table tbl(table::TableConfig::unicode_rounded(), &setup_pool);
            for (uint32_t r = 0; r < 10; ++r)
                for (uint32_t c = 0; c < 4; ++c)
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
        std::println("             [维度 A-7] alib5 RequestManager 调度基准             ");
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

        {
            std::pmr::unsynchronized_pool_resource pool;
            RequestManager<BenchCtx, BenchAdd, BenchLog> mgr(&pool);
            BenchCtx ctx;

            auto r_batch = bench("RequestManager 64-msg Push+Drain (pool)", 1000, 30, [&] {
                mgr.stop_requested.store(false, std::memory_order_relaxed);
                for (int i = 0; i < 48; ++i) mgr.push_request<BenchAdd>(static_cast<std::size_t>(i));
                for (int i = 0; i < 16; ++i) mgr.push_request<BenchLog>("tick");
                mgr.handle_request(ctx, [](RequestManager<BenchCtx, BenchAdd, BenchLog>* m) { m->stop(); });
                perf::do_not_optimize(ctx.sum);
            });
            std::println("{}", r_batch);

            BenchCountingResource counter(std::pmr::new_delete_resource());
            RequestManager<BenchCtx, BenchAdd, BenchLog> mgr_pmr(&counter);
            for (int i = 0; i < 64; ++i) mgr_pmr.push_request<BenchAdd>(1);
            mgr_pmr.handle_request(ctx, [](RequestManager<BenchCtx, BenchAdd, BenchLog>* m) { m->stop(); });
            std::println("[PMR 画像] RequestManager 64 条请求首发批处理: alloc_count={}, alloc_bytes={} B",
                counter.alloc_count, counter.alloc_bytes);
        }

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
    std::println("       alib5 多维度性能基准测试与复杂度评测 (section: {})        ", section);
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
