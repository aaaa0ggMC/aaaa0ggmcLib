/**
 * @file test_core_ref.cpp
 * @brief alib5 core ref 分区回移测试（alib6 core:ref 行为对齐）
 *
 * 覆盖：
 *  - 单层引用：valid / get / operator* / 隐式引用转换 / 赋值穿透
 *  - 容器扩容后依然不悬垂
 *  - alib6 命名导航（next_element / prev_element / advance / offset_element）
 *   与旧命名（next_ref / prev_ref / advance_ref / offset_ref）
 *  - [] 与 () 穿透
 *  - 多层引用：parent / child / with_index / get_indices / 结构化访问
 *  - release 安全的越界检查（panic_if，NDEBUG 下依然生效）用 ASSERT_DEATH 验证
 *  - const 引用访问
 */
#include <gtest/gtest.h>
#include <alib5/aref.h>
#include <functional>
#include <string>
#include <vector>

TEST(CoreRefTest, SingleRefBasic) {
    std::vector<int> vec = {10, 20, 30};
    auto r = alib5::ref(vec, 1);

    EXPECT_TRUE(r.valid());
    EXPECT_TRUE(r.has_data());
    EXPECT_EQ(*r, 20);
    EXPECT_EQ(r.get_index(), 1);

    *r = 200;
    EXPECT_EQ(vec[1], 200);

    // 隐式转换为引用
    int& raw_ref = r;
    raw_ref = 300;
    EXPECT_EQ(vec[1], 300);

    // -> 穿透
    EXPECT_EQ(r.operator->(), &vec[1]);
}

TEST(CoreRefTest, ReallocationSafety) {
    std::vector<int> vec = {1, 2, 3};
    auto r = alib5::ref(vec, 0);

    vec.reserve(10000);
    for (int i = 4; i <= 500; ++i) vec.push_back(i);

    EXPECT_EQ(*r, 1);
    *r = 999;
    EXPECT_EQ(vec[0], 999);
}

TEST(CoreRefTest, ExplicitNavigationBothNamingSchemes) {
    std::vector<int> vec = {10, 20, 30, 40};
    auto r = alib5::ref(vec, 1);

    // alib6 命名
    r.next_element();
    EXPECT_EQ(*r, 30);
    EXPECT_EQ(r.get_index(), 2);

    r.prev_element();
    EXPECT_EQ(*r, 20);

    r.advance(2);
    EXPECT_EQ(*r, 40);

    auto r_offset = r.offset_element(-3);
    EXPECT_EQ(*r_offset, 10);
    EXPECT_EQ(r.get_index(), 3); // 原对象不变

    // 旧命名仍然等价
    auto legacy = alib5::ref(vec, 0);
    legacy.next_ref();
    EXPECT_EQ(*legacy, 20);
    legacy.prev_ref();
    EXPECT_EQ(*legacy, 10);
    legacy.advance_ref(3);
    EXPECT_EQ(*legacy, 40);
    EXPECT_EQ(*legacy.offset_ref(-3), 10);
}

TEST(CoreRefTest, OperatorPassThrough) {
    // 下标 [] 穿透
    std::vector<std::string> str_vec = {"hello", "world"};
    auto str_ref = alib5::ref(str_vec, 0);
    EXPECT_EQ(str_ref[0], 'h');
    EXPECT_EQ(str_ref[4], 'o');
    str_ref[0] = 'H';
    EXPECT_EQ(str_vec[0], "Hello");

    // 调用 () 穿透
    std::vector<std::function<int(int, int)>> fn_vec = {
        [](int a, int b) { return a + b; },
        [](int a, int b) { return a * b; }
    };
    auto fn_ref1 = alib5::ref(fn_vec, 0);
    auto fn_ref2 = alib5::ref(fn_vec, 1);
    EXPECT_EQ(fn_ref1(3, 4), 7);
    EXPECT_EQ(fn_ref2(3, 4), 12);

    // 算术与比较运算符穿透
    std::vector<int> num_vec = {100};
    auto num_ref = alib5::ref(num_vec, 0);
    num_ref += 50;
    EXPECT_EQ(num_vec[0], 150);
    EXPECT_TRUE(num_ref > 100);
    EXPECT_FALSE(num_ref < 100);
    EXPECT_FALSE(num_ref == 100);
    EXPECT_TRUE(num_ref != 100);
    EXPECT_TRUE(num_ref <= 150);
    EXPECT_TRUE(num_ref >= 150);
    EXPECT_EQ(num_ref + 10, 160);
    EXPECT_EQ(num_ref - 10, 140);
    EXPECT_EQ(num_ref * 2, 300);
    EXPECT_EQ(num_ref / 3, 50);
    EXPECT_EQ(num_ref % 7, 3);

    ++num_ref;
    EXPECT_EQ(num_vec[0], 151);
    num_ref++;
    EXPECT_EQ(num_vec[0], 152);
    --num_ref;
    EXPECT_EQ(num_vec[0], 151);
    num_ref--;
    EXPECT_EQ(num_vec[0], 150);
}

