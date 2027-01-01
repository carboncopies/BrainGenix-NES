//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <Util/Metadata.h>
#include <Util/RecordingStorage.h>
#include <Util/SHA256.h>
#include <Util/StoragePaths.h>

namespace fs = std::filesystem;
namespace Meta = BG::NES::Util::Metadata;
namespace Rec = BG::NES::Util::Recordings;

namespace {

const std::string kID = "2adc00ad-6f0e-4a4e-9a51-3c1b0c0b3f11";
const std::string kOtherID = "00000000-0000-4000-8000-000000000001";

class RecordingStorageTest : public ::testing::Test {
protected:
    std::string TestRoot = "/tmp/nes-recording-unit-test-" + std::to_string(::getpid());
    std::string PreviousOutputBase;
    std::string Content = std::string("\x89HDF\r\n\x1a\n", 8) + std::string(1000, 'x') + "end";
    std::string Why;

    void SetUp() override {
        PreviousOutputBase = BG::NES::Util::Storage::GetOutputBasePath();
        fs::remove_all(TestRoot);
        BG::NES::Util::Storage::SetOutputBasePath(TestRoot);
    }
    void TearDown() override {
        BG::NES::Util::Storage::SetOutputBasePath(PreviousOutputBase);
        std::error_code Error;
        fs::remove_all(TestRoot, Error);
    }
    Rec::Piece Make(size_t _Offset, size_t _Length, const std::string& _ID = kID) {
        return {"alice", _ID, int64_t(_Offset), Content.substr(_Offset, _Length), int64_t(Content.size()), BG::NES::Util::SHA256Hex(Content)};
    }
    Rec::PutResult Put(const Rec::Piece& _Piece) {
        Why.clear();
        nlohmann::json Doc = Meta::NewDocument(Meta::Kind::Recording, _Piece.ID, _Piece.Owner, "alice");
        Doc["user"]["example"] = "xor";
        return Rec::Put(_Piece, Doc, Why);
    }
    fs::path Folder() { return fs::path(TestRoot) / "alice" / "Recordings"; }
    std::set<std::string> Listed() {
        std::set<std::string> IDs;
        std::error_code Error;
        Meta::ForEachStoredEntry("", [&](const std::string&, const std::string& _Category, const fs::directory_entry& _Entry) {
            if (_Category == "Recordings") IDs.insert(_Entry.path().filename().string());
            return true;
        }, Error);
        return IDs;
    }
};

} // namespace

TEST_F(RecordingStorageTest, PiecesMakeOneRecording) {
    EXPECT_EQ(Put(Make(0, 400)), Rec::PutResult::Stored);
    EXPECT_TRUE(Listed().empty()); // not before it is complete
    EXPECT_EQ(Put(Make(400, 400)), Rec::PutResult::Stored);
    EXPECT_EQ(Put(Make(400, 400)), Rec::PutResult::Stored); // sent again
    EXPECT_EQ(Put(Make(800, 400)), Rec::PutResult::Complete) << Why;
    EXPECT_EQ(Listed(), std::set<std::string>{kID});
    EXPECT_EQ(Put(Make(800, 400)), Rec::PutResult::Complete); // the reply got lost

    nlohmann::json Doc;
    ASSERT_TRUE(Meta::Read(Meta::MetadataPath(Meta::Kind::Recording, "alice", kID), Doc));
    EXPECT_EQ(Doc["nes"]["kind"], "Recording");
    EXPECT_EQ(Doc["nes"]["files"][0]["sha256"], BG::NES::Util::SHA256Hex(Content));
    EXPECT_EQ(Doc["nes"]["total_bytes"], Content.size());
    EXPECT_EQ(Doc["user"]["example"], "xor");

    std::string Data, All;
    int64_t Bytes = 0;
    while (All.size() < Content.size()) {
        ASSERT_TRUE(Rec::Get("alice", kID, int64_t(All.size()), 300, Data, Bytes, Why)) << Why;
        ASSERT_FALSE(Data.empty());
        All += Data;
    }
    EXPECT_EQ(All, Content);
    EXPECT_EQ(Bytes, int64_t(Content.size()));
    EXPECT_FALSE(Rec::Get("alice", kOtherID, 0, 300, Data, Bytes, Why));
}

