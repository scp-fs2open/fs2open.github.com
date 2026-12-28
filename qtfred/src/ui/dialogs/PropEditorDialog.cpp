#include "ui/dialogs/PropEditorDialog.h"

#include "ui_PropEditorDialog.h"

#include <globalincs/globals.h>
#include <globalincs/linklist.h>
#include <object/object.h>
#include <parse/parselo.h>
#include <prop/prop.h>
#include <ui/dialogs/ShipEditor/ShipTextureReplacementDialog.h>
#include <ui/util/SignalBlockers.h>
#include <ui/util/menu.h>
#include <ui/widgets/FlagList.h>

#include <QMetaObject>
#include <QShortcut>
#include <QSpinBox>

#include <algorithm>

namespace fso::fred::dialogs {

static SCP_string cueText(int cue) {
	SCP_string text;
	convert_sexp_to_string(text, cue, SEXP_SAVE_MODE);
	return text;
}

// Shows a cue. If the selected props have different ones, the tree is blank until the update box is checked, and
// then starts from the default.
static void loadCueTree(sexp_tree_view* tree, int cue, bool differ, bool update, const char* deflt) {
	if (differ && !update) {
		tree->clear_tree("");
	} else {
		tree->load_tree(differ ? -1 : cue, deflt);
		tree->expandAll();
	}
}

// Shows a delay, or nothing if it is -1.
static void showDelay(QSpinBox* box, int delay) {
	box->setMinimum(std::min(delay, 0));
	box->setSpecialValueText(delay < 0 ? QStringLiteral(" ") : QString());
	box->setValue(delay);
}

PropEditorDialog::PropEditorDialog(FredView* parent, EditorViewport* viewport)
	: QDialog(parent), ui(new ::Ui::PropEditorDialog()), _model(new PropEditorDialogModel(this, viewport)), _viewport(viewport) {
	ui->setupUi(this);

	// F6 / Shift+F6 cycle to the next / previous prop, mirroring the Next/Prev buttons.
	auto* nextShortcut = new QShortcut(QKeySequence(Qt::Key_F6), this);
	connect(nextShortcut, &QShortcut::activated, this, [this] { ui->nextButton->click(); });
	auto* prevShortcut = new QShortcut(QKeySequence(QStringLiteral("Shift+F6")), this);
	connect(prevShortcut, &QShortcut::activated, this, [this] { ui->prevButton->click(); });

	ui->propNameLineEdit->setMaxLength(NAME_LENGTH - 1);
	ui->spawnDelaySpinBox->setMaximum(MAX_PROP_CUE_DELAY);
	ui->despawnDelaySpinBox->setMaximum(MAX_PROP_CUE_DELAY);

	ui->spawnCueTree->initializeEditor(viewport->editor, nullptr, viewport);
	ui->despawnCueTree->initializeEditor(viewport->editor, nullptr, viewport);
	connect(ui->spawnCueTree, &sexp_tree_view::modified, this, [this] {
		_model->setSpawnCue(ui->spawnCueTree->_model);
		_loadedSpawnCue = cueText(_model->getSpawnCue());
	});
	connect(ui->despawnCueTree, &sexp_tree_view::modified, this, [this] {
		_model->setDespawnCue(ui->despawnCueTree->_model);
		_loadedDespawnCue = cueText(_model->getDespawnCue());
	});
	connect(ui->spawnCueTree, &sexp_tree_view::helpChanged, ui->cueHelpText, &QPlainTextEdit::setPlainText);
	connect(ui->despawnCueTree, &sexp_tree_view::helpChanged, ui->cueHelpText, &QPlainTextEdit::setPlainText);

	initializeUi();
	updateUi();

	connect(_model.get(), &PropEditorDialogModel::modelDataChanged, this, [this]() {
		initializeUi();
		updateUi();
	});

	connect(ui->propFlagsListWidget, &fso::fred::FlagListWidget::flagsChanged, this,
		[this](const QVector<std::pair<QString, int>>& snapshot) {
			const auto& labels = _model->getFlagLabels();
			for (const auto& [name, state] : snapshot) {
				for (size_t i = 0; i < labels.size(); ++i) {
					if (name == QString::fromStdString(labels[i].first)) {
						_model->setFlagState(i, state);
						break;
					}
				}
			}
			// Defer missionChanged to avoid re-entering FlagListWidget while it processes itemChanged,
			// which could invalidate the underlying item/model pointers.
			QMetaObject::invokeMethod(this, [this]() { _viewport->editor->missionChanged(); }, Qt::QueuedConnection);
		});

	// "Select Prop" menu: jump the editor to any prop in the mission.
	Editor* editor = viewport->editor;
	util::installSelectMenu(
		this,
		viewport,
		[]() {
			std::vector<util::SelectMenuEntry> entries;
			for (auto* ptr = GET_FIRST(&obj_used_list); ptr != END_OF_LIST(&obj_used_list); ptr = GET_NEXT(ptr)) {
				if (ptr->type == OBJ_PROP && Props[ptr->instance].has_value()) {
					entries.push_back({QString::fromUtf8(Props[ptr->instance]->prop_name), OBJ_INDEX(ptr)});
				}
			}
			return entries;
		},
		[this, editor]() { return _model->hasMultipleSelection() ? -1 : editor->currentObject; },
		[editor](int objnum) {
			editor->unmark_all();
			editor->selectObject(objnum);
		},
		tr("&Select Prop"));

	resize(QDialog::sizeHint());
}

PropEditorDialog::~PropEditorDialog() = default;

void PropEditorDialog::initializeUi() {
	util::SignalBlockers blockers(this);

	const auto& labels = _model->getFlagLabels();
	QVector<std::pair<QString, int>> toWidget;
	toWidget.reserve(static_cast<int>(labels.size()));

	for (size_t i = 0; i < labels.size(); ++i) {
		toWidget.append({QString::fromStdString(labels[i].first), _model->getFlagState()[i]});
	}
	ui->propFlagsListWidget->setFlags(toWidget);

	const auto& descs = _model->getPropFlagDescriptions();
	QVector<std::pair<QString, QString>> qtDescs;
	qtDescs.reserve(static_cast<int>(descs.size()));
	for (const auto& d : descs)
		qtDescs.append({QString::fromUtf8(d.first.c_str()), QString::fromUtf8(d.second.c_str())});
	ui->propFlagsListWidget->setFlagDescriptions(qtDescs);

	ui->propFlagsListWidget->setFilterVisible(true);
	ui->propFlagsListWidget->setToolbarVisible(true);

	ui->layerCombo->clear();
	for (const auto& name : _viewport->getLayerNames()) {
		ui->layerCombo->addItem(QString::fromStdString(name), QString::fromStdString(name));
	}

	const auto enable = _model->hasValidSelection();
	const auto has_props = _model->hasAnyPropsInMission();
	ui->propNameLineEdit->setEnabled(enable && !_model->hasMultipleSelection());
	ui->propFlagsListWidget->setEnabled(enable);
	ui->nextButton->setEnabled(has_props);
	ui->prevButton->setEnabled(has_props);
	ui->layerCombo->setEnabled(enable);
	ui->textureReplacementButton->setEnabled(_model->getSingleSelectedPropObject() >= 0);
	updateCueControls();
}

void PropEditorDialog::updateCueControls() {
	util::SignalBlockers blockers(this);

	const bool multi = _model->hasMultipleSelection();
	ui->updateSpawnCueCheckBox->setVisible(multi);
	ui->updateDespawnCueCheckBox->setVisible(multi);
	ui->updateSpawnCueCheckBox->setChecked(_model->getUpdateSpawnCue());
	ui->updateDespawnCueCheckBox->setChecked(_model->getUpdateDespawnCue());

	const bool spawn = _model->hasValidSelection() && (!multi || _model->getUpdateSpawnCue());
	const bool despawn = _model->hasValidSelection() && (!multi || _model->getUpdateDespawnCue());
	ui->spawnDelaySpinBox->setEnabled(spawn);
	ui->spawnCueTree->setEnabled(spawn);
	ui->despawnDelaySpinBox->setEnabled(despawn);
	ui->despawnCueTree->setEnabled(despawn);
}

void PropEditorDialog::loadCueTrees() {
	// the model reports every mission change, and reloading a tree the user is editing would collapse it.
	// The text is compared because a ship rename rewrites a cue without changing its node number.
	const bool spawnCuesDiffer = _model->spawnCuesDiffer();
	const bool despawnCuesDiffer = _model->despawnCuesDiffer();
	std::optional<SCP_string> spawnCue;
	std::optional<SCP_string> despawnCue;
	if (!spawnCuesDiffer)
		spawnCue = cueText(_model->getSpawnCue());
	if (!despawnCuesDiffer)
		despawnCue = cueText(_model->getDespawnCue());
	if (_loadedProps == _model->getSelectedProps() && _loadedSpawnCue == spawnCue && _loadedDespawnCue == despawnCue) {
		return;
	}

	_loadedProps = _model->getSelectedProps();
	_loadedSpawnCue = spawnCue;
	_loadedDespawnCue = despawnCue;

	if (_model->hasValidSelection()) {
		loadCueTree(ui->spawnCueTree, _model->getSpawnCue(), spawnCuesDiffer, _model->getUpdateSpawnCue(), "true");
		loadCueTree(ui->despawnCueTree, _model->getDespawnCue(), despawnCuesDiffer, _model->getUpdateDespawnCue(), "false");
	} else {
		ui->spawnCueTree->clear_tree("");
		ui->despawnCueTree->clear_tree("");
	}
}

void PropEditorDialog::updateUi() {
	util::SignalBlockers blockers(this);

	ui->propNameLineEdit->setText(QString::fromStdString(_model->getPropName()));
	ui->layerCombo->setCurrentIndex(ui->layerCombo->findData(QString::fromStdString(_model->getLayer())));
	showDelay(ui->spawnDelaySpinBox, _model->getSpawnDelay());
	showDelay(ui->despawnDelaySpinBox, _model->getDespawnDelay());
	loadCueTrees();
}

void PropEditorDialog::on_propNameLineEdit_editingFinished() {
	if (!_model->setPropName(ui->propNameLineEdit->text().toUtf8().constData())) {
		updateUi();
	}
}

void PropEditorDialog::on_nextButton_clicked() {
	_model->selectNextProp();
}

void PropEditorDialog::on_prevButton_clicked() {
	_model->selectPreviousProp();
}

void PropEditorDialog::on_layerCombo_currentIndexChanged(int index) {
	if (index < 0)
		return;
	_model->setLayer(ui->layerCombo->itemData(index).toString().toUtf8().constData());
}

void PropEditorDialog::on_spawnDelaySpinBox_valueChanged(int value) {
	_model->setSpawnDelay(value);
}

void PropEditorDialog::on_despawnDelaySpinBox_valueChanged(int value) {
	_model->setDespawnDelay(value);
}

void PropEditorDialog::on_updateSpawnCueCheckBox_toggled(bool value) {
	_model->setUpdateSpawnCue(value);
	updateCueControls();
	loadCueTree(ui->spawnCueTree, _model->getSpawnCue(), _model->spawnCuesDiffer(), value, "true");
}

void PropEditorDialog::on_updateDespawnCueCheckBox_toggled(bool value) {
	_model->setUpdateDespawnCue(value);
	updateCueControls();
	loadCueTree(ui->despawnCueTree, _model->getDespawnCue(), _model->despawnCuesDiffer(), value, "false");
}

void PropEditorDialog::on_textureReplacementButton_clicked() {
	// modal, so the selected prop cannot change or be deleted while its textures are edited
	ShipTextureReplacementDialog dialog(this, _viewport, false, _model->getSingleSelectedPropObject());
	dialog.exec();
}

} // namespace fso::fred::dialogs