TEST(CoreRefTest, ConstAccess) {
    const std::vector<int> vec = {1, 2, 3};
    auto r = alib5::ref(vec, 2);
    EXPECT_EQ(*r, 3);
    EXPECT_EQ(r.get(), 3);
    const int* p = r.ptr();
    EXPECT_EQ(*p, 3);
    int value = r; // const 隐式转换
    EXPECT_EQ(value, 3);
}

TEST(CoreRefTest, MultiRefBasicAndNavigation) {
    std::vector<std::vector<int>> matrix = {
        {1, 2, 3},
        {4, 5, 6},
        {7, 8, 9}
    };

    auto mr = alib5::refs(matrix, 1, 2);
    EXPECT_EQ(*mr, 6);

    *mr = 600;
    EXPECT_EQ(matrix[1][2], 600);

    // alib6 显式层级与索引导航
    auto parent = mr.parent();
    EXPECT_EQ(parent->size(), 3u);

    auto child = parent.child(0);
    EXPECT_EQ(*child, 4);

    auto neighbor = mr.with_index(1);
    EXPECT_EQ(*neighbor, 5);

    mr.prev_element();
    EXPECT_EQ(*mr, 5);

    mr.next_element();
    EXPECT_EQ(*mr, 600);
    EXPECT_EQ(mr.get_index(), 2u);
    ASSERT_EQ(mr.get_indices().size(), 2u);
    EXPECT_EQ(mr.get_indices()[0], 1u);
    EXPECT_EQ(mr.get_indices()[1], 2u);

    // const 访问
    const auto& cmr = mr;
    EXPECT_EQ(*cmr, 600);
    EXPECT_EQ(cmr.get_index(), 2u);

    // alib6 语义：operator[] / operator() 透明穿透到被引用元素，不再做层级导航
    auto shallow = alib5::refs(matrix, 1); // 引用 matrix[1] 这一层（vector<int>）
    EXPECT_EQ(shallow[0], 4);              // 等价 (*shallow)[0]
    EXPECT_EQ(shallow[2], 600);            // 上面 *mr = 600 已改过该元素
    EXPECT_EQ((*shallow).at(1), 5);        // 仅 [] 与 () 穿透；具名成员需先解引用

    // 可调用元素同样穿透
    std::vector<std::function<int(int)>> callables = {
        [](int x) { return x + 1; },
        [](int x) { return x * 2; }
    };
    auto callable = alib5::refs(callables, 1);
    EXPECT_EQ(callable(21), 42);

    // 层级导航改用显式 API（parent / with_index / child）
    auto up = mr.parent();
    EXPECT_EQ(up->size(), 3u);
    auto same = mr.with_index(0);
    EXPECT_EQ(*same, 4);
    auto down = up.child(1);
    EXPECT_EQ(*down, 5);
}

TEST(CoreRefTest, MultiRefDowncastFromDeeper) {
    std::vector<std::vector<int>> matrix = {{1, 2}, {3, 4}};
    auto deep = alib5::refs(matrix, 1, 1);
    // 从更深的引用降层：只拷贝前 N 个索引，最内层索引保持 1
    alib5::MultiRefWrapper<std::vector<std::vector<int>>, 1> shallow(deep);
    EXPECT_EQ(shallow.get_index(), 1u);
    EXPECT_EQ((*shallow)[0], 3); // matrix[1]
    EXPECT_EQ((*shallow)[1], 4);

    // 反向：从浅层加深一层
    auto deepened = shallow.child(0);
    EXPECT_EQ(*deepened, 3);
}

TEST(CoreRefTest, ReleaseSafeOutOfBoundsChecks) {
    // panic_if 在 NDEBUG（release）下依然生效：越界访问必须终止
    std::vector<int> vec = {1, 2, 3};
    auto r = alib5::ref(vec, 2);
    ASSERT_DEATH({
        r.set_index(5);
    }, "out of bounds");
}
