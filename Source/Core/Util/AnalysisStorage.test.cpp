//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <Util/AnalysisStorage.h>
#include <Util/Metadata.h>
#include <Util/SHA256.h>
#include <Util/StoragePaths.h>

namespace fs = std::filesystem;
namespace Meta = BG::NES::Util::Metadata;
namespace Ana = BG::NES::Util::Analyses;

namespace {

const std::string kID = "2adc00ad-6f0e-4a4e-9a51-3c1b0c0b3f11";
const std::string kGT = "00000000-0000-4000-8000-000000000001";
const std::string kSub = "00000000-0000-4000-8000-000000000002";

class AnalysisStorageTest : public ::testing::Test {
protected:
    std::string TestRoot = "/tmp/nes-analysis-unit-test-" + std::to_string(::getpid());
    std::string PreviousOutputBase;
    std::string Why;

    void SetUp() override {
        PreviousOutputBase = BG::NES::Util::Storage::GetOutputBasePath();
        fs::remove_all(TestRoot);
        BG::NES::Util::Storage::SetOutputBasePath(TestRoot);
        for (auto [Owner, ID] : {std::pair<std::string, std::string>{"alice", kGT}, {"bob", kSub}}) {
            fs::create_directories(fs::path(TestRoot) / Owner / "Recordings" / ID);
            nlohmann::json Doc = Meta::NewDocument(Meta::Kind::Recording, ID, Owner, Owner);
            Doc["nes"]["files"] = nlohmann::json::array({{{"name", "recording.h5"}, {"sha256", "sum of " + ID}}});
            std::ofstream(Meta::MetadataPath(Meta::Kind::Recording, Owner, ID)) << Doc;
        }
    }
    void TearDown() override {
        BG::NES::Util::Storage::SetOutputBasePath(PreviousOutputBase);
        std::error_code Error;
        fs::remove_all(TestRoot, Error);
    }
    nlohmann::json Scores() {
        return {{"kind", "Analysis"}, {"conditions", {{"in-domain", {{"ground_truth", {{"id", kGT}, {"sha256", "sum of " + kGT}}},
                                                                     {"submission", {{"id", kSub}, {"sha256", nullptr}}}}}}}};
    }
    Ana::PutResult Put(const std::string& _Scores, const std::string& _Report = "<!DOCTYPE html>", const std::string& _ID = kID) {
        Why.clear();
        nlohmann::json Doc = Meta::NewDocument(Meta::Kind::Analysis, _ID, "carol", "carol");
        Doc["user"]["example"] = "xor";
        return Ana::Put("carol", _ID, {{"scores.json", _Scores}, {"report.html", _Report}}, Doc, Why);
    }
    fs::path Folder() { return fs::path(TestRoot) / "carol" / "Analyses"; }
};

} // namespace

TEST_F(AnalysisStorageTest, StoresBothFilesWithLinks) {
    ASSERT_EQ(Put(Scores().dump()), Ana::PutResult::Complete) << Why;
    nlohmann::json Doc;
    ASSERT_TRUE(Meta::Read(Meta::MetadataPath(Meta::Kind::Analysis, "carol", kID), Doc));
    EXPECT_EQ(Doc["nes"]["kind"], "Analysis");
    EXPECT_EQ(Doc["nes"]["file_count"], 2);
    EXPECT_EQ(Doc["user"]["example"], "xor");
    const nlohmann::json& Links = Doc["links"]["recordings"];
    ASSERT_EQ(Links.size(), 2u);
    EXPECT_EQ(Links[0], nlohmann::json({{"condition", "in-domain"}, {"role", "ground_truth"}, {"id", kGT}, {"owner", "alice"}, {"sha256", "sum of " + kGT}}));
    EXPECT_EQ(Links[1]["role"], "submission");
    EXPECT_EQ(Links[1]["owner"], "bob");

    std::string Data;
    ASSERT_TRUE(Ana::Get("carol", kID, "scores.json", Data, Why)) << Why;
    EXPECT_EQ(Data, Scores().dump());
    ASSERT_TRUE(Ana::Get("carol", kID, "report.html", Data, Why)) << Why;
    EXPECT_EQ(Data, "<!DOCTYPE html>");
    EXPECT_FALSE(Ana::Get("carol", kID, "metadata.json", Data, Why));
    EXPECT_FALSE(Ana::Get("alice", kID, "scores.json", Data, Why));

    std::set<std::string> Listed;
    std::error_code Error;
    Meta::ForEachStoredEntry("", [&](const std::string&, const std::string& _Category, const fs::directory_entry& _Entry) {
        if (_Category == "Analyses") Listed.insert(_Entry.path().filename().string());
        return true;
    }, Error);
    EXPECT_EQ(Listed, std::set<std::string>{kID});
}

TEST_F(AnalysisStorageTest, NeverOverwrites) {
    ASSERT_EQ(Put(Scores().dump()), Ana::PutResult::Complete) << Why;
    EXPECT_EQ(Put(Scores().dump()), Ana::PutResult::Complete); // the reply got lost
    EXPECT_EQ(Put(Scores().dump(), "other"), Ana::PutResult::Refused);
    std::string Data;
    ASSERT_TRUE(Ana::Get("carol", kID, "report.html", Data, Why));
    EXPECT_EQ(Data, "<!DOCTYPE html>");
}

TEST_F(AnalysisStorageTest, RefusesWhatIsNoAnalysis) {
    nlohmann::json Missing = Scores(), Changed = Scores(), NoID = Scores(), Path = Scores();
    Missing["conditions"]["in-domain"]["submission"]["id"] = "00000000-0000-4000-8000-000000000009";
    Changed["conditions"]["in-domain"]["submission"]["sha256"] = "another";
    NoID["conditions"]["in-domain"].erase("submission");
    Path["conditions"]["in-domain"]["submission"]["id"] = "../../../etc";
    for (const std::string& Bad : {std::string("{"), std::string("[]"), std::string("{\"kind\": \"Analysis\"}"), std::string("{\"kind\": \"Analysis\", \"conditions\": {}}"),
                                   std::string("{\"kind\": \"Analysis\", \"conditions\": {\"x\": 1}}"), Missing.dump(), Changed.dump(), NoID.dump(), Path.dump()}) {
        EXPECT_EQ(Put(Bad), Ana::PutResult::Refused) << Bad;
        EXPECT_FALSE(Why.empty());
    }
    EXPECT_EQ(Put(Scores().dump(), ""), Ana::PutResult::Refused);
    EXPECT_EQ(Put(Scores().dump(), "x", "../x"), Ana::PutResult::Refused);
    EXPECT_EQ(Put(Scores().dump(), std::string(size_t(Ana::kMaxBytes), 'x')), Ana::PutResult::Refused);
    EXPECT_FALSE(fs::exists(Folder()));
    nlohmann::json Doc = Meta::NewDocument(Meta::Kind::Analysis, kID, "carol", "carol");
    Why.clear();
    EXPECT_EQ(Ana::Put("carol", kID, {{"scores.json", Scores().dump()}, {"../report.html", "x"}}, Doc, Why), Ana::PutResult::Refused);
}

TEST_F(AnalysisStorageTest, FollowsNoSymlinks) {
    fs::create_directories(Folder());
    fs::create_directories(fs::path(TestRoot) / "elsewhere");
    fs::create_directory_symlink(fs::path(TestRoot) / "elsewhere", Folder() / (".upload-" + kID));
    EXPECT_EQ(Put(Scores().dump()), Ana::PutResult::Failed);
    EXPECT_TRUE(fs::is_empty(fs::path(TestRoot) / "elsewhere"));
}
