#pragma once

#include <QtCore/QObject>

#include <physics/physics.h>
#include <mission/missiongrid.h>
#include <osapi/osapi.h>
#include <globalincs/pstypes.h>
#include <globalincs/globals.h>

#include <array>

class object;
class ship_subsys;

namespace fso::fred {

const float LOLLIPOP_SIZE = 2.5f;

enum class CursorMode {
	Selecting, Moving, Rotating
};

class Editor;
class EditorViewport;
struct ViewSettings;
struct Marking_box;
struct subsys_to_render;

class FredRenderer: public QObject {
 Q_OBJECT

	SCP_vector<int> rendering_order;
	int Fred_outline = 0;

	EditorViewport* _viewport = nullptr;
	os::Viewport* _targetView = nullptr;

	int _volumetric_model_num = -1;
	SCP_string _volumetric_cached_pof;

	FredRenderer(const FredRenderer& other) = delete;
	FredRenderer& operator=(const FredRenderer& other) = delete;

	ViewSettings& view();

	// the engine draws viewport labels in physical pixels
	float _devicePixelRatio = 1.0f;
	float labelFontScale();

 public:
	explicit FredRenderer(os::Viewport* targetView);
	~FredRenderer() override;

	os::Viewport* getTargetViewport() const { return _targetView; }

	void setViewport(EditorViewport* viewport);

	void resize(int width, int height);

	void render_grid(grid* gridp);
	void display_distances();
	void display_ship_info(int cur_object_index);
	void cancel_display_active_ship_subsystem(subsys_to_render& Render_subsys);
	// boxes: draw the bounding boxes (3D, inside the post-processing bracket, so that they use the depth of the
	// scene). Otherwise draw the labels (2D, after the bracket).
	void display_active_ship_subsystem(subsys_to_render& Render_subsys, int cur_object_index, bool boxes);

	void render_model_x_htl(vec3d* pos, grid* gridp, int col_scheme = 0);
	void render_compass();
	// True if the editor shows this object's model: the view filters, the hidden flag and the
	// layer filter all permit it. The model pass and the shadow pass both use it.
	bool isModelShown(object* objp);
	void render_one_model_htl(object* objp, int cur_object_index);
	void render_models(int cur_object_index);
	void render_volumetric_overlay();
	void freeVolumetricModel();
	void render_frame(int cur_object_index,
		subsys_to_render& Render_subsys,
		bool box_marking,
		const Marking_box& marking_box,
		qreal scale);

 signals:
	void scheduleUpdate();
};

} // namespace fso::fred
