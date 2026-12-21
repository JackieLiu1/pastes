#include "platform/applicationintegration.h"

#include <QDir>
#include <QFileInfo>
#include <QLibraryInfo>

void Platform::prepareInputMethod(void)
{
	const QByteArray module = qgetenv("QT_IM_MODULE");
	if ((module != "fcitx" && module != "fcitx5") || !qEnvironmentVariableIsEmpty("QT_IM_MODULES"))
		return;

	/* Some desktops select Fcitx for all Qt versions but only install its
	 * Qt 5 plugin. Check the paths used by this Qt 6 runtime, including
	 * the private plugin directory selected by the packaged qt.conf. */
	const QDir app = QFileInfo(QFileInfo("/proc/self/exe").symLinkTarget()).absoluteDir();
	QStringList paths = qEnvironmentVariable("QT_PLUGIN_PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts);
	paths << (app.exists("qt.conf") ? app.filePath("plugins") : QLibraryInfo::path(QLibraryInfo::PluginsPath));
	paths << app.absolutePath(); // Qt also searches beside the executable in the build tree.
	bool hasIBus = false;
	for (const QString &path : paths) {
		const QDir plugins(path + "/platforminputcontexts");
		if (!plugins.entryList({"*fcitx*.so"}, QDir::Files).isEmpty()) return;
		hasIBus |= plugins.exists("libibusplatforminputcontextplugin.so");
	}
	if (!hasIBus) return;

	/* Fcitx 5 exposes an IBus portal on the session bus. Qt can use it
	 * without a separate ibus-daemon or changes to the user's desktop. */
	qputenv("QT_IM_MODULE", "ibus");
	qputenv("IBUS_USE_PORTAL", "1");
}
