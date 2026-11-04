/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

#include <moa/common/Result.h>

namespace moa::unityfs
{

/// A source of bytes that a reader can read at any position. A bundle can be larger than memory, so the reader asks
/// for each range that it needs.
class ByteSource
{
public:
	virtual ~ByteSource() = default;

	[[nodiscard]] virtual uint64_t Size() const = 0;

	/// Fill the output with the bytes that start at the offset. Return an error if the range is not in the source.
	virtual Result<void> Read(uint64_t offset, std::span<std::byte> output) = 0;
};

/// Bytes in memory. The source keeps its own copy.
class MemorySource final: public ByteSource
{
public:
	explicit MemorySource(std::vector<std::byte> data);

	[[nodiscard]] uint64_t Size() const override { return _data.size(); }
	Result<void> Read(uint64_t offset, std::span<std::byte> output) override;

private:
	std::vector<std::byte> _data;
};

/// Bytes in a file. Reads from more than one thread are safe.
class FileSource final: public ByteSource
{
	struct Key
	{
		explicit Key() = default;
	};

public:
	[[nodiscard]] static Result<std::unique_ptr<FileSource>> Open(const std::filesystem::path& path);

	/// Use `Open`. Only `Open` can make the key.
	FileSource(Key key, std::ifstream stream, uint64_t size);

	[[nodiscard]] uint64_t Size() const override { return _size; }
	Result<void> Read(uint64_t offset, std::span<std::byte> output) override;

private:
	std::mutex _mutex;
	std::ifstream _stream;
	uint64_t _size;
};

/// A read-only memory map of a whole file. A read copies from the map, and `View` gives the bytes with no copy. The
/// operating system loads only the pages that a reader touches, so a 7 GB bundle opens at once.
class MappedFileSource final: public ByteSource
{
	struct Key
	{
		explicit Key() = default;
	};

public:
	struct Mapping;

	/// Map the file. Return an error on a platform with no memory maps (the web), or if the map fails.
	[[nodiscard]] static Result<std::unique_ptr<MappedFileSource>> Open(const std::filesystem::path& path);

	/// Use `Open`. Only `Open` can make the key.
	MappedFileSource(Key key, std::unique_ptr<Mapping> mapping);
	~MappedFileSource() override;

	[[nodiscard]] uint64_t Size() const override;
	Result<void> Read(uint64_t offset, std::span<std::byte> output) override;

	/// Return all the bytes of the file. The view stays valid while the source exists.
	[[nodiscard]] std::span<const std::byte> View() const;

private:
	std::unique_ptr<Mapping> _mapping;
};

/// Open a file for random reads: a memory map where the platform has one, otherwise reads through a stream.
[[nodiscard]] Result<std::unique_ptr<ByteSource>> OpenFileSource(const std::filesystem::path& path);

} // namespace moa::unityfs
