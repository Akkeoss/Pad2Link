#include <gtest/gtest.h>

#include "pad2link/update/version.hpp"

using namespace pad2link::update;

TEST(UpdateVersion, ReadsReleaseTags) {
    EXPECT_EQ(parse_version("1.2.3"), (Version{1, 2, 3}));
    EXPECT_EQ(parse_version("v1.0.0"), (Version{1, 0, 0}));
    EXPECT_EQ(parse_version("v.0.9.8"), (Version{0, 9, 8}));
    EXPECT_EQ(parse_version("v10.20.30"), (Version{10, 20, 30}));
}

TEST(UpdateVersion, RefusesWhatIsNotAPlainRelease) {
    for (const char* text : {"", "v", "1.2", "1.2.3.4", "1.2.3-beta", "1..3", "a.b.c", "1.2.3 ", "v1.2.x", "123456.0.0"}) {
        EXPECT_FALSE(parse_version(text).has_value()) << text;
    }
}

TEST(UpdateVersion, ComparesNumerically) {
    EXPECT_TRUE(is_newer("v1.0.1", "1.0.0"));
    EXPECT_TRUE(is_newer("v1.10.0", "1.9.9"));
    EXPECT_TRUE(is_newer("v2.0.0", "1.99.99"));
    EXPECT_FALSE(is_newer("v1.0.0", "1.0.0"));
    EXPECT_FALSE(is_newer("v0.9.9", "1.0.0"));
    EXPECT_FALSE(is_newer("v1.1.0-rc1", "1.0.0"));  // a pre-release is not offered
}
