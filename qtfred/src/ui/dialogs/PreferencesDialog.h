#pragma once

#include <QDialog>

#include "mission/dialogs/PreferencesDialogModel.h"
#include "ui/FredView.h"

class QKeySequenceEdit;

namespace fso::fred::dialogs {

namespace Ui {
class PreferencesDialog;
}

class PreferencesDialog : public QDialog {
	Q_OBJECT

public:
	explicit PreferencesDialog(FredView* parent, EditorViewport* viewport);
	~PreferencesDialog() override;

private slots:
	void applyChanges();
	// General
	void on_offerAutosaveRecovery_toggled(bool checked);
	void on_autosaveIntervalSeconds_valueChanged(int value);
	void on_sexpNumberEveryN_valueChanged(int value);
	void on_createBakOnSave_toggled(bool checked);
	void on_moveShipsWhenUndocking_toggled(bool checked);
	void on_alwaysSaveDisplayNames_toggled(bool checked);
	void on_checkPotentialIssues_toggled(bool checked);
	void on_applyAutoCorrections_toggled(bool checked);
	void on_toolbarIconSizeCombo_currentIndexChanged(int index);
	void on_outlineLodCombo_currentIndexChanged(int index);
	void on_labelFontScaleSpin_valueChanged(double value);
	void on_themeCombo_currentIndexChanged(int index);
	// Graphics
	void on_backendCombo_currentIndexChanged(int index);
	void on_enablePostProcessing_toggled(bool checked);
	void on_shadowQualityCombo_currentIndexChanged(int index);
	void on_shadowContactHardening_toggled(bool checked);
	void on_shadowMethodCombo_currentIndexChanged(int index);
	void on_aaModeCombo_currentIndexChanged(int index);
	void on_pathTracingCombo_currentIndexChanged(int index);
	void on_textureFilterCombo_currentIndexChanged(int index);
	void on_anisotropyCombo_currentIndexChanged(int index);
	void on_gammaSpin_valueChanged(double value);
	void on_dataMenuStyleCombo_currentIndexChanged(int index);
	void on_classicMenuLayout_toggled(bool checked);
	void on_showSexpHelpMissionEvents_toggled(bool checked);
	void on_showSexpHelpMissionGoals_toggled(bool checked);
	void on_showSexpHelpMissionCutscenes_toggled(bool checked);
	void on_showSexpHelpShipEditor_toggled(bool checked);
	void on_showSexpHelpWingEditor_toggled(bool checked);

	// Grid
	void on_xyPlaneRadio_toggled(bool checked);
	void on_xzPlaneRadio_toggled(bool checked);
	void on_yzPlaneRadio_toggled(bool checked);
	void on_gridCenterX_valueChanged(int value);
	void on_gridCenterY_valueChanged(int value);
	void on_gridCenterZ_valueChanged(int value);

	// Grid
	void on_resetGridButton_clicked();

	// Controls
	void on_invertOrbitX_toggled(bool checked);
	void on_invertOrbitY_toggled(bool checked);
	void on_orbitSelectionMidpoint_toggled(bool checked);
	void on_resetDefaultsButton_clicked();

private: // NOLINT(readability-redundant-access-specifiers)
	void initializeUi();
	void updateUi();

	std::unique_ptr<Ui::PreferencesDialog> ui;
	std::unique_ptr<PreferencesDialogModel> _model;
	std::map<ControlAction, QKeySequenceEdit*> _controlEditors;
	FredView* _fredView = nullptr;
	EditorViewport* _viewport = nullptr;
};

} // namespace fso::fred::dialogs
