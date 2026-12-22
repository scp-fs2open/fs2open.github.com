
#include "globalincs/pstypes.h"

#include <new>

namespace memory {
const quiet_alloc_t quiet_alloc;
void out_of_memory() {
	mprintf(("Memory allocation failed!!!!!!!!!!!!!!!!!!!\n"));
	Error(LOCATION, "Out of memory.  Try closing down other applications, increasing your\n"
		"virtual memory size, or installing more physical RAM.\n");
}

namespace {
void report_failed_new()
{
	// Error() allocates, and with this handler still installed a failure in there would call it again without end
	std::set_new_handler(nullptr);
	out_of_memory();
	// after Debug the game keeps running, and a later failure has to be reported too
	install_new_handler();
	// a handler that returns makes operator new try the allocation again
	throw std::bad_alloc();
}
}

void install_new_handler()
{
	std::set_new_handler(report_failed_new);
}
}
