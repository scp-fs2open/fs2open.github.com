#pragma once

#include "EditorViewport.h"
#include "FredRenderer.h"

#include <globalincs/globals.h>
#include <jumpnode/jumpnode.h>
#include <object/waypoint.h>
#include <osapi/osapi.h>
#include <ship/ship.h>

#include <QObject>
#include <QString>
#include <QTimer>
#include <functional>
#include <memory>
#include <stdexcept>

namespace fso::fred {

struct subsys_to_render {
	bool do_render = false;
	object* ship_obj = nullptr;
	ship_subsys* cur_subsys = nullptr;
};

enum class WingNameError {
	None,
	Empty,
	TooLong,
	DuplicateWing,
	DuplicateShip,
	DuplicateTargetPriority,
	DuplicateWaypointList,
	DuplicateJumpNode,
};

struct WingNameCheck {
	bool ok;
	WingNameError error;
	std::string message; // human-readable for dialogs
};

enum class GlobalShieldStatus {
	HasShields,
	NoShields,
	MixedShields
};

/*! Game editor.
 * Handles everything needed to edit the game,
 * without any knowledge of the actual GUI framework stack.
 *
 * Since SCP does not (yet) allow multiple simulations to run
 * simultaneously, this class should be treated as a singleton.
 *
 */
class Editor : public QObject {
	Q_OBJECT

  public:
	Editor();

	void clean_up_selections();

	void unmark_all();

	void createNewMission();

	/**
	 * @brief Returns the autosave file for a mission path, or the untitled autosave file for an empty path.
	 * @details The name contains a hash of the full path. Thus two missions with the same file name in
	 * different folders do not share an autosave.
	 */
	QString autosavePathFor(const QString& missionPath) const;

	/**
	 * @brief Deletes the autosave of a mission path, if it exists.
	 * @details Call it when the autosave content is not necessary: after a save, a revert, or a discard.
	 * Otherwise, the next load offers changes that are saved or that the user discarded.
	 */
	void removeAutosave(const QString& missionPath) const;

	void startAutosaveTimer(int intervalSeconds);
	void stopAutosaveTimer();
	/**
	 * @brief The file that Save writes to. It is empty for a new mission, a template, and an FS1 import.
	 * @details loadMission() and createNewMission() set it. Save As sets it with setCurrentMissionPath().
	 */
	const QString& currentMissionPath() const { return _currentMissionPath; }
	void setCurrentMissionPath(const QString& path);
	const QString& autosaveDirectory() const { return _autosaveDirectory; }
	static QString autosaveDirectoryPath();

	/**
	 * @brief Loads a mission.
	 * @param filepath The file to load.
	 * @param flags The MPF_* parse flags. A file with the .fst extension always loads as a template.
	 * @param offerAutosaveRecovery If true and a newer autosave exists, ask the user to load the autosave.
	 * @param keepCurrent If true and the file is missing or damaged, the open mission stays. The caller must then
	 * start the autosave timer again.
	 * @details On success, currentMissionPath() is the file that Save writes to, and missionLoaded() sends it.
	 * A recovered autosave belongs to filepath, and its content is not saved yet.
	 * @return true if the mission loaded. On failure, the editor shows an error, and creates a new mission if the
	 * open mission does not stay.
	 */
	bool loadMission(const std::string& filepath, int flags = 0, bool offerAutosaveRecovery = false, bool keepCurrent = false);

	void markObject(int objId);
	void unmarkObject(int objId);

	void selectObject(int objId);

	EditorViewport* createEditorViewport(os::Viewport* renderView);

	/* Schedules updates for all renderes */
	void updateAllViewports();

	int create_player(vec3d* pos, matrix* orient, int type = -1);

	int create_ship(matrix* orient, vec3d* pos, int ship_type);

	int create_waypoint(vec3d* pos, int waypoint_instance);

	bool query_ship_name_duplicate(int ship);

	void fix_ship_name(int ship);

	int getNumMarked();

	void hideMarkedObjects();
	void showHiddenObjects();

	void lockMarkedObjects();
	void unlockAllObjects();

	int dup_object(object* objp);

	int delete_object(int obj);

	void setActiveViewport(EditorViewport* viewport);

