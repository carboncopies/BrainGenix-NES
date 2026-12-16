//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: Tests of stored-item metadata (Docs/Metadata.md) and SHA-256.
*/

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <Util/Metadata.h>
#include <Util/SHA256.h>
#include <Util/StoragePaths.h>

namespace fs = std::filesystem;
namespace Meta = BG::NES::Util::Metadata;

namespace {

class MetadataTest : public ::testing::Test {
protected:
    std::string TestRoot = "/tmp/nes-metadata-unit-test-" + std::to_string(::getpid());
    std::string PreviousOutputBase;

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
    void WriteFile(const fs::path& _Path, const std::string& _Content) {
        fs::create_directories(_Path.parent_path());
        std::ofstream(_Path) << _Content;
    }
};

TEST(SHA256Test, test_KnownVectors) {
    EXPECT_EQ(BG::NES::Util::SHA256Hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(BG::NES::Util::SHA256Hex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(BG::NES::Util::SHA256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // A million 'a', fed in uneven pieces, crosses many block boundaries.
    BG::NES::Util::SHA256 Hash;
    std::string Piece(997, 'a');
    size_t Left = 1000000;
    while (Left > 0) {
        size_t Take = std::min(Left, Piece.size());
        Hash.Update(Piece.data(), Take);
        Left -= Take;
    }
    EXPECT_EQ(Hash.HexDigest(), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(MetadataNamesTest, test_IDsAndMetadataFiles) {
    EXPECT_TRUE(Meta::ValidID("2adc00ad-6f0e-4a4e-9a51-3c1b0c0b3f11"));
    EXPECT_TRUE(Meta::ValidID("2026-12-17_10:02:11-MySim"));
    EXPECT_FALSE(Meta::ValidID(""));
    EXPECT_FALSE(Meta::ValidID("../x"));
    EXPECT_FALSE(Meta::ValidID("a/b"));
    EXPECT_FALSE(Meta::ValidID(".hidden"));
    EXPECT_FALSE(Meta::ValidID("x.metadata.json"));
    EXPECT_TRUE(Meta::IsMetadataFile("metadata.json"));
    EXPECT_TRUE(Meta::IsMetadataFile("Sim.NES.metadata.json"));
    EXPECT_TRUE(Meta::IsMetadataFile("metadata.json.tmp.123.4"));
    EXPECT_FALSE(Meta::IsMetadataFile("model.netmorph"));
    for (Meta::Kind K : {Meta::Kind::NetmorphOutput, Meta::Kind::SavedSimulation, Meta::Kind::Model,
                         Meta::Kind::Renders, Meta::Kind::NeuroglancerDataset}) {
        EXPECT_EQ(Meta::KindFromName(Meta::KindName(K)), K);
        EXPECT_EQ(Meta::KindFromFolder(Meta::KindFolder(K)), K);
    }
    EXPECT_EQ(Meta::KindFromFolder("Meshes"), Meta::Kind::Unknown);
}

TEST(MetadataChecksTest, test_RandomSeedCellTypesAndSize) {
    int64_t Seed = 0;
    EXPECT_FALSE(Meta::ModelRandomSeed("neurons=10;", Seed));
    EXPECT_TRUE(Meta::ModelRandomSeed("neurons=10;\nrandomseed=42;\n", Seed));
    EXPECT_EQ(Seed, 42);
    EXPECT_TRUE(Meta::ModelRandomSeed("randomseed=1; randomseed=-1;", Seed));
    EXPECT_EQ(Seed, -1); // the last setting counts
    EXPECT_FALSE(Meta::ModelRandomSeed("myrandomseed=3;", Seed));

    EXPECT_EQ(Meta::CheckCellTypes({{"by", "region"}, {"map", {{"PN", "PN"}, {"KC", "KC"}}}}), "");
    EXPECT_NE(Meta::CheckCellTypes({{"by", "cell"}, {"map", nlohmann::json::object()}}), "");
    EXPECT_NE(Meta::CheckCellTypes({{"by", "neuron"}, {"map", {{"KC-1", 3}}}}), "");
    EXPECT_NE(Meta::CheckCellTypes("PN"), "");

    EXPECT_EQ(Meta::CheckUserFields({{"batch", "b1"}, {"tags", {"x", "y"}}}, nlohmann::json::object()), "");
    EXPECT_NE(Meta::CheckUserFields({{"tags", "x"}}, nlohmann::json::object()), "");
    EXPECT_NE(Meta::CheckUserFields({{"big", std::string(Meta::kMaxUserSectionBytes, 'x')}}, nlohmann::json::object()), "");
    EXPECT_NE(Meta::CheckUserFields(nlohmann::json::array(), nlohmann::json::object()), "");

    nlohmann::json Client, User;
    bool FromRegions = false;
    std::string Why;
    EXPECT_TRUE(Meta::ParseCreateRequest({{"ModelContent", "x"}}, Client, User, FromRegions, Why));
    EXPECT_TRUE(Client.empty() && User.empty() && !FromRegions);
    EXPECT_TRUE(Meta::ParseCreateRequest({{"ClientContext", {{"client_version", "1.5.0"}}}, {"Metadata", {{"batch", "b"}}},
                                          {"CellTypesFromRegions", true}}, Client, User, FromRegions, Why));
    EXPECT_EQ(Client["client_version"], "1.5.0");
    EXPECT_EQ(User["batch"], "b");
    EXPECT_TRUE(FromRegions);
    EXPECT_FALSE(Meta::ParseCreateRequest({{"CellTypesFromRegions", true}}, Client, User, FromRegions, Why, false));
    EXPECT_FALSE(Meta::ParseCreateRequest({{"Metadata", {{"cell_types", "PN"}}}}, Client, User, FromRegions, Why));
}

TEST_F(MetadataTest, test_UpdateWritesAtomicallyAndKeepsOthers) {
    std::string Path = (fs::path(TestRoot) / "alice" / "NetmorphOutput" / "out-1" / "metadata.json").string();
    fs::create_directories(fs::path(Path).parent_path());
    ASSERT_TRUE(Meta::Update(Path, [](nlohmann::json& _Doc) {
        _Doc = Meta::NewDocument(Meta::Kind::NetmorphOutput, "out-1", "alice", "alice");
        return true;
    }));
    nlohmann::json Doc;
    ASSERT_TRUE(Meta::Read(Path, Doc));
    EXPECT_EQ(Doc["nes"]["kind"], "NetmorphOutput");
    EXPECT_EQ(Doc["nes"]["owner"], "alice");
    EXPECT_FALSE(Doc["nes"]["nes_version"].get<std::string>().empty());

    // A change that returns false leaves the file as it was.
    EXPECT_FALSE(Meta::Update(Path, [](nlohmann::json& _Doc) { _Doc["user"]["x"] = 1; return false; }));
    ASSERT_TRUE(Meta::Read(Path, Doc));
    EXPECT_FALSE(Doc["user"].contains("x"));

    // No temporary files are left behind.
    for (const auto& Entry : fs::directory_iterator(fs::path(Path).parent_path())) {
        EXPECT_EQ(Entry.path().filename().string(), "metadata.json");
    }

    // Never through a symlink.
    std::string Link = (fs::path(TestRoot) / "alice" / "link.metadata.json").string();
    fs::create_symlink(Path, Link);
    EXPECT_FALSE(Meta::Update(Link, [](nlohmann::json& _Doc) { _Doc["user"]["x"] = 1; return true; }));
}

TEST_F(MetadataTest, test_FileListsSkipMetadataAndChecksum) {
    fs::path Dir = fs::path(TestRoot) / "alice" / "NetmorphOutput" / "out-2";
    WriteFile(Dir / "model.netmorph", "abc");
    WriteFile(Dir / "run.neurons", "");
    WriteFile(Dir / "metadata.json", "{}");
    nlohmann::json Nes;
    Meta::SetFileList(Nes, Dir.string(), true);
    ASSERT_EQ(Nes["file_count"], 2);
    EXPECT_EQ(Nes["total_bytes"], 3);
    EXPECT_EQ(Nes["files"][0]["name"], "model.netmorph");
    EXPECT_EQ(Nes["files"][0]["sha256"], "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(Nes["files"][1]["name"], "run.neurons");

    nlohmann::json Counts;
    WriteFile(Dir / "sub" / "deep.bin", "12345");
    Meta::SetFileCounts(Counts, Dir.string());
    EXPECT_EQ(Counts["file_count"], 3);
    EXPECT_EQ(Counts["total_bytes"], 8);
}

TEST_F(MetadataTest, test_FindOwnerPathsAndWalk) {
    WriteFile(fs::path(TestRoot) / "alice" / "NetmorphOutput" / "out-3" / "x.txt", "x");
    WriteFile(fs::path(TestRoot) / "bob" / "SavedSimulations" / "S1.NES", "[]");
    WriteFile(fs::path(TestRoot) / "bob" / "SavedSimulations" / "S1.NES.metadata.json", "{}");
    WriteFile(fs::path(TestRoot) / "bob" / "Models" / "M1", "model");
    WriteFile(fs::path(TestRoot) / "bob" / "stray.txt", "s");

    EXPECT_EQ(Meta::FindOwner(Meta::Kind::NetmorphOutput, "out-3", "bob"), "alice");
    EXPECT_EQ(Meta::FindOwner(Meta::Kind::SavedSimulation, "S1"), "bob");
    EXPECT_EQ(Meta::FindOwner(Meta::Kind::Model, "M1", "bob"), "bob");
    EXPECT_EQ(Meta::FindOwner(Meta::Kind::Model, "nope"), "");
    EXPECT_EQ(Meta::FindOwner(Meta::Kind::Model, "../bob/Models/M1"), "");
    EXPECT_EQ(Meta::MetadataPath(Meta::Kind::SavedSimulation, "bob", "S1"),
              (fs::path(TestRoot) / "bob" / "SavedSimulations" / "S1.NES.metadata.json").string());
    EXPECT_EQ(Meta::MetadataPath(Meta::Kind::Renders, "bob", "u-1"),
              (fs::path(TestRoot) / "bob" / "Renders" / "u-1" / "metadata.json").string());

    std::set<std::string> Seen;
    std::error_code Error;
    Meta::ForEachStoredEntry("", [&](const std::string& _Owner, const std::string& _Category, const fs::directory_entry& _Entry) {
        Seen.insert(_Owner + ":" + _Category + ":" + _Entry.path().filename().string());
        return true;
    }, Error);
    EXPECT_EQ(Seen, (std::set<std::string>{"alice:NetmorphOutput:out-3", "bob:SavedSimulations:S1.NES",
                                           "bob:Models:M1", "bob:Other:stray.txt"}));

    Seen.clear();
    Meta::ForEachStoredEntry("alice", [&](const std::string& _Owner, const std::string&, const fs::directory_entry&) {
        Seen.insert(_Owner);
        return true;
    }, Error);
    EXPECT_EQ(Seen, (std::set<std::string>{"alice"}));
}

TEST_F(MetadataTest, test_WriteFileItemKeepsMarksWhenSavedAgain) {
    WriteFile(fs::path(TestRoot) / "bob" / "Models" / "M2", "model-v1");
    ASSERT_TRUE(Meta::WriteFileItem(Meta::Kind::Model, "bob", "M2", "bob", {{"client_version", "1.5.0"}},
                                    {{"batch", "b1"}}, {{"simulation", "sim-a"}}, {{"neuron_class", "LIFC"}}));
    std::string Path = Meta::MetadataPath(Meta::Kind::Model, "bob", "M2");
    ASSERT_TRUE(Meta::Update(Path, [](nlohmann::json& _Doc) {
        _Doc["do_not_delete"] = {{"value", true}, {"set_by", "bob"}};
        _Doc["user"]["note"] = "keep";
        return true;
    }));

    WriteFile(fs::path(TestRoot) / "bob" / "Models" / "M2", "model-v2!");
    ASSERT_TRUE(Meta::WriteFileItem(Meta::Kind::Model, "bob", "M2", "bob", nlohmann::json::object(),
                                    {{"batch", "b2"}}, {{"simulation", "sim-b"}}));
    nlohmann::json Doc;
    ASSERT_TRUE(Meta::Read(Path, Doc));
    EXPECT_EQ(Doc["nes"]["total_bytes"], 9);
    EXPECT_EQ(Doc["links"]["simulation"], "sim-b");
    EXPECT_EQ(Doc["user"]["batch"], "b2");
    EXPECT_EQ(Doc["user"]["note"], "keep");
    EXPECT_TRUE(Doc["do_not_delete"]["value"].get<bool>());
    EXPECT_EQ(Doc["changes"].size(), 1u);
}

TEST_F(MetadataTest, test_EnsureSectionsMarksOldItemsPartial) {
    nlohmann::json Doc = nlohmann::json::object();
    Meta::EnsureSections(Doc, Meta::Kind::SavedSimulation, "Old", "rahul");
    EXPECT_TRUE(Doc["nes"]["partial"].get<bool>());
    EXPECT_EQ(Doc["nes"]["owner"], "rahul");
    EXPECT_TRUE(Doc["user"].is_object());
    EXPECT_TRUE(Doc["changes"].is_array());
    Meta::AppendChange(Doc, "rkoene", "do_not_delete set");
    EXPECT_EQ(Doc["changes"][0]["who"], "rkoene");
}

} // namespace
