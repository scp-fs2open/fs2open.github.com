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

namespace fso::fred::dialogs {

static SCP_string cueText(int cue) {
	SCP_string text;
	convert_sexp_to_string(text, cue, SEXP_SAVE_MODE);
	return text;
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
	ui->spawnDelaySpinBox->setEnabled(enable);
	ui->despawnDelaySpinBox->setEnabled(enable);
	ui->spawnCueTree->setEnabled(enable);
	ui->despawnCueTree->setEnabled(enable);
}

void PropEditorDialog::loadCueTrees() {
	// the model reports every mission change, and reloading a tree the user is editing would collapse it.
	// The text is compared because a ship rename rewrites a cue without changing its node number.
	auto spawnCue = cueText(_model->getSpawnCue());
	auto despawnCue = cueText(_model->getDespawnCue());
	if (_loadedProps == _model->getSelectedProps() && _loadedSpawnCue == spawnCue && _loadedDespawnCue == despawnCue) {
		return;
	}

	_loadedProps = _model->getSelectedProps();
	_loadedSpawnCue = spawnCue;
	_loadedDespawnCue = despawnCue;

	if (_model->hasValidSelection()) {
		ui->spawnCueTree->load_tree(_model->getSpawnCue(), "true");
		ui->despawnCueTree->load_tree(_model->getDespawnCue(), "false");
		ui->spawnCueTree->expandAll();
		ui->despawnCueTree->expandAll();
	} else {
		ui->spawnCueTree->clear_tree("");
		ui->despawnCueTree->clear_tree("");
	}
}

void PropEditorDialog::updateUi() {
	util::SignalBlockers blockers(this);

	ui->propNameLineEdit->setText(QString::fromStdString(_model->getPropName()));
	ui->layerCombo->setCurrentIndex(ui->layerCombo->findData(QString::fromStdString(_model->getLayer())));
	ui->spawnDelaySpinBox->setValue(_model->getSpawnDelay());
	ui->despawnDelaySpinBox->setValue(_model->getDespawnDelay());
	ui->cuesDifferLabel->setVisible(_model->cuesDiffer());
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

void PropEditorDialog::on_textureReplacementButton_clicked() {
	// modal, so the selected prop cannot change or be deleted while its textures are edited
	ShipTextureReplacementDialog dialog(this, _viewport, false, _model->getSingleSelectedPropObject());
	dialog.exec();
}

} // namespace fso::fred::dialogs
