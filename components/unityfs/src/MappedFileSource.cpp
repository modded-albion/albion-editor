/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <algorithm>

#include "moa/unityfs/ByteSource.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace moa::unityfs
{

#if defined(_WIN32)

/// The handles of the map. The destructor closes them in the reverse order of creation.
struct MappedFileSource::Mapping
{
	HANDLE file = INVALID_HANDLE_VALUE;
	HANDLE mapping = nullptr;
	const std::byte* data = nullptr;
	uint64_t size = 0;

	Mapping() = default;
	Mapping(const Mapping&) = delete;
	Mapping& operator=(const Mapping&) = delete;
	~Mapping()
	{
		if (data != nullptr)
		{
			UnmapViewOfFile(data);
		}
		if (mapping != nullptr)
		{
			CloseHandle(mapping);
		}
		if (file != INVALID_HANDLE_VALUE)
		{
			CloseHandle(file);
		}
	}
};

Result<std::unique_ptr<MappedFileSource>> MappedFileSource::Open(const std::filesystem::path& path)
{
	auto mapping = std::make_unique<Mapping>();
	mapping->file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
	                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS, nullptr);
	if (mapping->file == INVALID_HANDLE_VALUE)
	{
		return MakeError("cannot open {} (error {})", path.string(), GetLastError());
	}
	LARGE_INTEGER size {};
	if (!GetFileSizeEx(mapping->file, &size))
	{
		return MakeError("cannot read the size of {} (error {})", path.string(), GetLastError());
	}
	mapping->size = static_cast<uint64_t>(size.QuadPart);
	// Windows cannot map an empty file. An empty file needs no map.
	if (mapping->size > 0)
	{
		mapping->mapping = CreateFileMappingW(mapping->file, nullptr, PAGE_READONLY, 0, 0, nullptr);
		if (mapping->mapping == nullptr)
		{
			return MakeError("cannot map {} (error {})", path.string(), GetLastError());
		}
		mapping->data = static_cast<const std::byte*>(MapViewOfFile(mapping->mapping, FILE_MAP_READ, 0, 0, 0));
		if (mapping->data == nullptr)
		{
			return MakeError("cannot map a view of {} (error {})", path.string(), GetLastError());
		}
	}
	return std::make_unique<MappedFileSource>(Key {}, std::move(mapping));
}

#elif !defined(__EMSCRIPTEN__)

/// The file descriptor and the map. The destructor removes the map and closes the file.
struct MappedFileSource::Mapping
{
	int file = -1;
	const std::byte* data = nullptr;
	uint64_t size = 0;

	Mapping() = default;
	Mapping(const Mapping&) = delete;
	Mapping& operator=(const Mapping&) = delete;
	~Mapping()
	{
		if (data != nullptr)
		{
			munmap(const_cast<std::byte*>(data), static_cast<size_t>(size));
		}
		if (file >= 0)
		{
			close(file);
		}
	}
};

Result<std::unique_ptr<MappedFileSource>> MappedFileSource::Open(const std::filesystem::path& path)
{
	auto mapping = std::make_unique<Mapping>();
	mapping->file = open(path.c_str(), O_RDONLY);
	if (mapping->file < 0)
	{
		return MakeError("cannot open {}", path.string());
	}
	struct stat status {};
	if (fstat(mapping->file, &status) != 0)
	{
		return MakeError("cannot read the size of {}", path.string());
	}
	mapping->size = static_cast<uint64_t>(status.st_size);
	if (mapping->size > 0)
	{
		auto* data = mmap(nullptr, static_cast<size_t>(mapping->size), PROT_READ, MAP_PRIVATE, mapping->file, 0);
		if (data == MAP_FAILED)
		{
			return MakeError("cannot map {}", path.string());
		}
		mapping->data = static_cast<const std::byte*>(data);
	}
	return std::make_unique<MappedFileSource>(Key {}, std::move(mapping));
}

#else

/// The web has no memory maps of local files. The browser build reads a picked file through another source.
struct MappedFileSource::Mapping
{
	const std::byte* data = nullptr;
	uint64_t size = 0;
};

Result<std::unique_ptr<MappedFileSource>> MappedFileSource::Open(const std::filesystem::path& path)
{
	return MakeError("this platform has no memory maps: {}", path.string());
}

#endif

MappedFileSource::MappedFileSource(Key /*key*/, std::unique_ptr<Mapping> mapping)
    : _mapping(std::move(mapping))
{
}

MappedFileSource::~MappedFileSource() = default;

uint64_t MappedFileSource::Size() const
{
	return _mapping->size;
}

std::span<const std::byte> MappedFileSource::View() const
{
	return {_mapping->data, static_cast<size_t>(_mapping->size)};
}

Result<void> MappedFileSource::Read(uint64_t offset, std::span<std::byte> output)
{
	if (offset > _mapping->size || output.size() > _mapping->size - offset)
	{
		return MakeError("the range {}+{} is not in the {} bytes of the map", offset, output.size(), _mapping->size);
	}
	std::copy_n(_mapping->data + offset, output.size(), output.begin());
	return {};
}

Result<std::unique_ptr<ByteSource>> OpenFileSource(const std::filesystem::path& path)
{
	if (auto mapped = MappedFileSource::Open(path); mapped)
	{
		return std::unique_ptr<ByteSource>(std::move(*mapped));
	}
	auto file = FileSource::Open(path);
	if (!file)
	{
		return file.GetError();
	}
	return std::unique_ptr<ByteSource>(std::move(*file));
}

} // namespace moa::unityfs
