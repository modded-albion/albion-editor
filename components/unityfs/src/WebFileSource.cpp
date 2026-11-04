/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/WebFileSource.h"

#include <emscripten.h>

// The JavaScript side keeps the picked File in Module.moaPickedFile. Offsets and sizes go as doubles, which hold every
// integer up to 2^53, so files larger than 4 GB work.

// clang-format off
EM_JS(void, moa_request_pick, (const char* accept), {
	const input = document.createElement("input");
	input.type = "file";
	input.accept = UTF8ToString(accept);
	input.onchange = () => {
		if (input.files.length > 0) {
			Module.moaPickedFile = input.files[0];
			Module.moaPickReady = true;
		}
	};
	input.click();
});

EM_JS(int, moa_poll_pick, (), {
	if (Module.moaPickReady) {
		Module.moaPickReady = false;
		return 1;
	}
	return 0;
});

EM_JS(double, moa_picked_size, (), {
	return Module.moaPickedFile ? Module.moaPickedFile.size : -1;
});

EM_JS(char*, moa_picked_name, (), {
	return stringToNewUTF8(Module.moaPickedFile ? Module.moaPickedFile.name : "");
});

EM_ASYNC_JS(int, moa_read_picked, (double offset, void* output, double size), {
	try {
		const file = Module.moaPickedFile;
		const buffer = await file.slice(offset, offset + size).arrayBuffer();
		if (buffer.byteLength !== size) {
			return 0;
		}
		HEAPU8.set(new Uint8Array(buffer), output);
		return 1;
	} catch (error) {
		console.error("moa_read_picked", error);
		return 0;
	}
});
// clang-format on

namespace moa::unityfs
{

void WebFileSource::RequestPick(const std::string& accept)
{
	moa_request_pick(accept.c_str());
}

bool WebFileSource::PollPick()
{
	return moa_poll_pick() != 0;
}

std::string WebFileSource::PickedName()
{
	auto* name = moa_picked_name();
	std::string result(name);
	free(name);
	return result;
}

Result<std::unique_ptr<WebFileSource>> WebFileSource::OpenPicked()
{
	const auto size = moa_picked_size();
	if (size < 0)
	{
		return MakeError("the user picked no file");
	}
	return std::make_unique<WebFileSource>(Key {}, static_cast<uint64_t>(size));
}

WebFileSource::WebFileSource(Key /*key*/, uint64_t size)
    : _size(size)
{
}

Result<void> WebFileSource::Read(uint64_t offset, std::span<std::byte> output)
{
	if (offset > _size || output.size() > _size - offset)
	{
		return MakeError("the range {}+{} is not in the {} bytes of the file", offset, output.size(), _size);
	}
	if (output.empty())
	{
		return {};
	}
	if (moa_read_picked(static_cast<double>(offset), output.data(), static_cast<double>(output.size())) == 0)
	{
		return MakeError("the browser did not read {}+{} of the file", offset, output.size());
	}
	return {};
}

} // namespace moa::unityfs
