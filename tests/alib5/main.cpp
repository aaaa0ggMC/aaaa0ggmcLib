/**
 * @file main.cpp
 * @brief ALib5 GoogleTest 运行入口
 */
#include <gtest/gtest.h>

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
