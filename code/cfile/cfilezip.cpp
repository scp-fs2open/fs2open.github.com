/* ShivanSpS - ZIP Parser for FSO */

#include "cfile/cfilepack.h"

#include <algorithm>
#include <array>

namespace {

constexpr uint32_t ZIP_LOCAL_HEADER = 0x04034b50;
constexpr uint32_t ZIP_CENTRAL_HEADER = 0x02014b50;
constexpr uint32_t ZIP_CENTRAL_SIGNATURE = 0x05054b50;
constexpr uint32_t ZIP_END_RECORD = 0x06054b50;
constexpr uint32_t ZIP64_END_LOCATOR = 0x07064b50;
constexpr uint32_t ZIP64_END_RECORD = 0x06064b50;
constexpr uint16_t ZIP64_EXTRA_FIELD = 0x0001;
constexpr uint16_t ZIP_STORE_FLAGS = 0x0808; // UTF-8 name and data descriptor
constexpr size_t ZIP_CENTRAL_HEADER_SIZE = 46;

uint16_t le16(const uint8_t* bytes)
{
	return static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
}

uint32_t le32(const uint8_t* bytes)
{
	return le16(bytes) | (static_cast<uint32_t>(le16(bytes + 2)) << 16);
}

uint64_t le64(const uint8_t* bytes)
{
	return le32(bytes) | (static_cast<uint64_t>(le32(bytes + 4)) << 32);
}

struct ZipDirectory {
	uint64_t offset;
	uint64_t size;
	uint64_t entries;
};

bool directory_fits(const ZipDirectory& directory, uint64_t end)
{
	return directory.offset <= end && directory.size == end - directory.offset &&
	       directory.entries <= directory.size / ZIP_CENTRAL_HEADER_SIZE;
}

bool read_end_record(FILE* fp, const uint8_t* record, uint64_t offset, ZipDirectory& directory)
{
	if (le16(record + 4) != 0 || le16(record + 6) != 0 || le16(record + 8) != le16(record + 10)) {
		return false; // Split archive
	}
	directory = {le32(record + 16), le32(record + 12), le16(record + 10)};
	if (directory_fits(directory, offset)) {
		return true;
	}

	std::array<uint8_t, 20> locator;
	if (offset < locator.size() || !cf_pack_read_at(fp, offset - locator.size(), locator.data(), locator.size()) ||
	    le32(locator.data()) != ZIP64_END_LOCATOR || le32(locator.data() + 4) != 0 || le32(locator.data() + 16) != 1) {
		return false;
	}

	const auto record_offset = le64(locator.data() + 8);
	const auto locator_offset = offset - locator.size();
	std::array<uint8_t, 56> zip64;
	if (record_offset > locator_offset || locator_offset - record_offset < zip64.size() ||
	    !cf_pack_read_at(fp, record_offset, zip64.data(), zip64.size()) ||
	    le32(zip64.data()) != ZIP64_END_RECORD || le64(zip64.data() + 4) != locator_offset - record_offset - 12 ||
	    le32(zip64.data() + 16) != 0 || le32(zip64.data() + 20) != 0 ||
	    le64(zip64.data() + 24) != le64(zip64.data() + 32)) {
		return false;
	}
	directory = {le64(zip64.data() + 48), le64(zip64.data() + 40), le64(zip64.data() + 32)};
	return directory_fits(directory, record_offset);
}

bool find_directory(FILE* fp, uint64_t file_size, ZipDirectory& directory)
{
	constexpr size_t end_record_size = 22;
	if (file_size < end_record_size) {
		return false;
	}
	const auto tail_size = static_cast<size_t>(std::min<uint64_t>(file_size, end_record_size + UINT16_MAX));
	SCP_vector<uint8_t> tail(tail_size);
	const auto tail_offset = file_size - tail_size;
	if (!cf_pack_read_at(fp, tail_offset, tail.data(), tail.size())) {
		return false;
	}
	for (size_t i = tail.size() - end_record_size + 1; i != 0;) {
		const auto record = tail.data() + --i;
		if (le32(record) == ZIP_END_RECORD && le16(record + 20) == tail.size() - i - end_record_size &&
		    read_end_record(fp, record, tail_offset + i, directory)) {
			return true;
		}
	}
	return false;
}

struct ZipMember {
	uint64_t size;
	uint64_t stored_size;
	uint64_t local_offset;
	uint32_t disk;
};

bool read_zip64_extra(FILE* fp, uint64_t offset, size_t size, ZipMember& member)
{
	SCP_vector<uint8_t> extra(size);
	if (extra.empty() || !cf_pack_read_at(fp, offset, extra.data(), extra.size())) {
		return false;
	}
	for (size_t pos = 0; extra.size() - pos >= 4;) {
		const auto id = le16(extra.data() + pos);
		const auto length = le16(extra.data() + pos + 2);
		pos += 4;
		if (length > extra.size() - pos) {
			return false;
		}
		if (id == ZIP64_EXTRA_FIELD) {
			const auto end = pos + length;
			// The ZIP64 extra field contains only the values that overflowed their legacy fields.
			for (auto field : {&member.size, &member.stored_size, &member.local_offset}) {
				if (*field == UINT32_MAX) {
					if (end - pos < 8) {
						return false;
					}
					*field = le64(extra.data() + pos);
					pos += 8;
				}
			}
			if (member.disk == UINT16_MAX) {
				if (end - pos < 4) {
					return false;
				}
				member.disk = le32(extra.data() + pos);
			}
			return true;
		}
		pos += length;
	}
	return false;
}

bool get_data_offset(FILE* fp, const ZipMember& member, uint64_t directory_offset, uint16_t flags,
                     const SCP_string& path, uint64_t& data_offset)
{
	std::array<uint8_t, 30> local;
	if (member.local_offset > directory_offset || directory_offset - member.local_offset < local.size() ||
	    !cf_pack_read_at(fp, member.local_offset, local.data(), local.size()) ||
	    le32(local.data()) != ZIP_LOCAL_HEADER || le16(local.data() + 6) != flags || le16(local.data() + 8) != 0 ||
	    le16(local.data() + 26) != path.size()) {
		return false;
	}
	const auto name_offset = member.local_offset + local.size();
	// The local extra field can differ in length from the central directory's extra field.
	data_offset = name_offset + path.size() + le16(local.data() + 28);
	if (data_offset > directory_offset || member.size > directory_offset - data_offset) {
		return false;
	}
	SCP_string local_path(path.size(), '\0');
	return cf_pack_read_at(fp, name_offset, local_path.data(), local_path.size()) && local_path == path;
}

time_t zip_mtime(uint16_t date, uint16_t time)
{
	if (date == 0) {
		return 0;
	}
	std::tm stamp{};
	stamp.tm_year = 80 + (date >> 9);
	stamp.tm_mon = ((date >> 5) & 15) - 1;
	stamp.tm_mday = date & 31;
	stamp.tm_hour = time >> 11;
	stamp.tm_min = (time >> 5) & 63;
	stamp.tm_sec = (time & 31) * 2;
	stamp.tm_isdst = -1;
	return std::mktime(&stamp);
}

} // namespace

