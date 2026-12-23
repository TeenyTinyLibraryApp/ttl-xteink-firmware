#include <gtest/gtest.h>

#include <fstream>
#include <sstream>
#include <string>

#include "ttl/TtlSyncJob.h"

namespace {

std::string source(const char* relative) {
  std::ifstream in(std::string(REPO_ROOT) + "/" + relative);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

std::string functionBody(const std::string& text, const std::string& signature) {
  const size_t start = text.find(signature);
  if (start == std::string::npos) return {};
  const size_t end = text.find("\n}\n", start);
  return end == std::string::npos ? text.substr(start) : text.substr(start, end - start);
}

}  // namespace

// 0.19.8: updating a TTA app (Blogs, News, Magazine, ...) must not run One Sync.
TEST(TtlSyncJob, AppUpdateRunsAppsLegOnly) {
  EXPECT_EQ(ttl::ttlWorkForJob(ttl::kSyncJobAppUpdate), ttl::TtlSyncWork::AppUpdate);
  EXPECT_NE(ttl::kSyncJobAppUpdate, ttl::kSyncJobOneSync);
}

TEST(TtlSyncJob, OtherJobsUnchanged) {
  EXPECT_EQ(ttl::ttlWorkForJob(ttl::kSyncJobOneSync), ttl::TtlSyncWork::OneSync);
  EXPECT_EQ(ttl::ttlWorkForJob(0), ttl::TtlSyncWork::OneSync);
  EXPECT_EQ(ttl::ttlWorkForJob(ttl::kSyncJobFirmwareCheck), ttl::TtlSyncWork::FirmwareCheck);
  EXPECT_EQ(ttl::ttlWorkForJob(ttl::kSyncJobUpload), ttl::TtlSyncWork::Upload);
  EXPECT_EQ(ttl::ttlWorkForJob(ttl::kSyncJobPair), ttl::TtlSyncWork::Pair);
}

// The bug itself: startAppUpdate (update alert on opening the app, and Settings > Apps > Update) opened One Sync.
TEST(TtlSyncJob, StartAppUpdateDoesNotOpenOneSync) {
  const std::string body =
      functionBody(source("src/activities/ttl/UpdateAlertActivity.cpp"), "void UpdateAlertActivity::startAppUpdate(");
  ASSERT_FALSE(body.empty());
  EXPECT_NE(body.find("kJobAppUpdate"), std::string::npos);
  EXPECT_EQ(body.find("kJobSync"), std::string::npos);
}

// The apps-only run must not pull in books, feed apps or reading state.
TEST(TtlSyncJob, AppUpdateRunIsAppsLegOnly) {
  const std::string body =
      functionBody(source("src/activities/ttl/TtlSyncActivity.cpp"), "void TtlSyncActivity::runAppUpdate(");
  ASSERT_FALSE(body.empty());
  EXPECT_NE(body.find("ttlRunAppSync("), std::string::npos);
  EXPECT_EQ(body.find("ttlRunSync("), std::string::npos);
  EXPECT_EQ(body.find("ttlRunAppFetch("), std::string::npos);
  EXPECT_EQ(body.find("ttlSyncReadingState("), std::string::npos);
}
