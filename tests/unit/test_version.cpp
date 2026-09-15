#include <lode/version.hpp>

#include <gtest/gtest.h>

namespace {

TEST(Version, ReportsSemanticVersion) {
    EXPECT_EQ(lode::version(), "0.1.0");
}

TEST(Version, ConstantsMatchString) {
    EXPECT_EQ(lode::kVersionMajor, 0);
    EXPECT_EQ(lode::kVersionMinor, 1);
    EXPECT_EQ(lode::kVersionPatch, 0);
}

}  // namespace
