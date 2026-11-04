/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/ByteSource.h"

#include <algorithm>

namespace moa::unityfs
{

namespace
{
[[nodiscard]] bool RangeIsInside(uint64_t offset, uint64_t count, uint64_t size)
{
	return offset <= size && count <= size - offset;
}
} // namespace

MemorySource::MemorySource(std::vector<std::byte> data)
    : _data(std::move(data))
{
}

Result<void> MemorySource::Read(uint64_t offset, std::span<std::byte> output)
{
	if (!RangeIsInside(offset, output.size(), _data.size()))
	{
		return MakeError("the range {}+{} is not in the {} bytes of memory", offset, output.size(), _data.size());
	}
	std::copy_n(_data.begin() + static_cast<std::ptrdiff_t>(offset), output.size(), output.begin());
	return {};
}

Result<std::unique_ptr<FileSource>> FileSource::Open(const std::filesystem::path& path)
{
	std::error_code error;
	const auto size = std::filesystem::file_size(path, error);
	if (error)
	{
		return MakeError("cannot read the size of {}: {}", path.string(), error.message());
	}
	std::ifstream stream(path, std::ios::binary);
	if (!stream)
	{
		return MakeError("cannot open {}", path.string());
	}
	return std::make_unique<FileSource>(Key {}, std::move(stream), size);
}

FileSource::FileSource(Key /*key*/, std::ifstream stream, uint64_t size)
    : _stream(std::move(stream))
    , _size(size)
{
}

Result<void> FileSource::Read(uint64_t offset, std::span<std::byte> output)
{
	if (!RangeIsInside(offset, output.size(), _size))
	{
		return MakeError("the range {}+{} is not in the {} bytes of the file", offset, output.size(), _size);
	}
	const std::scoped_lock lock(_mutex);
	_stream.clear();
	_stream.seekg(static_cast<std::streamoff>(offset));
	_stream.read(reinterpret_cast<char*>(output.data()), static_cast<std::streamsize>(output.size()));
	if (!_stream)
	{
		return MakeError("the file read at {} for {} bytes did not complete", offset, output.size());
	}
	return {};
}

} // namespace moa::unityfs
