#include "Settings.h"

#include <QStandardPaths>

Settings::Settings(const QString &file, QObject *parent) : QObject(parent), m_store(file, QSettings::IniFormat)
{
}

QStringList Settings::sources() const
{
    if (m_store.contains("sources"))
        return m_store.value("sources").toStringList();
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    return pictures.isEmpty() ? QStringList() : QStringList{pictures};
}
