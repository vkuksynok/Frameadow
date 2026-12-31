#include "PhotoGridModel.h"
#include "PhotoLibrary.h"
#include "app/App.h"
#include "core/Thumbnailer.h"
#include "core/VideoFile.h"

#include <QCollator>
#include <QDateTime>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>

namespace {

constexpr qreal Gap = 4;
constexpr qreal HeaderHeight = 56;

qreal targetSide(PhotoGridModel::TileSize size)
{
    switch (size) {
    case PhotoGridModel::Small: return 108;
    case PhotoGridModel::Medium: return 176;
    case PhotoGridModel::Large: return 260;
    }
    return 176;
}

// Converting every single time to a local date would take most of the time a large collection needs.
// Neighbouring photos mostly belong to the same month, so its limits are remembered.
class MonthFinder
{
public:
    int monthOf(qint64 taken) // counted from the year 0
    {
        if (taken < m_start || taken >= m_end) {
            const QDate date = QDateTime::fromMSecsSinceEpoch(taken).date();
            const QDate first(date.year(), date.month(), 1);
            m_start = first.startOfDay().toMSecsSinceEpoch();
            m_end = first.addMonths(1).startOfDay().toMSecsSinceEpoch();
            m_month = date.year() * 12 + date.month() - 1;
        }
        return m_month;
    }

private:
    qint64 m_start = 0;
    qint64 m_end = 0;
    int m_month = 0;
};

QString monthTitle(int month)
{
    QString name = App::instance()->locale().standaloneMonthName(month % 12 + 1);
    name[0] = name[0].toUpper();
    return PhotoGridModel::tr("%1 %2", "month and year").arg(name).arg(month / 12);
}

// Finds the photos that contain all words in their name, folder or month.
class Search
{
public:
    explicit Search(const QString &query)
        : m_words(query.split(u' ', Qt::SkipEmptyParts)), m_locale(App::instance()->locale()) {}
    bool matches(const PhotoInfo &photo)
    {
        if (m_words.isEmpty())
            return true;
        const int month = m_months.monthOf(photo.taken);
        if (month != m_lastMonth) {
            const int number = month % 12 + 1;
            m_monthText = monthTitle(month) + u' ' + m_locale.monthName(number);
            m_lastMonth = month;
        }
        const QString text = photo.name + u' ' + photo.folder.section(u'/', 1) + u' ' + m_monthText;
        return std::ranges::all_of(m_words, [&](const QString &word) { return text.contains(word, Qt::CaseInsensitive); });
    }

private:
    QStringList m_words;
    QLocale m_locale;
    MonthFinder m_months;
    int m_lastMonth = -1;
    QString m_monthText;
};

qreal aspectOf(const PhotoInfo &photo)
{
    if (photo.size.isEmpty())
        return 1.5;
    return std::clamp(qreal(photo.size.width()) / photo.size.height(), 0.5, 3.0);
}

} // namespace

PhotoGridModel::PhotoGridModel(QObject *parent) : QObject(parent), m_library(App::instance()->library())
{
    connect(m_library, &PhotoLibrary::photosChanged, this, &PhotoGridModel::refilter);
    connect(m_library, &PhotoLibrary::favoritesChanged, this, [this] {
        if (m_scope == "favorites") {
            refilter();
        } else {
            ++m_revision; // hearts on the tiles
            emit layoutChanged();
        }
    });
    connect(m_library, &PhotoLibrary::albumsChanged, this, [this] {
        if (m_scope.startsWith("album:"))
            refilter();
    });
    connect(App::instance(), &App::languageChanged, this, &PhotoGridModel::layout);
}

void PhotoGridModel::setScope(const QString &scope)
{
    if (m_scope == scope)
        return;
    m_scope = scope;
    emit scopeChanged();
    clearSelection();
    refilter();
}

void PhotoGridModel::setQuery(const QString &query)
{
    if (m_query == query)
        return;
    m_query = query;
    emit queryChanged();
    refilter();
}

void PhotoGridModel::setWidth(qreal width)
{
    if (qFuzzyCompare(m_width, width))
        return;
    m_width = width;
    emit widthChanged();
    layout();
}

