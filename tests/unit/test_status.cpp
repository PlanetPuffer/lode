#include <lode/status.hpp>

#include <memory>
#include <string>

#include <gtest/gtest.h>

namespace {

using lode::Code;
using lode::Result;
using lode::Status;

TEST(Status, DefaultIsOk) {
    const Status s;
    EXPECT_TRUE(s.ok());
    EXPECT_TRUE(static_cast<bool>(s));
    EXPECT_EQ(s.code(), Code::kOk);
    EXPECT_TRUE(s.detail().empty());
}

TEST(Status, ErrorCarriesCodeAndDetail) {
    const Status s = Status::error(Code::kCorruption, "bad magic");
    EXPECT_FALSE(s.ok());
    EXPECT_FALSE(static_cast<bool>(s));
    EXPECT_EQ(s.code(), Code::kCorruption);
    EXPECT_EQ(s.detail(), "bad magic");
}

TEST(Result, HoldsValue) {
    const Result<int> r = 42;
    ASSERT_TRUE(r.ok());
    EXPECT_EQ(*r, 42);
}

TEST(Result, HoldsError) {
    const Result<int> r = Status::error(Code::kNotFound, "no such series");
    ASSERT_FALSE(r.ok());
    EXPECT_EQ(r.status().code(), Code::kNotFound);
    EXPECT_EQ(r.status().detail(), "no such series");
}

TEST(Result, MovesOutMoveOnlyValue) {
    Result<std::unique_ptr<int>> r = std::make_unique<int>(7);
    ASSERT_TRUE(r.ok());
    const std::unique_ptr<int> p = std::move(r).value();
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(*p, 7);
}

TEST(Result, ArrowReachesMembers) {
    const Result<std::string> r = std::string("abc");
    EXPECT_EQ(r->size(), 3U);
}

}  // namespace
