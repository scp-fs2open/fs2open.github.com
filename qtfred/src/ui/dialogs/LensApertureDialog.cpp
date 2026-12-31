#include "LensApertureDialog.h"
#include "ui/util/SignalBlockers.h"
#include "ui_LensApertureDialog.h"

#include <graphics/lens_flare.h>
#include <math/floating.h>

#include <QtWidgets/QCheckBox>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QSlider>

#include <cmath>

namespace fso::fred::dialogs {

namespace {

using graphics::lens_overrides;
using graphics::lens_settings;

// One row of the dialog. The controls are made from this table, and they read and write through it.
struct lens_field {
	const char* section; // starts a new group box, unless null
	const char* label;

	enum class kind {
		Real,    // a slider carrying a float, quantized to `decimals` places
		Integer, // a slider carrying a whole number
		Boolean, // a checkbox
	};
	kind type;

	float min;
	float max;
	int decimals; // Real only, and also the step size of the slider

	float (*get)(const lens_settings&);
	void (*set)(lens_settings&, float);
	// Copy the override that this value is part of. The iris and the anamorphic look are one override each.
	void (*store)(lens_overrides&, const lens_settings&);
};

void store_aperture(lens_overrides& ov, const lens_settings& s) { ov.aperture = s.aperture; }
void store_anamorphic(lens_overrides& ov, const lens_settings& s) { ov.anamorphic = s.anamorphic; }

// A QSlider holds only integers
float field_scale(const lens_field& f)
{
	return (f.type == lens_field::kind::Real) ? std::pow(10.0f, i2fl(f.decimals)) : 1.0f;
}

// clang-format off
const lens_field Lens_fields[] = {
	{"Iris",        "Blades",                lens_field::kind::Integer,  0.0f,  64.0f, 0,
		[](const lens_settings& s) { return i2fl(s.aperture.blades); },
		[](lens_settings& s, float v) { s.aperture.blades = fl2ir(v); }, store_aperture},
	{nullptr,       "Blade rotation (deg)",  lens_field::kind::Real,     0.0f, 180.0f, 1,
		[](const lens_settings& s) { return s.aperture.rotation; },
		[](lens_settings& s, float v) { s.aperture.rotation = v; }, store_aperture},
	{nullptr,       "Blade curvature",       lens_field::kind::Real,    -1.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.curvature; },
		[](lens_settings& s, float v) { s.aperture.curvature = v; }, store_aperture},
	{nullptr,       "Edge softness",         lens_field::kind::Real,     0.0f,   0.5f, 4,
		[](const lens_settings& s) { return s.aperture.softness; },
		[](lens_settings& s, float v) { s.aperture.softness = v; }, store_aperture},