TEST_F(RecordingStorageTest, NeverOverwrites) {
    ASSERT_EQ(Put(Make(0, Content.size())), Rec::PutResult::Complete) << Why;
    const std::string First = BG::NES::Util::SHA256File((Folder() / kID / Rec::kFileName).string());
    Content += "another";
    EXPECT_EQ(Put(Make(0, Content.size())), Rec::PutResult::Refused);
    EXPECT_EQ(Put(Make(0, 10)), Rec::PutResult::Refused);
    EXPECT_EQ(BG::NES::Util::SHA256File((Folder() / kID / Rec::kFileName).string()), First);
}

TEST_F(RecordingStorageTest, RefusesWrongPieces) {
    EXPECT_EQ(Put(Make(400, 400)), Rec::PutResult::Refused); // not started
    EXPECT_EQ(Put(Make(0, 400)), Rec::PutResult::Stored);
    EXPECT_EQ(Put(Make(600, 100)), Rec::PutResult::Refused); // a gap
    Rec::Piece Bad = Make(400, 603 + 8);
    Bad.Data[5] = '?';
    EXPECT_EQ(Put(Bad), Rec::PutResult::Refused); // damaged
    EXPECT_NE(Why.find("checksum"), std::string::npos) << Why;
    EXPECT_TRUE(Listed().empty());
    EXPECT_EQ(Put(Make(0, Content.size())), Rec::PutResult::Complete) << Why; // from the start again

    for (const std::string& ID : {"../../etc", "x", "", "2ADC00AD-6F0E-4A4E-9A51-3C1B0C0B3F11"}) {
        EXPECT_EQ(Put(Make(0, 400, ID)), Rec::PutResult::Refused) << ID;
    }
    Bad = Make(0, 400, kOtherID);
    Bad.Data = "not HDF5";
    EXPECT_EQ(Put(Bad), Rec::PutResult::Refused);
    Bad = Make(0, 400, kOtherID);
    Bad.FileBytes = 100;
    EXPECT_EQ(Put(Bad), Rec::PutResult::Refused);
}

TEST_F(RecordingStorageTest, FollowsNoSymlinks) {
    fs::create_directories(Folder());
    fs::create_directories(fs::path(TestRoot) / "elsewhere");
    fs::create_directory_symlink(fs::path(TestRoot) / "elsewhere", Folder() / (".upload-" + kID));
    EXPECT_NE(Put(Make(0, 400)), Rec::PutResult::Stored);
    EXPECT_TRUE(fs::is_empty(fs::path(TestRoot) / "elsewhere"));
}

TEST_F(RecordingStorageTest, RemovesOnlyExpiredUploads) {
    ASSERT_EQ(Put(Make(0, 400)), Rec::PutResult::Stored);
    ASSERT_EQ(Put(Make(0, Content.size(), kOtherID)), Rec::PutResult::Complete) << Why;
    const fs::path Upload = Folder() / (".upload-" + kID);
    EXPECT_TRUE(fs::exists(Upload)); // recent
    const auto Old = fs::file_time_type::clock::now() - std::chrono::hours(25);
    fs::last_write_time(Upload / Rec::kFileName, Old);
    fs::last_write_time(Folder() / kOtherID / Rec::kFileName, Old);
    ASSERT_EQ(Put(Make(0, 400, "00000000-0000-4000-8000-000000000002")), Rec::PutResult::Stored);
    EXPECT_FALSE(fs::exists(Upload));
    EXPECT_TRUE(fs::exists(Folder() / kOtherID / Rec::kFileName)); // a stored recording stays
}
