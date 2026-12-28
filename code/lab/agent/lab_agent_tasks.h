#pragma once

#include "lab/agent/lab_agent_json.h"

#include <chrono>
#include <variant>

class LabManager;

/**
 * A command that needs more than one frame. The next command starts after the task is complete.
 */
class LabAgentTask {
  public:
	LabAgentTask() = default;
	virtual ~LabAgentTask() = default;

	LabAgentTask(const LabAgentTask&) = delete;
	LabAgentTask& operator=(const LabAgentTask&) = delete;

	// Called one time at the start of each frame. Returns null until the task is complete. Throws LabAgentError if the task fails.
	virtual json_ptr update() = 0;
};

// A command gives its result immediately, or a task that gives the result later
using LabAgentResult = std::variant<json_ptr, std::unique_ptr<LabAgentTask>>;

/**
 * Counts frames until a limit. The time limit is also for frames, because a slow engine can need too much time for them.
 */
class FrameCounter {
  public:
	static constexpr int MAX_FRAMES = 100000;
	// A client waits longer than this for a reply. See COMMAND_TIMEOUT in scripts/lab_agent.py.
	static constexpr float MAX_SECONDS = 240.0f;

	explicit FrameCounter(int max_frames, float max_seconds = MAX_SECONDS) : m_max_frames(max_frames), m_max_seconds(max_seconds) {}

	// Counts one frame. Returns true at a limit.
	bool nextFrame();
	int frames() const { return m_frames; }

  private:
	std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now();
	int m_max_frames;
	float m_max_seconds;
	int m_frames = 0;
};

class WaitTask : public LabAgentTask {
  public:
	explicit WaitTask(FrameCounter counter) : m_counter(counter) {}
	json_ptr update() override;

  private:
	FrameCounter m_counter;
};

/**
 * Renders some frames, then writes a PNG file. Hides the lab windows and the profiler until it is destroyed.
 */
class ScreenshotTask : public LabAgentTask {
  public:
	ScreenshotTask(LabManager& lab, SCP_string name, int settle_frames, bool show_ui);
	~ScreenshotTask() override;
	json_ptr update() override;

  private:
	LabManager& m_lab;
	SCP_string m_name;
	SCP_string m_path;
	FrameCounter m_settle;
	bool m_restore_ui = false;
	bool m_requested = false;
};