	{"Rim grating", "Strength",              lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.grating.strength; },
		[](lens_settings& s, float v) { s.aperture.grating.strength = v; }, store_aperture},
	{nullptr,       "Density",               lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.grating.density; },
		[](lens_settings& s, float v) { s.aperture.grating.density = v; }, store_aperture},
	{nullptr,       "Length",                lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.grating.length; },
		[](lens_settings& s, float v) { s.aperture.grating.length = v; }, store_aperture},
	{nullptr,       "Width",                 lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.grating.width; },
		[](lens_settings& s, float v) { s.aperture.grating.width = v; }, store_aperture},
	{nullptr,       "Softness",              lens_field::kind::Real,     0.0f,   0.5f, 4,
		[](const lens_settings& s) { return s.aperture.grating.softness; },
		[](lens_settings& s, float v) { s.aperture.grating.softness = v; }, store_aperture},

	{"Scratches",   "Strength",              lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.scratches.strength; },
		[](lens_settings& s, float v) { s.aperture.scratches.strength = v; }, store_aperture},
	{nullptr,       "Density",               lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.scratches.density; },
		[](lens_settings& s, float v) { s.aperture.scratches.density = v; }, store_aperture},
	{nullptr,       "Length",                lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.scratches.length; },
		[](lens_settings& s, float v) { s.aperture.scratches.length = v; }, store_aperture},
	{nullptr,       "Width",                 lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.scratches.width; },
		[](lens_settings& s, float v) { s.aperture.scratches.width = v; }, store_aperture},
	{nullptr,       "Rotation (deg)",        lens_field::kind::Real,     0.0f, 180.0f, 1,
		[](const lens_settings& s) { return s.aperture.scratches.rotation; },
		[](lens_settings& s, float v) { s.aperture.scratches.rotation = v; }, store_aperture},
	{nullptr,       "Rotation variation",    lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.scratches.rotation_variation; },
		[](lens_settings& s, float v) { s.aperture.scratches.rotation_variation = v; }, store_aperture},
	{nullptr,       "Softness",              lens_field::kind::Real,     0.0f,   graphics::MAX_LENS_SPECK_SOFTNESS, 4,
		[](const lens_settings& s) { return s.aperture.scratches.softness; },
		[](lens_settings& s, float v) { s.aperture.scratches.softness = v; }, store_aperture},

	{"Dust",        "Strength",              lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.dust.strength; },
		[](lens_settings& s, float v) { s.aperture.dust.strength = v; }, store_aperture},
	{nullptr,       "Density",               lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.dust.density; },
		[](lens_settings& s, float v) { s.aperture.dust.density = v; }, store_aperture},
	{nullptr,       "Radius",                lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.aperture.dust.radius; },
		[](lens_settings& s, float v) { s.aperture.dust.radius = v; }, store_aperture},
	{nullptr,       "Softness",              lens_field::kind::Real,     0.0f,   graphics::MAX_LENS_SPECK_SOFTNESS, 4,
		[](const lens_settings& s) { return s.aperture.dust.softness; },
		[](lens_settings& s, float v) { s.aperture.dust.softness = v; }, store_aperture},

	{"Anamorphic",  "Squeeze",               lens_field::kind::Real,     1.0f,   3.0f, 2,
		[](const lens_settings& s) { return s.anamorphic.squeeze; },
		[](lens_settings& s, float v) { s.anamorphic.squeeze = v; }, store_anamorphic},
	{nullptr,       "Streak strength",       lens_field::kind::Real,     0.0f,   2.0f, 2,
		[](const lens_settings& s) { return s.anamorphic.streak.strength; },
		[](lens_settings& s, float v) { s.anamorphic.streak.strength = v; }, store_anamorphic},
	{nullptr,       "Streak length",         lens_field::kind::Real,     0.0f,   4.0f, 2,
		[](const lens_settings& s) { return s.anamorphic.streak.length; },
		[](lens_settings& s, float v) { s.anamorphic.streak.length = v; }, store_anamorphic},
	{nullptr,       "Streak thickness",      lens_field::kind::Real,     0.0f,   0.2f, 4,
		[](const lens_settings& s) { return s.anamorphic.streak.thickness; },
		[](lens_settings& s, float v) { s.anamorphic.streak.thickness = v; }, store_anamorphic},
	{nullptr,       "Streak tint (red)",     lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.anamorphic.streak.tint[0]; },
		[](lens_settings& s, float v) { s.anamorphic.streak.tint[0] = v; }, store_anamorphic},
	{nullptr,       "Streak tint (green)",   lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.anamorphic.streak.tint[1]; },
		[](lens_settings& s, float v) { s.anamorphic.streak.tint[1] = v; }, store_anamorphic},
	{nullptr,       "Streak tint (blue)",    lens_field::kind::Real,     0.0f,   1.0f, 2,
		[](const lens_settings& s) { return s.anamorphic.streak.tint[2]; },
		[](lens_settings& s, float v) { s.anamorphic.streak.tint[2] = v; }, store_anamorphic},

	{"Strength",    "Lens intensity",        lens_field::kind::Real,     0.0f,  10.0f, 3,
		[](const lens_settings& s) { return s.intensity; },
		[](lens_settings& s, float v) { s.intensity = v; },
		[](lens_overrides& ov, const lens_settings& s) { ov.intensity = s.intensity; }},
	{nullptr,       "Ghost brightness",      lens_field::kind::Real,     0.0f, 500.0f, 1,
		[](const lens_settings& s) { return s.ghost_brightness; },
		[](lens_settings& s, float v) { s.ghost_brightness = v; },
		[](lens_overrides& ov, const lens_settings& s) { ov.ghost_brightness = s.ghost_brightness; }},
	{nullptr,       "Starburst brightness",  lens_field::kind::Real,     0.0f,  10.0f, 2,
		[](const lens_settings& s) { return s.starburst_brightness; },
		[](lens_settings& s, float v) { s.starburst_brightness = v; },
		[](lens_overrides& ov, const lens_settings& s) { ov.starburst_brightness = s.starburst_brightness; }},
	{nullptr,       "Draw starburst",        lens_field::kind::Boolean,  0.0f,   1.0f, 0,
		[](const lens_settings& s) { return s.starburst ? 1.0f : 0.0f; },
		[](lens_settings& s, float v) { s.starburst = (v != 0.0f); },
		[](lens_overrides& ov, const lens_settings& s) { ov.starburst = s.starburst; }},
	{nullptr,       "Starburst scale",       lens_field::kind::Real,     0.0f,   4.0f, 2,
		[](const lens_settings& s) { return s.starburst_scale; },
		[](lens_settings& s, float v) { s.starburst_scale = v; },
		[](lens_overrides& ov, const lens_settings& s) { ov.starburst_scale = s.starburst_scale; }},
	{nullptr,       "Keep sun bitmap",       lens_field::kind::Boolean,  0.0f,   1.0f, 0,
		[](const lens_settings& s) { return s.keep_sun_bitmap ? 1.0f : 0.0f; },
		[](lens_settings& s, float v) { s.keep_sun_bitmap = (v != 0.0f); },
		[](lens_overrides& ov, const lens_settings& s) { ov.keep_sun_bitmap = s.keep_sun_bitmap; }},
	{nullptr,       "Max ghosts",            lens_field::kind::Integer,  0.0f,
		i2fl(graphics::MAX_LENS_FLARE_GHOSTS), 0,
		[](const lens_settings& s) { return i2fl(s.max_ghosts); },
		[](lens_settings& s, float v) { s.max_ghosts = fl2ir(v); },
		[](lens_overrides& ov, const lens_settings& s) { ov.max_ghosts = s.max_ghosts; }},
};
// clang-format on

