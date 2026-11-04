/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <memory>
#include <span>
#include <string>

#include <moa/common/Result.h>

#include "ByteSource.h"

namespace moa::unityfs
{

/// A file that the user picks in the browser. The file stays in the browser: each read copies only the range that it
/// asks for into the memory of the program, so a file larger than that memory (data.unity3d is 7.3 GB) works.
///
/// A read waits for the browser (Blob.slice and arrayBuffer). The program must link with Asyncify, so that the call
/// stack of the read can wait without a second thread.
///
/// Only the browser build has this class. The desktop builds use MappedFileSource.
class WebFileSource final: public ByteSource
{
	struct Key
	{
		explicit Key() = default;
	};

public:
	/// Show the file prompt of the browser. Call it from the frame that handles the click of the user, because the
	/// browser shows the prompt only soon after an action of the user.
	static void RequestPick(const std::string& accept);

	/// Return true one time after the user picks a file. The file stays the picked file until the next pick.
	[[nodiscard]] static bool PollPick();

	/// Return the name of the picked file, or an empty text.
	[[nodiscard]] static std::string PickedName();

	/// Make a source for the picked file. Return an error if the user picked no file.
	[[nodiscard]] static Result<std::unique_ptr<WebFileSource>> OpenPicked();

	/// Use `OpenPicked`. Only `OpenPicked` can make the key.
	WebFileSource(Key key, uint64_t size);

	[[nodiscard]] uint64_t Size() const override { return _size; }
	Result<void> Read(uint64_t offset, std::span<std::byte> output) override;

private:
	uint64_t _size;
};

} // namespace moa::unityfs
