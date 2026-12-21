#include <gtest/gtest.h>
#include <string>

#include "pickup/codec/url.h"

using namespace pickup::codec;

TEST(UrlTest, EncodeEmpty) {
  EXPECT_EQ(url::encode(""), "");
}

TEST(UrlTest, DecodeEmpty) {
  EXPECT_EQ(url::decode(""), "");
}

TEST(UrlTest, EncodeNormalChars) {
  EXPECT_EQ(url::encode("abc123"), "abc123");
}

TEST(UrlTest, EncodeSpace) {
  EXPECT_EQ(url::encode("a b"), "a%20b");
}

TEST(UrlTest, EncodePlus) {
  EXPECT_EQ(url::encode("a+b"), "a%2Bb");
}

TEST(UrlTest, EncodeSpecialChars) {
  std::string encoded = url::encode("a/b?c#d");
  EXPECT_NE(encoded, "a/b?c#d");
  EXPECT_EQ(encoded, "a%2Fb%3Fc%23d");
}

TEST(UrlTest, Roundtrip) {
  std::string input = "hello world!@#$%^&*()_+-=[]{}|;':\",./<>?";
  std::string encoded = url::encode(input);
  std::string decoded = url::decode(encoded);
  EXPECT_EQ(decoded, input);
}

TEST(UrlTest, DecodePlusStaysPlus) {
  EXPECT_EQ(url::decode("a+b"), "a+b");
}

TEST(UrlTest, DecodePercentEncoded) {
  EXPECT_EQ(url::decode("%20"), " ");
  EXPECT_EQ(url::decode("%41"), "A");
  EXPECT_EQ(url::decode("%7a"), "z");
}

TEST(UrlTest, DecodeInvalidPercentKeepsLiteral) {
  EXPECT_EQ(url::decode("%XX"), "%XX");
  EXPECT_EQ(url::decode("%G1"), "%G1");
  EXPECT_EQ(url::decode("abc%"), "abc%");
  EXPECT_EQ(url::decode("%2"), "%2");
}

TEST(UrlTest, DecodeStrictValid) {
  auto decoded = url::decodeStrict("a%20b%2Bc%7E");
  ASSERT_TRUE(decoded.has_value());
  EXPECT_EQ(*decoded, "a b+c~");
  auto plus = url::decodeStrict("a+b");
  ASSERT_TRUE(plus.has_value());
  EXPECT_EQ(*plus, "a+b");
}

TEST(UrlTest, DecodeStrictRejectsMalformed) {
  EXPECT_FALSE(url::decodeStrict("%GG").has_value());
  EXPECT_FALSE(url::decodeStrict("%").has_value());
  EXPECT_FALSE(url::decodeStrict("abc%").has_value());
  EXPECT_FALSE(url::decodeStrict("%2").has_value());
  EXPECT_FALSE(url::decodeStrict("%G1").has_value());
}

TEST(UrlTest, FormEncodeDecode) {
  EXPECT_EQ(url::formEncode("a b+c"), "a+b%2Bc");
  auto decoded = url::formDecode("a+b%2Bc");
  ASSERT_TRUE(decoded.has_value());
  EXPECT_EQ(*decoded, "a b+c");
  EXPECT_FALSE(url::formDecode("a%GG").has_value());
  EXPECT_FALSE(url::formDecode("a%").has_value());
}

TEST(UrlTest, CharsetRoundtrip) {
  const std::string inputs[] = {
      "",
      "a",
      "abc",
      "a b",
      "a+b",
      "a%b",
      "a&b=c?d/e#f",
      "hello@world.com",
      "~!@#$%^&*()_+`-=[]{}|;':\",./<>?",
      "1234567890",
  };
  for (const auto& input : inputs) {
    std::string encoded = url::encode(input);
    std::string decoded = url::decode(encoded);
    EXPECT_EQ(decoded, input) << "Failed roundtrip for input: " << input;
  }
}
