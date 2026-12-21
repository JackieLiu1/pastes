#include <QCoreApplication>
#include <QDebug>
#include <QJsonArray>
#include <QJsonObject>
#include <QPluginLoader>

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc != 2) return 1;

	QPluginLoader plugin(QString::fromLocal8Bit(argv[1]));
	plugin.setLoadHints(QLibrary::ResolveAllSymbolsHint);
	if (!plugin.instance()) {
		qCritical() << "Cannot load Fcitx plugin" << plugin.errorString();
		return 1;
	}
	const auto metadata = plugin.metaData();
	const auto keys = metadata.value("MetaData").toObject().value("Keys").toArray();
	if (metadata.value("IID") != "org.qt-project.Qt.QPlatformInputContextFactoryInterface.5.1" ||
		!keys.contains("fcitx") || !keys.contains("fcitx5")) {
		qCritical() << "Unexpected Fcitx input context metadata" << metadata;
		return 1;
	}
	return 0;
}
