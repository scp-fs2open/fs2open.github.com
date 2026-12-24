#pragma once

#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRegularExpressionValidator>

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

inline void set_text_if_changed(QPlainTextEdit* edit, const QString& text)
{
	if (edit->toPlainText() != text) {
		edit->setPlainText(text);
	}
}

/**
 * @brief Lets the user type a name that isn't in the list
 */
inline void allow_new_names(QComboBox* combo, int max_length)
{
	combo->setEditable(true);
	combo->setInsertPolicy(QComboBox::NoInsert);
	// a completer would turn a new name into a listed one that starts the same way
	combo->setCompleter(nullptr);
	combo->lineEdit()->setMaxLength(max_length);
	// the mission file reads these as a comment and as the start of a string
	combo->lineEdit()->setValidator(new QRegularExpressionValidator(QRegularExpression("[^;\"]*"), combo));
}

} // namespace fso::fred::util
