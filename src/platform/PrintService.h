#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class PrintService : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by App")

public:
    using QObject::QObject;

    Q_INVOKABLE QStringList printers() const;
    Q_INVOKABLE QString defaultPrinter() const;
    Q_INVOKABLE QVariantList paperSizes(const QString &printer) const; // [{id, name}]
    Q_INVOKABLE int defaultPaperSize(const QString &printer) const;
    // Page and printable area in points: {width, height, x, y, printableWidth, printableHeight}
    Q_INVOKABLE QVariantMap page(const QString &printer, int paper, bool landscape) const;

    // options: printer, paper, landscape, copies, fill
    Q_INVOKABLE void print(const QString &path, const QVariantMap &options);

signals:
    void finished();
    void failed(const QString &message);
};