constexpr int Num_lens_fields = static_cast<int>(std::size(Lens_fields));

} // namespace

LensApertureDialog::LensApertureDialog(QWidget* parent, BackgroundEditorDialogModel* model)
	: QDialog(parent), ui(new Ui::LensApertureDialog()), _model(model)
{
	ui->setupUi(this);

	buildFields();

	auto reset = [this](void (*clear)(lens_overrides&)) {
		lens_overrides overrides = BackgroundEditorDialogModel::getLensOverrides();
		clear(overrides);
		_model->setLensOverrides(overrides);
		updateUi();
	};
	connect(ui->resetApertureButton, &QPushButton::clicked, this, [reset]() {
		reset([](lens_overrides& ov) { ov.aperture.reset(); });
	});
	connect(ui->resetAnamorphicButton, &QPushButton::clicked, this, [reset]() {
		reset([](lens_overrides& ov) { ov.anamorphic.reset(); });
	});
	connect(ui->resetStrengthButton, &QPushButton::clicked, this, [reset]() {
		reset([](lens_overrides& ov) {
			lens_overrides keep;
			keep.aperture = ov.aperture;
			keep.anamorphic = ov.anamorphic;
			ov = keep;
		});
	});

	updateUi();
}

LensApertureDialog::~LensApertureDialog() = default;

void LensApertureDialog::buildFields()
{
	auto* outer = ui->scrollAreaContents->layout();
	QFormLayout* form = nullptr;

	_rows.resize(Num_lens_fields);

	for (int i = 0; i < Num_lens_fields; i++) {
		const lens_field& f = Lens_fields[i];
		row& r = _rows[i];

		if (f.section != nullptr) {
			auto* group = new QGroupBox(QString::fromUtf8(f.section), ui->scrollAreaContents);
			form = new QFormLayout(group);
			outer->addWidget(group);
		}
		Assertion(form != nullptr, "The first lens field must open a section!");

		if (f.type == lens_field::kind::Boolean) {
			r.check = new QCheckBox();
			connect(r.check, &QCheckBox::toggled, this, [this, i]() { applyField(i); });
			form->addRow(QString::fromUtf8(f.label), r.check);
			continue;
		}

		const float scale = field_scale(f);
		r.slider = new QSlider(Qt::Horizontal);
		r.slider->setMinimum(fl2ir(f.min * scale));
		r.slider->setMaximum(fl2ir(f.max * scale));
		r.value = new QLabel();
		// The row must not move when the number of digits changes
		r.value->setMinimumWidth(60);
		r.value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

		connect(r.slider, &QSlider::valueChanged, this, [this, i]() { applyField(i); });

		auto* rowLayout = new QHBoxLayout();
		rowLayout->addWidget(r.slider);
		rowLayout->addWidget(r.value);
		form->addRow(QString::fromUtf8(f.label), rowLayout);
	}

	outer->addItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));
}

void LensApertureDialog::updateUi()
{
	util::SignalBlockers blockers(this);

	ui->noLensWarningLabel->setVisible(!BackgroundEditorDialogModel::getLensMounted());

	const graphics::lens_settings settings = BackgroundEditorDialogModel::getLensSettings();

	for (int i = 0; i < Num_lens_fields; i++) {
		const lens_field& f = Lens_fields[i];
		const float value = f.get(settings);

		if (f.type == lens_field::kind::Boolean) {
			_rows[i].check->setChecked(value != 0.0f);
			continue;
		}

		_rows[i].slider->setValue(fl2ir(value * field_scale(f)));
		_rows[i].value->setText(QString::number(value, 'f', f.decimals));
	}

	updateResetButtons();
}

void LensApertureDialog::updateResetButtons()
{
	const lens_overrides& overrides = BackgroundEditorDialogModel::getLensOverrides();
	ui->resetApertureButton->setEnabled(overrides.aperture.has_value());
	ui->resetAnamorphicButton->setEnabled(overrides.anamorphic.has_value());
	ui->resetStrengthButton->setEnabled(overrides.any_strength());
}

void LensApertureDialog::applyField(int index)
{
	const lens_field& f = Lens_fields[index];
	const row& r = _rows[index];

	const float value = (f.type == lens_field::kind::Boolean) ? (r.check->isChecked() ? 1.0f : 0.0f)
															  : i2fl(r.slider->value()) / field_scale(f);
	if (r.value != nullptr) {
		r.value->setText(QString::number(value, 'f', f.decimals));
	}

	// Start from the values in force and not from the other controls. A slider can show only a rounded or
	// limited value, and the user did not change that one.
	lens_settings settings = BackgroundEditorDialogModel::getLensSettings();
	f.set(settings, value);
	lens_overrides overrides = BackgroundEditorDialogModel::getLensOverrides();
	f.store(overrides, settings);
	_model->setLensOverrides(overrides);
	updateResetButtons();
}

} // namespace fso::fred::dialogs
