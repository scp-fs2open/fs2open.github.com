#include "save_file_dialog.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>

namespace fso::fred::util {

QString getSaveFileName(QWidget* parent, const QString& caption, const QString& dir, const QString& filter, const QString& extension)
{
	QString path = dir;
	while (true)
	{
		path = QFileDialog::getSaveFileName(parent, caption, path, filter);
		if (path.isEmpty() || path.endsWith(extension, Qt::CaseInsensitive))
			return path;

		path += extension;
		const QFileInfo info(path);
		if (!info.exists())
			return path;

		auto result = QMessageBox::warning(parent, caption,
			QObject::tr("%1 already exists.\nDo you want to replace it?").arg(info.fileName()),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
		if (result == QMessageBox::Yes)
			return path;
	}
}

} // namespace fso::fred::util
