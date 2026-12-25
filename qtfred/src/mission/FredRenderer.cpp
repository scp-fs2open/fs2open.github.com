
#include "FredRenderer.h"
#include "Editor.h"
#include "EditorViewport.h"

#include <QTimer>

#include <cmath>

#include <globalincs/alphacolors.h>
#include <mission/missiongrid.h>
#include <globalincs/systemvars.h>
#include <io/timer.h>
#include <osapi/osapi.h>
#include <io/key.h>
#include <object/object.h>
#include <globalincs/linklist.h>
#include <render/3d.h>
#include <graphics/font.h>
#include <graphics/matrix.h>
#include <graphics/light.h>
#include <graphics/path_tracing.h>
#include <graphics/shadows.h>
#include <lighting/lighting.h>
#include <starfield/starfield.h>
#include <ship/ship.h>
#include <ship/shipfx.h>
#include <jumpnode/jumpnode.h>
#include <asteroid/asteroid.h>
#include <prop/prop.h>
#include <iff_defs/iff_defs.h>
#include <math/fvi.h>
#include <graphics/light.h>
#include <mod_table/mod_table.h>
#include <cfile/cfile.h>
#include <cmdline/cmdline.h>
#include <missioneditor/common.h>

#include <functional>
#include <optional>

#include "mission/object.h"
#include "prop/prop.h"
#include "weapon/weapon.h"


namespace {
const float CONVERT_DEGREES = 57.29578f; // conversion factor from radians to degrees

// The denoiser keeps 31 frames (MAX_HISTORY in denoise.sdr). After three times this number, less than 5% of the light from
// before the change remains.
const int FRAMES_TO_CONVERGE = 96;

const int FRED_COLOUR_WHITE = 0xffffff;
const int FRED_COLOUR_YELLOW_GREEN = 0xc8ff00;

void enable_htl() {
	// g3_set_view_matrix() sets Proj_fov from its zoom, so the projection always uses the field of view of the g3 view
	gr_set_proj_matrix(Proj_fov,
					   gr_screen.aspect * static_cast<float>(gr_screen.clip_width)
						   / static_cast<float>(gr_screen.clip_height),
					   1.0f,
					   EDITOR_DEFAULT_DRAW_DIST);
	gr_set_view_matrix(&Eye_position, &Eye_matrix);
}

void disable_htl() {
	gr_end_proj_matrix();
	gr_end_view_matrix();
}

//! Scoped gr_scene_texture_begin()/end(), so the two can't drift apart as render_frame() grows.
struct ScenePostProcessing {
	ScenePostProcessing() { gr_scene_texture_begin(); }
	~ScenePostProcessing() { gr_scene_texture_end(); }

