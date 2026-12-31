#pragma once

#include "PhotoInfo.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <algorithm>

class PhotoLibrary;

// Lays a set of photos out in rows, optionally grouped by month. The view knows every row's exact
// position in advance and only instantiates the ones on screen.
class PhotoGridModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // "all", "favorites", "album:<id>" or "folder:<path>"
    Q_PROPERTY(QString scope READ scope WRITE setScope NOTIFY scopeChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(qreal width READ width WRITE setWidth NOTIFY widthChanged)
    Q_PROPERTY(TileSize tileSize READ tileSize WRITE setTileSize NOTIFY tileSizeChanged)
    Q_PROPERTY(bool grouped READ isGrouped WRITE setGrouped NOTIFY groupedChanged)
    Q_PROPERTY(int count READ count NOTIFY layoutChanged)
    Q_PROPERTY(int videoCount READ videoCount NOTIFY layoutChanged)
    Q_PROPERTY(int rowCount READ rowCount NOTIFY layoutChanged)
    Q_PROPERTY(qreal totalHeight READ totalHeight NOTIFY layoutChanged)
    Q_PROPERTY(int revision READ revision NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList timeline READ timeline NOTIFY layoutChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(int selectionRevision READ selectionRevision NOTIFY selectionChanged)

public:
    enum TileSize { Small, Medium, Large };
    Q_ENUM(TileSize)

    explicit PhotoGridModel(QObject *parent = nullptr);

    QString scope() const { return m_scope; }
    void setScope(const QString &scope);
    QString query() const { return m_query; }
    void setQuery(const QString &query);
    qreal width() const { return m_width; }
    void setWidth(qreal width);
    TileSize tileSize() const { return m_tileSize; }
    void setTileSize(TileSize size);
    bool isGrouped() const { return m_grouped; }
    void setGrouped(bool grouped);

    int count() const { return int(m_photos.size()); }
    int videoCount() const { return int(std::ranges::count_if(m_photos, &PhotoInfo::isVideo)); }
    int rowCount() const { return int(m_rows.size()); }
    qreal totalHeight() const { return m_totalHeight; }
    int revision() const { return m_revision; }
    int selectedCount() const { return int(m_selected.size()); }
    int selectionRevision() const { return m_selectionRevision; }

    Q_INVOKABLE int rowAt(qreal y) const;
    Q_INVOKABLE qreal rowY(int row) const;
    // {header, height, title, count, items: [{path, name, x, width, url, favorite, video, duration}]}
    Q_INVOKABLE QVariantMap row(int row) const;
    Q_INVOKABLE int rowOf(const QString &path) const;
    Q_INVOKABLE QString titleAt(qreal y) const;
    QVariantList timeline() const; // [{title, year, y}] for every month

    Q_INVOKABLE QStringList paths() const;
    // The photo at the top of the view and how far it is scrolled, to find the place again after
    // the layout has changed. positionOf() is negative when that photo is gone.
    Q_INVOKABLE QVariantMap anchorAt(qreal y) const;
    Q_INVOKABLE qreal positionOf(const QVariantMap &anchor) const;
    // Neighbour for keyboard navigation; `direction` is a Qt.Key_* arrow.
    Q_INVOKABLE QString neighbor(const QString &path, int direction) const;

    Q_INVOKABLE bool isSelected(const QString &path) const { return m_selected.contains(path); }
    Q_INVOKABLE void toggle(const QString &path);
    Q_INVOKABLE void selectTo(const QString &path); // range from the last toggled photo
    Q_INVOKABLE bool isGroupSelected(int headerRow) const;
    Q_INVOKABLE void toggleGroup(int headerRow);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE QStringList selectedPaths() const; // in display order

signals:
    void scopeChanged();
    void queryChanged();
    void widthChanged();
    void tileSizeChanged();
    void groupedChanged();
    void layoutChanged();
    void selectionChanged();

private:
    struct Cell
    {
        qsizetype photo = 0;
        qreal x = 0;
        qreal width = 0;
    };
    struct Row
    {
        qreal y = 0;
        qreal height = 0;
        QString title;          // header rows only
        int year = 0;           // header rows only
        qsizetype first = 0;    // header rows: range of photos in the group
        qsizetype count = 0;
        QList<Cell> cells;
        bool isHeader() const { return cells.isEmpty(); }
    };

    void refilter();
    PhotoInfo outsidePhoto(const QString &path);
    void layout();
    void layoutGroup(qsizetype first, qsizetype count, qreal &y);
    void touchSelection();
    std::pair<int, int> locate(const QString &path) const;

    QPointer<PhotoLibrary> m_library;
    QString m_scope;
    QString m_query;
    qreal m_width = 0;
    TileSize m_tileSize = Medium;
    bool m_grouped = true;

    QList<PhotoInfo> m_photos;
    QHash<QString, PhotoInfo> m_outside; // photos of albums and favourites that the library doesn't index
    QStringList m_unread;                // videos among them that haven't been opened yet
    QList<Row> m_rows;
    qreal m_totalHeight = 0;
    int m_revision = 0;

    QSet<QString> m_selected;
    QString m_anchor;
    int m_selectionRevision = 0;
};