void PhotoGridModel::setTileSize(TileSize size)
{
    if (m_tileSize == size)
        return;
    m_tileSize = size;
    emit tileSizeChanged();
    layout();
}

void PhotoGridModel::setGrouped(bool grouped)
{
    if (m_grouped == grouped)
        return;
    m_grouped = grouped;
    emit groupedChanged();
    refilter();
}

PhotoInfo PhotoGridModel::outsidePhoto(const QString &path)
{
    const QFileInfo file(path);
    PhotoInfo &photo = m_outside[path];
    if (photo.modified == file.lastModified().toMSecsSinceEpoch() && photo.fileSize == file.size())
        return photo;
    photo = PhotoLibrary::basicInfo(path);
    if (photo.isVideo())
        m_unread << path; // takes too long to let the window wait
    else
        photo = PhotoLibrary::readInfo(path);
    return photo;
}

void PhotoGridModel::refilter()
{
    m_photos.clear();
    if (m_library && !m_scope.isEmpty()) {
        Search search(m_query);
        const auto addMatching = [&](auto accept) {
            for (const PhotoInfo &photo : m_library->photos()) {
                if (accept(photo) && search.matches(photo))
                    m_photos << photo;
            }
        };
        // Albums and favourites may hold photos from outside the source folders.
        const auto addListed = [&](const QStringList &paths) {
            for (const QString &path : paths) {
                const PhotoInfo *known = m_library->find(path);
                if (!known && !QFileInfo::exists(path))
                    continue;
                if (const PhotoInfo photo = known ? *known : outsidePhoto(path); search.matches(photo))
                    m_photos << photo;
            }
            std::sort(m_photos.begin(), m_photos.end(), newestFirst);
        };
        const QString argument = m_scope.section(u':', 1);
        if (m_scope == "all") {
            addMatching([](const PhotoInfo &) { return true; });
        } else if (m_scope == "favorites") {
            addListed(m_library->favoritePaths());
        } else if (m_scope.startsWith("folder:")) {
            addMatching([&](const PhotoInfo &photo) { return photo.folder.compare(argument, Qt::CaseInsensitive) == 0; });
            QCollator collator;
            collator.setNumericMode(true);
            collator.setCaseSensitivity(Qt::CaseInsensitive);
            if (!m_grouped)
                std::sort(m_photos.begin(), m_photos.end(), [&](const PhotoInfo &a, const PhotoInfo &b) {
                    return collator.compare(a.name, b.name) < 0;
                });
        } else if (m_scope.startsWith("album:")) {
            addListed(m_library->albumPaths(argument.toLongLong()));
        }
    }

    if (!m_unread.isEmpty())
        QtConcurrent::mapped(std::exchange(m_unread, {}), &PhotoLibrary::readInfo)
            .then(this, [this](const QFuture<PhotoInfo> &videos) {
                for (const PhotoInfo &video : videos.results())
                    m_outside.insert(video.path, video);
                refilter();
            });

    if (!m_selected.isEmpty()) {
        QSet<QString> present;
        for (const PhotoInfo &photo : std::as_const(m_photos)) {
            if (m_selected.contains(photo.path))
                present.insert(photo.path);
        }
        if (present.size() != m_selected.size()) {
            m_selected = present;
            touchSelection();
        }
    }
    layout();
}

void PhotoGridModel::layoutGroup(qsizetype first, qsizetype count, qreal &y)
{
    const qreal side = targetSide(m_tileSize);
    if (m_tileSize != Large) {
        const int columns = std::max(2, int(std::round((m_width + Gap) / (side + Gap))));
        const qreal cell = std::floor((m_width - Gap * (columns - 1)) / columns);
        for (qsizetype i = 0; i < count; i += columns) {
            Row row;
            row.y = y;
            row.height = cell + Gap;
            for (qsizetype c = 0; c < std::min<qsizetype>(columns, count - i); ++c)
                row.cells << Cell{first + i + c, qreal(c) * (cell + Gap), cell};
            y += row.height;
            m_rows << row;
        }
        return;
    }

    // "River": photos keep their proportions and rows are stretched to the full width.
    qsizetype i = 0;
    while (i < count) {
        qreal aspects = 0;
        qsizetype taken = 0;
        qreal height = side;
        while (i + taken < count) {
            aspects += aspectOf(m_photos[first + i + taken]);
            ++taken;
            height = (m_width - Gap * qreal(taken - 1)) / aspects;
            if (height <= side)
                break;
        }
        height = std::floor(std::min(height, side)); // the last row stays at its natural size
        Row row;
        row.y = y;
        row.height = height + Gap;
        qreal x = 0;
        for (qsizetype c = 0; c < taken; ++c) {
            qreal width = std::floor(aspectOf(m_photos[first + i + c]) * height);
            const bool closesRow = c == taken - 1 && x + width > m_width - side / 3;
            if (closesRow)
                width = m_width - x;
            row.cells << Cell{first + i + c, x, width};
            x += width + Gap;
        }
        y += row.height;
        m_rows << row;
        i += taken;
    }
}

