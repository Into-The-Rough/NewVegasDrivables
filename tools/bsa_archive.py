import struct
import zlib


class BSAReader:
    def __init__(self, filepath):
        self.filepath = filepath
        self.files = {}  #lowercase path -> (offset, size, compressed)
        self._archive_compressed = False
        self._embed_names = False
        self._index(filepath)

    def _index(self, filepath):
        with open(filepath, "rb") as f:
            magic = f.read(4)
            if magic != b'BSA\x00':
                raise ValueError(f"Not a BSA file: {filepath}")

            version, folder_offset, archive_flags, folder_count, file_count, \
                total_folder_name_len, total_file_name_len, file_flags, padding = \
                struct.unpack('<IIIIIIIHH', f.read(32))

            if version != 104:
                raise ValueError(f"Unsupported BSA version {version}")

            self._archive_compressed = bool(archive_flags & 0x4)
            self._embed_names = bool(archive_flags & 0x100)
            has_folder_names = bool(archive_flags & 0x1)
            has_file_names = bool(archive_flags & 0x2)

            #read folder records
            folders = []
            for _ in range(folder_count):
                name_hash, fcount, offset = struct.unpack('<QII', f.read(16))
                actual_offset = offset - total_file_name_len
                folders.append((name_hash, fcount, actual_offset))

            #read folder names + file records
            file_records = []  #(folder_name, file_hash, size_raw, offset)
            for _, fcount, offset in folders:
                folder_name = ""
                if has_folder_names:
                    name_len = struct.unpack('B', f.read(1))[0]
                    folder_name = f.read(name_len).rstrip(b'\x00').decode('ascii', errors='replace')

                for _ in range(fcount):
                    file_hash, size_raw, data_offset = struct.unpack('<QII', f.read(16))
                    file_records.append((folder_name, file_hash, size_raw, data_offset))

            #read file names
            file_names = []
            if has_file_names:
                names_blob = f.read(total_file_name_len)
                pos = 0
                for _ in range(file_count):
                    end = names_blob.index(b'\x00', pos)
                    file_names.append(names_blob[pos:end].decode('ascii', errors='replace'))
                    pos = end + 1

            #build index
            for idx, (folder, file_hash, size_raw, data_offset) in enumerate(file_records):
                fname = file_names[idx] if idx < len(file_names) else ""
                full_path = f"{folder}\\{fname}".lower() if folder else fname.lower()

                toggle = bool(size_raw & 0x40000000)
                actual_size = size_raw & 0x3FFFFFFF
                is_compressed = self._archive_compressed ^ toggle

                self.files[full_path] = (data_offset, actual_size, is_compressed)

    def has_file(self, path):
        key = path.lower().replace("/", "\\")
        return key in self.files

    def extract(self, path):
        """Extract a file's bytes. Returns bytes or None."""
        key = path.lower().replace("/", "\\")
        entry = self.files.get(key)
        if not entry:
            return None

        offset, size, compressed = entry
        with open(self.filepath, "rb") as f:
            f.seek(offset)
            #skip embedded name if present
            if self._embed_names:
                name_len = struct.unpack('B', f.read(1))[0]
                f.seek(name_len, 1)
                size -= (1 + name_len)

            if compressed:
                orig_size = struct.unpack('<I', f.read(4))[0]
                data = zlib.decompress(f.read(size - 4), bufsize=orig_size)
            else:
                data = f.read(size)

        return data

