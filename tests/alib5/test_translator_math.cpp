#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/adiscrete_math.h>
#include <alib5/atranslator.h>
#include <string>

namespace {
    const char* kEnJson = R"json({
        "id": "en_us",
        "title": "English (US)",
        "app": {
            "name": "GameStudio",
            "welcome": "Welcome back, {}!",
            "nested": { "desc": "Deep translation" }
        },
        "items": ["Sword", "Shield", "Potion"]
    })json";

    const char* kZhJson = R"json({
        "id": "zh_cn",
        "title": "简体中文",
        "app": {
            "name": "游戏工作室",
            "welcome": "欢迎回来，{}！",
            "nested": { "desc": "深度翻译" }
        },
        "items": ["宝剑", "盾牌", "药水"]
    })json";
} // namespace

TEST(TranslatorTest, LoadSwitchAndFlattenMoveSSO) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::Translator tr(&tracker);
        EXPECT_TRUE(tr.load_from_memory(kEnJson));
        EXPECT_TRUE(tr.load_from_memory(kZhJson));
        EXPECT_EQ(tr.current_language, "en_us");
        EXPECT_EQ(tr.get_key_value_dots("app.name"), "GameStudio");
        EXPECT_EQ(tr.get_key_value("/app/nested/desc"), "Deep translation");

        EXPECT_TRUE(tr.switch_language("zh_cn"));
        EXPECT_FALSE(tr.switch_language("fr_fr"));
        EXPECT_EQ(tr.get_key_value_dots("items.2"), "药水");

        auto flat_dots_opt = tr.flatten_dots("zh_cn", 64, &tracker);
        ASSERT_TRUE(flat_dots_opt.has_value());
        alib5::FlattenTranslator flat_dots = std::move(*flat_dots_opt);
        EXPECT_EQ(flat_dots.type, alib5::FlattenTranslator::Dots);
        EXPECT_EQ(flat_dots.get_key_value("app.name"), "游戏工作室");
        EXPECT_EQ(flat_dots.translate("app.welcome", "Alice"), "欢迎回来，Alice！");

        // Move constructor & move assignment must rebuild mapper so views never dangle on SSO
        alib5::FlattenTranslator moved_ctor(std::move(flat_dots));
        EXPECT_EQ(moved_ctor.get_key_value("app.nested.desc"), "深度翻译");

        alib5::FlattenTranslator copied(moved_ctor);
        EXPECT_EQ(copied.get_key_value("items.0"), "宝剑");

        alib5::FlattenTranslator moved_assign = std::move(copied);
        EXPECT_EQ(moved_assign.get_key_value("app.name"), "游戏工作室");

        auto flat_jsonp = tr.flatten_jsonp("en_us", 128, &tracker);
        ASSERT_TRUE(flat_jsonp.has_value());
        EXPECT_EQ(flat_jsonp->get_key_value("/items/1"), "Shield");
        EXPECT_GT(tracker.allocated_bytes(), 0u);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}

TEST(TranslatorTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::Translator tr(&tracker);
        EXPECT_TRUE(tr.load_from_memory(kEnJson));
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        auto flat = tr.flatten_dots("en_us", 256, &tracker);
        ASSERT_TRUE(flat.has_value());
        EXPECT_EQ(flat->get_key_value("app.name"), "GameStudio");
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}

TEST(DiscreteMathTest, ModularAndPrimeHelpers) {
    EXPECT_TRUE(alib5::congruence_modulo(7, 25, 4));
    EXPECT_FALSE(alib5::congruence_modulo(7, 25, 5));
    EXPECT_TRUE(alib5::congruence_modulo(97ULL, "1234567890123456789", "1234567890123456886"));
    EXPECT_EQ(alib5::fast_pow_modulo(2LL, 10LL, 1000LL), 24LL);
    EXPECT_EQ(alib5::isqrt(0), 0);
    EXPECT_EQ(alib5::isqrt(81), 9);
    EXPECT_EQ(alib5::isqrt(80), 8);

    EXPECT_FALSE(alib5::is_prime(1));
    EXPECT_TRUE(alib5::is_prime(2));
    EXPECT_TRUE(alib5::is_prime(97));
    EXPECT_FALSE(alib5::is_prime(99));

    auto factors = alib5::split_number(360);
    ASSERT_EQ(factors.size(), 3u);
    EXPECT_EQ(factors[0].base, 2);
    EXPECT_EQ(factors[0].power, 3);
    EXPECT_EQ(factors[1].base, 3);
    EXPECT_EQ(factors[1].power, 2);
    EXPECT_EQ(factors[2].base, 5);
    EXPECT_EQ(factors[2].power, 1);
}
