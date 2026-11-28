#include "ShipEditorDialog.h"

#include "ui_ShipEditorDialog.h"

#include "iff_defs/iff_defs.h"
#include "mission/missionmessage.h"
#include "missioneditor/common.h"
#include "mission/object.h"

#include <globalincs/linklist.h>
#include <ship/ship.h>
#include <ui/util/SignalBlockers.h>
#include <ui/util/menu.h>

#include <ui/dialogs/General/CheckBoxListDialog.h>
#include <QVariant>
#include <QShortcut>
#include <QSignalBlocker>

namespace fso::fred::dialogs {

ShipEditorDialog::ShipEditorDialog(FredView* parent, EditorViewport* viewport)
	: QDialog(parent), SexpTreeEditorInterface(flagset<TreeFlags>()),
	  ui(new Ui::ShipEditorDialog()), _model(new ShipEditorDialogModel(this, viewport)),
	  _viewport(viewport)
{
	this->setFocus();
	ui->setupUi(this);
	_show_sexp_help = viewport->Show_sexp_help_ship_editor;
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

	// F6 / Shift+F6 cycle to the next / previous ship, mirroring the Next/Prev buttons.
	auto* nextShortcut = new QShortcut(QKeySequence(Qt::Key_F6), this);
	connect(nextShortcut, &QShortcut::activated, this, [this] { ui->nextButton->click(); });
	auto* prevShortcut = new QShortcut(QKeySequence(QStringLiteral("Shift+F6")), this);
	connect(prevShortcut, &QShortcut::activated, this, [this] { ui->prevButton->click(); });

	ui->shipNameEdit->setMaxLength(NAME_LENGTH - 1);
	ui->shipDisplayNameEdit->setMaxLength(NAME_LENGTH - 1);
	ui->altNameCombo->lineEdit()->setMaxLength(NAME_LENGTH - 1);
	ui->callsignCombo->lineEdit()->setMaxLength(CALLSIGN_LEN);
	ui->cargoTitleEdit->setMaxLength(NAME_LENGTH - 1);

	initializeUi();
	updateUi();

	connect(_model.get(), &AbstractDialogModel::modelChanged, this, [this] {
		initializeUi();
		// The model can raise the distances to the minimum, or the marked ships can now have different distances.
		updateArrivalDistanceField();
	});
	connect(_model.get(), &ShipEditorDialogModel::shipMarkingChanged, this, [this] {
		initializeUi();
		updateUi();
	});

	connect(ui->arrivalTree, &sexp_tree_view::modified, this, &ShipEditorDialog::on_arrivalTree_modified);
	connect(ui->arrivalTree, &sexp_tree_view::helpChanged, this, &ShipEditorDialog::on_arrivalTree_helpChanged);
	connect(ui->arrivalTree, &sexp_tree_view::miniHelpChanged, this, &ShipEditorDialog::on_arrivalTree_miniHelpChanged);
	connect(ui->departureTree, &sexp_tree_view::modified, this, &ShipEditorDialog::on_departureTree_modified);
	connect(ui->departureTree, &sexp_tree_view::helpChanged, this, &ShipEditorDialog::on_departureTree_helpChanged);
	connect(ui->departureTree, &sexp_tree_view::miniHelpChanged, this, &ShipEditorDialog::on_departureTree_miniHelpChanged);

	// Column One

	connect(ui->cargoCombo->lineEdit(), (&QLineEdit::editingFinished), this, &ShipEditorDialog::cargoChanged);
	connect(ui->cargoTitleEdit, (&QLineEdit::editingFinished), this, &ShipEditorDialog::cargoTitleChanged);
	connect(ui->altNameCombo->lineEdit(), (&QLineEdit::textEdited), this, &ShipEditorDialog::altNameChanged);
	connect(ui->callsignCombo->lineEdit(), (&QLineEdit::textEdited), this, &ShipEditorDialog::callsignChanged);

	// ui->cargoCombo->installEventFilter(this);

	// "Select Ship" menu: jump the editor to any ship (or player) in the mission.
	Editor* editor = viewport->editor;
	util::installSelectMenu(
		this,
		viewport,
		[]() {
			std::vector<util::SelectMenuEntry> entries;
			for (auto* ptr = GET_FIRST(&obj_used_list); ptr != END_OF_LIST(&obj_used_list); ptr = GET_NEXT(ptr)) {
				if (ptr->type == OBJ_SHIP || ptr->type == OBJ_START) {
					entries.push_back({QString::fromUtf8(Ships[ptr->instance].ship_name), OBJ_INDEX(ptr)});
				}
			}
			return entries;
		},
		[this, editor]() { return _model->getIfMultipleShips() ? -1 : editor->currentObject; },
		[editor](int objnum) {
			editor->unmark_all();
			editor->selectObject(objnum);
		},
		tr("&Select Ship"));

	// Resize the dialog to the minimum size
	resize(QDialog::sizeHint());
}

ShipEditorDialog::~ShipEditorDialog() = default;

int ShipEditorDialog::getShipClass() const
{
	return _model->getShipClass();
}

int ShipEditorDialog::getSingleShip() const
{
	return _model->getSingleShip();
}

bool ShipEditorDialog::getIfMultipleShips() const
{
	return _model->getIfMultipleShips();
}

void ShipEditorDialog::on_miscButton_clicked()
{
	auto dialog = new dialogs::ShipFlagsDialog(this, _viewport);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}

void ShipEditorDialog::on_initialStatusButton_clicked()
{
	auto dialog = new dialogs::ShipInitialStatusDialog(this, _viewport, getIfMultipleShips());
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}

void ShipEditorDialog::on_initialOrdersButton_clicked()
{
	auto dialog =
		new dialogs::ShipGoalsDialog(this, _viewport, getIfMultipleShips(), getSingleShip(), -1);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}

void ShipEditorDialog::on_tblInfoButton_clicked()
{
	auto dialog = new TableViewerDialog(this, _viewport, "Ship TBL Data",
	                                     "ships.tbl", "*-shp.tbm", Ship_info[getShipClass()].name);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}

// Syncs selection-dependent structure: enabled states, window title, and the combos
// whose contents depend on current mission state. Safe to run mid-edit — does not
// overwrite user-editable values or reload the sexp trees.
void ShipEditorDialog::initializeUi()
{
	util::SignalBlockers blockers(this);

	enableDisable();

	if (_model->getNumSelectedPlayers()) {
		ui->teamCombo->setEnabled(_model->getTeam() != -1);
	} else {
		ui->teamCombo->setEnabled(_model->getUIEnable());
	}

	if (_model->getNumSelectedObjects()) {
		ui->altNameCombo->setEnabled(!_model->getIfMultipleShips());
		ui->callsignCombo->setEnabled(!_model->getIfMultipleShips());
	}

	// Layer combo — always rebuild so it reflects current mission layers
	ui->layerCombo->clear();
	for (const auto& name : _viewport->getLayerNames()) {
		ui->layerCombo->addItem(QString::fromStdString(name), QString::fromStdString(name));
	}
	ui->layerCombo->setCurrentIndex(ui->layerCombo->findData(QString::fromStdString(_model->getLayer())));
	ui->layerCombo->setEnabled(_model->getNumSelectedObjects() > 0);

	// Arrival target combo — contents depend on which ships are currently marked
	object* objp;
	int restrict_to_players;
	ui->arrivalTargetCombo->clear();
	if (_model->getArrivalLocation() != ArrivalLocation::FROM_DOCK_BAY) {
		// Add Special Arrivals
		for (restrict_to_players = 0; restrict_to_players < 2; restrict_to_players++) {
			for (size_t j = 0; j < Iff_info.size(); j++) {
				char tmp[NAME_LENGTH + 15];
				stuff_special_arrival_anchor_name(tmp, static_cast<int>(j), restrict_to_players, false);

				ui->arrivalTargetCombo->addItem(tmp, QVariant(get_special_anchor(tmp).value()));
			}
		}
		// Add All Ships
		for (objp = GET_FIRST(&obj_used_list); objp != END_OF_LIST(&obj_used_list); objp = GET_NEXT(objp)) {
			if (((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) &&
				!(objp->flags[Object::Object_Flags::Marked])) {
				auto ship = get_ship_from_obj(objp);
				ui->arrivalTargetCombo->addItem(Ships[ship].ship_name, QVariant(ship));
			}
		}
	} else {
		for (objp = GET_FIRST(&obj_used_list); objp != END_OF_LIST(&obj_used_list); objp = GET_NEXT(objp)) {
			if (((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) &&
				!(objp->flags[Object::Object_Flags::Marked])) {
				polymodel* pm;

				// determine if this ship has a docking bay
				pm = model_get(Ship_info[Ships[objp->instance].ship_info_index].model_num);
				Assert(pm);
				if (pm->ship_bay && (pm->ship_bay->num_paths > 0)) {
					auto ship = get_ship_from_obj(objp);
					ui->arrivalTargetCombo->addItem(Ships[ship].ship_name, QVariant(ship));
				}
			}
		}
	}
	ui->arrivalTargetCombo->setCurrentIndex(ui->arrivalTargetCombo->findData(_model->getArrivalTarget()));

	// Departure target combo — only ships with docking bays
	ui->departureTargetCombo->clear();
	for (objp = GET_FIRST(&obj_used_list); objp != END_OF_LIST(&obj_used_list); objp = GET_NEXT(objp)) {
		if (((objp->type == OBJ_SHIP) || (objp->type == OBJ_START)) && !(objp->flags[Object::Object_Flags::Marked])) {
			polymodel* pm;

			// determine if this ship has a docking bay
			pm = model_get(Ship_info[Ships[objp->instance].ship_info_index].model_num);
			Assert(pm);
			if (pm->ship_bay && (pm->ship_bay->num_paths > 0)) {
				auto ship = get_ship_from_obj(objp);
				ui->departureTargetCombo->addItem(Ships[ship].ship_name, QVariant(ship));
			}
		}
	}
	ui->departureTargetCombo->setCurrentIndex(ui->departureTargetCombo->findData(_model->getDepartureTarget()));
}

// Overwrites every editable value from the model, including rebuilding the static
// combos and reloading the arrival/departure sexp trees.
void ShipEditorDialog::updateUi()
{
	util::SignalBlockers blockers(this);

	// Column one
	ui->shipNameEdit->setText(_model->getShipName().c_str());
	ui->shipDisplayNameEdit->setText(_model->getShipDisplayName().c_str());

	auto shipClass = _model->getShipClass();
	ui->shipClassCombo->clear();
	for (size_t i = 0; i < Ship_info.size(); i++) {
		ui->shipClassCombo->addItem(Ship_info[i].name, QVariant(static_cast<int>(i)));
	}
	ui->shipClassCombo->setCurrentIndex(ui->shipClassCombo->findData(shipClass));

	auto ai = _model->getAIClass();
	ui->AIClassCombo->clear();
	for (auto j = 0; j < Num_ai_classes; j++) {
		ui->AIClassCombo->addItem(Ai_class_names[j], QVariant(j));
	}
	ui->AIClassCombo->setCurrentIndex(ui->AIClassCombo->findData(ai));

	ui->teamCombo->clear();
	if (_model->getNumSelectedPlayers()) {
		for (auto i = 0; i < MAX_TVT_TEAMS; i++) {
			ui->teamCombo->addItem(Iff_info[i].iff_name, QVariant(static_cast<int>(i)));
		}
	} else {
		auto team = _model->getTeam();
		for (size_t i = 0; i < Iff_info.size(); i++) {
			ui->teamCombo->addItem(Iff_info[i].iff_name, QVariant(static_cast<int>(i)));
		}
		ui->teamCombo->setCurrentIndex(ui->teamCombo->findData(team));
	}

	auto cargo = _model->getCargo();
	ui->cargoCombo->clear();
	for (int j = 0; j < Num_cargo; j++) {
		ui->cargoCombo->addItem(Cargo_names[j]);
	}
	int cargoIdx = ui->cargoCombo->findText(QString(cargo.c_str()));
	if (cargoIdx < 0) {
		ui->cargoCombo->addItem(cargo.c_str());
		cargoIdx = ui->cargoCombo->count() - 1;
	}
	ui->cargoCombo->setCurrentIndex(cargoIdx);
	ui->cargoTitleEdit->setText(_model->getCargoTitle().c_str());

	if (_model->getNumSelectedObjects() && !_model->getIfMultipleShips()) {
		auto altname = _model->getAltName();
		ui->altNameCombo->clear();
		ui->altNameCombo->addItem("<none>");
		for (auto j = 0; j < Mission_alt_type_count; j++) {
			ui->altNameCombo->addItem(Mission_alt_types[j]);
		}
		int altNameIdx = ui->altNameCombo->findText(QString(altname.c_str()));
		if (altNameIdx >= 0) {
			ui->altNameCombo->setCurrentIndex(altNameIdx);
		} else {
			ui->altNameCombo->setEditText("<none>");
		}

		auto callsign = _model->getCallsign();
		ui->callsignCombo->clear();
		ui->callsignCombo->addItem("<none>");
		for (auto j = 0; j < Mission_callsign_count; j++) {
			SCP_string current = Mission_callsigns[j];
			ui->callsignCombo->addItem(Mission_callsigns[j], current.c_str());
		}
		int callsignIdx = ui->callsignCombo->findText(QString(callsign.c_str()));
		if (callsignIdx >= 0) {
			ui->callsignCombo->setCurrentIndex(callsignIdx);
		} else {
			ui->callsignCombo->setEditText("<none>");
		}
	}

	// Column two
	ui->wing->setText(_model->getWing().c_str());

	ui->personaCombo->setCurrentIndex(ui->personaCombo->findData(_model->getPersona()));

	ui->killScoreEdit->setValue(_model->getScore());
	ui->assistEdit->setValue(_model->getAssist());

	ui->playerShipCheckBox->setChecked(_model->getPlayer());
	ui->respawnSpinBox->setValue(_model->getRespawn());
	ui->hotkeyCombo->setCurrentIndex(_model->getHotkey());

	// Arrival
	auto arrivalLocation = _model->getArrivalLocationIndex();
	ui->arrivalLocationCombo->clear();
	for (int i = 0; i < MAX_ARRIVAL_NAMES; i++) {
		ui->arrivalLocationCombo->addItem(Arrival_location_names[i], QVariant(i));
	}
	ui->arrivalLocationCombo->setCurrentIndex(ui->arrivalLocationCombo->findData(arrivalLocation));

	updateArrivalDistanceField();
	ui->arrivalDelaySpinBox->setValue(_model->getArrivalDelay());

	ui->updateArrivalCueCheckBox->setChecked(_model->getArrivalCue());

	ui->arrivalTree->initializeEditor(_viewport->editor, this, _viewport);
	if (_model->getNumSelectedShips()) {
		if (_model->getIfMultipleShips()) {
			ui->arrivalTree->clear_tree("");
		}
		if (_model->getUseCue()) {
			ui->arrivalTree->load_tree(_model->getArrivalFormula());
			ui->arrivalTree->expandAll();
		} else {
			ui->arrivalTree->clear_tree("");
		}
		if (!_model->getIfMultipleShips()) {
			int j = ui->arrivalTree->select_sexp_node;
			if (j != -1) {
				ui->arrivalTree->hilite_item(j);
			}
		}
	} else {
		ui->arrivalTree->clear_tree("");
	}

	ui->noArrivalWarpCheckBox->setCheckState(Qt::CheckState(_model->getNoArrivalWarp()));
	ui->dockWarpinCheckBox->setCheckState(Qt::CheckState(_model->getDockWarpinChange()));

	// Departure
	auto departureLocation = _model->getDepartureLocationIndex();
	ui->departureLocationCombo->clear();
	for (int i = 0; i < MAX_DEPARTURE_NAMES; i++) {
		ui->departureLocationCombo->addItem(Departure_location_names[i], QVariant(i));
	}
	ui->departureLocationCombo->setCurrentIndex(ui->departureLocationCombo->findData(departureLocation));

	ui->departureDelaySpinBox->setValue(_model->getDepartureDelay());

	ui->departureTree->initializeEditor(_viewport->editor, this, _viewport);
	if (_model->getNumSelectedShips()) {
		if (_model->getIfMultipleShips()) {
			ui->departureTree->clear_tree("");
		}
		if (_model->getUseCue()) {
			ui->departureTree->load_tree(_model->getDepartureFormula(), "false");
			ui->departureTree->expandAll();
		} else {
			ui->departureTree->clear_tree("");
		}
		if (!_model->getIfMultipleShips()) {
			auto i = ui->arrivalTree->select_sexp_node;
			if (i != -1) {
				i = ui->departureTree->select_sexp_node;
				ui->departureTree->hilite_item(i);
			}
		}
	} else {
		ui->departureTree->clear_tree("");
	}

	ui->noDepartureWarpCheckBox->setCheckState(Qt::CheckState(_model->getNoDepartureWarp()));
	ui->dockWarpoutCheckBox->setCheckState(Qt::CheckState(_model->getDockWarpoutChange()));

	ui->updateDepartureCueCheckBox->setChecked(_model->getDepartureCue());
}
// Enables disbales controls based on what is selected
void ShipEditorDialog::enableDisable()
{
	if (!_model->getUseCue()) {
		ui->arrivalLocationCombo->setEnabled(false);
		ui->arrivalDelaySpinBox->setEnabled(false);
		ui->arrivalDistanceEdit->setEnabled(false);
		ui->arrivalTargetCombo->setEnabled(false);
		ui->arrivalTree->setEnabled(false);

		ui->departureLocationCombo->setEnabled(false);
		ui->departureDelaySpinBox->setEnabled(false);
		ui->departureTargetCombo->setEnabled(false);
		ui->departureTree->setEnabled(false);

		ui->noArrivalWarpCheckBox->setEnabled(false);
		ui->noDepartureWarpCheckBox->setEnabled(false);

		ui->dockWarpinCheckBox->setEnabled(false);
		ui->dockWarpoutCheckBox->setEnabled(false);

		ui->restrictArrivalPathsButton->setEnabled(false);
		ui->restrictDeparturePathsButton->setEnabled(false);
	} else {
		ui->arrivalLocationCombo->setEnabled(_model->getUIEnable());
		ui->arrivalDistanceEdit->setEnabled(_model->getUIEnable() && _model->arrivalNeedsDistance());
		ui->arrivalTargetCombo->setEnabled(_model->getUIEnable() && _model->arrivalNeedsTarget());
		if (_model->getArrivalLocation() == ArrivalLocation::FROM_DOCK_BAY) {
			if (_model->getArrivalTarget() >= 0 && _model->getSingleShip() >= 0) {
				ui->restrictArrivalPathsButton->setEnabled(_model->getUIEnable());
			} else {
				ui->restrictArrivalPathsButton->setEnabled(false);
			}
			ui->customWarpinButton->setEnabled(false);
		} else {
			ui->restrictArrivalPathsButton->setEnabled(false);
			ui->customWarpinButton->setEnabled(_model->getUIEnable());
		}

		ui->departureLocationCombo->setEnabled(_model->getUIEnable());
		if (_model->getDepartureLocationIndex()) {
			ui->departureTargetCombo->setEnabled(_model->getUIEnable());
		} else {
			ui->departureTargetCombo->setEnabled(false);
		}
		if (_model->getDepartureLocation() == DepartureLocation::TO_DOCK_BAY) {
			if (_model->getDepartureTarget() >= 0 && _model->getSingleShip() >= 0) {
				ui->restrictDeparturePathsButton->setEnabled(_model->getUIEnable());
			} else {
				ui->restrictDeparturePathsButton->setEnabled(false);
			}
			ui->customWarpoutButton->setEnabled(false);
		} else {
			ui->restrictDeparturePathsButton->setEnabled(false);
			ui->customWarpoutButton->setEnabled(_model->getUIEnable());
		}

		ui->arrivalDelaySpinBox->setEnabled(_model->getUIEnable());
		ui->arrivalTree->setEnabled(_model->getUIEnable());
		ui->departureDelaySpinBox->setEnabled(_model->getUIEnable());
		ui->departureTree->setEnabled(_model->getUIEnable());
		ui->noArrivalWarpCheckBox->setEnabled(_model->getUIEnable() && !_model->getPlayer());
		ui->noDepartureWarpCheckBox->setEnabled(_model->getUIEnable());

		ui->dockWarpinCheckBox->setEnabled(_model->getUIEnable() && !_model->getPlayer());
		ui->dockWarpoutCheckBox->setEnabled(_model->getUIEnable());
	}

	if (_model->getNumSelectedObjects()) {
		ui->shipNameEdit->setEnabled(!_model->getIfMultipleShips());
		ui->shipDisplayNameEdit->setEnabled(!_model->getIfMultipleShips());
		ui->shipClassCombo->setEnabled(true);
		ui->altNameCombo->setEnabled(true);
		ui->initialStatusButton->setEnabled(true);
		ui->weaponsButton->setEnabled(_model->getShipClass() >= 0);
		ui->miscButton->setEnabled(true);
		ui->textureReplacementButton->setEnabled(true);
		ui->altShipClassButton->setEnabled(true);
		ui->specialStatsButton->setEnabled(true);
	} else {
		ui->shipNameEdit->setEnabled(false);
		ui->shipDisplayNameEdit->setEnabled(false);
		ui->shipClassCombo->setEnabled(false);
		ui->altNameCombo->setEnabled(false);
		ui->initialStatusButton->setEnabled(false);
		ui->weaponsButton->setEnabled(false);
		ui->miscButton->setEnabled(false);
		ui->textureReplacementButton->setEnabled(false);
		ui->altShipClassButton->setEnabled(false);
		ui->specialStatsButton->setEnabled(false);
	}

	// disable textures unless exactly one ship/player is selected
	ui->textureReplacementButton->setEnabled(_model->getNumSelectedObjects() == 1);

	ui->AIClassCombo->setEnabled(_model->getUIEnable());
	ui->cargoCombo->setEnabled(_model->getUIEnable());
	ui->cargoTitleEdit->setEnabled(_model->getUIEnable());
	ui->hotkeyCombo->setEnabled(_model->getUIEnable());
	if ((_model->getShipClass() >= 0) && !(Ship_info[_model->getShipClass()].flags[Ship::Info_Flags::Cargo]) &&
		!(Ship_info[_model->getShipClass()].flags[Ship::Info_Flags::No_ship_type]))
		ui->initialOrdersButton->setEnabled(_model->getUIEnable());
	else if (_model->getIfMultipleShips())
		ui->initialOrdersButton->setEnabled(_model->getUIEnable());
	else
		ui->initialOrdersButton->setEnabled(false);

	// !pship_count used because if allowed to clear, we would have no player starts
	// mission_type 0 = multi, 1 = single
	if (!(The_mission.game_type & MISSION_TYPE_MULTI) || !_model->getNumUnmarkedPlayers() ||
		(_model->getNumUnmarkedPlayers() + _model->getNumSelectedObjects() > MAX_PLAYERS) ||
		(_model->getNumValidPlayers() < _model->getNumSelectedObjects()))
		ui->playerShipCheckBox->setEnabled(false);
	else
		ui->playerShipCheckBox->setEnabled(true);
	if (The_mission.game_type & MISSION_TYPE_MULTI) {
		ui->respawnSpinBox->setEnabled(_model->getUIEnable());
	} else {
		ui->respawnSpinBox->setEnabled(false);
	}

	// show the "set player" button only if single player
	if (!(The_mission.game_type & MISSION_TYPE_MULTI))
		ui->playerShipButton->setVisible(true);
	else
		ui->playerShipButton->setVisible(false);

	// enable the "set player" button only if single player, single edit, and ship is in player wing
	{
		int marked_ship = (_model->getIfPlayerShip() >= 0) ? _model->getIfPlayerShip() : _model->getSingleShip();
		const bool isPlayerWing = marked_ship >= 0 && _model->wingIsPlayerWing(Ships[marked_ship].wingnum);
		if (!(The_mission.game_type & MISSION_TYPE_MULTI) && (_model->getNumSelectedObjects() > 0) &&
			(_model->getIfMultipleShips() != true) && (isPlayerWing == true))
			ui->playerShipButton->setEnabled(true);
		else
			ui->playerShipButton->setEnabled(false);
	}

	const bool noPlayerSelected = (_model->getNumSelectedPlayers() == 0);
	ui->deleteButton->setEnabled(_model->getUIEnable() && noPlayerSelected);
	ui->resetButton->setEnabled(_model->getUIEnable() && noPlayerSelected);
	ui->killScoreEdit->setEnabled(_model->getUIEnable());
	ui->assistEdit->setEnabled(_model->getUIEnable());

	ui->tblInfoButton->setEnabled(_model->getShipClass() >= 0);

	if (_model->getUseCue() > 1) {
		ui->updateArrivalCueCheckBox->setVisible(true);
		ui->updateDepartureCueCheckBox->setVisible(true);
	} else {
		ui->updateArrivalCueCheckBox->setVisible(false);
		ui->updateDepartureCueCheckBox->setVisible(false);
	}

	if (_model->getNumSelectedPlayers() > 0) {
		// player ships don't take orders from the player
		ui->playerOrdersButton->setEnabled(false);
	} else if (_model->getIfMultipleShips() || (_model->getNumSelectedObjects() > 1)) {
		// we will allow the ignore orders dialog to be multi edit if all selected
		// ships are the same type.  the ship_type variable holds the ship types
		// for all ships.  Determine how may bits set and enable/diable window
		// as appropriate
		if (_model->getShipOrders().find(std::numeric_limits<size_t>::max()) != _model->getShipOrders().end()) {
			ui->playerOrdersButton->setEnabled(false);
		} else {
			ui->playerOrdersButton->setEnabled(true);
		}
	} else {
		// always enabled when one ship is selected
		ui->playerOrdersButton->setEnabled(_model->getUIEnable());
	}

	// always enabled if >= 1 ship selected
	ui->personaCombo->setEnabled(_model->getUIEnable());

	if (_model->getIfMultipleShips()) {
		this->setWindowTitle("Edit Marked Ships");
	} else if (_model->getNumSelectedPlayers()) {
		this->setWindowTitle("Edit Player Ship");
	} else {
		this->setWindowTitle("Edit Ship");
	}
}
void ShipEditorDialog::cargoChanged()
{
	const QString entry = ui->cargoCombo->lineEdit()->text();
	if (!entry.isEmpty() && entry != _model->getCargo().c_str()) {
		const auto textBytes = entry.toUtf8();
		const SCP_string NewCargo = textBytes.toStdString();
		_model->setCargo(NewCargo);
	}
}
void ShipEditorDialog::cargoTitleChanged()
{
	const QString entry = ui->cargoTitleEdit->text();
	if (!entry.isEmpty() && entry != _model->getCargoTitle().c_str()) {
		const SCP_string NewCargoTitle = entry.toUtf8().constData();
		_model->setCargoTitle(NewCargoTitle);
	}
}
void ShipEditorDialog::altNameChanged()
{
	const QString entry = ui->altNameCombo->lineEdit()->text();
	if (!entry.isEmpty() && entry != _model->getAltName().c_str()) {
		const auto textBytes = entry.toUtf8();
		const SCP_string NewAltname = textBytes.toStdString();
		_model->setAltName(NewAltname);
	}
}
void ShipEditorDialog::callsignChanged()
{
	const QString entry = ui->callsignCombo->lineEdit()->text();
	if (!entry.isEmpty() && entry != _model->getCallsign().c_str()) {
		const auto textBytes = entry.toUtf8();
		const SCP_string newCallsign = textBytes.toStdString();
		_model->setCallsign(newCallsign);
	}
}

void ShipEditorDialog::on_textureReplacementButton_clicked()
{
	auto dialog = new dialogs::ShipTextureReplacementDialog(this, _viewport, getIfMultipleShips());
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}

void ShipEditorDialog::on_playerShipButton_clicked()
{
	_model->makeSolePlayerStart();
}
void ShipEditorDialog::on_altShipClassButton_clicked()
{
	auto dialog = new dialogs::ShipAltShipClass(this, _viewport);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}
void ShipEditorDialog::on_prevButton_clicked()
{
	commitTypedArrivalDistance();
	_model->onPrevious();
}
void ShipEditorDialog::on_nextButton_clicked()
{
	commitTypedArrivalDistance();
	_model->onNext();
}
void ShipEditorDialog::on_resetButton_clicked()
{
	_model->onShipReset();
}
void ShipEditorDialog::on_deleteButton_clicked()
{
	_model->onDeleteShip();
}
void ShipEditorDialog::on_weaponsButton_clicked()
{
	auto dialog = new dialogs::ShipWeaponsDialog(this, _viewport, getIfMultipleShips());
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}
void ShipEditorDialog::on_playerOrdersButton_clicked()
{
	QVector<std::pair<QString, int>> toWidget;
	for (const auto& p : _model->getPlayerOrders())
		toWidget.append({QString::fromUtf8(p.first.c_str()), p.second});

	dialogs::CheckBoxListDialog dlg(this);
	dlg.setCaption(tr("Player Orders Accepted"));
	dlg.setTristate(true);
	dlg.setOptions(toWidget);

	if (dlg.exec() == QDialog::Accepted) {
		SCP_vector<std::pair<SCP_string, int>> orders;
		for (const auto& [name, state] : dlg.getFlags())
			orders.emplace_back(name.toUtf8().constData(), state);
		_model->applyPlayerOrders(orders);
	}
}
void ShipEditorDialog::on_specialStatsButton_clicked()
{
	auto dialog = new dialogs::ShipSpecialStatsDialog(this, _viewport);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}
void ShipEditorDialog::on_hideCuesButton_clicked()
{
	const auto showHelp = _show_sexp_help;

	_cues_hidden = !_cues_hidden;

	ui->arrivalGroupBox->setVisible(!_cues_hidden);
	ui->departureGroupBox->setVisible(!_cues_hidden);
	ui->HelpTitle->setVisible(!_cues_hidden && showHelp);
	ui->helpText->setVisible(!_cues_hidden && showHelp);
	ui->hideCuesButton->setText(_cues_hidden ? "Show Cues" : "Hide Cues");

	QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	resize(sizeHint());
}
void ShipEditorDialog::on_restrictArrivalPathsButton_clicked()
{
	CheckBoxListDialog dlg(this);
	dlg.setCaption("Restrict Arrival Paths");
	auto arrivalPaths = _model->getArrivalPaths();

	QVector<std::pair<QString, bool>> checkbox_list;
	for (const auto& path : arrivalPaths) {
		checkbox_list.append({path.first.c_str(), path.second});
	}
	dlg.setOptions(checkbox_list); // TODO upgrade checkbox to accept and display item descriptions
	if (dlg.exec() == QDialog::Accepted) {
		auto returned_values = dlg.getCheckedStates();

		SCP_vector<std::pair<SCP_string, bool>> updatedPaths;

		for (int i = 0; i < checkbox_list.size(); ++i) {
			SCP_string name = checkbox_list[i].first.toUtf8().constData();
			updatedPaths.emplace_back(name, returned_values[i]);
		}

		_model->setArrivalPaths(updatedPaths);
	}
}
void ShipEditorDialog::on_customWarpinButton_clicked()
{
	auto dialog = new dialogs::ShipCustomWarpDialog(this, _viewport, false);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}
void ShipEditorDialog::on_restrictDeparturePathsButton_clicked()
{
	CheckBoxListDialog dlg(this);
	dlg.setCaption("Restrict Departure Paths");
	auto departurePaths = _model->getDeparturePaths();

	QVector<std::pair<QString, bool>> checkbox_list;
	for (const auto& path : departurePaths) {
		checkbox_list.append({path.first.c_str(), path.second});
	}
	dlg.setOptions(checkbox_list); // TODO upgrade checkbox to accept and display item descriptions
	if (dlg.exec() == QDialog::Accepted) {
		auto returned_values = dlg.getCheckedStates();

		SCP_vector<std::pair<SCP_string, bool>> updatedPaths;

		for (int i = 0; i < checkbox_list.size(); ++i) {
			SCP_string name = checkbox_list[i].first.toUtf8().constData();
			updatedPaths.emplace_back(name, returned_values[i]);
		}

		_model->setDeparturePaths(updatedPaths);
	}
}
void ShipEditorDialog::on_customWarpoutButton_clicked()
{
	auto dialog = new dialogs::ShipCustomWarpDialog(this, _viewport, true);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}

/*---------------------------------------------------------
					WARNING
Do not try to optimise string entries; this convoluted method is necessary to avoid fatal errors caused by QT
-----------------------------------------------------------*/
void ShipEditorDialog::on_shipNameEdit_editingFinished()
{
	const QString entry = ui->shipNameEdit->text();
	if (!entry.isEmpty() && entry != _model->getShipName().c_str()) {
		const auto textBytes = entry.toUtf8();
		const std::string NewShipName = textBytes.toStdString();
		const SCP_string oldShipName = _model->getShipName();
		_model->setShipName(NewShipName);

		// a refused rename leaves the ship name as it was, and its display name with it
		if (_model->getShipName() != oldShipName) {
			_model->setShipDisplayName(Editor::get_display_name_for_text_box(_model->getShipName()));
		}
	}

	// sync the variable to the edit box
	ui->shipDisplayNameEdit->setText(_model->getShipDisplayName().c_str());
}
void ShipEditorDialog::on_shipDisplayNameEdit_editingFinished()
{
	const QString entry = ui->shipDisplayNameEdit->text();
	if (entry != _model->getShipDisplayName().c_str()) {
		const auto textBytes = entry.toUtf8();
		const std::string NewShipDisplayName = textBytes.toStdString();
		_model->setShipDisplayName(NewShipDisplayName);
	}
}
void ShipEditorDialog::on_shipClassCombo_currentIndexChanged(int index)
{
	auto shipClassIdx = ui->shipClassCombo->itemData(index).toInt();
	_model->setShipClass(shipClassIdx);
}
void ShipEditorDialog::on_AIClassCombo_currentIndexChanged(int index)
{
	auto aiClassIdx = ui->AIClassCombo->itemData(index).toInt();
	_model->setAIClass(aiClassIdx);
}
void ShipEditorDialog::on_teamCombo_currentIndexChanged(int index)
{
	auto teamIdx = ui->teamCombo->itemData(index).toInt();
	_model->setTeam(teamIdx);
}
void ShipEditorDialog::on_layerCombo_currentIndexChanged(int index)
{
	if (index < 0)
		return;
	_model->setLayer(ui->layerCombo->itemData(index).toString().toUtf8().constData());
}
void ShipEditorDialog::on_hotkeyCombo_currentIndexChanged(int index)
{
	_model->setHotkey(index);
}
void ShipEditorDialog::on_personaCombo_currentIndexChanged(int index)
{
	auto personaIdx = ui->personaCombo->itemData(index).toInt();
	_model->setPersona(personaIdx);
}
void ShipEditorDialog::on_killScoreEdit_valueChanged(int value)
{
	_model->setScore(value);
}
void ShipEditorDialog::on_assistEdit_valueChanged(int value)
{
	_model->setAssist(value);
}
void ShipEditorDialog::on_playerShipCheckBox_toggled(bool value)
{
	_model->setPlayer(value);
}
void ShipEditorDialog::on_respawnSpinBox_valueChanged(int value)
{
	_model->setRespawn(value);
}
void ShipEditorDialog::on_arrivalLocationCombo_currentIndexChanged(int index)
{
	auto arrivalLocationIdx = ui->arrivalLocationCombo->itemData(index).toInt();
	_model->setArrivalLocationIndex(arrivalLocationIdx);
}
void ShipEditorDialog::on_arrivalTargetCombo_currentIndexChanged(int index)
{
	auto arrivalLocationIdx = ui->arrivalTargetCombo->itemData(index).toInt();
	_model->setArrivalTarget(arrivalLocationIdx);
}
// Shows the arrival distance of the model. If the field already shows that value, the field does not change.
void ShipEditorDialog::updateArrivalDistanceField()
{
	QSignalBlocker blocker(ui->arrivalDistanceEdit);
	auto* field = ui->arrivalDistanceEdit;
	if (_model->getArrivalDistanceMixed()) {
		if (!field->isBlank())
			field->setMixed();
	} else if (field->isBlank() || field->value() != _model->getArrivalDistance()) {
		field->setSingleValue(_model->getArrivalDistance());
	}
}
// The distance field has no keyboard tracking. A typed value goes to the model only on Enter or focus loss. F6 and
// Shift+F6 click Next and Prev without a focus change, so give the typed value to the current ship first.
void ShipEditorDialog::commitTypedArrivalDistance()
{
	ui->arrivalDistanceEdit->interpretText();
}
void ShipEditorDialog::on_arrivalDistanceEdit_valueChanged(int value)
{
	// "-" is not a real value. Each ship keeps its own distance.
	if (ui->arrivalDistanceEdit->isBlank())
		return;
	_model->setArrivalDistance(value);
}
void ShipEditorDialog::on_arrivalDelaySpinBox_valueChanged(int value)
{
	_model->setArrivalDelay(value);
}
void ShipEditorDialog::on_updateArrivalCueCheckBox_toggled(bool value)
{
	_model->setArrivalCue(value);
}
void ShipEditorDialog::on_noArrivalWarpCheckBox_stateChanged(int state)
{
	if (state == Qt::PartiallyChecked)
		return;
	_model->setNoArrivalWarp(state);
}
void ShipEditorDialog::on_arrivalTree_modified()
{
	_model->setArrivalTreeDirty(ui->arrivalTree->_model);
}
void ShipEditorDialog::on_arrivalTree_helpChanged(const QString& help)
{
	ui->helpText->setPlainText(help);
}
void ShipEditorDialog::on_arrivalTree_miniHelpChanged(const QString& help)
{
	ui->HelpTitle->setText(help);
}
void ShipEditorDialog::on_dockWarpinCheckBox_stateChanged(int state)
{
	if (state == Qt::PartiallyChecked)
		return;
	_model->setDockWarpinChange(state);
}
void ShipEditorDialog::on_departureLocationCombo_currentIndexChanged(int index)
{
	auto depLocationIdx = ui->departureLocationCombo->itemData(index).toInt();
	_model->setDepartureLocationIndex(depLocationIdx);
}
void ShipEditorDialog::on_departureTargetCombo_currentIndexChanged(int index)
{
	auto depLocationIdx = ui->departureTargetCombo->itemData(index).toInt();
	_model->setDepartureTarget(depLocationIdx);
}
void ShipEditorDialog::on_departureDelaySpinBox_valueChanged(int value)
{
	_model->setDepartureDelay(value);
}
void ShipEditorDialog::on_updateDepartureCueCheckBox_toggled(bool value)
{
	_model->setDepartureCue(value);
}
void fred::dialogs::ShipEditorDialog::on_departureTree_modified()
{
	_model->setDepartureTreeDirty(ui->departureTree->_model);
}
void ShipEditorDialog::on_departureTree_helpChanged(const QString& help)
{
	ui->helpText->setPlainText(help);
}
void ShipEditorDialog::on_departureTree_miniHelpChanged(const QString& help)
{
	ui->HelpTitle->setText(help);
}
void ShipEditorDialog::on_noDepartureWarpCheckBox_stateChanged(int state)
{
	if (state == Qt::PartiallyChecked)
		return;
	_model->setNoDepartureWarp(state);
}
void ShipEditorDialog::on_dockWarpoutCheckBox_stateChanged(int state)
{
	if (state == Qt::PartiallyChecked)
		return;
	_model->setDockWarpoutChange(state);
}
} // namespace fso::fred::dialogs