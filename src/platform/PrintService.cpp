#include "PrintService.h"
#include "core/ImageDecoder.h"
#include "core/ImageLoader.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QPainter>
#include <QPointer>
#include <QPrinter>
#include <QPrinterInfo>
#include <QThreadPool>

#include <memory>

namespace {

std::unique_ptr<QPrinter> createPrinter(const QString &name, int paper, bool landscape)
{
    auto printer = std::make_unique<QPrinter>(QPrinterInfo::printerInfo(name), QPrinter::HighResolution);
    if (paper >= 0)
        printer->setPageSize(QPageSize(static_cast<QPageSize::PageSizeId>(paper)));
    printer->setPageOrientation(landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    return printer;
}

} // namespace

QStringList PrintService::printers() const { return QPrinterInfo::availablePrinterNames(); }

QString PrintService::defaultPrinter() const { return QPrinterInfo::defaultPrinterName(); }

QVariantList PrintService::paperSizes(const QString &printer) const
{
    QVariantList result;
    for (const QPageSize &size : QPrinterInfo::printerInfo(printer).supportedPageSizes()) {
        if (size.id() != QPageSize::Custom)
            result << QVariantMap{{"id", int(size.id())}, {"name", size.name()}};
    }
    return result;
}

int PrintService::defaultPaperSize(const QString &printer) const
{
    return int(QPrinterInfo::printerInfo(printer).defaultPageSize().id());
}

QVariantMap PrintService::page(const QString &printer, int paper, bool landscape) const
{
    if (printer.isEmpty())
        return {};
    const auto device = createPrinter(printer, paper, landscape);
    const QRectF full = device->pageLayout().fullRect(QPageLayout::Point);
    const QRectF printable = device->pageLayout().paintRect(QPageLayout::Point);
    return {{"width", full.width()},   {"height", full.height()},
            {"x", printable.x()},      {"y", printable.y()},
            {"printableWidth", printable.width()}, {"printableHeight", printable.height()}};
}

void PrintService::print(const QString &path, const QVariantMap &options)
{
    const QImage shown = ImageLoader::instance()->cached(path).image; // may be turned on the screen only
    QThreadPool::globalInstance()->start([self = QPointer(this), path, options, shown] {
        QString error;
        const QImage image = shown.isNull() ? ImageDecoder::decode(path).image : shown;
        const auto printer = createPrinter(options["printer"].toString(), options["paper"].toInt(),
                                           options["landscape"].toBool());
        printer->setCopyCount(qBound(1, options["copies"].toInt(), 99));
        printer->setDocName(QFileInfo(path).fileName());

        QPainter painter;
        if (image.isNull()) {
            error = tr("Couldn't open \"%1\".").arg(QFileInfo(path).fileName());
        } else if (!painter.begin(printer.get())) {
            error = tr("The printer isn't responding.");
        } else {
            const QRectF area(QPointF(), printer->pageRect(QPrinter::DevicePixel).size());
            const bool fill = options["fill"].toBool();
            QRectF target({}, QSizeF(image.size()).scaled(area.size(), fill ? Qt::KeepAspectRatioByExpanding
                                                                            : Qt::KeepAspectRatio));
            target.moveCenter(area.center());
            painter.setClipRect(area);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(target, image);
            if (!painter.end() || printer->printerState() == QPrinter::Error)
                error = tr("The photo couldn't be printed.");
        }
        QMetaObject::invokeMethod(qApp, [self, error] {
            if (self)
                error.isEmpty() ? emit self->finished() : emit self->failed(error);
        }, Qt::QueuedConnection);
    });
}