void PhotoGridModel::layout()
{
    m_rows.clear();
    qreal y = 0;
    if (m_width > 0 && !m_photos.isEmpty()) {
        if (!m_grouped) {
            layoutGroup(0, m_photos.size(), y);
        } else {
            MonthFinder months;
            qsizetype start = 0;
            while (start < m_photos.size()) {
                const int month = months.monthOf(m_photos[start].taken);
                qsizetype end = start + 1;
                while (end < m_photos.size() && months.monthOf(m_photos[end].taken) == month)
                    ++end;
                Row header;
                header.y = y;
                header.height = HeaderHeight;
                header.title = monthTitle(month);
                header.year = month / 12;
                header.first = start;
                header.count = end - start;
                m_rows << header;
                y += HeaderHeight;
                layoutGroup(start, end - start, y);
                start = end;
            }
        }
    }
    m_totalHeight = y;
    ++m_revision;
    emit layoutChanged();
}

int PhotoGridModel::rowAt(qreal y) const
{
    const auto it = std::ranges::upper_bound(m_rows, y, {}, &Row::y);
    return std::max(0, int(it - m_rows.begin()) - 1);
}

qreal PhotoGridModel::rowY(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows[row].y : m_totalHeight;
}

QVariantMap PhotoGridModel::row(int index) const
{
    if (index < 0 || index >= m_rows.size())
        return {};
    const Row &row = m_rows[index];
    QVariantList items;
    for (const Cell &cell : row.cells) {
        const PhotoInfo &photo = m_photos[cell.photo];
        const qreal cover = std::max(cell.width, row.height) * qGuiApp->devicePixelRatio();
        const int side = m_tileSize == Large ? int(row.height * qGuiApp->devicePixelRatio()) : int(cover);
        items << QVariantMap{{"path", photo.path},
                             {"name", photo.name},
                             {"x", cell.x},
                             {"width", cell.width},
                             {"url", ThumbnailProvider::url(photo.path, photo.modified, side)},
                             {"favorite", m_library && m_library->isFavorite(photo.path)},
                             {"video", photo.isVideo()},
                             {"duration", photo.duration > 0 ? VideoFile::timeText(photo.duration) : QString()}};
    }
    return {{"header", row.isHeader()},
            {"height", row.isHeader() ? row.height : row.height - Gap},
            {"title", row.title},
            {"count", int(row.count)},
            {"items", items}};
}

std::pair<int, int> PhotoGridModel::locate(const QString &path) const
{
    for (int r = 0; r < m_rows.size(); ++r) {
        for (int c = 0; c < m_rows[r].cells.size(); ++c) {
            if (m_photos[m_rows[r].cells[c].photo].path == path)
                return {r, c};
        }
    }
    return {-1, -1};
}

int PhotoGridModel::rowOf(const QString &path) const { return locate(path).first; }

QString PhotoGridModel::titleAt(qreal y) const
{
    for (int r = rowAt(y); r >= 0 && r < m_rows.size(); --r) {
        if (m_rows[r].isHeader())
            return m_rows[r].title;
    }
    return {};
}

QVariantList PhotoGridModel::timeline() const
{
    QVariantList result;
    for (const Row &row : m_rows) {
        if (row.isHeader())
            result << QVariantMap{{"title", row.title}, {"year", QString::number(row.year)}, {"y", row.y}};
    }
    return result;
}

