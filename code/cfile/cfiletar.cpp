/* ShivanSpS - TAR Parser for FSO */

#include "cfile/cfilepack.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <string_view>

namespace {

constexpr size_t TAR_BLOCK_SIZE = 512;
constexpr uint64_t TAR_METADATA_LIMIT = 1024 * 1024;
using TarBlock = std::array<char, TAR_BLOCK_SIZE>;

std::string_view tar_string(const char* field, size_t width)
{
	const auto end = static_cast<const char*>(std::memchr(field, '\0', width));
	return {field, end ? static_cast<size_t>(end - field) : width};
}

bool read_number(std::string_view field, unsigned base, uint64_t& value)
{
	value = 0;
	for (const char c : field) {
		const auto digit = static_cast<unsigned>(c - '0');
		if (digit >= base || value > (UINT64_MAX - digit) / base) {
			return false;
		}
		value = value * base + digit;
	}
	return !field.empty();
}

bool read_tar_number(const char* field, size_t width, uint64_t& value)
{
	if (static_cast<unsigned char>(field[0]) == 0x80) {
		// GNU tar stores large positive values as big-endian binary with a marker byte.
		value = 0;
		for (size_t i = 1; i < width; ++i) {
			if (value > (UINT64_MAX >> 8)) {
				return false;
			}
			value = (value << 8) | static_cast<unsigned char>(field[i]);
		}
		return true;
	}
	const auto text = tar_string(field, width);
	const auto first = text.find_first_not_of(' ');
	if (first == std::string_view::npos) {
		value = 0;
		return true;
	}
	return read_number(text.substr(first, text.find_last_not_of(' ') - first + 1), 8, value);
}

bool valid_header(const TarBlock& header)
{
	constexpr size_t checksum_offset = 148;
	constexpr size_t checksum_size = 8;
	uint64_t expected;
	if (!read_tar_number(header.data() + checksum_offset, checksum_size, expected)) {
		return false;
	}
	unsigned checksum = 0;
	for (size_t i = 0; i < header.size(); ++i) {
		checksum += (i >= checksum_offset && i < checksum_offset + checksum_size)
		                ? static_cast<unsigned char>(' ')
		                : static_cast<unsigned char>(header[i]);
	}
	return checksum == expected;
}

struct TarAttributes {
	SCP_string path;
	std::optional<uint64_t> size;
	bool sparse = false;
};

bool read_pax_attributes(std::string_view data, TarAttributes& attrs)
{
	while (!data.empty()) {
		const auto space = data.find(' ');
		uint64_t length;
		if (space == std::string_view::npos || !read_number(data.substr(0, space), 10, length) ||
		    length > data.size() || length <= space + 2 || data[static_cast<size_t>(length) - 1] != '\n') {
			return false;
		}
		const auto record = data.substr(space + 1, static_cast<size_t>(length) - space - 2);
		const auto equal = record.find('=');
		if (equal == std::string_view::npos || equal == 0) {
			return false;
		}
		const auto key = record.substr(0, equal);
		const auto value = record.substr(equal + 1);
		if (key == "path") {
			attrs.path.assign(value.data(), value.size());
		} else if (key == "size") {
			uint64_t size;
			if (!read_number(value, 10, size)) {
				return false;
			}
			attrs.size = size;
		} else if (key.substr(0, 11) == "GNU.sparse." || key == "SCHILY.realsize") {
			attrs.sparse = true;
		}
		data.remove_prefix(static_cast<size_t>(length));
	}
	return true;
}

SCP_string member_path(const TarBlock& header)
{
	const auto name = tar_string(header.data(), 100);
	SCP_string result;
	// Only the POSIX ustar layout uses this part of the header as a path prefix.
	if (std::memcmp(header.data() + 257, "ustar\0", 6) == 0) {
		const auto prefix = tar_string(header.data() + 345, 155);
		if (!prefix.empty()) {
			result.assign(prefix.data(), prefix.size());
			result += '/';
		}
	}
	result.append(name.data(), name.size());
	return result;
}

bool zero_block(const TarBlock& header)
{
	return std::all_of(header.begin(), header.end(), [](char c) { return c == '\0'; });
}

} // namespace

bool cf_read_tar_index(FILE* fp, SCP_vector<CFilePackEntry>& entries)
{
	if (cf_stdio_seek(fp, 0, SEEK_END) != 0) {
		return false;
	}
	const auto length = cf_stdio_tell(fp);
	if (length < 0) {
		return false;
	}
	const auto end = static_cast<uint64_t>(length);
	TarAttributes attrs;
	for (uint64_t offset = 0; end - offset >= TAR_BLOCK_SIZE;) {
		TarBlock header;
		if (!cf_pack_read_at(fp, offset, header.data(), header.size())) {
			return false;
		}
		const auto data_offset = offset + TAR_BLOCK_SIZE;
		if (zero_block(header)) {
			return end - data_offset >= TAR_BLOCK_SIZE &&
			       cf_pack_read_at(fp, data_offset, header.data(), header.size()) && zero_block(header);
		}

		const char type = header[156];
		uint64_t size;
		if (!valid_header(header) || !read_tar_number(header.data() + 124, 12, size) || type == 'S') {
			return false;
		}
		const bool metadata = type == 'x' || type == 'g' || type == 'L' || type == 'K';
		if (!metadata && attrs.size) {
			size = *attrs.size;
		}
		if (size > end - data_offset) {
			return false;
		}
		const auto padding = (TAR_BLOCK_SIZE - size % TAR_BLOCK_SIZE) % TAR_BLOCK_SIZE;
		if (padding > end - data_offset - size) {
			return false;
		}
		offset = data_offset + size + padding;

		if (type == 'x' || type == 'L') {
			if (size == 0 || size > TAR_METADATA_LIMIT) {
				return false;
			}
			SCP_string data(static_cast<size_t>(size), '\0');
			if (!cf_pack_read_at(fp, data_offset, data.data(), data.size())) {
				return false;
			}
			if (type == 'L') {
				data.resize(tar_string(data.data(), data.size()).size());
				attrs.path = std::move(data);
			} else if (!read_pax_attributes({data.data(), data.size()}, attrs)) {
				return false;
			}
		} else if (!metadata) {
			if ((type == '\0' || type == '0') && !attrs.sparse) {
				uint64_t seconds;
				const auto mtime = read_tar_number(header.data() + 136, 12, seconds) &&
				                           seconds <= static_cast<uint64_t>(std::numeric_limits<time_t>::max())
				                       ? static_cast<time_t>(seconds)
				                       : 0;
				auto path = attrs.path.empty() ? member_path(header) : std::move(attrs.path);
				entries.push_back({std::move(path), data_offset, size, mtime});
			}
			attrs = {};
		}
	}
	return false;
}