	///! Non-copyable.
	Editor(const Editor&) = delete;
	///! Non-copyable.
	const Editor& operator=(const Editor&) = delete;

  public slots:
	/*! Update the game but doesn't render anything. */
	void update();

	/*! Emit layerVisibilityChanged — called by EditorViewport after toggling a layer. */
	void notifyLayerVisibilityChanged() { layerVisibilityChanged(); }

	/*! Emit layerStructureChanged — called by EditorViewport when layers are added/removed or objects move between layers. */
	void notifyLayerStructureChanged() { layerStructureChanged(); }

	/*! Emit layerListChanged — called by EditorViewport when layer names are added/removed/reloaded. */
	void notifyLayerListChanged() { layerListChanged(); }

  signals:
	/**
	 * @brief Emitted when the autosave timer fires; receiver performs the actual file save.
	 * @param savePath Absolute path for the autosave file
	 */
	void autosaveDue(const QString& savePath);

	/**
	 * @brief Signal for when a new mission has been loaded
	 * @param filepath The path of the mission file, empty if new mission
	 */
	/**
	 * @param filepath The value of currentMissionPath().
	 * @param hasUnsavedContent true if the mission content is not in that file (a recovered autosave).
	 */
	void missionLoaded(const std::string& filepath, bool hasUnsavedContent);

	/**
	 * @brief A signal emitted when the mission has changed somehow
	 */
	void missionChanged();

	/**
	 * @brief Signal which is emitted when the currently selected object changed
	 * @param new_obj The newly selected object index, may be -1 if no object is selected
	 */
	void currentObjectChanged(int new_obj);

	/**
	 * @brief A signal which is emitted if the marking status of an object changed
	 * @param obj The object which changed
	 * @param marked @c true if the object is now marked, @c false otherwise
	 */
	void objectMarkingChanged(int obj, bool marked);

	/**
	 * @brief A signal emitted when a layer's visibility has been toggled
	 */
	void layerVisibilityChanged();

	/**
	 * @brief A signal emitted when the layer list changes (add/remove) or an object moves between layers
	 */
	void layerStructureChanged();

	/**
	 * @brief A signal emitted when the layer name list itself changes (add/remove/reload)
	 */
	void layerListChanged();

  public:
	// object numbers for ships in a wing.
	int wing_objects[MAX_WINGS][MAX_SHIPS_PER_WING];

	int currentObject = -1;
	int cur_wing = -1;
	int cur_ship = -1;

	waypoint* cur_waypoint = nullptr;
	waypoint_list* cur_waypoint_list = nullptr;

	subsys_to_render Render_subsys;

	void ai_update_goal_references(sexp_ref_type type, const char* old_name, const char* new_name);

	// Goober5000
	void update_texture_replacements(const char* old_name, const char* new_name);

	int set_reinforcement(const char* name, int state);

	/**
	 * @brief Forms a wing from marked objects
	 *
	 * @returns  0 If successful, or
	 * @returns -1 If an error occured
	 */
	int create_wing();

	enum class LockedObjects { Include, Skip };

	/**
	 * @brief Mark all ships within this wing
	 *
	 * @param[in] wing Index of the wing to mark
	 * @param[in] locked Skip for the Select Wing commands: like a click in the viewport, they do not select
	 *                   a locked ship. Include for a selection of the wing by name, for example in the Wing Editor.
	 */
	void mark_wing(int wing, LockedObjects locked);

	bool query_single_wing_marked();

	bool wing_is_player_wing(int);

	static bool wing_contains_player_start(int);

	static WingNameCheck validate_wing_name(const SCP_string& new_name, int ignore_wing = -1);

	bool rename_wing(int wing, const SCP_string& new_name, bool rename_members = true);

	// DA 1/7/99 These ship names are not variables
	int rename_ship(int ship, const char* name, bool update_display_name = true);

	/**
	 * @brief Delete a whole wing, leaving ships intact but wingless.
	 *
	 * @param[in] wing_num Index of the wing
	 */
	void disband_wing(int wing_num);

	void delete_marked();

	int delete_wing(int wing_num, int bypass = 0);

	void select_next_subsystem();
	void select_previous_subsystem();
	void cancel_select_subsystem();

	void select_next_object();
	void select_previous_object();

	static SCP_vector<SCP_string> get_docking_list(int model_index);

