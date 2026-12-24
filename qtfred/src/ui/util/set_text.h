#pragma once

#include <QComboBox>
#include <QLineEdit>

namespace fso::fred::util {

/**
 * @brief Sets the text of a box from the model without disturbing it when it already shows that text
 *
 * Dialogs refresh every box after each keystroke, and setText() moves the cursor to the end even if nothing changed.
 */
inline void set_text_if_changed(QLineEdit* edit, const QString& text)
{
	if (edit->text() != text) {
		edit->setText(text);
	}
}

inline void set_text_if_changed(QComboBox* combo, const QString& text)
{
	if (combo->currentText() != text) {
		combo->setEditText(text);
	}
}

} // namespace fso::fred::util
