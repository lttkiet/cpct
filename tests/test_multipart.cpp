#include <gtest/gtest.h>
#include "compress/types.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace compress {
    std::vector<std::string> find_multipart_parts(const std::string& primary_path);
    std::string multipart_filename(const std::string& base_path, int part_index,
                                    MultipartMode mode, const std::string& format_ext);
    namespace detail {
        uint64_t parse_size_suffix(const std::string& s);
    }
}

using namespace compress;

TEST(MultipartTest, ParseSizeSuffix) {
    EXPECT_EQ(detail::parse_size_suffix("1K"), 1024ULL);
    EXPECT_EQ(detail::parse_size_suffix("1KB"), 1024ULL);
    EXPECT_EQ(detail::parse_size_suffix("10M"), 10ULL * 1024 * 1024);
    EXPECT_EQ(detail::parse_size_suffix("10MB"), 10ULL * 1024 * 1024);
    EXPECT_EQ(detail::parse_size_suffix("2G"), 2ULL * 1024 * 1024 * 1024);
    EXPECT_EQ(detail::parse_size_suffix("2GB"), 2ULL * 1024 * 1024 * 1024);
    EXPECT_EQ(detail::parse_size_suffix("512B"), 512ULL);
    EXPECT_EQ(detail::parse_size_suffix("512"), 512ULL);
    EXPECT_EQ(detail::parse_size_suffix("0"), 0ULL);
    EXPECT_EQ(detail::parse_size_suffix(""), 0ULL);
    EXPECT_EQ(detail::parse_size_suffix("M"), 0ULL);
    EXPECT_EQ(detail::parse_size_suffix("10XYZ"), 0ULL);
}

TEST(MultipartTest, MultipartFilenames) {
    // ZIP split mode: first part
    std::string name = multipart_filename("archive.zip", 1, MultipartMode::SPLIT, ".zip");
    EXPECT_NE(name.find(".z01"), std::string::npos) << name;
    EXPECT_EQ(name, "archive.z01");

    // RAR volume mode
    std::string rarname = multipart_filename("archive.rar", 0, MultipartMode::RAR_VOLUME, ".rar");
    EXPECT_EQ(rarname, "archive.part1.rar");

    rarname = multipart_filename("archive.rar", 1, MultipartMode::RAR_VOLUME, ".rar");
    EXPECT_EQ(rarname, "archive.part2.rar");
}

TEST(MultipartTest, FindMultipartZipParts) {
    fs::path dir = fs::temp_directory_path() / "cpct_multipart_find_test";
    fs::remove_all(dir);
    fs::create_directories(dir);

    std::ofstream((dir / "arc.z01").string()) << "p1";
    std::ofstream((dir / "arc.z02").string()) << "p2";
    std::ofstream((dir / "arc.zip").string()) << "p3";

    auto parts = find_multipart_parts((dir / "arc.zip").string());
    ASSERT_EQ(parts.size(), 3U);
    EXPECT_EQ(fs::path(parts[0]).filename(), "arc.z01");
    EXPECT_EQ(fs::path(parts[1]).filename(), "arc.z02");
    EXPECT_EQ(fs::path(parts[2]).filename(), "arc.zip");

    fs::remove_all(dir);
}