	void exportShieldSysData(SCP_vector<GlobalShieldStatus>& teams, SCP_map<int, GlobalShieldStatus>& types) const;
	void importShieldSysData(const SCP_vector<GlobalShieldStatus>& teams, const SCP_map<int, GlobalShieldStatus>& types);
	void normalizeShieldSysData();

	static void strip_quotation_marks(SCP_string& str);
	static void pad_with_newline(SCP_string& str, size_t max_size = std::numeric_limits<size_t>::max());
	static SCP_string get_display_name_for_text_box(const SCP_string &orig_name);

	// per-team ship and weapon usage (class index -> count used in starting wings)
	struct LoadoutUseCounts {
		SCP_map<int, int> ships;
		SCP_map<int, int> weapons;
	};

	const SCP_vector<LoadoutUseCounts> &getStartingWingLoadoutUseCounts();

	static const ai_goal_list* getAi_goal_list();
	static int getAigoal_list_size();

  private slots:
	void performTimedAutosave();

  private: // NOLINT(readability-redundant-access-specifiers)
	/**
	 * @brief Asks the user to load the autosave of a mission if the autosave is newer than the mission file.
	 * @return The autosave path with native separators, or an empty string if the mission file stays.
	 */
	QString askToUseNewerAutosave(const QString& missionPath);

	QTimer*  _autosaveTimer        = nullptr;
	QString  _autosaveDirectory;
	QString  _currentMissionPath;

	void clearMission(bool fast_reload = false);

	void initialSetup();

	void setupCurrentObjectIndices(int obj);
	// Next or previous object: moves the selection one object forward or back in obj_used_list
	void select_adjacent_object(bool forward);

	SCP_vector<std::unique_ptr<EditorViewport>> _viewports;
	EditorViewport* _lastActiveViewport = nullptr;

	int numMarked = 0;

	SCP_vector<GlobalShieldStatus> Shield_sys_teams;
	SCP_map<int, GlobalShieldStatus> Shield_sys_types;	// ship class -> shield status; absent = HasShields

	bool already_deleting_wing = false;

	// ship and weapon usage pools, one entry per team
	SCP_vector<LoadoutUseCounts> _loadout_usage;

	int common_object_delete(int obj);

	int reference_handler(const char* name, sexp_ref_type type, int obj);

	int sexp_reference_handler(int node, sexp_src source, int source_index, const char* msg);
	int orders_reference_handler(sexp_src source, int source_index, char* msg);

	void retire_ship_name(int ship);

	int delete_ship_from_wing(int ship);

	int invalidate_references(const char* name, sexp_ref_type type);

	void delete_reinforcement(const char* name);

	// changes the currently selected wing.  It is assumed that cur_wing == cur_ship's wing
	// number.  Don't call this if this won't be true, or else you'll screw things up.
	void set_cur_wing(int wing);

	/**
	 * @brief Checks wing dependencies
	 *
	 * @TODO verify
	 */
	int check_wing_dependencies(int wing_num);

	void clear_deleted_wing(int wing_num);

	/**
	 * @brief Takes a player out of a wing, deleting wing if that was the only ship in it.
	 */
	void remove_player_from_wing(int player, int min = 1);

	/**
	 * @brief Takes a ship out of a wing, deleting the wing if that was the only ship in it.
	 *
	 * @param[in] ship Index of the ship to remove (Ships[i])
	 * @param[in] min  Minimum number of ships in a wing.
	 *   Pass a 0 to allow a wing to exist without any ships in it, or pass a value >1 to have the wing deleted when it
	 * has this many members in it
	 */
	void remove_ship_from_wing(int ship, int min = 1);

	/**
	 * @brief Finds a free wing slot (i.e. unused)
	 */
	static int find_free_wing();

	int get_visible_sub_system_count(ship* shipp);

	int get_next_visible_subsys(ship* shipp, ship_subsys** next_subsys);

	int get_prev_visible_subsys(ship* shipp, ship_subsys** prev_subsys);

	void updateStartingWingLoadoutUseCounts();
};

} // namespace fso::fred

extern char Fred_callsigns[MAX_SHIPS][NAME_LENGTH + 1];
extern char Fred_alt_names[MAX_SHIPS][NAME_LENGTH + 1];
