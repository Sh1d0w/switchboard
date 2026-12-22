#include "prefs.h"

#include <QCoreApplication>

namespace Prefs {

void setNames() {
    QCoreApplication::setOrganizationName(Organization);
    QCoreApplication::setApplicationName(Application);
}

} // namespace Prefs
