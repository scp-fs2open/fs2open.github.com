#ifndef CFILE_CFILEPACK_H
#define CFILE_CFILEPACK_H

#include "globalincs/vmallocator.h"

#include <cstdio>
#include <cstdint>
#include <ctime>
#include <limits>

struct CFilePackEntry {
	SCP_string path;
	uint64_t offset;
	uint64_t size;
	time_t mtime;
};

bool cf_read_zip_index(FILE* fp, SCP_vector<CFilePackEntry>& entries);
bool cf_read_tar_index(FILE* fp, SCP_vector<CFilePackEntry>& entries);

inline int cf_stdio_seek(FILE* fp, int64_t offset, int origin)
{
#ifdef _WIN32
	return _fseeki64(fp, offset, origin);
#elif defined(__ANDROID__)
	return fseeko64(fp, offset, origin);
#else
	if (offset < std::numeric_limits<off_t>::min() || offset > std::numeric_limits<off_t>::max()) {
		return -1;
	}
	return fseeko(fp, static_cast<off_t>(offset), origin);
#endif
}

inline int64_t cf_stdio_tell(FILE* fp)
{
#ifdef _WIN32
	return _ftelli64(fp);
#elif defined(__ANDROID__)
	return ftello64(fp);
#else
	return ftello(fp);
#endif
}

inline bool cf_pack_read_at(FILE* fp, uint64_t offset, void* data, size_t size)
{
	return offset <= INT64_MAX && cf_stdio_seek(fp, static_cast<int64_t>(offset), SEEK_SET) == 0 &&
	       fread(data, 1, size, fp) == size;
}

#endif
