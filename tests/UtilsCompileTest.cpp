#include <gtest/gtest.h>
#include <string>
#include <vector>

#include "pickup/utils/Print.hpp"
#include "pickup/utils/SuccessResult.hpp"

using namespace pickup::utils;

TEST(SuccessResultTest, SuccessAndFailure) {
  auto ok = SuccessResult<int>::success(42);
  EXPECT_TRUE(ok.isSuccess());
  EXPECT_EQ(ok.value(), 42);
  EXPECT_EQ(ok.valueOr(0), 42);

  auto bad = SuccessResult<int>::failure();
  EXPECT_FALSE(bad.isSuccess());
  EXPECT_EQ(bad.valueOr(7), 7);

  SuccessResult<std::string> text = SuccessResult<std::string>::success("hi");
  EXPECT_TRUE(text.isSuccess());
  EXPECT_EQ(text.value(), "hi");
  EXPECT_EQ(SuccessResult<std::string>::failure().valueOr("fallback"), "fallback");
}

TEST(SuccessResultTest, BoolStatusConstructor) {
  auto ok = SuccessResult<int>(true, 5);
  EXPECT_TRUE(ok.isSuccess());
  EXPECT_EQ(ok.value(), 5);
  auto bad = SuccessResult<int>(false, 5);
  EXPECT_FALSE(bad.isSuccess());
  EXPECT_EQ(bad.valueOr(-1), -1);
}

TEST(PrintTest, ToStringOverloadsUnambiguous) {
  EXPECT_EQ(toString(1), "1");
  EXPECT_EQ(toString(3.5), "3.500000");
  EXPECT_EQ(toString(std::string("a")), "\"a\"");

  const std::string vec = toString(std::vector<int>{1, 2});
  EXPECT_NE(vec.find("[0] => 1"), std::string::npos);
  EXPECT_NE(vec.find("[1] => 2"), std::string::npos);

  const std::string nested = toString(std::vector<std::vector<int>>{std::vector<int>{7}});
  EXPECT_NE(nested.find("std::vector<>"), std::string::npos);
  EXPECT_NE(nested.find("[0] => 7"), std::string::npos);
}
