#include "ui/palette/PaletteView.h"

#include "ui/theme/ThemeManager.h"

#include <QApplication>
#include <QDrag>
#include <QIcon>
#include <QMimeData>
#include <QPainter>
#include <QStyle>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QVariant>

namespace geck::ui {

namespace {

    // Let Qt lay out the icon and caption, but constrain the decoration to the palette's icon size.
    // This keeps the title below the image and preserves the normal selection/focus rendering.
    class PaletteItemDelegate final : public QStyledItemDelegate {
    public:
        PaletteItemDelegate(int iconSize, QObject* parent)
            : QStyledItemDelegate(parent)
            , _iconSize(iconSize) {
        }

        QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
            const int padding = constants::SPACING_GRID;
            const int captionHeight = index.data(Qt::DisplayRole).toString().isEmpty()
                ? 0
                : option.fontMetrics.height();
            return QSize(_iconSize + padding * 2,
                _iconSize + padding * 2 + captionHeight);
        }

        void paint(QPainter* painter, const QStyleOptionViewItem& option,
            const QModelIndex& index) const override {
            QStyleOptionViewItem itemOption(option);
            initStyleOption(&itemOption, index);

            painter->save();
            painter->setClipRect(option.rect);

            QStyle* style = option.widget ? option.widget->style() : QApplication::style();
            QStyleOptionViewItem backgroundOption(itemOption);
            backgroundOption.text.clear();
            backgroundOption.icon = QIcon();
            backgroundOption.features &= ~(QStyleOptionViewItem::HasDisplay
                | QStyleOptionViewItem::HasDecoration);
            style->drawControl(QStyle::CE_ItemViewItem, &backgroundOption, painter, option.widget);

            const int padding = constants::SPACING_GRID;
            const QRect iconRect(
                option.rect.left() + (option.rect.width() - _iconSize) / 2,
                option.rect.top() + padding,
                _iconSize,
                _iconSize);

            const QVariant decoration = index.data(Qt::DecorationRole);
            QPixmap pixmap = qvariant_cast<QPixmap>(decoration);
            if (pixmap.isNull()) {
                const QIcon icon = qvariant_cast<QIcon>(decoration);
                if (!icon.isNull()) {
                    pixmap = icon.pixmap(_iconSize, _iconSize);
                }
            }
            if (!pixmap.isNull()) {
                const QPixmap fitted = pixmap.scaled(
                    QSize(_iconSize, _iconSize), Qt::KeepAspectRatio, Qt::SmoothTransformation);
                const QPoint position(
                    iconRect.left() + (iconRect.width() - fitted.width()) / 2,
                    iconRect.top() + (iconRect.height() - fitted.height()) / 2);
                painter->drawPixmap(position, fitted);
            }

            const QString label = index.data(Qt::DisplayRole).toString();
            if (!label.isEmpty()) {
                const int captionHeight = option.fontMetrics.height();
                const QRect captionRect(
                    option.rect.left() + padding,
                    option.rect.bottom() - captionHeight + 1,
                    option.rect.width() - padding * 2,
                    captionHeight);
                painter->setPen(option.palette.color(
                    option.state & QStyle::State_Selected ? QPalette::HighlightedText : QPalette::Text));
                painter->setFont(option.font);
                painter->drawText(captionRect,
                    Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine,
                    option.fontMetrics.elidedText(label, Qt::ElideRight, captionRect.width()));
            }

            painter->restore();
        }

    private:
        int _iconSize;
    };

} // namespace

PaletteView::PaletteView(int iconSize, QWidget* parent)
    : QListView(parent)
    , _iconSize(iconSize) {
    setViewMode(QListView::IconMode);
    setResizeMode(QListView::Adjust); // reflows the columns on resize
    setUniformItemSizes(true);        // fixed cells let the view lay out without measuring
    setMovement(QListView::Static);
    setIconSize(QSize(iconSize, iconSize));
    setSelectionMode(QAbstractItemView::SingleSelection);
    // One line, elided: names run to "Vault 13 Outer Door", and wrapping them would make the row
    // height depend on the longest caption on screen. The full name stays in the tooltip.
    setWordWrap(false);
    setItemDelegate(new PaletteItemDelegate(iconSize, this));
    applyGridSize();
}

void PaletteView::setShowLabels(bool show) {
    if (_showLabels == show) {
        return;
    }
    _showLabels = show;
    applyGridSize();
}

void PaletteView::applyGridSize() {
    const int padding = constants::SPACING_GRID * 2;
    const int caption = _showLabels ? fontMetrics().height() : 0;
    setGridSize(QSize(_iconSize + padding, _iconSize + padding + caption));
}

void PaletteView::startDrag(Qt::DropActions supportedActions) {
    const QModelIndexList indexes = selectedIndexes();
    if (indexes.isEmpty() || model() == nullptr) {
        return;
    }

    // Not named `data`: QWidget has a member of that name, and MSVC fails the build on the shadow.
    QMimeData* payload = model()->mimeData(indexes);
    if (payload == nullptr) {
        return;
    }

    // No drag pixmap on purpose: the editor renders the item on the map under the cursor, and the
    // view's default image would sit beside it as a larger duplicate.
    auto* drag = new QDrag(this);
    drag->setMimeData(payload);
    drag->exec(supportedActions, Qt::CopyAction);
}

} // namespace geck::ui