QStringList PhotoGridModel::paths() const
{
    QStringList result;
    result.reserve(m_photos.size());
    for (const PhotoInfo &photo : m_photos)
        result << photo.path;
    return result;
}

QVariantMap PhotoGridModel::anchorAt(qreal y) const
{
    for (int r = rowAt(y); r < m_rows.size(); ++r) {
        if (!m_rows[r].isHeader())
            return {{"path", m_photos[m_rows[r].cells.first().photo].path}, {"offset", y - m_rows[r].y}};
    }
    return {};
}

qreal PhotoGridModel::positionOf(const QVariantMap &anchor) const
{
    const int row = rowOf(anchor["path"].toString());
    return row < 0 ? -1 : std::max(0.0, m_rows[row].y + std::min(anchor["offset"].toReal(), m_rows[row].height));
}

QString PhotoGridModel::neighbor(const QString &path, int direction) const
{
    if (m_photos.isEmpty())
        return {};
    const auto [r, c] = locate(path);
    if (r < 0)
        return m_photos.first().path;
    const Cell &cell = m_rows[r].cells[c];
    if (direction == Qt::Key_Left || direction == Qt::Key_Right) {
        const qsizetype next = cell.photo + (direction == Qt::Key_Right ? 1 : -1);
        return m_photos[std::clamp<qsizetype>(next, 0, m_photos.size() - 1)].path;
    }
    const int step = direction == Qt::Key_Down ? 1 : -1;
    int target = r + step;
    while (target >= 0 && target < m_rows.size() && m_rows[target].isHeader())
        target += step;
    if (target < 0 || target >= m_rows.size())
        return path;
    const qreal middle = cell.x + cell.width / 2;
    const auto &cells = m_rows[target].cells;
    const auto closest = std::ranges::min_element(cells, {}, [middle](const Cell &candidate) {
        return std::abs(candidate.x + candidate.width / 2 - middle);
    });
    return m_photos[closest->photo].path;
}

void PhotoGridModel::touchSelection()
{
    ++m_selectionRevision;
    emit selectionChanged();
}

void PhotoGridModel::toggle(const QString &path)
{
    if (!m_selected.remove(path))
        m_selected.insert(path);
    m_anchor = path;
    touchSelection();
}

void PhotoGridModel::selectTo(const QString &path)
{
    const auto position = [this](const QString &wanted) {
        return std::ranges::find(m_photos, wanted, &PhotoInfo::path) - m_photos.begin();
    };
    auto from = position(m_anchor), to = position(path);
    if (from >= m_photos.size() || to >= m_photos.size()) {
        toggle(path);
        return;
    }
    if (from > to)
        std::swap(from, to);
    for (auto i = from; i <= to; ++i)
        m_selected.insert(m_photos[i].path);
    touchSelection();
}

bool PhotoGridModel::isGroupSelected(int headerRow) const
{
    if (headerRow < 0 || headerRow >= m_rows.size() || !m_rows[headerRow].count)
        return false;
    const Row &row = m_rows[headerRow];
    for (qsizetype i = row.first; i < row.first + row.count; ++i) {
        if (!m_selected.contains(m_photos[i].path))
            return false;
    }
    return true;
}

void PhotoGridModel::toggleGroup(int headerRow)
{
    if (headerRow < 0 || headerRow >= m_rows.size())
        return;
    const bool remove = isGroupSelected(headerRow);
    const Row &row = m_rows[headerRow];
    for (qsizetype i = row.first; i < row.first + row.count; ++i) {
        if (remove)
            m_selected.remove(m_photos[i].path);
        else
            m_selected.insert(m_photos[i].path);
    }
    touchSelection();
}

void PhotoGridModel::selectAll()
{
    for (const PhotoInfo &photo : std::as_const(m_photos))
        m_selected.insert(photo.path);
    touchSelection();
}

void PhotoGridModel::clearSelection()
{
    m_anchor.clear();
    if (m_selected.isEmpty())
        return;
    m_selected.clear();
    touchSelection();
}

QStringList PhotoGridModel::selectedPaths() const
{
    QStringList result;
    for (const PhotoInfo &photo : m_photos) {
        if (m_selected.contains(photo.path))
            result << photo.path;
    }
    return result;
}
