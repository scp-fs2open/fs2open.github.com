#include "lab/agent/lab_agent_tasks.h"

#include "graphics/2d.h"
#include "lab/manager/lab_manager.h"
#include "osapi/osapi.h"
#include "tracing/ProfilerOverlay.h"

#include <cerrno>

namespace {
// Unlike the cfile functions, this uses a relative path from the current directory. Portable mode gives such paths.
bool file_exists(const SCP_string& path)
{
	FILE* file = fopen(path.c_str(), "rb");
	if (file == nullptr) {
		return false;
	}
	fclose(file);
	return true;
}
} // namespace

bool FrameCounter::nextFrame()
{
	++m_frames;
	const std::chrono::duration<float> elapsed = std::chrono::steady_clock::now() - m_start;
	return m_frames >= m_max_frames || elapsed.count() >= m_max_seconds;
}

json_ptr WaitTask::update()
{
	if (!m_counter.nextFrame()) {
		return nullptr;
	}

	json_ptr result(json_object());
	set_integer(result.get(), "frames", m_counter.frames());
	return result;
}

ScreenshotTask::ScreenshotTask(LabManager& lab, SCP_string name, int settle_frames, bool show_ui)
	: m_lab(lab), m_name(std::move(name)), m_path(os_get_config_path("screenshots/" + m_name + ".png")), m_settle(settle_frames)
{
	// Remove an old file, because its existence shows later that the screenshot is complete
	if (std::remove(m_path.c_str()) != 0 && errno != ENOENT) {
		throw LabAgentError("Cannot replace the file '" + m_path + "'.");
	}

	if (!show_ui && !lab.Renderer->getUiHidden()) {
		lab.Renderer->setUiHidden(true);
		m_restore_ui = true;
	}
	tracing::profiler_overlay_set_hidden(!show_ui);
}

ScreenshotTask::~ScreenshotTask()
{
	if (m_restore_ui) {
		m_lab.Renderer->setUiHidden(false);
	}
	tracing::profiler_overlay_set_hidden(false);
}

json_ptr ScreenshotTask::update()
{
	if (!m_requested) {
		if (m_settle.nextFrame()) {
			// The renderers read the last complete frame, not the frame that is in progress. That frame has the new state.
			gr_request_screenshot(m_name.c_str());
			m_requested = true;
		}
		return nullptr;
	}

	// The flip at the end of the last frame wrote the file
	if (!file_exists(m_path)) {
		throw LabAgentError("The engine did not write the screenshot '" + m_path + "'.");
	}

	json_ptr result(json_object());
	set_string(result.get(), "path", m_path);
	set_integer(result.get(), "width", gr_screen.max_w);
	set_integer(result.get(), "height", gr_screen.max_h);
	return result;
}
