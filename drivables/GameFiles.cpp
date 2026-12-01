#include "nvse/GameAPI.h"
#include "GameFiles.h"
#include "Log.h"
#include <memory>
#include <new>

namespace Drivables::GameFiles
{
	constexpr UInt32 kBufferSize = 0x4000;
	constexpr UInt32 kSizeLimit = 64 << 20;
	constexpr UInt32 kVtblArchiveFile = 0x10A45FC;

	struct CloseFile
	{
		void operator()(BSFile* file) const { file->Destructor(true); }
	};

	bool Read(const char* path, uint32_t archive, std::vector<uint8_t>& out)
	{
		out.clear();
		if (!path || !*path) return false;
		//filefinder owns override/archive precedence; the caller owns the returned stream
		std::unique_ptr<BSFile, CloseFile> file(CdeclCall<BSFile*>(0xAFDF20, path, UInt32(0), kBufferSize, archive));
		if (!file) {
			Log("game files: open failed: %s (archive mask %X)", path, archive);
			return false;
		}
		const void* streamType = *reinterpret_cast<void**>(file.get());
		if (!file->IsReadable()) {
			Log("game files: stream not readable: %s (archive mask %X, vtable %p)", path, archive, streamType);
			return false;
		}
		//getsize and readbuf dispatch to the archive subclass, including decompression
		const UInt32 entrySize = file->GetSize();
		//0xAFB300 consumes the embedded name; 0xAFBBF0 clamps reads to entry size minus true file position
		//only uncompressed archive sizes include that prefix; compressed getsize is already decoded length
		const UInt32 prefix = streamType == reinterpret_cast<const void*>(kVtblArchiveFile) ? file->m_trueFilePos : 0;
		if (prefix > entrySize) {
			Log("game files: invalid archive position: %s (entry %u, position %u)", path, entrySize, prefix);
			return false;
		}
		const UInt32 size = entrySize - prefix;
		if (!size || size > kSizeLimit) {
			Log("game files: invalid size: %s (bytes %u, limit %u, vtable %p)", path, size, kSizeLimit, streamType);
			return false;
		}
		try {
			out.resize(size);
		} catch (const std::bad_alloc&) {
			Log("game files: allocation failed: %s (bytes %u)", path, size);
			return false;
		}
		//readbuf advances its own buffering/decompression state; do not adjust stream offsets
		const UInt32 got = file->ReadBuf(out.data(), size);
		if (got != size) {
			out.clear();
			Log("game files: short read: %s (expected %u, got %u, vtable %p)", path, size, got, streamType);
			return false;
		}
		Log("game files: read %s (%u bytes, prefix %u, vtable %p)", path, got, prefix, streamType);
		return true;
	}
}