	ScenePostProcessing(const ScenePostProcessing&) = delete;
	ScenePostProcessing& operator=(const ScenePostProcessing&) = delete;
};

/**
 * @brief Render the shadow pass for the current camera.
 *
 * Call this on each frame, also when post-processing is off. The shadow map has its own
 * framebuffer, and models receive shadows when Shadow_quality is not Disabled (see
 * modelrender.cpp). If this pass does not run, models sample a stale shadow map. This is the same
 * as game_render_frame(), which calls shadows_render_all() after stars_draw() on each frame.
 *
 * The filter gives the objects that cast shadows. Use the same filter as the model pass, so that
 * hidden objects do not cast shadows.
 *
 * shadows_render_all() works on the HTL proj/view matrix stack -- the same one enable_htl() and
 * disable_htl() push and pop for the starfield -- and expects it to be open: it ends whatever is
 * active (gr_end_view_matrix() asserts on modelview_matrix_depth) and restores it when done. The
 * starfield's disable_htl() just popped that stack, hence the push here, and the matching pop
 * afterwards so the next frame's enable_htl() doesn't assert on a stack left open.
 */
void render_shadows(const std::function<bool(object*)>& filter) {
	// Use the projection of the model pass, so that the cascades fit the frustum that the user looks
	// through. enable_htl() also uses Proj_fov, but not the draw distances of the game.
	enable_htl();

	shadows_render_all(Proj_fov, &Eye_matrix, &Eye_position, nullptr, nullptr, nullptr, filter);

	disable_htl();
}

bool fred_colors_inited = false;
color colour_white;
color colour_green;
color colour_black;
color colour_yellow_green;

void init_fred_colors() {
	if (fred_colors_inited) {
		return;
	}

	fred_colors_inited = true;

	gr_init_alphacolor(&colour_white, 255, 255, 255, 255);
	gr_init_alphacolor(&colour_green, 0, 200, 0, 255);
	gr_init_alphacolor(&colour_yellow_green, 200, 255, 0, 255);
	gr_init_alphacolor(&colour_black, 0, 0, 0, 255);
}

int grid_colors_inited = 0;
color Fred_grid_bright;
color Fred_grid_dark;

void draw_asteroid_field() {
	int i, j;
	vec3d p[8], ip[8];
	vertex v[8], iv[8];

	for (i = 0; i < 1 /*MAX_ASTEROID_FIELDS*/; i++) {
		if (Asteroid_field.num_initial_asteroids) {
			p[0].xyz.x = p[2].xyz.x = p[4].xyz.x = p[6].xyz.x = Asteroid_field.min_bound.xyz.x;
			p[1].xyz.x = p[3].xyz.x = p[5].xyz.x = p[7].xyz.x = Asteroid_field.max_bound.xyz.x;
			p[0].xyz.y = p[1].xyz.y = p[4].xyz.y = p[5].xyz.y = Asteroid_field.min_bound.xyz.y;
			p[2].xyz.y = p[3].xyz.y = p[6].xyz.y = p[7].xyz.y = Asteroid_field.max_bound.xyz.y;
			p[0].xyz.z = p[1].xyz.z = p[2].xyz.z = p[3].xyz.z = Asteroid_field.min_bound.xyz.z;
			p[4].xyz.z = p[5].xyz.z = p[6].xyz.z = p[7].xyz.z = Asteroid_field.max_bound.xyz.z;

			for (j = 0; j < 8; j++) {
				g3_rotate_vertex(&v[j], &p[j]);
			}

			g3_draw_line(&v[0], &v[1]);
			g3_draw_line(&v[2], &v[3]);
			g3_draw_line(&v[4], &v[5]);
			g3_draw_line(&v[6], &v[7]);
			g3_draw_line(&v[0], &v[2]);
			g3_draw_line(&v[1], &v[3]);
			g3_draw_line(&v[4], &v[6]);
			g3_draw_line(&v[5], &v[7]);
			g3_draw_line(&v[0], &v[4]);
			g3_draw_line(&v[1], &v[5]);
			g3_draw_line(&v[2], &v[6]);
			g3_draw_line(&v[3], &v[7]);


			// maybe draw inner box
			if (Asteroid_field.has_inner_bound) {
				gr_set_color(16, 192, 92);

				ip[0].xyz.x = ip[2].xyz.x = ip[4].xyz.x = ip[6].xyz.x = Asteroid_field.inner_min_bound.xyz.x;
				ip[1].xyz.x = ip[3].xyz.x = ip[5].xyz.x = ip[7].xyz.x = Asteroid_field.inner_max_bound.xyz.x;
				ip[0].xyz.y = ip[1].xyz.y = ip[4].xyz.y = ip[5].xyz.y = Asteroid_field.inner_min_bound.xyz.y;
				ip[2].xyz.y = ip[3].xyz.y = ip[6].xyz.y = ip[7].xyz.y = Asteroid_field.inner_max_bound.xyz.y;
				ip[0].xyz.z = ip[1].xyz.z = ip[2].xyz.z = ip[3].xyz.z = Asteroid_field.inner_min_bound.xyz.z;
				ip[4].xyz.z = ip[5].xyz.z = ip[6].xyz.z = ip[7].xyz.z = Asteroid_field.inner_max_bound.xyz.z;

				for (j = 0; j < 8; j++) {
					g3_rotate_vertex(&iv[j], &ip[j]);
				}

				g3_draw_line(&iv[0], &iv[1]);
				g3_draw_line(&iv[2], &iv[3]);
				g3_draw_line(&iv[4], &iv[5]);
				g3_draw_line(&iv[6], &iv[7]);
				g3_draw_line(&iv[0], &iv[2]);
				g3_draw_line(&iv[1], &iv[3]);
				g3_draw_line(&iv[4], &iv[6]);
				g3_draw_line(&iv[5], &iv[7]);
				g3_draw_line(&iv[0], &iv[4]);
				g3_draw_line(&iv[1], &iv[5]);
				g3_draw_line(&iv[2], &iv[6]);
				g3_draw_line(&iv[3], &iv[7]);
			}
		}
	}
}

enum class subsystem_highlight { BOUNDING_BOX, LABEL };

void fredhtl_render_subsystem_highlight(fso::fred::subsys_to_render *s2r, subsystem_highlight highlight, float label_scale = 1.0f)
{
	vertex text_center;
	SCP_string buf;

	auto objp = s2r->ship_obj;
	auto ss = s2r->cur_subsys;

	auto pmi = model_get_instance(Ships[objp->instance].model_instance_num);
	auto pm = model_get(pmi->model_num);
	int subobj_num = ss->system_info->subobj_num;

	auto bsp = &pm->submodel[subobj_num];

	// transform bounding box corners from submodel-local space to world space
	// and draw edges as thick camera-facing quads via g3_render_rod
	color clr_red;
	gr_init_color(&clr_red, 255, 32, 32);
	float rod_width = 2.0f;

	auto transform_and_draw_box = [&](const vec3d *bbox, int sobj_num) {
		vec3d corners[8];
		for (int i = 0; i < 8; i++)
			model_instance_local_to_global_point(&corners[i], &bbox[i], pm, pmi, sobj_num, &objp->orient, &objp->pos);

		// 12 edges of a box: front face, back face, connecting edges
		// bounding_box indices: 0=BBL 1=BBR 2=BTR 3=BTL 4=FBL 5=FBR 6=FTR 7=FTL
		static const int edges[12][2] = {
			{7, 6}, {6, 5}, {5, 4}, {4, 7},  // front face
			{3, 2}, {2, 1}, {1, 0}, {0, 3},  // back face
			{7, 3}, {6, 2}, {4, 0}, {5, 1},  // connecting edges
		};

		for (const auto& edge : edges) {
			vec3d pts[2] = { corners[edge[0]], corners[edge[1]] };
			g3_render_rod(&clr_red, 2, pts, rod_width);
		}
	};

	if (highlight == subsystem_highlight::BOUNDING_BOX) {
		enable_htl();

		// draw a box around the subsystem
		transform_and_draw_box(bsp->bounding_box, subobj_num);

		// draw another box around a gun for a two-part turret
		if ((ss->system_info->turret_gun_sobj >= 0) && (ss->system_info->turret_gun_sobj != ss->system_info->subobj_num))
			transform_and_draw_box(pm->submodel[ss->system_info->turret_gun_sobj].bounding_box, ss->system_info->turret_gun_sobj);

		disable_htl();
	} else {
		// get text
		buf = ss->system_info->subobj_name;

		// add weapons if present
		for (int i = 0; i < ss->weapons.num_primary_banks; ++i)
		{
			int wi = ss->weapons.primary_bank_weapons[i];
			if (wi >= 0)
			{
				buf += "\n";
				buf += Weapon_info[wi].name;
			}
		}
		for (int i = 0; i < ss->weapons.num_secondary_banks; ++i)
		{
			int wi = ss->weapons.secondary_bank_weapons[i];
			if (wi >= 0)
			{
				buf += "\n";
				buf += Weapon_info[wi].name;
			}
		}

		//draw the text.  rotate the center of the subsystem into place before finding out where to put the text
		vec3d center_pt;
		vm_vec_unrotate(&center_pt, &bsp->offset, &objp->orient);
		vm_vec_add2(&center_pt, &objp->pos);
		g3_rotate_vertex(&text_center, &center_pt);
		g3_project_vertex(&text_center);
		if (!(text_center.flags & PF_OVERFLOW)) {
			gr_string_outlined((int)text_center.screen.xyw.x, (int)text_center.screen.xyw.y, buf.c_str(), &colour_white, &colour_black, 2, GR_RESIZE_FULL, label_scale);
		}
	}
}

void render_active_rect(bool box_marking, const fso::fred::Marking_box& marking_box) {
	if (box_marking) {
		gr_set_color(255, 255, 255);
		gr_line(marking_box.x1, marking_box.y1, marking_box.x1, marking_box.y2);
		gr_line(marking_box.x1, marking_box.y2, marking_box.x2, marking_box.y2);
		gr_line(marking_box.x2, marking_box.y2, marking_box.x2, marking_box.y1);
		gr_line(marking_box.x2, marking_box.y1, marking_box.x1, marking_box.y1);
	}
}

void draw_compass_arrow(vec3d* v0) {
	vec3d v1 = vmd_zero_vector;
	vertex tv0, tv1;

	g3_rotate_vertex(&tv0, v0);
	g3_rotate_vertex(&tv1, &v1);
	g3_project_vertex(&tv0);
	g3_project_vertex(&tv1);
	//	tv0.sx = (tv0.sx - tv1.sx) * 1 + tv1.sx;
	//	tv0.sy = (tv0.sy - tv1.sy) * 1 + tv1.sy;
	g3_draw_line(&tv0, &tv1);
}

}

