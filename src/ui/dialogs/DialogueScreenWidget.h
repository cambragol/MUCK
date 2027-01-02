#pragma once

#include <QColor>
#include <QHash>
#include <QImage>
#include <QList>
#include <QRect>
#include <QString>
#include <QWidget>

namespace geck {

/**
 * Fallout 2's dialogue screen as the engine draws it (fallout2-ce game_dialog.cc), for the dialogue editor: the
 * screen's own art (alltlk.frm, di_talk.frm along its foot), the talking head in its 388 x 200 window at (126, 14)
 * over its backdrop, the NPC's reply in the reply box at (135, 225), and the player's options, numbered, in the
 * option box at (127, 325), in the dialogue font (font1.aaf) and its colours. An option's colour is its mood, as the
 * Empathy perk shows it: bright blue good, lime green neutral, pure red bad, with magenta/light-red reaction hover
 * colours. It is drawn at 640 x 480 and scaled to the widget, pixels kept square.
 */
class DialogueScreenWidget : public QWidget {
    Q_OBJECT

public:
    struct Font {
        QImage sheet; ///< 16 x 16 letters, white, the letters' levels in alpha
        int cellWidth = 0;
        int maxHeight = 0;
        int letterSpacing = 0;
        int wordSpacing = 0;
        int lineSpacing = 0;
        QList<int> widths;
    };
    struct Option {
        QString text;
        QString mood; ///< "good", "bad" or empty
        bool low = false;
    };

    explicit DialogueScreenWidget(QWidget* parent = nullptr);

    void setArt(const QImage& screen, const Font& font, const QHash<QString, QColor>& colors);
    /// Use a stylized built-in dialogue frame when target-specific screen art is unavailable.
    void setFallbackPreview();
    void setBackdrop(const QImage& backdrop);
    /// The head's picture now (388 x 200, see-through around it), or none: then the critter's own picture.
    void setHeadFrame(const QImage& frame);
    void setCritter(const QImage& critter);
    void setReply(const QString& text);
    void setOptions(const QList<Option>& options);

    /// The 640 x 480 screen as it is drawn now.
    [[nodiscard]] QImage render() const;
    /// The option under a point of the widget (-1: none), and whether a point is on the reply.
    [[nodiscard]] int optionAt(const QPoint& at) const;
    [[nodiscard]] bool onReply(const QPoint& at) const;
    /// How many of the options fit the box as the engine lays them out (the rest get no button in the game).
    [[nodiscard]] int optionsShown() const { return _shown; }
    /// Whether the reply runs past its box (the player scrolls it in the game).
    [[nodiscard]] bool replyOverflows() const { return _replyOverflow; }
    /// A text's width in the dialogue font, and its lines wrapped as gameDialogDrawText wraps them.
    [[nodiscard]] int textWidth(const QString& text) const;
    [[nodiscard]] QStringList wrap(const QString& text, int width) const;

signals:
    void optionClicked(int index);                             ///< followed, as the player picks it
    void optionMenuRequested(int index, const QPoint& global); ///< right-clicked: edit it
    void replyDoubleClicked();
    void replyMenuRequested(const QPoint& global);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void layoutOptions();
    void drawText(QImage& image, int x, int y, const QString& text, const QColor& colour) const;
    [[nodiscard]] QPoint toScreen(const QPoint& at) const;
    [[nodiscard]] QRect target() const;
    [[nodiscard]] const QImage& tinted(const QColor& colour) const;

    QImage _screen;
    Font _font;
    QHash<QString, QColor> _colors;
    mutable QHash<QRgb, QImage> _tinted;
    QImage _backdrop;
    QImage _head;
    QImage _critter;
    QString _reply;
    QList<Option> _options;
    QList<QRect> _optionRects; ///< in screen pixels, one per option shown
    QList<QStringList> _optionLines;
    int _shown = 0;
    bool _replyOverflow = false;
    bool _fallbackPreview = false;
    int _hover = -1;
};

} // namespace geck
