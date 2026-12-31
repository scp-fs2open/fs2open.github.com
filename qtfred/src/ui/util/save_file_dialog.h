#pragma once

#include <QString>

class QWidget;

namespace fso::fred::util {

/**
 * @brief Shows a save dialog and returns a path that always ends in @p extension.
 *
 * Some Linux dialogs return the name exactly as typed. If the extension has to be added, the dialog's
 * own overwrite prompt checked a different file, so this asks again for the completed path.
 *
 * @param parent     Parent widget for the dialogs.
 * @param caption    Title of the save dialog.
 * @param dir        Initial directory.
 * @param filter     File type filter, e.g. "FS2 missions (*.fs2)".
 * @param extension  Required extension, including the period.
 * @return The chosen path, or an empty string if the user cancelled.
 */
QString getSaveFileName(QWidget* parent, const QString& caption, const QString& dir, const QString& filter, const QString& extension);

} // namespace fso::fred::util