namespace fso::fred {
ViewSettings::ViewSettings() {
}

FredRenderer::FredRenderer(os::Viewport* targetView) : _targetView(targetView) {
	init_fred_colors();

	// Each change of the scene comes through this signal
	connect(this, &FredRenderer::scheduleUpdate, this, [this] { _framesToConverge = FRAMES_TO_CONVERGE; });
}
FredRenderer::~FredRenderer() {
	freeVolumetricModel();
}
void FredRenderer::setViewport(EditorViewport* viewport) {
	Assertion(_viewport == nullptr, "Resetting viewport is not supported");
	Assertion(viewport != nullptr, "Invalid viewport specified!");

	_viewport = viewport;
}

void FredRenderer::freeVolumetricModel() {
	if (_volumetric_model_num >= 0) {
		model_unload(_volumetric_model_num);
		_volumetric_model_num = -1;
	}
	_volumetric_cached_pof.clear();
}

void FredRenderer::render_grid(grid* gridp) {
	int i, ncols, nrows;

	enable_htl();
	gr_zbuffer_set(0);

	if (!grid_colors_inited) {
		grid_colors_inited = 1;

		gr_init_color(&Fred_grid_dark, 64, 64, 64);
		gr_init_color(&Fred_grid_bright, 128, 128, 128);
	}

	ncols = gridp->ncols;
	nrows = gridp->nrows;
	gr_set_color_fast(&Fred_grid_dark);

	//	Draw the column lines.
	for (i = 0; i <= ncols; i++) {
		g3_draw_htl_line(&gridp->gpoints1[i], &gridp->gpoints2[i]);
	}
	//	Draw the row lines.
	for (i = 0; i <= nrows; i++) {
		g3_draw_htl_line(&gridp->gpoints3[i], &gridp->gpoints4[i]);
	}

	ncols = gridp->ncols / 2;
	nrows = gridp->nrows / 2;

	// now draw the larger, brighter gridlines that is x10 the scale of smaller one.
	gr_set_color_fast(&Fred_grid_bright);

	for (i = 0; i <= ncols; i++) {
		g3_draw_htl_line(&gridp->gpoints5[i], &gridp->gpoints6[i]);
	}

	for (i = 0; i <= nrows; i++) {
		g3_draw_htl_line(&gridp->gpoints7[i], &gridp->gpoints8[i]);
	}

	disable_htl();
	gr_zbuffer_set(1);
}


void FredRenderer::display_distances() {
	char buf[20];
	object *objp, *o2;
	vec3d pos;
	vertex v;


	gr_set_color(255, 0, 0);
	objp = GET_FIRST(&obj_used_list);
	while (objp != END_OF_LIST(&obj_used_list))
	{
		if (objp->flags[Object::Object_Flags::Marked])
		{
			o2 = GET_NEXT(objp);
			while (o2 != END_OF_LIST(&obj_used_list))
			{
				if (o2->flags[Object::Object_Flags::Marked])
				{
					rpd_line(&objp->pos, &o2->pos);
					vm_vec_avg(&pos, &objp->pos, &o2->pos);
					g3_rotate_vertex(&v, &pos);
					if (!(v.codes & CC_BEHIND))
						if (!(g3_project_vertex(&v) & PF_OVERFLOW)) {
							sprintf(buf, "%.1f", vm_vec_dist(&objp->pos, &o2->pos));
							gr_set_color_fast(&colour_white);
							gr_string((int)v.screen.xyw.x, (int)v.screen.xyw.y, buf, GR_RESIZE_FULL, labelFontScale());
						}
				}



				o2 = GET_NEXT(o2);
			}
		}

		objp = GET_NEXT(objp);
	}
}

void FredRenderer::display_ship_info(int cur_object_index) {
	char buf[512], pos[80];
	int render = 1;
	object* objp;
	vertex v;

	objp = GET_FIRST(&obj_used_list);
	while (objp != END_OF_LIST(&obj_used_list)) {
		Assert(objp->type != OBJ_NONE);
		Fred_outline = 0;
		render = 1;
		if (OBJ_INDEX(objp) == cur_object_index) {
			Fred_outline = FRED_COLOUR_WHITE;
		} else if (objp->flags[Object::Object_Flags::Marked]) { // is it a marked object?
			Fred_outline = FRED_COLOUR_YELLOW_GREEN;
		} else {
			Fred_outline = 0;
		}

		if (!_viewport->isObjectShown(objp)) {
			render = 0;
		}

		g3_rotate_vertex(&v, &objp->pos);
		if (!(v.codes & CC_BEHIND) && render) {
			if (!(g3_project_vertex(&v) & PF_OVERFLOW)) {
				*buf = 0;
				if (view().Show_ship_info) {
					if ((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) {
						ship* shipp;
						int ship_type;

						shipp = &Ships[objp->instance];
						ship_type = shipp->ship_info_index;
						Assert(ship_type >= 0);
						sprintf(buf, "%s\n%s", shipp->ship_name, Ship_info[ship_type].short_name);
					} else if (objp->type == OBJ_WAYPOINT) {
						int idx;
						waypoint_list* wp_list = find_waypoint_list_with_instance(objp->instance, &idx);
						Assertion(wp_list != nullptr, "Could not find waypoint list for object instance %d", objp->instance);
						if (wp_list == nullptr) {
							objp = GET_NEXT(objp);
							continue;
						}
						sprintf(buf, "%s\nWaypoint %d", wp_list->get_name(), idx + 1);
					} else if (objp->type == OBJ_JUMP_NODE) {
						CJumpNode* jnp = jumpnode_get_by_objnum(OBJ_INDEX(objp));
						sprintf(buf, "%s\n%s", jnp->GetName(), jnp->GetDisplayName());
					} else if (objp->type == OBJ_PROP) {
						auto propp = prop_id_lookup(objp->instance);
						if (propp != nullptr) {
							sprintf(buf, "%s\n", propp->prop_name);
						}
					} else
						Assert(0);
				}

				if (view().Show_coordinates) {
					sprintf(pos, "(%.0f,%.0f,%.0f)", objp->pos.xyz.x, objp->pos.xyz.y, objp->pos.xyz.z);
					if (*buf)
						strcat_s(buf, "\n");

					strcat_s(buf, pos);
				}

				if (*buf) {
					if (Fred_outline == FRED_COLOUR_WHITE) {
						gr_set_color_fast(&colour_green);
					} else if (Fred_outline == FRED_COLOUR_YELLOW_GREEN) {
						gr_set_color_fast(&colour_yellow_green);
					} else {
						gr_set_color_fast(&colour_white);
					}

					gr_string((int) v.screen.xyw.x, (int) v.screen.xyw.y, buf, GR_RESIZE_FULL, labelFontScale());
				}
			}
		}

		objp = GET_NEXT(objp);
	}
}

void FredRenderer::cancel_display_active_ship_subsystem(subsys_to_render& Render_subsys) {
	Render_subsys.do_render = false;
	Render_subsys.ship_obj = NULL;
	Render_subsys.cur_subsys = NULL;
}

void FredRenderer::display_active_ship_subsystem(subsys_to_render& Render_subsys, int cur_object_index, bool boxes) {
	const auto highlight = boxes ? subsystem_highlight::BOUNDING_BOX : subsystem_highlight::LABEL;
	const float label_scale = boxes ? 1.0f : labelFontScale();

	if (cur_object_index != -1) {
		if (Objects[cur_object_index].type == OBJ_SHIP) {
			object* objp = &Objects[cur_object_index];
			if (!_viewport->isObjectShown(objp)) {
				return;
			}

			// if this option is checked, we want to render info for all subsystems, not just the ones we select with K and Shift-K
			if (view().Highlight_selectable_subsys) {
				auto shipp = &Ships[objp->instance];

				// The boxes of all subsystems in one call, and their labels in a second call, so that no box hides
				// a label
				for (auto ss : list_range(&shipp->subsys_list)) {
					if (ss->system_info->subobj_num != -1) {
						subsys_to_render s2r = { true, objp, ss };
						fredhtl_render_subsystem_highlight(&s2r, highlight, label_scale);
					}
				}
			}
			// otherwise select individual subsystems, or not, as normal
			else {
				// switching to a new ship, so reset. The second call of a frame then finds no ship and resets again,
				// which has no effect.
				if (objp != Render_subsys.ship_obj) {
					cancel_display_active_ship_subsystem(Render_subsys);
					return;
				}

				if (Render_subsys.do_render) {
					fredhtl_render_subsystem_highlight(&Render_subsys, highlight, label_scale);
				} else {
					cancel_display_active_ship_subsystem(Render_subsys);
				}
			}
		}
	}
}

void FredRenderer::render_compass() {
	if (!view().Show_compass) {
		return;
	}

	vec3d v, eye = vmd_zero_vector;

	gr_set_clip(gr_screen.max_w - 100, 0, 100, 100);
	g3_start_frame(0); // ** Accounted for
	// required !!!
	vm_vec_scale_add2(&eye, &_viewport->camera.eye_orient.vec.fvec, -1.5f);
	g3_set_view_matrix(&eye, &_viewport->camera.eye_orient, 1.0f);

	v.xyz.x = 1.0f;
	v.xyz.y = v.xyz.z = 0.0f;
	if (vm_vec_dot(&eye, &v) < 0.0f) {
		gr_set_color(159, 20, 20);
	} else {
		gr_set_color(255, 32, 32);
	}
	draw_compass_arrow(&v);

	v.xyz.y = 1.0f;
	v.xyz.x = v.xyz.z = 0.0f;
	if (vm_vec_dot(&eye, &v) < 0.0f) {
		gr_set_color(20, 159, 20);
	} else {
		gr_set_color(32, 255, 32);
	}
	draw_compass_arrow(&v);

	v.xyz.z = 1.0f;
	v.xyz.x = v.xyz.y = 0.0f;
	if (vm_vec_dot(&eye, &v) < 0.0f) {
		gr_set_color(20, 20, 159);
	} else {
		gr_set_color(32, 32, 255);
	}
	draw_compass_arrow(&v);

	g3_end_frame(); // ** Accounted for
}



void FredRenderer::render_model_x_htl(vec3d* pos, grid* gridp, int  /*col_scheme*/) {
	vec3d gpos; //	Location of point on grid.
	vec3d tpos;
	float dxz;
	plane tplane;
	vec3d* gv;

	if (!view().Show_grid_positions) {
		return;
	}

	tplane.A = gridp->gmatrix.vec.uvec.xyz.x;
	tplane.B = gridp->gmatrix.vec.uvec.xyz.y;
	tplane.C = gridp->gmatrix.vec.uvec.xyz.z;
	tplane.D = gridp->planeD;

	compute_point_on_plane(&gpos, &tplane, pos);
	dxz = vm_vec_dist(pos, &gpos) / 8.0f;
	gv = &gridp->gmatrix.vec.uvec;
	if (gv->xyz.x * pos->xyz.x + gv->xyz.y * pos->xyz.y + gv->xyz.z * pos->xyz.z < -gridp->planeD) {
		gr_set_color(0, 127, 0);
	} else {
		gr_set_color(192, 192, 192);
	}


	g3_draw_htl_line(&gpos, pos); //	Line from grid to object center.

	tpos = gpos;

	vm_vec_scale_add2(&gpos, &gridp->gmatrix.vec.rvec, -dxz / 2);
	vm_vec_scale_add2(&gpos, &gridp->gmatrix.vec.fvec, -dxz / 2);

	vm_vec_scale_add2(&tpos, &gridp->gmatrix.vec.rvec, dxz / 2);
	vm_vec_scale_add2(&tpos, &gridp->gmatrix.vec.fvec, dxz / 2);

	g3_draw_htl_line(&gpos, &tpos);

	vm_vec_scale_add2(&gpos, &gridp->gmatrix.vec.rvec, dxz);
	vm_vec_scale_add2(&tpos, &gridp->gmatrix.vec.rvec, -dxz);

	g3_draw_htl_line(&gpos, &tpos);
}

bool FredRenderer::isModelShown(object* objp) {
	// if this object isn't fully created yet, don't render it
	if (objp->type == OBJ_SHIP && Ships[objp->instance].create_time == 0)
		return false;
	if (objp->type == OBJ_PROP && (!Props[objp->instance].has_value() || Props[objp->instance].value().create_time == 0))
		return false;

	if (objp->type == OBJ_JUMP_NODE) {
		return false; // jump nodes have their own render loop in render_frame
	}

	return _viewport->isObjectShown(objp);
}

bool FredRenderer::isModelSolid(object* objp) {
	if (!isModelShown(objp)) {
		return false;
	}
	// Ships and player starts draw polygons only with Show_ship_models (else only outlines). Props draw polygons when
	// either flag is on.
	if ((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) {
		return view().Show_ship_models;
	}
	if (objp->type == OBJ_PROP) {
		return view().Show_ship_models || view().Show_outlines;
	}
	return true;
}

bool FredRenderer::setModelParams(object* objp, model_render_params* params) {
	const bool isShip = (objp->type == OBJ_SHIP) || (objp->type == OBJ_START);
	if ((!isShip && (objp->type != OBJ_PROP)) || !isModelSolid(objp)) {
		return false;
	}

	uint64_t flags = MR_NORMAL;
	if (!view().Lighting_on) {
		flags |= MR_NO_LIGHTING;
	}
	if (view().FullDetail) {
		flags |= MR_FULL_DETAIL;
	}
	params->set_flags(flags);
	params->set_debug_flags(0);

	if (!isShip) {
		auto propp = prop_id_lookup(objp->instance);
		return propp != nullptr && SCP_vector_inbounds(Prop_info, propp->prop_info_index);
	}

	uint debug_flags = 0;
	if (view().Show_dock_points) {
		debug_flags |= MR_DEBUG_DOCK_POINTS;
	}
	if (view().Show_bay_paths) {
		debug_flags |= MR_DEBUG_BAY_PATHS;
	}
	if (view().Show_paths_fred) {
		debug_flags |= MR_DEBUG_PATHS;
	}
	params->set_debug_flags(debug_flags);

	const auto& shipp = Ships[objp->instance];
	params->set_replacement_textures(model_get_instance(shipp.model_instance_num)->texture_replace);
	if (Ship_info[shipp.ship_info_index].uses_team_colors) {
		params->set_team_color(shipp.team_name, shipp.secondary_team_name, shipp.team_change_timestamp, shipp.team_change_time);
	}
	return true;
}

void FredRenderer::render_one_model_htl(object* objp,
										int cur_object_index,
										bool solidModels) {
	int z;
	object* o2;

	Assert(objp->type != OBJ_NONE);
	// OBJ_POINT objects (briefing icons / camera lookat) are a FRED2-era construct.  QtFRED's
	// briefing dialog renders its icons in its own widget and never adds them to the main
	// object list, so encountering one here means something has gone very wrong.
	Assertion(objp->type != OBJ_POINT, "OBJ_POINT object (instance %d) appeared in the main editor's render loop; QtFRED does not support OBJ_POINT objects.", objp->instance);

	if (!isModelShown(objp)) {
		return;
	}

	Fred_outline = 0;

	if (!view().Draw_outlines_on_selected_ships && ((OBJ_INDEX(objp) == cur_object_index) || (objp->flags[Object::Object_Flags::Marked]))) {
		/* don't draw the outlines we would normally draw */;
	} else if (OBJ_INDEX(objp) == cur_object_index) {
		Fred_outline = FRED_COLOUR_WHITE;
	} else if (objp->flags[Object::Object_Flags::Marked]) { // is it a marked object?
		Fred_outline = FRED_COLOUR_YELLOW_GREEN;
	} else if ((objp->type == OBJ_SHIP) && view().Show_outlines) {
		color* iff_color = iff_get_color_by_team_and_object(Ships[objp->instance].team, -1, 1, objp);

		Fred_outline = (iff_color->red << 16) | (iff_color->green << 8) | (iff_color->blue);
	} else if ((objp->type == OBJ_START) && view().Show_outlines) {
		Fred_outline = 0x007f00;
	} else {
		Fred_outline = 0;
	}

	// build flags
	if ((objp->type == OBJ_PROP) && (view().Show_ship_models || view().Show_outlines)) {
		uint64_t flags = MR_NORMAL;

		if (!view().Lighting_on) {
			flags |= MR_NO_LIGHTING;
		}

		if (view().FullDetail) {
			flags |= MR_FULL_DETAIL;
		}

		auto propp = prop_id_lookup(objp->instance);
		if (propp == nullptr || !SCP_vector_inbounds(Prop_info, propp->prop_info_index)) {
			return;
		}

		model_render_params render_info;
		render_info.set_debug_flags(0);
		render_info.set_replacement_textures(model_get_instance(propp->model_instance_num)->texture_replace);

		if (Fred_outline) {
			// use a different LOD for the wireframe to reduce visual clutter on high-poly models
			int prop_model_num = Prop_info[propp->prop_info_index].model_num;
			int outline_lod = std::min(view().Outline_lod, model_get(prop_model_num)->n_detail_levels - 1);
			render_info.set_detail_level_lock(outline_lod);
			render_info.set_color(Fred_outline >> 16, (Fred_outline >> 8) & 0xff, Fred_outline & 0xff);
			render_info.set_flags(flags | MR_SHOW_OUTLINE_HTL | MR_NO_LIGHTING | MR_NO_POLYS | MR_NO_TEXTURING);
			model_render_immediate(&render_info,
								   prop_model_num,
								   propp->model_instance_num,
								   &objp->orient,
								   &objp->pos);
			render_info.set_detail_level_lock(-1);
		}

		model_render_params solid_info;
		if (solidModels && setModelParams(objp, &solid_info)) {
			model_render_immediate(&solid_info,
								   Prop_info[propp->prop_info_index].model_num,
								   propp->model_instance_num,
								   &objp->orient,
								   &objp->pos);
		}
	} else if ((view().Show_ship_models || view().Show_outlines) && ((objp->type == OBJ_SHIP) || (objp->type == OBJ_START))) {
		uint64_t flags = 0;

		g3_start_instance_matrix(&Eye_position, &Eye_matrix, 0);
		if (view().Show_ship_models) {
			flags = MR_NORMAL;
		} else {
			flags = MR_NO_POLYS;
		}

		z = objp->instance;

		if (!view().Lighting_on) {
			flags |= MR_NO_LIGHTING;
		}

		if (view().FullDetail) {
			flags |= MR_FULL_DETAIL;
		}

		g3_done_instance(false);

		int ship_model_num = Ship_info[Ships[z].ship_info_index].model_num;
		int ship_model_instance_num = Ships[z].model_instance_num;

		// Outline pass: use a dedicated pass with MR_NO_POLYS so is_outlines_only_htl fires
		// in the renderer. Modern HTL models don't have outline_buffer, so relying on
		// MR_SHOW_OUTLINE_HTL alone (without MR_NO_POLYS) silently does nothing.
		if (Fred_outline) {
			model_render_params outline_info;
			// use a different LOD for the wireframe to reduce visual clutter on high-poly models
			int outline_lod = std::min(view().Outline_lod, model_get(ship_model_num)->n_detail_levels - 1);
			outline_info.set_detail_level_lock(outline_lod);

			outline_info.set_color(Fred_outline >> 16, (Fred_outline >> 8) & 0xff, Fred_outline & 0xff);
			outline_info.set_flags(flags | MR_SHOW_OUTLINE_HTL | MR_NO_POLYS | MR_NO_LIGHTING | MR_NO_TEXTURING);
			model_render_immediate(&outline_info, ship_model_num, ship_model_instance_num, &objp->orient, &objp->pos);

			outline_info.set_detail_level_lock(-1);
		}

		model_render_params render_info;
		if (setModelParams(objp, &render_info)) {
			if (solidModels) {
				model_render_immediate(&render_info, ship_model_num, ship_model_instance_num, &objp->orient, &objp->pos);
			} else if (render_info.get_debug_flags()) {
				// The deferred pass draws only the model
				model_render_debug(ship_model_num, &objp->orient, &objp->pos, render_info.get_model_flags(),
					render_info.get_debug_flags(), render_info.get_object_number(), render_info.get_detail_level_lock());
			}
		}

		if (view().Draw_outline_at_warpin_position
			&& (Ships[z].arrival_cue != Locked_sexp_true || Ships[z].arrival_delay > 0)
			&& Ships[z].arrival_cue != Locked_sexp_false
			&& !Ships[z].flags[Ship::Ship_Flags::No_arrival_warp])
		{
			int warp_type = Warp_params[Ships[z].warpin_params_index].warp_type;
			if (warp_type == WT_DEFAULT || warp_type == WT_KNOSSOS || warp_type == WT_DEFAULT_THEN_KNOSSOS || (warp_type & WT_DEFAULT_WITH_FIREBALL)) {
				float warpin_dist = shipfx_calculate_arrival_warp_distance(objp);

				// project the ship forward as far as it should go
				vec3d warpin_pos;
				vm_vec_scale_add(&warpin_pos, &objp->pos, &objp->orient.vec.fvec, warpin_dist);

				model_render_params warpin_info;
				warpin_info.set_color(65, 65, 65);	// grey; see rgba_defaults
				warpin_info.set_flags(flags | MR_SHOW_OUTLINE_HTL | MR_NO_LIGHTING | MR_NO_POLYS | MR_NO_TEXTURING);
				model_render_immediate(&warpin_info, Ship_info[Ships[z].ship_info_index].model_num, Ships[z].model_instance_num, &objp->orient, &warpin_pos);
			}
		}
	} else {
		int r = 0, g = 0, b = 0;

		if (objp->type == OBJ_SHIP) {
			if (!view().Show_ships) {
				return;
			}

			color* iff_color = iff_get_color_by_team_and_object(Ships[objp->instance].team, -1, 1, objp);

			r = iff_color->red;
			g = iff_color->green;
			b = iff_color->blue;
		} else if (objp->type == OBJ_START) {
			r = 0;
			g = 127;
			b = 0;
		} else if (objp->type == OBJ_WAYPOINT) {
			waypoint_list* wpt_list = find_waypoint_list_with_instance(objp->instance);
			if (wpt_list && wpt_list->get_has_custom_color()) {
				r = wpt_list->get_color_r();
				g = wpt_list->get_color_g();
				b = wpt_list->get_color_b();
			} else {
				r = 96;
				g = 0;
				b = 112;
			}
		} else if (objp->type == OBJ_PROP) {
			r = 255;
			g = 255;
			b = 255;
		} else
			Assert(0);

		float size = fl_sqrt(vm_vec_dist(&_viewport->camera.eye_pos, &objp->pos) / 20.0f);

		if (size < LOLLIPOP_SIZE) {
			size = LOLLIPOP_SIZE;
		}

		if (Fred_outline) {
			gr_set_color(std::min(r * 2, 255), std::min(g * 2, 255), std::min(b * 2, 255));
			g3_draw_htl_sphere(&objp->pos, size * 1.5f);
		} else {
			gr_set_color(r, g, b);
			g3_draw_htl_sphere(&objp->pos, size);
		}
	}

	if (objp->type == OBJ_WAYPOINT) {
		waypoint_list* wpt_list = find_waypoint_list_with_instance(objp->instance);
		if (!wpt_list || !wpt_list->get_no_draw_lines()) {
			for (auto objIdx : rendering_order) {
				o2 = &Objects[objIdx];
				if (o2->type == OBJ_WAYPOINT) {
					if ((o2->instance == objp->instance - 1) || (o2->instance == objp->instance + 1)) {
						g3_draw_htl_line(&o2->pos, &objp->pos);
					}
				}
			}
		}
	}

	render_model_x_htl(&objp->pos, _viewport->The_grid);
	rendering_order.push_back(OBJ_INDEX(objp));
}

void FredRenderer::render_volumetric_overlay() {
	if (!The_mission.volumetrics) {
		return;
	}

	constexpr float alpha = 0.35f;

	const volumetric_nebula& neb = *The_mission.volumetrics;
	if (!neb.get_enabled() || neb.getHullPof().empty()) {
		return;
	}

	const SCP_string& pof = neb.getHullPof();
	if (pof != _volumetric_cached_pof) {
		// Stamp the cache before model_load so a re-entrant paint (e.g. from
		// an Error() dialog pumping events on a missing POF) sees the load
		// as already attempted and bails out instead of re-loading.
		freeVolumetricModel();
		_volumetric_cached_pof = pof;
		if (cf_exists_full(pof.c_str(), CF_TYPE_MODELS)) {
			_volumetric_model_num = model_load(pof.c_str());
		} else {
			mprintf(("Volumetric nebula hull POF '%s' not found; skipping editor overlay.\n", pof.c_str()));
			if (_viewport->dialogProvider != nullptr) {
				SCP_string msg = "Volumetric nebula hull POF '";
				msg += pof;
				msg += "' was not found. The nebula will render without an editor overlay until a valid POF is set in the Volumetric Nebula dialog.";
				// This function runs inside the scene frame. A modal dialog here runs the event loop, and a paint in
				// that loop would start a second frame inside this one. Thus show the dialog after this paint.
				IDialogProvider* provider = _viewport->dialogProvider;
				QTimer::singleShot(0, this, [provider, msg]() {
					provider->showButtonDialog(DialogType::Warning, "Volumetric Nebula POF Missing", msg, {DialogButton::Ok});
				});
			}
		}
	}

	if (_volumetric_model_num < 0) {
		return;
	}

	const auto& col = neb.getNebulaColor();
	// Premultiply by alpha. MR_NO_TEXTURING + MR_ALL_XPARENT lands on
	// ALPHA_BLEND_ADDITIVE (glBlendFunc(GL_ONE, GL_ONE)) which ignores
	// src.alpha, so scaling RGB here is what actually controls intensity.
	const int r = static_cast<int>(std::get<0>(col) * alpha * 255.0f);
	const int g = static_cast<int>(std::get<1>(col) * alpha * 255.0f);
	const int b = static_cast<int>(std::get<2>(col) * alpha * 255.0f);
	const vec3d pos = neb.getPos();

	enable_htl();

	model_render_params fill;
	fill.set_color(r, g, b);
	fill.set_alpha(1.0f);
	fill.set_flags(MR_NO_LIGHTING | MR_NO_TEXTURING | MR_NO_BATCH | MR_ALL_XPARENT);
	model_render_immediate(&fill, _volumetric_model_num, &vmd_identity_matrix, &pos);

	disable_htl();
}

void FredRenderer::render_deferred_models(model_draw_list& scene) {
	enable_htl();

	// This must come before model_render_queue(), which reads Deferred_lighting
	gr_deferred_lighting_begin(true);
	scene.init();

	for (int i = 0; i <= Highest_object_index; ++i) {
		object* objp = &Objects[i];
		// The same tests as in obj_render_all()
		if ((objp->type == OBJ_NONE) || !objp->flags[Object::Object_Flags::Renders] || !obj_in_view_cone(objp)) {
			continue;
		}

		model_render_params params;
		if (!setModelParams(objp, &params)) {
			continue;
		}
		int model_num, model_instance_num;
		if (objp->type == OBJ_PROP) {
			model_num = object_get_model_num(objp);
			model_instance_num = object_get_model_instance_num(objp);
		} else {
			// object_get_model_num() does not know OBJ_START
			model_num = Ship_info[Ships[objp->instance].ship_info_index].model_num;
			model_instance_num = Ships[objp->instance].model_instance_num;
		}
		model_render_queue(&params, &scene, model_num, model_instance_num, &objp->orient, &objp->pos);
	}

	scene.init_render();

	if (Shadow_quality != ShadowQuality::Disabled) {
		shadow_cascade_params_bind(Num_cockpit_shadow_cascades, Num_shadow_cascades);
	}

	gr_zbuffer_set(ZBUFFER_TYPE_FULL);
	scene.render_all(ZBUFFER_TYPE_FULL);
	gr_zbuffer_set(ZBUFFER_TYPE_READ);
	gr_zbias(0);
	gr_set_cull(0);
	gr_clear_states();
	gr_set_fill_mode(GR_FILL_MODE_SOLID);

	gr_deferred_lighting_msaa();
	gr_deferred_lighting_end();

	// The parser does not make the volume of a volumetric nebula when Fred_running is set, so there is no fog to draw.
	// render_volumetric_overlay() shows the nebula.
	const bool no_volume = The_mission.volumetrics && The_mission.volumetrics->get_enabled();
	if (no_volume) {
		gr_override_fog(true);
	}
	gr_deferred_lighting_finish();
	if (no_volume) {
		gr_override_fog(false);
	}

	gr_reset_lighting();
	gr_zbuffer_set(ZBUFFER_TYPE_FULL);

	disable_htl();
}

void FredRenderer::render_transparent_models(model_draw_list& scene) {
	enable_htl();

	gr_zbuffer_set(ZBUFFER_TYPE_READ);
	scene.render_all(ZBUFFER_TYPE_READ);
	scene.render_all(ZBUFFER_TYPE_NONE);
	scene.render_insignias();
	scene.render_arcs();

	gr_zbuffer_set(ZBUFFER_TYPE_FULL);
	gr_zbias(0);
	gr_set_cull(0);
	gr_set_fill_mode(GR_FILL_MODE_SOLID);
	gr_clear_states();
	gr_reset_lighting();

	disable_htl();
}

void FredRenderer::continuePathTracing() {
	if (!path_tracing_active()) {
		// When path tracing starts, the image needs all frames
		_framesToConverge = FRAMES_TO_CONVERGE;
		return;
	}
	if (_framesToConverge > 0) {
		--_framesToConverge;
		continueUpdate();
	} else if (!path_tracing_denoiser_active()) {
		// The reference and the tests add samples without a limit
		continueUpdate();
	}
}

void FredRenderer::render_models(int cur_object_index, bool solidModels) {
	gr_set_color_fast(&colour_white);

	rendering_order.clear();

	if ((ENVMAP == -1) && strlen(The_mission.envmap_name)) {
		ENVMAP = bm_load(The_mission.envmap_name);
	}

	bool f = false;
	enable_htl();

	// Mirrors obj_render_queue_all()'s bind right before scene.render_all(). The model shaders
	// read rtShadowSampleCount, the RTAO params and the per-cascade smoothness out of this block,
	// but that bind lives in obj_render_queue_all() and we render through obj_render_all(), so
	// nothing here binds it for the model pass. Without it the pass runs on the zero-filled
	// fallback UBO -- a sample count of 0, which collapses traceShadowRayCone() to a single hard
	// ray and makes shadows ignore the sun's angular size entirely.
	if (Shadow_quality != ShadowQuality::Disabled) {
		shadow_cascade_params_bind(Num_cockpit_shadow_cascades, Num_shadow_cascades);
	}

	auto render_function = [&](object* objp) {
		this->render_one_model_htl(objp, cur_object_index, solidModels);
	};

	obj_render_all(render_function, &f);

	disable_htl();
}

void FredRenderer::render_frame(int cur_object_index,
	subsys_to_render& Render_subsys,
	bool box_marking,
	const Marking_box& marking_box,
	qreal scale)
{

	// Make sure our render target is the one being drawn into
	gr_use_viewport(_targetView);
	_devicePixelRatio = static_cast<float>(scale);

	// The size in device pixels. The Vulkan swap chain uses the same value where the surface lets the client
	// select the size (Wayland), so gr_screen and the swap chain agree. See os::Viewport::getPixelSize().
	const auto pixelSize = _targetView->getPixelSize();

	// Resize the rendering window in case the previous size was different
	gr_screen_resize(static_cast<int>(pixelSize.first), static_cast<int>(pixelSize.second));

	char buf[256];
	int x, y, w, h, inst;
	vec3d pos;
	vertex v;
	angles a, a_deg; //a is in rads, a_deg is in degrees

	if (g3_in_frame())
		g3_end_frame(); // ** Accounted for

	gr_reset_clip();
	gr_clear();

	g3_start_frame(1); // ** Accounted for
	// 1 means use zbuffering

	font::set_font(font::FONT1);
	light_reset();

	g3_set_view_matrix(&_viewport->camera.eye_pos, &_viewport->camera.eye_orient, EDITOR_DEFAULT_FOV);

	// Path tracing and -gr_rt_debug need a deferred pass. Without the solid models and the light, there is nothing to trace.
	const bool pathTracingPossible = view().Graphics.enablePostProcessing && view().Show_ship_models &&
		view().Lighting_on && light_deferred_enabled();
	path_tracing_set_editor_view_supported(pathTracingPossible);
	const bool deferred = pathTracingPossible && (path_tracing_active() || Cmdline_gr_rt_debug > 0);

	Ray_tracing_editor_params = [this](object* objp, model_render_params* params) {
		return setModelParams(objp, params);
	};

	// Optionally run the 3D world through the game's HDR post-processing pipeline (bloom,
	// tonemapping) instead of drawing straight to the default framebuffer.
	// Brackets only the 3D content, the same way game_render_frame() does; the 2D overlays further
	// down (distances, ship info, tooltips) stay outside it.
	std::optional<ScenePostProcessing> postProcessing;
	if (view().Graphics.enablePostProcessing) {
		postProcessing.emplace();
	} else {
		// gr_scene_texture_begin() builds the ray-tracing data of the frame. Without it, raytraced shadows on
		// Vulkan would go missing or use old positions.
		gr_prepare_frame_ray_tracing();
	}
	Ray_tracing_editor_params = nullptr;

	// Force max star detail so the editor always shows the full Num_stars count
	// regardless of the player's graphics quality setting (Detail.num_stars can be 0).
	int saved_detail_stars = Detail.num_stars;
	Detail.num_stars = MAX_DETAIL_VALUE;
	enable_htl();
	// For the motion vectors. Call this in each frame, so that the previous camera is always that of the previous frame.
	gr_capture_scene_camera(_viewport->camera.eye_pos);
	stars_draw(view().Show_stars, view().Show_stars, view().Show_stars, 0, 0);
	disable_htl();
	Detail.num_stars = saved_detail_stars;

	// Only an object that the model pass draws with polygons casts a shadow
	render_shadows([this](object* objp) { return isModelSolid(objp); });

	// The grid and the other lines come after the deferred pass, because they are not a part of the lit scene
	model_draw_list scene;
	if (deferred) {
		render_deferred_models(scene);
	}

	if (view().Show_horizon) {
		gr_set_color(128, 128, 64);
		g3_draw_horizon_line();
	}

	gr_set_color(192, 96, 16);
	draw_asteroid_field();

	if (view().Show_grid) {
		render_grid(_viewport->The_grid);
	}

	if (deferred) {
		render_transparent_models(scene);
	}

	gr_set_color(0, 0, 64);
	render_models(cur_object_index, !deferred);
	render_volumetric_overlay();

	// Inside the post-processing bracket, so that the jump nodes use the depth of the scene and ships hide them
	gr_set_color(0, 160, 0);

	enable_htl();
	for (auto& jn : Jump_nodes) {
		const object* jnObj = jn.GetSCPObject();
		if (jnObj != nullptr && _viewport->isObjectShown(jnObj)) {
			jn.Render(&jnObj->pos);
		}
	}
	disable_htl();

	// The boxes also use the depth of the scene, so the hull hides the far edges. Their labels come after the bracket.
	display_active_ship_subsystem(Render_subsys, cur_object_index, true);

	postProcessing.reset();

	if (view().Show_distances) {
		display_distances();
	}

	display_ship_info(cur_object_index);
	display_active_ship_subsystem(Render_subsys, cur_object_index, false);
	render_active_rect(box_marking, marking_box);

	if (query_valid_object(_viewport->Cursor_over) && _viewport->isObjectShown(&Objects[_viewport->Cursor_over])) { // display a tool-tip like infobox
		pos = Objects[_viewport->Cursor_over].pos;
		inst = Objects[_viewport->Cursor_over].instance;
		if ((Objects[_viewport->Cursor_over].type == OBJ_SHIP) || (Objects[_viewport->Cursor_over].type == OBJ_START)) {
			vm_extract_angles_matrix(&a, &Objects[_viewport->Cursor_over].orient);

			a_deg.h = a.h * CONVERT_DEGREES; // convert angles to more readable degrees
			a_deg.p = a.p * CONVERT_DEGREES;
			a_deg.b = a.b * CONVERT_DEGREES;

			sprintf(buf,
					"%s\n%s\n( %.1f , %.1f , %.1f ) \nPitch: %.2f\nBank: %.2f\nHeading: %.2f",
					Ships[inst].ship_name,
					Ship_info[Ships[inst].ship_info_index].short_name,
					pos.xyz.x,
					pos.xyz.y,
					pos.xyz.z,
					a_deg.p,
					a_deg.b,
					a_deg.h);
		} else if (Objects[_viewport->Cursor_over].type == OBJ_WAYPOINT) {
			int idx;
			waypoint_list* wp_list = find_waypoint_list_with_instance(inst, &idx);
			Assertion(wp_list != nullptr, "Could not find waypoint list for object instance %d", inst);
			if (wp_list == nullptr) {
				sprintf(buf, "Waypoint %d\n( %.1f , %.1f , %.1f ) ", idx + 1, pos.xyz.x, pos.xyz.y, pos.xyz.z);
			} else {
				sprintf(buf,
						"%s\nWaypoint %d\n( %.1f , %.1f , %.1f ) ",
						wp_list->get_name(),
						idx + 1,
						pos.xyz.x,
						pos.xyz.y,
						pos.xyz.z);
			}
		} else {
			sprintf(buf, "( %.1f , %.1f , %.1f ) ", pos.xyz.x, pos.xyz.y, pos.xyz.z);
		}

		g3_rotate_vertex(&v, &pos);
		if (!(v.codes & CC_BEHIND)) {
			if (!(g3_project_vertex(&v) & PF_OVERFLOW)) {
				gr_get_string_size(&w, &h, buf);
				// scale the box to match the scaled label text
				w = fl2i(w * labelFontScale());
				h = fl2i(h * labelFontScale());

				x = (int) v.screen.xyw.x;
				y = (int) v.screen.xyw.y + 20;
				// keep the whole box inside the drawing area
				x = std::max(7, std::min(x, gr_screen.clip_width - w - 1));
				y = std::max(6, std::min(y, gr_screen.clip_height - h - 1));

				gr_set_color_fast(&colour_white);
				gr_rect(x - 7, y - 6, w + 8, h + 7);

				gr_set_color_fast(&colour_black);
				gr_rect(x - 5, y - 5, w + 5, h + 5);

				gr_set_color_fast(&colour_white);
				gr_string(x, y, buf, GR_RESIZE_FULL, labelFontScale());
			}
		}
	}

	sprintf(buf, "(%.1f,%.1f,%.1f)", _viewport->camera.eye_pos.xyz.x, _viewport->camera.eye_pos.xyz.y, _viewport->camera.eye_pos.xyz.z);
	gr_get_string_size(&w, &h, buf);
	w = fl2i(w * labelFontScale());
	gr_set_color_fast(&colour_white);
	gr_string(gr_screen.max_w - w - 2, 2, buf, GR_RESIZE_FULL, labelFontScale());

	const auto hiddenLayerCount = _viewport->getHiddenLayerCount();
	if (hiddenLayerCount > 0) {
		gr_set_color(255, 0, 0);
		sprintf(buf, "%d %s Hidden",
				hiddenLayerCount,
				hiddenLayerCount == 1 ? "Layer" : "Layers");
		gr_string(8, 8, buf, GR_RESIZE_FULL, labelFontScale());
	}

	g3_end_frame(); // ** Accounted for
	render_compass();

	gr_flip();

	gr_reset_clip();

	g3_start_frame(0); // ** Accounted for
	g3_set_view_matrix(&_viewport->camera.eye_pos, &_viewport->camera.eye_orient, EDITOR_DEFAULT_FOV);

	continuePathTracing();

	// Other views, such as the briefing map, have no deferred pass
	path_tracing_set_editor_view_supported(false);
}
void FredRenderer::resize(int width, int height) {
	// Make sure the following call targets the right view port
	gr_use_viewport(_targetView);

	gr_screen_resize(width, height);

	// We need to rerender the scene now
	scheduleUpdate();
}
ViewSettings& FredRenderer::view() {
	return _viewport->view;
}

float FredRenderer::labelFontScale() {
	return view().Label_font_scale * _devicePixelRatio;
}

} // namespace fso::fred