bool cf_read_zip_index(FILE* fp, SCP_vector<CFilePackEntry>& entries, size_t& unsupported_members)
{
	unsupported_members = 0;
	if (cf_stdio_seek(fp, 0, SEEK_END) != 0) {
		return false;
	}
	const auto file_size = cf_stdio_tell(fp);
	ZipDirectory directory;
	if (file_size < 0 || !find_directory(fp, static_cast<uint64_t>(file_size), directory)) {
		return false;
	}

	auto cursor = directory.offset;
	const auto end = cursor + directory.size;
	for (uint64_t i = 0; i < directory.entries; ++i) {
		std::array<uint8_t, ZIP_CENTRAL_HEADER_SIZE> header;
		if (end - cursor < header.size() || !cf_pack_read_at(fp, cursor, header.data(), header.size()) ||
		    le32(header.data()) != ZIP_CENTRAL_HEADER) {
			return false;
		}
		const auto name_offset = cursor + header.size();
		const auto name_size = le16(header.data() + 28);
		const auto extra_size = le16(header.data() + 30);
		cursor = name_offset + name_size + extra_size + le16(header.data() + 32);
		if (cursor > end) {
			return false;
		}

		const auto flags = le16(header.data() + 8);
		const auto attributes = le32(header.data() + 38);
		const auto file_type = (attributes >> 16) & 0170000;
		if (name_size == 0 || (attributes & 0x18) != 0 || (file_type != 0 && file_type != 0100000)) {
			continue;
		}
		SCP_string path(name_size, '\0');
		if (!cf_pack_read_at(fp, name_offset, path.data(), path.size())) {
			return false;
		}
		if (path.back() == '/' || path.back() == '\\') {
			continue;
		}
		if (le16(header.data() + 10) != 0 || (flags & ~ZIP_STORE_FLAGS) != 0) {
			++unsupported_members;
			continue;
		}

		ZipMember member{le32(header.data() + 24), le32(header.data() + 20), le32(header.data() + 42),
		                 le16(header.data() + 34)};
		if ((member.size == UINT32_MAX || member.stored_size == UINT32_MAX || member.local_offset == UINT32_MAX ||
		     member.disk == UINT16_MAX) && !read_zip64_extra(fp, name_offset + name_size, extra_size, member)) {
			return false;
		}
		uint64_t data_offset;
		if (member.disk != 0 || member.size != member.stored_size ||
		    !get_data_offset(fp, member, directory.offset, flags, path, data_offset)) {
			return false;
		}
		entries.push_back({std::move(path), data_offset, member.size,
		                   zip_mtime(le16(header.data() + 14), le16(header.data() + 12))});
	}

	// A central directory may end with a digital signature record.
	std::array<uint8_t, 6> signature;
	return cursor == end || (end - cursor >= signature.size() &&
	                         cf_pack_read_at(fp, cursor, signature.data(), signature.size()) &&
	                         le32(signature.data()) == ZIP_CENTRAL_SIGNATURE &&
	                         le16(signature.data() + 4) == end - cursor - signature.size());
}
