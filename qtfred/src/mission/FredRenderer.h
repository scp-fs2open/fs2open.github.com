#pragma once

#include <QtCore/QObject>

#include <physics/physics.h>
#include <mission/missiongrid.h>
#include <osapi/osapi.h>
#include <globalincs/pstypes.h>
#include <globalincs/globals.h>

#include <array>

class model_draw_list;
class model_render_params;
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

	// The denoiser of the path tracer adds the frames together, but the editor draws only after a change. This is the
	// number of frames to draw without a change.
	int _framesToConverge = 0;
	void continuePathTracing();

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
	// True if the editor draws the polygons of this object's model, and not only its outline or a sphere
	bool isModelSolid(object* objp);
	// Sets the parameters for the polygons of the object's model. Returns false if isModelSolid() is
	// false, or if the object is not a ship, a player start or a prop.
	bool setModelParams(object* objp, model_render_params* params);
	void render_one_model_htl(object* objp, int cur_object_index, bool solidModels);
	// solidModels: also draw the polygons of the models. False if the deferred pass draws them.
	void render_models(int cur_object_index, bool solidModels);
	// The two parts of the deferred pass. Path tracing needs this pass. The scene must exist until the second part ends.
	void render_deferred_models(model_draw_list& scene);
	static void render_transparent_models(model_draw_list& scene);
	void render_volumetric_overlay();
	void freeVolumetricModel();
	void render_frame(int cur_object_index,
		subsys_to_render& Render_subsys,
		bool box_marking,
		const Marking_box& marking_box,
		qreal scale);

 signals:
	void scheduleUpdate();
	//! Asks for one more frame without a change of the scene
	void continueUpdate();
};

} // namespace fso::fred
