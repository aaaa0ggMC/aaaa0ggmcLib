#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/aalgorithm.h>
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

namespace {
    using alib5::algo::sort::bubble;
    using alib5::algo::sort::cocktail;
    using alib5::algo::sort::comb;
    using alib5::algo::sort::gnome;
    using alib5::algo::sort::insertion;
    using alib5::algo::sort::odd_even;
    using alib5::algo::sort::selection;
    using alib5::algo::sort::shell;
    using alib5::algo::sort::quick;
    using alib5::algo::sort::PartitionLomuto;
    using alib5::algo::sort::PartitionHoare;
    using alib5::algo::sort::PartitionMedianThree;
} // namespace

TEST(AlgoTest, SortingAlgorithmsAscendingAndDescending) {
    const std::vector<int> original = {64, 34, 25, 12, 22, 11, 90, -5, 0, 42};
    std::vector<int> expected_asc = original;
    std::sort(expected_asc.begin(), expected_asc.end());
    std::vector<int> expected_desc = original;
    std::sort(expected_desc.begin(), expected_desc.end(), std::greater<>{});

    auto check_sort = [&](auto sort_fn) {
        auto v = original;
        sort_fn(v.begin(), v.end(), std::less<>{}, false);
        EXPECT_EQ(v, expected_asc);

        auto v_rev = original;
        sort_fn(v_rev.begin(), v_rev.end(), std::less<>{}, true);
        EXPECT_EQ(v_rev, expected_desc);
    };

    check_sort([](auto b, auto e, auto cmp, bool rev) { bubble(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { cocktail(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { comb(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { gnome(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { insertion(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { odd_even(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { selection(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { shell(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { quick<PartitionMedianThree>(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { quick<PartitionLomuto>(b, e, cmp, rev); });
    check_sort([](auto b, auto e, auto cmp, bool rev) { quick<PartitionHoare>(b, e, cmp, rev); });
}

TEST(AlgoTest, SortingEdgeCasesEmptySingleTwoElements) {
    auto check_edges = [&](auto sort_fn) {
        std::vector<int> empty;
        sort_fn(empty.begin(), empty.end(), std::less<>{}, false);
        EXPECT_TRUE(empty.empty());

        std::vector<int> single = {42};
        sort_fn(single.begin(), single.end(), std::less<>{}, false);
        EXPECT_EQ(single, (std::vector<int>{42}));

        std::vector<int> two = {2, 1};
        sort_fn(two.begin(), two.end(), std::less<>{}, false);
        EXPECT_EQ(two, (std::vector<int>{1, 2}));
    };

    check_edges([](auto b, auto e, auto cmp, bool rev) { bubble(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { cocktail(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { comb(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { gnome(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { insertion(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { odd_even(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { selection(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { shell(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { quick<PartitionMedianThree>(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { quick<PartitionLomuto>(b, e, cmp, rev); });
    check_edges([](auto b, auto e, auto cmp, bool rev) { quick<PartitionHoare>(b, e, cmp, rev); });
}

TEST(AlgoTest, SwapInjectionTracking) {
    std::vector<int> v = {5, 4, 3, 2, 1};
    int swap_count = 0;

    bubble(v.begin(), v.end(), std::less<>{}, false, [&](std::size_t i, std::size_t j) {
        ++swap_count;
        EXPECT_NE(i, j);
    });

    EXPECT_GT(swap_count, 0);
    EXPECT_TRUE(std::is_sorted(v.begin(), v.end()));
}

TEST(AlgoTest, SearchingAlgorithmsPlainAndKMP) {
    const std::string text = "ABC ABCDAB ABCDABCDABDE";
    const std::string pattern = "ABCDABD";

    auto it_plain = alib5::algo::search::plain_pattern(
        text.begin(), text.end(), pattern.begin(), pattern.end());
    ASSERT_NE(it_plain, text.end());
    EXPECT_EQ(std::distance(text.begin(), it_plain), 15);

    auto it_kmp = alib5::algo::search::kmp(
        text.begin(), text.end(), pattern.begin(), pattern.end());
    ASSERT_NE(it_kmp, text.end());
    EXPECT_EQ(std::distance(text.begin(), it_kmp), 15);

    const std::string missing = "NOT_IN_TEXT";
    EXPECT_EQ(
        alib5::algo::search::kmp(text.begin(), text.end(), missing.begin(), missing.end()),
        text.end());
}

TEST(AlgoTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;
    const std::string long_pattern = "ABCDABCDABCDABCDABCDABCDABCDABCDABCDABD";
    const std::string text = "XYZ_ABCDABCDABCDABCDABCDABCDABCDABCDABCDABD_TAIL";

    {
        alib5::algo::search::KmpContext<std::string::const_iterator> ctx(
            long_pattern.begin(), long_pattern.end(), &tracker);
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        auto pos = alib5::algo::search::kmp(text.begin(), text.end(), ctx);
        ASSERT_NE(pos, text.end());
        EXPECT_EQ(std::distance(text.begin(), pos), 4);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
