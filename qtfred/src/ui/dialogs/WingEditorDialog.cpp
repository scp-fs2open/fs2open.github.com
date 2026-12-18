#include "WingEditorDialog.h"
#include "General/CheckBoxListDialog.h"
#include "General/ImagePickerDialog.h"
#include "ShipEditor/ShipGoalsDialog.h"
#include "ShipEditor/ShipCustomWarpDialog.h"

#include "ui_WingEditorDialog.h"

#include <globalincs/globals.h>
#include <mission/missionparse.h>
#include <ship/ship.h>
#include <ui/util/SignalBlockers.h>
#include <ui/util/ImageRenderer.h>
#include <QShortcut>
#include <ui/util/menu.h>
#include <QMessageBox>

namespace fso::fred::dialogs {

WingEditorDialog::WingEditorDialog(FredView* parent, EditorViewport* viewport)
	: QDialog(parent), SexpTreeEditorInterface(flagset<TreeFlags>()),
	  ui(new Ui::WingEditorDialog()), _model(new WingEditorDialogModel(this, viewport)),
	  _viewport(viewport)
{
	ui->setupUi(this);

	_show_sexp_help = viewport->Show_sexp_help_wing_editor;
	ui->HelpTitle->setVisible(_show_sexp_help);
	ui->helpText->setVisible(_show_sexp_help);

	// Shift+F1 toggles the sexp help pane for this session without changing the saved preference.
	auto* helpToggle = new QShortcut(QKeySequence(QStringLiteral("Shift+F1")), this);
	connect(helpToggle, &QShortcut::activated, this, [this] {
		_show_sexp_help = !_show_sexp_help;
		ui->HelpTitle->setVisible(!_cues_hidden && _show_sexp_help);
		ui->helpText->setVisible(!_cues_hidden && _show_sexp_help);
		QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
		resize(sizeHint());
	});

	// F6 / Shift+F6 cycle to the next / previous wing, mirroring the Next/Prev buttons.
	auto* nextShortcut = new QShortcut(QKeySequence(Qt::Key_F6), this);
	connect(nextShortcut, &QShortcut::activated, this, [this] { ui->nextWingButton->click(); });
	auto* prevShortcut = new QShortcut(QKeySequence(QStringLiteral("Shift+F6")), this);
	connect(prevShortcut, &QShortcut::activated, this, [this] { ui->prevWingButton->click(); });

	ui->wingNameEdit->setMaxLength(NAME_LENGTH - 1);
	ui->wingDisplayNameEdit->setMaxLength(NAME_LENGTH - 1);

	setWindowTitle(tr("Wing Editor"));
	
	// Whenever the model reports changes, refresh the UI
	connect(_model.get(), &AbstractDialogModel::modelChanged, this, &WingEditorDialog::updateUi);
	connect(_model.get(), &WingEditorDialogModel::wingChanged, this, [this] {
		initializeUi();
		updateUi();
	});

	connect(ui->arrivalTree, &sexp_tree_view::modified, this, &WingEditorDialog::on_arrivalTree_modified);
	connect(ui->arrivalTree, &sexp_tree_view::helpChanged, this, [this](const QString& help) { ui->helpText->setPlainText(help); });
	connect(ui->arrivalTree, &sexp_tree_view::miniHelpChanged, this, [this](const QString& help) { ui->HelpTitle->setText(help); });
	connect(ui->departureTree, &sexp_tree_view::modified, this, &WingEditorDialog::on_departureTree_modified);
	connect(ui->departureTree, &sexp_tree_view::helpChanged, this, [this](const QString& help) { ui->helpText->setPlainText(help); });
	connect(ui->departureTree, &sexp_tree_view::miniHelpChanged, this, [this](const QString& help) { ui->HelpTitle->setText(help); });

	// "Select Wing" menu: jump the editor to any wing in the mission.
	Editor* editor = viewport->editor;
	util::installSelectMenu(
		this,
		viewport,
		[]() {
			std::vector<util::SelectMenuEntry> entries;
			for (int i = 0; i < MAX_WINGS; i++) {
				if (Wings[i].wave_count) {
					entries.push_back({QString::fromUtf8(Wings[i].name), i});
				}
			}
			return entries;
		},
		[editor]() { return editor->cur_wing; },
		[editor](int wing) { editor->mark_wing(wing, Editor::LockedObjects::Include); },
		tr("&Select Wing"));

	initializeUi();
	updateUi();

	// Resize the dialog to the minimum size
	resize(QDialog::sizeHint());
}

WingEditorDialog::~WingEditorDialog() = default;

void WingEditorDialog::updateUi()
{
	util::SignalBlockers blockers(this);
	
	ui->waveThresholdSpinBox->setMaximum(_model->getMaxWaveThreshold());
	ui->arrivalDistanceSpinBox->setMinimum(_model->getMinArrivalDistance());
	
	// Top section, first column
	ui->wingNameEdit->setText(_model->getWingName().c_str());
	ui->wingDisplayNameEdit->setText(_model->getWingDisplayName().c_str());
	ui->wingLeaderCombo->setCurrentIndex(_model->getWingLeaderIndex());
	ui->numWavesSpinBox->setValue(_model->getNumberOfWaves());
	ui->waveThresholdSpinBox->setValue(_model->getWaveThreshold());
	ui->hotkeyCombo->setCurrentIndex(ui->hotkeyCombo->findData(_model->getHotkey()));

	// Top section, second column
	ui->formationCombo->setCurrentIndex(ui->formationCombo->findData(_model->getFormationId()));
	ui->formationScaleSpinBox->setValue(_model->getFormationScale());
	updateLogoPreview();

	// Arrival controls
	ui->arrivalLocationCombo->setCurrentIndex(static_cast<int>(_model->getArrivalType()));
	ui->arrivalDelaySpinBox->setValue(_model->getArrivalDelay());
	ui->minDelaySpinBox->setValue(_model->getMinWaveDelay());
	ui->maxDelaySpinBox->setValue(_model->getMaxWaveDelay());
	ui->arrivalTargetCombo->setCurrentIndex(ui->arrivalTargetCombo->findData(_model->getArrivalTarget()));
	ui->arrivalDistanceSpinBox->setValue(_model->getArrivalDistance());

	ui->arrivalTree->initializeEditor(_viewport->editor, this, _viewport);
	ui->arrivalTree->load_tree(_model->getArrivalTree());
	ui->arrivalTree->expandAll();
	if (ui->arrivalTree->select_sexp_node != -1) {
		ui->arrivalTree->hilite_item(ui->arrivalTree->select_sexp_node);
	}
	ui->noArrivalWarpCheckBox->setChecked(_model->getNoArrivalWarpFlag());
	ui->noArrivalWarpAdjustCheckbox->setChecked(_model->getNoArrivalWarpAdjustFlag());

	// Departure controls
	ui->departureLocationCombo->setCurrentIndex(static_cast<int>(_model->getDepartureType()));
	ui->departureDelaySpinBox->setValue(_model->getDepartureDelay());
	ui->departureTargetCombo->setCurrentIndex(ui->departureTargetCombo->findData(_model->getDepartureTarget()));
	ui->departureTree->initializeEditor(_viewport->editor, this, _viewport);
	ui->departureTree->load_tree(_model->getDepartureTree());
	ui->departureTree->expandAll();
	if (ui->departureTree->select_sexp_node != -1) {
		ui->departureTree->hilite_item(ui->departureTree->select_sexp_node);
	}
	ui->noDepartureWarpCheckBox->setChecked(_model->getNoDepartureWarpFlag());
	ui->noDepartureWarpAdjustCheckbox->setChecked(_model->getNoDepartureWarpAdjustFlag());

	enableOrDisableControls();
}

void WingEditorDialog::updateLogoPreview()
{
	QImage img;
	QString err;
	const auto filename = _model->getSquadLogo();
	if (fso::fred::util::loadImageToQImage(filename, img, &err)) {
		// scale to the preview area
		const auto pix = QPixmap::fromImage(img).scaled(ui->squadLogoImage->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
		ui->squadLogoImage->setPixmap(pix);
		ui->squadLogoFile->setText(filename.c_str());
	} else {
		ui->squadLogoImage->setPixmap(QPixmap());
		ui->squadLogoFile->setText("(no logo)");
	}
}

void WingEditorDialog::enableOrDisableControls()
{
	util::SignalBlockers blockers(this);
	
	auto enableAll = [&](bool on) {
		// Top section, first column
		ui->wingNameEdit->setEnabled(on);
		ui->wingDisplayNameEdit->setEnabled(on);
		ui->wingLeaderCombo->setEnabled(on);
		ui->numWavesSpinBox->setEnabled(on);
		ui->waveThresholdSpinBox->setEnabled(on);
		ui->hotkeyCombo->setEnabled(on);
		ui->wingFlagsButton->setEnabled(on);
		// Top section, second column
		ui->formationCombo->setEnabled(on);
		ui->formationScaleSpinBox->setEnabled(on);
		ui->alignFormationButton->setEnabled(on);
		// Top section, third column
		ui->deleteWingButton->setEnabled(on);
		ui->disbandWingButton->setEnabled(on);
		ui->addShipButton->setEnabled(on);
		ui->initialOrdersButton->setEnabled(on);
		// Middle section
		ui->setSquadLogoButton->setEnabled(on);
		// Arrival controls
		ui->arrivalLocationCombo->setEnabled(on);
		ui->arrivalDelaySpinBox->setEnabled(on);
		ui->minDelaySpinBox->setEnabled(on);
		ui->maxDelaySpinBox->setEnabled(on);
		ui->arrivalTargetCombo->setEnabled(on);
		ui->arrivalDistanceSpinBox->setEnabled(on);
		ui->restrictArrivalPathsButton->setEnabled(on);
		ui->customWarpinButton->setEnabled(on);
		ui->arrivalTree->setEnabled(on);
		ui->noArrivalWarpCheckBox->setEnabled(on);
		ui->noArrivalWarpAdjustCheckbox->setEnabled(on);
		// Departure controls
		ui->departureLocationCombo->setEnabled(on);
		ui->departureDelaySpinBox->setEnabled(on);
		ui->departureTargetCombo->setEnabled(on);
		ui->restrictDeparturePathsButton->setEnabled(on);
		ui->customWarpoutButton->setEnabled(on);
		ui->departureTree->setEnabled(on);
		ui->noDepartureWarpCheckBox->setEnabled(on);
		ui->noDepartureWarpAdjustCheckbox->setEnabled(on);
	};

	if (!_model->wingIsValid()) {
		enableAll(false);
		clearGeneralFields();
		clearArrivalFields();
		clearDepartureFields();
		return;
	}

	enableAll(true);

	const bool isPlayerWing = _model->isPlayerWing();
	const bool containsPlayerStart = _model->containsPlayerStart();
	const bool allFighterBombers = _model->wingAllFighterBombers();

	// Waves / Threshold: locked for multiplayer starting/TVT wings, which must have exactly one
	// wave; single-player wings, including the player wing, can have multiple waves.  Also
	// requires all members to be fighter/bombers.
	const bool wavesEnabled = !(isPlayerWing && (The_mission.game_type & MISSION_TYPE_MULTI)) && allFighterBombers;
	ui->numWavesSpinBox->setEnabled(wavesEnabled);
	ui->waveThresholdSpinBox->setEnabled(wavesEnabled);

	// Arrival delay is locked for starting wings (SP player wing or MP starting wing), since
	// they must be present at mission start; the arrival location remains editable because it
	// governs where subsequent waves arrive from
	const bool arrivalDelayEditable = !isPlayerWing;
	ui->arrivalDelaySpinBox->setEnabled(arrivalDelayEditable);
	ui->minDelaySpinBox->setEnabled(arrivalDelayEditable);
	ui->maxDelaySpinBox->setEnabled(arrivalDelayEditable);

	// Arrival location, target/distance, and path/custom buttons
	const bool arrivalIsDockBay = _model->arrivalIsDockBay();
	const bool arrivalNeedsTarget = _model->arrivalNeedsTarget();

	ui->arrivalLocationCombo->setEnabled(true);
	ui->arrivalTargetCombo->setEnabled(arrivalNeedsTarget);
	ui->arrivalDistanceSpinBox->setEnabled(_model->arrivalNeedsDistance());
	ui->restrictArrivalPathsButton->setEnabled(arrivalIsDockBay);
	ui->customWarpinButton->setEnabled(!arrivalIsDockBay);

	// Arrival cue tree: the wing containing the Player-1 start must be present at mission
	// start, so its cue is only editable if it has multiple waves (where the cue governs
	// the arrival of subsequent waves)
	ui->arrivalTree->setEnabled(!containsPlayerStart || _model->getNumberOfWaves() > 1);

	// The "no arrival warp" checkboxes are always editable
	ui->noArrivalWarpCheckBox->setEnabled(true);
	ui->noArrivalWarpAdjustCheckbox->setEnabled(true);

	// Departure side: never gated by starting-wing rule
	ui->departureLocationCombo->setEnabled(true);
	ui->departureDelaySpinBox->setEnabled(true);
	ui->departureTree->setEnabled(true);

	// Departure target and path/custom depends on location
	const bool departureIsDockBay = _model->departureIsDockBay();
	const bool departureNeedsTarget = _model->departureNeedsTarget();

	ui->departureTargetCombo->setEnabled(departureNeedsTarget);
	ui->restrictDeparturePathsButton->setEnabled(departureIsDockBay);
	ui->customWarpoutButton->setEnabled(!departureIsDockBay);

	// "No departure warp" checkboxes always enabled with a valid wing
	ui->noDepartureWarpCheckBox->setEnabled(true);
	ui->noDepartureWarpAdjustCheckbox->setEnabled(true);
}

void WingEditorDialog::clearGeneralFields()
{
	util::SignalBlockers blockers(this);

	ui->wingNameEdit->clear();
	ui->wingDisplayNameEdit->clear();
	ui->wingLeaderCombo->setCurrentIndex(-1);

	ui->hotkeyCombo->setCurrentIndex(-1);
	ui->formationCombo->setCurrentIndex(-1);

	ui->squadLogoFile->setText("");
}

void WingEditorDialog::clearArrivalFields()
{
	util::SignalBlockers blockers(this);
	
	ui->arrivalLocationCombo->setCurrentIndex(-1);
	ui->arrivalDelaySpinBox->setValue(ui->arrivalDelaySpinBox->minimum());
	ui->minDelaySpinBox->setValue(ui->minDelaySpinBox->minimum());
	ui->maxDelaySpinBox->setValue(ui->maxDelaySpinBox->minimum());

	ui->arrivalTargetCombo->setCurrentIndex(-1);
	ui->arrivalDistanceSpinBox->setValue(ui->arrivalDistanceSpinBox->minimum());

	ui->arrivalTree->clear();
}

void WingEditorDialog::clearDepartureFields()
{
	util::SignalBlockers blockers(this);
	
	ui->departureLocationCombo->setCurrentIndex(-1);
	ui->departureDelaySpinBox->setValue(ui->departureDelaySpinBox->minimum());

	ui->departureTargetCombo->setCurrentIndex(-1);

	ui->departureTree->clear();
}

void WingEditorDialog::refreshLeaderCombo()
{
	util::SignalBlockers blockers(this);
	ui->wingLeaderCombo->clear();
	auto [sel, names] = _model->getLeaderList();
	for (int i = 0; i < (int)names.size(); ++i) {
		ui->wingLeaderCombo->addItem(QString::fromUtf8(names[i].c_str()), i);
	}
	ui->wingLeaderCombo->setCurrentIndex((sel >= 0 && sel < (int)names.size()) ? sel : -1);
}

void WingEditorDialog::refreshHotkeyCombo()
{
	util::SignalBlockers blockers(this);
	ui->hotkeyCombo->clear();
	for (auto& [id, label] : _model->getHotkeyList())
		ui->hotkeyCombo->addItem(QString::fromUtf8(label.c_str()), id);
}

void WingEditorDialog::refreshFormationCombo()
{
	util::SignalBlockers blockers(this);
	ui->formationCombo->clear();
	for (auto& [id, label] : _model->getFormationList())
		ui->formationCombo->addItem(QString::fromUtf8(label.c_str()), id);
}

void WingEditorDialog::refreshArrivalLocationCombo()
{
	util::SignalBlockers blockers(this);
	ui->arrivalLocationCombo->clear();
	for (auto& [id, label] : _model->getArrivalLocationList())
		ui->arrivalLocationCombo->addItem(QString::fromUtf8(label.c_str()), id);
}

void WingEditorDialog::refreshDepartureLocationCombo()
{
	util::SignalBlockers blockers(this);
	ui->departureLocationCombo->clear();
	for (auto& [id, label] : _model->getDepartureLocationList())
		ui->departureLocationCombo->addItem(QString::fromUtf8(label.c_str()), id);
}

void WingEditorDialog::refreshArrivalTargetCombo()
{
	util::SignalBlockers blockers(this);
	ui->arrivalTargetCombo->clear();
	auto items = _model->getArrivalTargetList();
	for (auto& [id, label] : items) {
		ui->arrivalTargetCombo->addItem(QString::fromUtf8(label.c_str()), id);
	}
}

void WingEditorDialog::refreshDepartureTargetCombo()
{
	util::SignalBlockers blockers(this);
	ui->departureTargetCombo->clear();
	auto items = _model->getDepartureTargetList();
	for (auto& [id, label] : items) {
		ui->departureTargetCombo->addItem(QString::fromUtf8(label.c_str()), id);
	}
}

void WingEditorDialog::initializeUi()
{
	refreshLeaderCombo();
	refreshHotkeyCombo();
	refreshFormationCombo();
	refreshArrivalLocationCombo();
	refreshDepartureLocationCombo();
	refreshArrivalTargetCombo();
	refreshDepartureTargetCombo();
}

void WingEditorDialog::on_hideCuesButton_clicked()
{
	const auto showHelp = _show_sexp_help;

	_cues_hidden = !_cues_hidden;
	
	ui->arrivalGroupBox->setVisible(!_cues_hidden);
	ui->departureGroupBox->setVisible(!_cues_hidden);
	ui->helpText->setVisible(!_cues_hidden && showHelp);
	ui->HelpTitle->setVisible(!_cues_hidden && showHelp);
	ui->hideCuesButton->setText(_cues_hidden ? "Show Cues" : "Hide Cues");

	QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	resize(sizeHint());
}

void WingEditorDialog::on_wingNameEdit_editingFinished()
{
	const auto newName = ui->wingNameEdit->text().toStdString();
	_model->setWingName(newName);

	// rename_wing already auto-sets the display name from the hash; just sync the edit box
	ui->wingDisplayNameEdit->setText(Editor::get_display_name_for_text_box(_model->getWingName()).c_str());
}

void WingEditorDialog::on_wingDisplayNameEdit_editingFinished()
{
	const auto newDisplayName = ui->wingDisplayNameEdit->text().toStdString();
	if (newDisplayName != _model->getWingDisplayName()) {
		_model->setWingDisplayName(newDisplayName);
	}
}

void WingEditorDialog::on_wingLeaderCombo_currentIndexChanged(int index)
{
	_model->setWingLeaderIndex(index);
}

void WingEditorDialog::on_numWavesSpinBox_valueChanged(int value)
{
	_model->setNumberOfWaves(value);
	ui->waveThresholdSpinBox->setMaximum(_model->getMaxWaveThreshold());
}

void WingEditorDialog::on_waveThresholdSpinBox_valueChanged(int value)
{
	_model->setWaveThreshold(value);
}

void WingEditorDialog::on_hotkeyCombo_currentIndexChanged(int /*index*/)
{
	const int value = ui->hotkeyCombo->currentData().toInt(); // -1, 0..MAX_KEYED_TARGETS, or MAX_KEYED_TARGETS for Hidden
	_model->setHotkey(value);
}

void WingEditorDialog::on_formationCombo_currentIndexChanged(int /*index*/)
{
	_model->setFormationId(ui->formationCombo->currentData().toInt());
}

void WingEditorDialog::on_formationScaleSpinBox_valueChanged(double value)
{
	_model->setFormationScale(static_cast<float>(value));
}

void WingEditorDialog::on_alignFormationButton_clicked()
{
	_model->alignWingFormation();
}

void WingEditorDialog::on_setSquadLogoButton_clicked()
{
	const auto files = _model->getSquadLogoList();
	if (files.empty()) {
		QMessageBox::information(this, "Select Squad Image", "No images found.");
		return;
	}

	QStringList qnames;
	qnames.reserve(static_cast<int>(files.size()));
	for (const auto& s : files)
		qnames << QString::fromStdString(s);

	ImagePickerDialog dlg(this);
	dlg.setWindowTitle("Select Squad Image");
	dlg.allowUnset(true);
	dlg.setImageFilenames(qnames);

	// Optional: preselect current
	dlg.setInitialSelection(QString::fromStdString(_model->getSquadLogo()));

	if (dlg.exec() != QDialog::Accepted)
		return;

	const SCP_string chosen = dlg.selectedFile().toUtf8().constData();
	_model->setSquadLogo(chosen);
	updateLogoPreview();
}

void WingEditorDialog::on_prevWingButton_clicked()
{
	_model->selectPreviousWing();
}

void WingEditorDialog::on_nextWingButton_clicked()
{
	_model->selectNextWing();
}

void WingEditorDialog::on_deleteWingButton_clicked()
{
	if (QMessageBox::question(this, "Confirm", "Are you sure you want to delete this wing? This will remove the wing and delete its ships.") == QMessageBox::Yes) {
		_model->deleteCurrentWing();
	}
}

void WingEditorDialog::on_disbandWingButton_clicked()
{
	if (QMessageBox::question(this, "Confirm", "Are you sure you want to disband this wing? This will remove the wing but leave its ships intact.") == QMessageBox::Yes) {
		_model->disbandCurrentWing();
	}
}

void WingEditorDialog::on_addShipButton_clicked()
{
	if (_model->wingIsFull()) {
		QMessageBox::information(this, "Add Ship", "Max ships per wing limit reached");
		return;
	}
	const auto conflict = _model->newShipNameConflict();
	if (!conflict.empty()) {
		QMessageBox::information(this, "Add Ship", QString::fromStdString(conflict));
		return;
	}
	if (!_model->addShipFromLeader()) {
		QMessageBox::information(this, "Add Ship", "Could not create another ship");
		return;
	}
	refreshLeaderCombo();
}

void WingEditorDialog::on_initialOrdersButton_clicked()
{
	if (!_model->wingIsValid()) {
		QMessageBox::warning(this, "Initial Orders", "No valid wing selected.");
		return;
	}

	const int wingIndex = _model->getCurrentWingIndex(); // or your equivalent getter
	if (wingIndex < 0) {
		QMessageBox::warning(this, "Initial Orders", "No valid wing selected.");
		return;
	}

	// block for empty wings (matches old FRED behavior where goals apply to the wing's ships)
	if (Wings[wingIndex].wave_count <= 0) {
		QMessageBox::information(this, "Initial Orders", "This wing has no ships (wave_count == 0).");
		return;
	}

	// Open the existing ShipGoals dialog in wing mode
	fso::fred::dialogs::ShipGoalsDialog dlg(this, _viewport, false, -1, wingIndex);

	dlg.exec();
}

void WingEditorDialog::on_wingFlagsButton_clicked()
{
	QVector<std::pair<QString, int>> qtFlags;
	for (const auto& f : _model->getWingFlags())
		qtFlags.append({QString::fromUtf8(f.first.c_str()), f.second ? Qt::Checked : Qt::Unchecked});

	QVector<std::pair<QString, QString>> qtDescs;
	for (const auto& d : _model->getWingFlagDescriptions())
		qtDescs.append({QString::fromUtf8(d.first.c_str()), QString::fromUtf8(d.second.c_str())});

	dialogs::CheckBoxListDialog dlg(this);
	dlg.setCaption(tr("Wing Flags"));
	dlg.setOptions(qtFlags);
	dlg.setOptionDescriptions(qtDescs);

	if (dlg.exec() == QDialog::Accepted) {
		SCP_vector<std::pair<SCP_string, bool>> result;
		for (const auto& f : dlg.getFlags())
			result.emplace_back(f.first.toUtf8().constData(), f.second == Qt::Checked);
		_model->setWingFlags(result);
	}
}

void WingEditorDialog::on_arrivalLocationCombo_currentIndexChanged(int /*index*/)
{
	const int value = ui->arrivalLocationCombo->currentData().toInt();
	_model->setArrivalType(static_cast<ArrivalLocation>(value));
	refreshArrivalTargetCombo();
	updateUi();
}

void WingEditorDialog::on_arrivalDelaySpinBox_valueChanged(int value)
{
	_model->setArrivalDelay(value);
}

void WingEditorDialog::on_minDelaySpinBox_valueChanged(int value)
{
	_model->setMinWaveDelay(value);

	util::SignalBlockers blockers(this);
	ui->maxDelaySpinBox->setMinimum(value);
}

void WingEditorDialog::on_maxDelaySpinBox_valueChanged(int value)
{
	_model->setMaxWaveDelay(value);
}

void WingEditorDialog::on_arrivalTargetCombo_currentIndexChanged(int /*index*/)
{
	const int value = ui->arrivalTargetCombo->currentData().toInt();
	_model->setArrivalTarget(value);
	updateUi();
}

void WingEditorDialog::on_arrivalDistanceSpinBox_valueChanged(int value)
{
	_model->setArrivalDistance(value);
}

void WingEditorDialog::on_restrictArrivalPathsButton_clicked()
{
	CheckBoxListDialog dlg(this);
	dlg.setCaption("Select Wing Flags");

	// Get our path list and convert it to Qt's internal types
	auto wingFlags = _model->getArrivalPaths();

	QVector<std::pair<QString, bool>> checkbox_list;

	for (const auto& flag : wingFlags) {
		checkbox_list.append({flag.first.c_str(), flag.second});
	}

	dlg.setOptions(checkbox_list);

	if (dlg.exec() == QDialog::Accepted) {
		auto returned_values = dlg.getCheckedStates();

		SCP_vector<std::pair<SCP_string, bool>> updatedFlags;

		for (int i = 0; i < checkbox_list.size(); ++i) {
			SCP_string name = checkbox_list[i].first.toUtf8().constData();
			updatedFlags.emplace_back(name, returned_values[i]);
		}

		_model->setArrivalPaths(updatedFlags);
	}
}

void WingEditorDialog::on_customWarpinButton_clicked()
{
	if (!_model->wingIsValid())
		return;

	auto dlg = fso::fred::dialogs::ShipCustomWarpDialog(this,
		_viewport,
		false,
		_model->getCurrentWingIndex(),
		true);
	dlg.exec();
}

void WingEditorDialog::on_arrivalTree_modified()
{
	int new_sexp = ui->arrivalTree->_model.save_tree();
	_model->setArrivalTree(new_sexp);
}

void WingEditorDialog::on_noArrivalWarpCheckBox_toggled(bool checked)
{
	_model->setNoArrivalWarpFlag(checked);
}

void WingEditorDialog::on_noArrivalWarpAdjustCheckbox_toggled(bool checked)
{
	_model->setNoArrivalWarpAdjustFlag(checked);
}

void WingEditorDialog::on_departureLocationCombo_currentIndexChanged(int /*index*/)
{
	const int value = ui->departureLocationCombo->currentData().toInt();
	_model->setDepartureType(static_cast<DepartureLocation>(value));
	refreshDepartureTargetCombo();
	updateUi();
}

void WingEditorDialog::on_departureDelaySpinBox_valueChanged(int value)
{
	_model->setDepartureDelay(value);
}

void WingEditorDialog::on_departureTargetCombo_currentIndexChanged(int /*index*/)
{
	const int value = ui->departureTargetCombo->currentData().toInt();
	_model->setDepartureTarget(value);
}

void WingEditorDialog::on_restrictDeparturePathsButton_clicked()
{
	CheckBoxListDialog dlg(this);
	dlg.setCaption("Select Wing Flags");

	// Get our path list and convert it to Qt's internal types
	auto wingFlags = _model->getDeparturePaths();

	QVector<std::pair<QString, bool>> checkbox_list;

	for (const auto& flag : wingFlags) {
		checkbox_list.append({flag.first.c_str(), flag.second});
	}

	dlg.setOptions(checkbox_list);

	if (dlg.exec() == QDialog::Accepted) {
		auto returned_values = dlg.getCheckedStates();

		SCP_vector<std::pair<SCP_string, bool>> updatedFlags;

		for (int i = 0; i < checkbox_list.size(); ++i) {
			SCP_string name = checkbox_list[i].first.toUtf8().constData();
			updatedFlags.emplace_back(name, returned_values[i]);
		}

		_model->setDeparturePaths(updatedFlags);
	}
}

void WingEditorDialog::on_customWarpoutButton_clicked()
{
	if (!_model->wingIsValid())
		return;

	auto dlg = fso::fred::dialogs::ShipCustomWarpDialog(this,
		_viewport,
		true,
		_model->getCurrentWingIndex(),
		true);
	dlg.exec();
}

void WingEditorDialog::on_departureTree_modified()
{
	int new_sexp = ui->departureTree->_model.save_tree();
	_model->setDepartureTree(new_sexp);
}

void WingEditorDialog::on_noDepartureWarpCheckBox_toggled(bool checked)
{
	_model->setNoDepartureWarpFlag(checked);
}

void WingEditorDialog::on_noDepartureWarpAdjustCheckbox_toggled(bool checked)
{
	_model->setNoDepartureWarpAdjustFlag(checked);
}

void WingEditorDialog::on_arrivalTree_helpChanged(const QString& help)
{
	ui->helpText->setPlainText(help);
}

void WingEditorDialog::on_arrivalTree_miniHelpChanged(const QString& help)
{
	ui->HelpTitle->setText(help);
}

void WingEditorDialog::on_departureTree_helpChanged(const QString& help)
{
	ui->helpText->setPlainText(help);
}

void WingEditorDialog::on_departureTree_miniHelpChanged(const QString& help)
{
	ui->HelpTitle->setText(help);
}

} // namespace fso::fred::dialogs
