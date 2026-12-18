// Tests the default source dialect that V8 reports to embedders
// (v8::V8::GetDefaultSourceDialect).

#include <string>

#include "include/v8-initialization.h"
#include "src/flags/flags.h"
#include "test/common/flag-utils.h"
#include "test/unittests/test-utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace v8 {

using SourceDialectDefaultTest = WithDefaultPlatformMixin<::testing::Test>;

TEST_F(SourceDialectDefaultTest, JsEngWithoutFlag) {
  EXPECT_EQ(std::string("js-eng"), V8::GetDefaultSourceDialect());
}

TEST_F(SourceDialectDefaultTest, FollowsFlag) {
  {
    i::FlagScope<const char*> source_dialect_scope(&i::v8_flags.source_dialect,
                                                   "js-spa");
    EXPECT_EQ(std::string("js-spa"), V8::GetDefaultSourceDialect());
  }
  EXPECT_EQ(std::string("js-eng"), V8::GetDefaultSourceDialect());
}

}  // namespace v8
