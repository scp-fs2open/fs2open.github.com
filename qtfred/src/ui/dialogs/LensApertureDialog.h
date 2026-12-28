#pragma once

#include <QtWidgets/QDialog>

#include "mission/dialogs/BackgroundEditorDialogModel.h"

class QCheckBox;
class QLabel;
class QSlider;

namespace fso::fred::dialogs {

namespace Ui {
class LensApertureDialog;
}

// Edits the overrides of the camera lens of the mission, thus all of lens_settings. Each control applies
// immediately. The controls come from the field table in LensApertureDialog.cpp and not from the .ui file.
class LensApertureDialog : public QDialog {
	Q_OBJECT

  public:
	explicit LensApertureDialog(QWidget* parent, BackgroundEditorDialogModel* model);
	~LensApertureDialog() override;

  private:
	// The widgets of one field: a slider with its value, or a checkbox
	struct row {
		QSlider* slider = nullptr;
		QLabel* value = nullptr;
		QCheckBox* check = nullptr;
	};

	void buildFields();
	void updateUi();
	// A reset button is enabled when the mission overrides its group
	void updateResetButtons();
	void applyField(int index);

	std::unique_ptr<Ui::LensApertureDialog> ui;
	BackgroundEditorDialogModel* _model;
	SCP_vector<row> _rows; // parallel to the field table
};

} // namespace fso::fred::dialogs
