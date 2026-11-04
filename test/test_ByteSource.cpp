/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>

#include <filesystem>
#include <fstream>
#include <vector>

#include <gtest/gtest.h>
#include <moa/unityfs/ByteSource.h>

using namespace moa::unityfs;

namespace
{
/// A file in the temporary folder that the test writes, and removes at the end.
class TemporaryFile
{
public:
	explicit TemporaryFile(const std::vector<std::byte>& data)
	    : _path(std::filesystem::temp_directory_path() / ("moa_bytesource_" + std::to_string(data.size()) + ".bin"))
	{
		std::ofstream file(_path, std::ios::binary);
		file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
	}
	~TemporaryFile()
	{
		std::error_code error;
		std::filesystem::remove(_path, error);
	}
	TemporaryFile(const TemporaryFile&) = delete;
	TemporaryFile& operator=(const TemporaryFile&) = delete;

	[[nodiscard]] const std::filesystem::path& Path() const { return _path; }

private:
	std::filesystem::path _path;
};

std::vector<std::byte> Pattern(size_t size)
{
	std::vector<std::byte> data(size);
	for (size_t i = 0; i < size; ++i)
	{
		data[i] = static_cast<std::byte>((i * 31) & 0xff);
	}
	return data;
}
} // namespace

TEST(MappedFileSource, ReadsTheSameBytesAsTheFile)
{
	const auto data = Pattern(100'000);
	const TemporaryFile file(data);
	{
		auto source = MappedFileSource::Open(file.Path());
		ASSERT_TRUE(source) << source.GetError().message;
		EXPECT_EQ((*source)->Size(), data.size());
		ASSERT_EQ((*source)->View().size(), data.size());
		EXPECT_TRUE(std::equal(data.begin(), data.end(), (*source)->View().begin()));

		std::vector<std::byte> part(1000);
		ASSERT_TRUE((*source)->Read(98'000, part));
		EXPECT_TRUE(std::equal(part.begin(), part.end(), data.begin() + 98'000));
		EXPECT_FALSE((*source)->Read(99'500, part));
	}
}

TEST(MappedFileSource, MapsAnEmptyFile)
{
	const TemporaryFile file({});
	auto source = MappedFileSource::Open(file.Path());
	ASSERT_TRUE(source) << source.GetError().message;
	EXPECT_EQ((*source)->Size(), 0u);
	EXPECT_TRUE((*source)->View().empty());
}

TEST(MappedFileSource, RefusesAFileThatIsNotThere)
{
	EXPECT_FALSE(MappedFileSource::Open(std::filesystem::temp_directory_path() / "moa_no_such_file.bin"));
	EXPECT_FALSE(OpenFileSource(std::filesystem::temp_directory_path() / "moa_no_such_file.bin"));
}

TEST(OpenFileSource, ReadsLikeFileSource)
{
	const auto data = Pattern(5000);
	const TemporaryFile file(data);
	auto best = OpenFileSource(file.Path());
	auto stream = FileSource::Open(file.Path());
	ASSERT_TRUE(best && stream);
	std::vector<std::byte> a(4000);
	std::vector<std::byte> b(4000);
	ASSERT_TRUE((*best)->Read(500, a));
	ASSERT_TRUE((*stream)->Read(500, b));
	EXPECT_EQ(a, b);
}
