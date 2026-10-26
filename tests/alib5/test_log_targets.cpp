/**
 * @file test_log_targets.cpp
 * @brief alib5 日志输出目标回归测试 (ALib5)
 *
 * 覆盖从 alib6 回移时已核实的缺陷：
 *  - 缺陷 4：日志文件以 `"w"` 打开会截断已有内容（alib6 用 `"a"`）；
 *    `File::write` / `File::flush` 未判空指针。
 *  - 缺陷 5：`RotateFile::try_open` 失败也自增 rotate_index（alib6 仅成功时自增）。
 */
#include <gtest/gtest.h>
#include <alib5/alogger.h>
#include <alib5/log/targets.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

    using alib5::lot::File;
    using alib5::lot::RotateFile;
    using alib5::lot::RotateFileConfig;

    /// 测试用临时目录（每个用例独立子目录，避免并行/重复运行互相污染）。
    std::filesystem::path make_tmp_dir(std::string_view name) {
        auto base = std::filesystem::temp_directory_path() / "alib5_gtest5_log";
        std::filesystem::create_directories(base);
        auto dir = base / std::string(name);
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        return dir;
    }

    std::string read_all(const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    /// 构造一条最小可用的 LogMsg（关闭附加信息，gen_composed 直接返回 body + '\n'）。
    alib5::LogMsg make_msg(std::string_view body) {
        alib5::LogMsgConfig cfg;
        cfg.disable_extra_information = true;
        alib5::LogMsg msg(
            std::pmr::polymorphic_allocator<char>(),
            std::pmr::polymorphic_allocator<alib5::LogCustomTag>(),
            cfg
        );
        msg.body.assign(body);
        return msg;
    }

} // namespace

// ==================== 缺陷 4：File 打开模式必须是 append ====================

TEST(LogTargetsPort, FileOpenAppendsInsteadOfTruncating) {
    auto dir = make_tmp_dir("file_append");
    auto path = dir / "out.log";

    // 预先写入既有内容
    {
        std::FILE* pre = std::fopen(path.string().c_str(), "w");
        ASSERT_NE(pre, nullptr);
        std::fputs("PRE-EXISTING-LINE\n", pre);
        std::fclose(pre);
    }

    // alib6 parity: File 以 "a" 打开，绝不能清掉已有内容。
    File target(path.string());
    auto msg = make_msg("NEW-LINE\n");
    target.write(msg);
    target.flush();
    target.close();

    const auto content = read_all(path);
    EXPECT_NE(content.find("PRE-EXISTING-LINE"), std::string::npos);
    EXPECT_NE(content.find("NEW-LINE"), std::string::npos);
}

TEST(LogTargetsPort, FileReopenKeepsEarlierContent) {
    auto dir = make_tmp_dir("file_reopen");
    auto path = dir / "out.log";

    {
        File target(path.string());
        auto m1 = make_msg("FIRST\n");
        target.write(m1);
        target.close();
    }
    {
        // 重新打开同一路径：旧实现用 "w" 会把 FIRST 冲掉。
        File target(path.string());
        auto m2 = make_msg("SECOND\n");
        target.write(m2);
        target.close();
    }

    const auto content = read_all(path);
    EXPECT_NE(content.find("FIRST"), std::string::npos);
    EXPECT_NE(content.find("SECOND"), std::string::npos);
}

TEST(LogTargetsPort, FileWriteAndFlushAreNullSafe) {
    // File(FILE*) 允许传入空指针（例如外部流尚未就绪）；
    // write/flush 必须安全早退，不能解引用空指针。
    File target(static_cast<std::FILE*>(nullptr));
    auto dropped = make_msg("dropped\n");
    EXPECT_NO_THROW(target.write(dropped));
    EXPECT_NO_THROW(target.flush());
    EXPECT_NO_THROW(target.close());
    SUCCEED();
}

// ==================== 缺陷 5：try_open 失败不得自增 rotate_index ====================

TEST(LogTargetsPort, RotateFileFailedOpenDoesNotAdvanceIndex) {
    auto dir = make_tmp_dir("rotate_fail");
    // 指向一个不存在的目录，保证 fopen 必然失败。
    auto bad_fmt = (dir / "missing_subdir" / "rot{1}.log").string();

    std::string captured_path;
    int callback_count = 0;
    RotateFileConfig cfg(
        bad_fmt,
        0,   // 不按大小轮转
        -1,  // 不按时间轮转
        [&](std::string_view p, RotateFile&) {
            captured_path = std::string(p);
            ++callback_count;
        }
    );

    RotateFile target(cfg);
    EXPECT_EQ(callback_count, 1);
    // 关键回归点：打开失败时 rotate_index 必须保持 0，
    // 否则后续重试会跳到 rot1.log，与磁盘上的文件永久错位。
    EXPECT_NE(captured_path.find("rot0.log"), std::string::npos);
    EXPECT_EQ(captured_path.find("rot1.log"), std::string::npos);

    // 写入必须安全降级（f 为空时什么都不做），且不能崩溃。
    auto dropped = make_msg("dropped\n");
    EXPECT_NO_THROW(target.write(dropped));
    EXPECT_NO_THROW(target.flush());
}

TEST(LogTargetsPort, RotateFileSuccessfulOpenAdvancesIndexAndAppends) {
    auto dir = make_tmp_dir("rotate_ok");
    auto fmt = (dir / "rot{1}.log").string();

    RotateFileConfig cfg(fmt, 0, -1, nullptr);
    RotateFile target(cfg);

    // 第一次成功打开 -> rotate_index 变为 1，文件名为 rot0.log
    auto hello = make_msg("HELLO\n");
    auto first = target.get_current_filepath();
    EXPECT_NE(first.find("rot0.log"), std::string::npos);
    target.write(hello);
    target.flush();

    // 手动关掉再开一次：应当轮转到 rot1.log，且 rot0.log 的内容不被清空。
    target.close();
    target.try_open();
    auto world = make_msg("WORLD\n");
    auto second = target.get_current_filepath();
    EXPECT_NE(second.find("rot1.log"), std::string::npos);
    target.write(world);
    target.flush();
    target.close();

    const auto first_content = read_all(dir / "rot0.log");
    EXPECT_NE(first_content.find("HELLO"), std::string::npos);

    const auto second_content = read_all(dir / "rot1.log");
    EXPECT_NE(second_content.find("WORLD"), std::string::npos);
    // "a" 模式下轮转文件也不会把上一轮的内容写进来
    EXPECT_EQ(second_content.find("HELLO"), std::string::npos);
}

// ==================== 经 Logger 全链路的 File 目标 ====================

TEST(LogTargetsPort, FileTargetThroughLoggerKeepsContent) {
    auto dir = make_tmp_dir("logger_file");
    auto path = dir / "logger.log";

    {
        std::FILE* pre = std::fopen(path.string().c_str(), "w");
        ASSERT_NE(pre, nullptr);
        std::fputs("SEED\n", pre);
        std::fclose(pre);
    }

    {
        alib5::Logger lg;
        lg.append_mod<File>("file_out", path.string());
        alib5::LogFactory lf(lg, "targets_test");
        lf << "pipeline-line" << alib5::endlog;
        lg.flush();
    }

    const auto content = read_all(path);
    EXPECT_NE(content.find("SEED"), std::string::npos);
    EXPECT_NE(content.find("pipeline-line"), std::string::npos);
}
