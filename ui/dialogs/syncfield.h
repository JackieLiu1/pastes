#ifndef PASTES_SYNCFIELD_H
#define PASTES_SYNCFIELD_H

class QFormLayout;
class QLineEdit;
class QString;

namespace SyncField {

enum class Icon { Folder, Account, Lock };
QLineEdit *add(QFormLayout *form, const QString &label, Icon icon);

}

#endif
