#ifndef PLATFORM_APPLICATIONINTEGRATION_H
#define PLATFORM_APPLICATIONINTEGRATION_H

#include <QtGlobal>

class QIcon;

namespace Platform {

struct ApplicationBehavior
{
	bool showOnLaunch = false;
	bool showOnActivation = false;
	bool showOnSecondInstance = false;
};

const ApplicationBehavior &applicationBehavior(void);
/* Qt chooses its input context while constructing QApplication. */
#ifdef Q_OS_LINUX
void prepareInputMethod(void);
#else
inline void prepareInputMethod(void) {}
#endif
void configureApplication(void);
QIcon trayIcon(void);

}
#endif
