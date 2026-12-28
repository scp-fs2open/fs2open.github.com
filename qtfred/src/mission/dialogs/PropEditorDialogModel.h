#pragma once

#include "mission/dialogs/AbstractDialogModel.h"
#include "mission/missionparse.h"
#include "missioneditor/sexp_tree_model.h"

struct prop;

namespace fso::fred::dialogs {

class PropEditorDialogModel : public AbstractDialogModel {
	Q_OBJECT

 public:
	PropEditorDialogModel(QObject* parent, EditorViewport* viewport);

	bool apply() override;
	void reject() override;

	bool hasValidSelection() const;
	bool hasMultipleSelection() const;
	int getSingleSelectedPropObject() const;
	static bool hasAnyPropsInMission();
	const SCP_string& getPropName() const;
	bool setPropName(const SCP_string& name);

	const SCP_vector<std::pair<SCP_string, size_t>>& getFlagLabels() const;
	const SCP_vector<int>& getFlagState() const;
	void setFlagState(size_t index, int state);
	static SCP_vector<std::pair<SCP_string, SCP_string>> getPropFlagDescriptions();

	void selectNextProp();
	void selectPreviousProp();

	SCP_string getLayer() const;
	void setLayer(const SCP_string& layer);

	const SCP_vector<int>& getSelectedProps() const;
	int getSpawnCue() const;
	int getDespawnCue() const;
	bool spawnCuesDiffer() const;
	bool despawnCuesDiffer() const;
	bool getUpdateSpawnCue() const;
	bool getUpdateDespawnCue() const;
	void setUpdateSpawnCue(bool update);
	void setUpdateDespawnCue(bool update);
	// -1 if the selected props have different delays
	int getSpawnDelay() const;
	int getDespawnDelay() const;
	void setSpawnCue(const SexpTreeModel& tree);
	void setDespawnCue(const SexpTreeModel& tree);
	void setSpawnDelay(int delay);
	void setDespawnDelay(int delay);

 signals:
	void modelDataChanged();

 private slots:
	void onSelectedObjectChanged(int);
	void onSelectedObjectMarkingChanged(int, bool);
	void onMissionChanged();

 private: // NOLINT(readability-redundant-access-specifiers)
	void initializeData();
	void scheduleInitializeData();
	void showErrorDialogNoCancel(const SCP_string& message);
	void selectPropFromObjectList(object* start, bool forward);
	void selectFirstPropInMission();
	SCP_vector<int> getSelectedPropObjects() const;
	SCP_vector<prop*> selectedProps() const;
	static bool getFlagValueForObject(const object& obj, size_t flag_index);
	static int tristate_set(bool value, int current_state);

	SCP_string _propName;
	SCP_vector<std::pair<SCP_string, size_t>> _flagLabels;
	SCP_vector<int> _flagState;
	SCP_vector<int> _selectedPropObjects;
	bool _updateSpawnCue = true;
	bool _updateDespawnCue = true;
	bool _bypass_errors = false;
	bool _initPending = false;
};

}
