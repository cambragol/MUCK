#include "SFMLWidget.h"
#include "ui/core/EditorWidget.h"
#include "viewport/ViewportController.h"
#include "ui/dragdrop/MimeTypes.h"

#include <QPaintEvent>
#include <QResizeEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QCoreApplication>
#include <algorithm>
#include <type_traits>
#include <spdlog/spdlog.h>
#include <SFML/Graphics/Image.hpp>

#include "pattern/PatternSerializer.h"
#include <QFile>
#include <utility>
#ifdef Q_WS_X11
#include <Qt/qx11info_x11.h>
#include <X11/Xlib.h>
#endif

namespace geck {

SFMLWidget::SFMLWidget(QWidget* parent)
    : QWidget(parent)
    , _renderTexture(std::make_unique<sf::RenderTexture>())
    , _editorWidget(nullptr) {

    this->setAttribute(Qt::WA_NoSystemBackground);
    this->setAttribute(Qt::WA_DontCreateNativeAncestors);

    this->setMouseTracking(true);
    this->setFocusPolicy(Qt::StrongFocus);

    this->setAcceptDrops(true);

    this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

SFMLWidget::~SFMLWidget() = default;

void SFMLWidget::setEditorWidget(EditorWidget* editorWidget) {
    _editorWidget = editorWidget;
}

sf::RenderTexture* SFMLWidget::getRenderTarget() {
    if (!ensureRenderTexture(this->size())) {
        return nullptr;
    }
    return _renderTexture.get();
}

void SFMLWidget::paintEvent(QPaintEvent* event) {
    QWidget::paintEvent(event);

    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);

    if (!_frameImage.isNull()) {
        painter.drawImage(rect(), _frameImage);
    }
}

void SFMLWidget::resizeEvent(QResizeEvent* event) {
    _needsResize = true;

    if (_editorWidget) {
        sf::Event sfmlEvent = sf::Event::Resized{
            { static_cast<unsigned int>(event->size().width()),
                static_cast<unsigned int>(event->size().height()) }
        };
        _editorWidget->handleEvent(sfmlEvent);
    }

    QWidget::resizeEvent(event);
}

void SFMLWidget::mousePressEvent(QMouseEvent* event) {
    if (event && _editorWidget) {
        updateModifierState(event->modifiers());
        handleSFMLEvent(createMouseEvent(event, true));
    }
    QWidget::mousePressEvent(event);
}

void SFMLWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event && _editorWidget) {
        updateModifierState(event->modifiers());
        handleSFMLEvent(createMouseEvent(event, false));
    }
    QWidget::mouseReleaseEvent(event);
}

void SFMLWidget::mouseMoveEvent(QMouseEvent* event) {
    if (event && _editorWidget) {
        updateModifierState(event->modifiers());
        handleSFMLEvent(sf::Event::MouseMoved{ { event->pos().x(), event->pos().y() } });
    }

    QWidget::mouseMoveEvent(event);
}

void SFMLWidget::wheelEvent(QWheelEvent* event) {
    if (event && _editorWidget) {
        updateModifierState(event->modifiers());

        // macOS trackpads provide pixel deltas for two-finger scrolling. Move the
        // map by that screen-space distance instead of treating it as a zoom wheel
        const QPoint pixelDelta = event->pixelDelta();
        if (!pixelDelta.isNull() && width() > 0 && height() > 0) {
            const sf::Vector2f viewSize = _editorWidget->viewport().getView().getSize();
            const sf::Vector2f worldDelta{
                -static_cast<float>(pixelDelta.x()) * viewSize.x / static_cast<float>(width()),
                -static_cast<float>(pixelDelta.y()) * viewSize.y / static_cast<float>(height())
            };
            _editorWidget->viewport().panBy(worldDelta);
            event->accept();
            return;
        }

        // Conventional mouse wheels (which normally have no pixelDelta) retain
        // the existing zoom behaviour.
        handleSFMLEvent(createWheelEvent(event));
        event->accept();
        return;
    }

    QWidget::wheelEvent(event);
}

bool SFMLWidget::event(QEvent* event) {
    if (event->type() == QEvent::NativeGesture && _editorWidget) {
        auto* gesture = static_cast<QNativeGestureEvent*>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            const float factor = 1.0f + static_cast<float>(gesture->value());
            if (factor > 0.0f && width() > 0 && height() > 0) {
                auto& viewport = _editorWidget->viewport();
                const QPointF position = gesture->position();
                const sf::Vector2f oldSize = viewport.getView().getSize();
                const sf::Vector2f oldCenter = viewport.getView().getCenter();
                const float xRatio = static_cast<float>(position.x()) / static_cast<float>(width()) - 0.5f;
                const float yRatio = static_cast<float>(position.y()) / static_cast<float>(height()) - 0.5f;
                const sf::Vector2f anchor{
                    oldCenter.x + xRatio * oldSize.x,
                    oldCenter.y + yRatio * oldSize.y
                };

                viewport.setZoomLevel(viewport.getZoomLevel() * factor);

                const sf::Vector2f newSize = viewport.getView().getSize();
                viewport.getView().setCenter({
                    anchor.x - xRatio * newSize.x,
                    anchor.y - yRatio * newSize.y
                });
            }
            event->accept();
            return true;
        }
    }

    // Claim Ctrl+C/X/V while the map has focus so they arrive as key presses for the editor's
    // copy/cut/paste, rather than firing a window-wide shortcut (the Log panel's Copy is one).
    if (event->type() == QEvent::ShortcutOverride && _editorWidget) {
        const auto* keyEvent = static_cast<QKeyEvent*>(event);
        const bool controlOnly = (keyEvent->modifiers() & ~Qt::KeypadModifier) == Qt::ControlModifier;
        if (controlOnly && (keyEvent->key() == Qt::Key_C || keyEvent->key() == Qt::Key_X || keyEvent->key() == Qt::Key_V)) {
            event->accept();
            return true;
        }
    }
    return QWidget::event(event);
}

void SFMLWidget::keyPressEvent(QKeyEvent* event) {
    if (event && _editorWidget) {
        updateModifierState(event->modifiers());
    }
    if (event && _editorWidget && !event->isAutoRepeat()) {
        const auto key = convertQtKeyToSf(event->key());
        if (key != sf::Keyboard::Key::Unknown) {
            sf::Event::KeyPressed pressed{ key };
            pressed.alt = event->modifiers().testFlag(Qt::AltModifier);
            pressed.control = event->modifiers().testFlag(Qt::ControlModifier);
            pressed.shift = event->modifiers().testFlag(Qt::ShiftModifier);
            pressed.system = event->modifiers().testFlag(Qt::MetaModifier);
            handleSFMLEvent(pressed);
        }
    }

    QWidget::keyPressEvent(event);
}

void SFMLWidget::keyReleaseEvent(QKeyEvent* event) {
    if (event && _editorWidget) {
        updateModifierState(event->modifiers());
    }
    if (event && _editorWidget && !event->isAutoRepeat()) {
        const auto key = convertQtKeyToSf(event->key());
        if (key != sf::Keyboard::Key::Unknown) {
            handleSFMLEvent(sf::Event::KeyReleased{ key });
        }
    }

    QWidget::keyReleaseEvent(event);
}

void SFMLWidget::focusOutEvent(QFocusEvent* event) {
    updateModifierState(Qt::NoModifier);
    QWidget::focusOutEvent(event);
}

void SFMLWidget::updateModifierState(Qt::KeyboardModifiers modifiers) {
    if (!_editorWidget) {
        return;
    }

    bool control = modifiers.testFlag(Qt::ControlModifier);
#ifdef Q_OS_MACOS
    // Preserve the existing macOS Control-click mapping: Qt reports the physical Control key
    // through MetaModifier for the secondary-click event generated by the system.
    control = control || modifiers.testFlag(Qt::MetaModifier);
#endif

    _editorWidget->setModifierState(
        modifiers.testFlag(Qt::ShiftModifier),
        control,
        modifiers.testFlag(Qt::AltModifier));
}

void SFMLWidget::updateAndRender() {
    if (!_editorWidget) {
        return;
    }

    const QSize currentSize = size();
    if (currentSize.width() <= 0 || currentSize.height() <= 0) {
        return;
    }

    if (!ensureRenderTexture(currentSize)) {
        return;
    }

    float deltaTime = _deltaClock.restart().asSeconds();

    _editorWidget->update(deltaTime);

    _renderTexture->clear(sf::Color::Black);
    _editorWidget->render(*_renderTexture, deltaTime);
    _renderTexture->display();

    sf::Image image = _renderTexture->getTexture().copyToImage();
    _frameImage = QImage(image.getPixelsPtr(),
        static_cast<int>(image.getSize().x),
        static_cast<int>(image.getSize().y),
        QImage::Format_RGBA8888)
                      .copy();

    update();
}

bool SFMLWidget::ensureRenderTexture(const QSize& size) {
    if (!_renderTexture) {
        _renderTexture = std::make_unique<sf::RenderTexture>();
        _needsResize = true;
    }

    const unsigned int targetWidth = static_cast<unsigned int>(std::max(1, size.width()));
    const unsigned int targetHeight = static_cast<unsigned int>(std::max(1, size.height()));

    if (_needsResize || _renderTexture->getSize().x != targetWidth || _renderTexture->getSize().y != targetHeight) {
        if (!_renderTexture->resize(sf::Vector2u{ targetWidth, targetHeight })) {
            spdlog::error("SFMLWidget: Failed to resize render texture {}x{}", targetWidth, targetHeight);
            return false;
        }

        _renderTexture->setSmooth(false);
        const sf::FloatRect viewRect(sf::Vector2f{ 0.f, 0.f },
            sf::Vector2f{ static_cast<float>(targetWidth), static_cast<float>(targetHeight) });
        _renderTexture->setView(sf::View(viewRect));
        _needsResize = false;
    }

    return true;
}

void SFMLWidget::handleSFMLEvent(const sf::Event& event) {
    if (_editorWidget) {
        _editorWidget->handleEvent(event);
    }
}

sf::Event SFMLWidget::createMouseEvent(QMouseEvent* qtEvent, bool isPressed) const {
    sf::Mouse::Button button = sf::Mouse::Button::Left;
    switch (qtEvent->button()) {
        case Qt::LeftButton:
            button = sf::Mouse::Button::Left;
            break;
        case Qt::RightButton:
            button = sf::Mouse::Button::Right;
            break;
        case Qt::MiddleButton:
            button = sf::Mouse::Button::Middle;
            break;
        default:
            button = sf::Mouse::Button::Left;
            break;
    }

#ifdef Q_OS_MACOS
    // macOS turns a Control+left-click into a secondary (right) click at the OS level.
    // The editor uses Control as its toggle-selection modifier, so without this a real
    // Ctrl+click would arrive as a right-click and never reach the selection path
    // (it would just look like a no-op pan). Map it back to a left click when Control
    // is held — Qt swaps the physical Control key to Qt::MetaModifier on macOS by
    // default — so the left-button selection path runs and getSelectionModifier(),
    // which reads the physical Control key, applies the toggle. Plain right-clicks
    // (no Control) keep their panning / mode-cancel behaviour.
    if (button == sf::Mouse::Button::Right && qtEvent->modifiers().testFlag(Qt::MetaModifier)) {
        button = sf::Mouse::Button::Left;
    }
#endif

    sf::Vector2i position{ static_cast<int>(qtEvent->position().x()), static_cast<int>(qtEvent->position().y()) };
    if (isPressed) {
        return sf::Event::MouseButtonPressed{ button, position };
    }
    return sf::Event::MouseButtonReleased{ button, position };
}

sf::Event SFMLWidget::createWheelEvent(QWheelEvent* qtEvent) const {
    return sf::Event::MouseWheelScrolled{
        sf::Mouse::Wheel::Vertical,
        qtEvent->angleDelta().y() / 120.0f,
        { static_cast<int>(qtEvent->position().x()), static_cast<int>(qtEvent->position().y()) }
    };
}

sf::Vector2f SFMLWidget::mapToWorld(const QPointF& pos) const {
    if (_needsResize) {
        const_cast<SFMLWidget*>(this)->ensureRenderTexture(size());
    }
    if (_renderTexture && _renderTexture->getSize().x > 0 && _renderTexture->getSize().y > 0) {
        return _renderTexture->mapPixelToCoords(sf::Vector2i(static_cast<int>(pos.x()), static_cast<int>(pos.y())));
    }
    return { static_cast<float>(pos.x()), static_cast<float>(pos.y()) };
}

sf::Keyboard::Key SFMLWidget::convertQtKeyToSf(int qtKey) const {
    using sf::Keyboard::Key;

    const auto toKey = [](Key base, int offset) {
        using Underlying = std::underlying_type_t<Key>;
        return static_cast<Key>(static_cast<Underlying>(base) + offset);
    };

    if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z) {
        return toKey(Key::A, qtKey - Qt::Key_A);
    }

    if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9) {
        return toKey(Key::Num0, qtKey - Qt::Key_0);
    }

    switch (qtKey) {
        case Qt::Key_Escape:
            return Key::Escape;
        case Qt::Key_BracketLeft:
        case Qt::Key_BraceLeft: // Shift+[ on a US keyboard
            return Key::LBracket;
        case Qt::Key_BracketRight:
        case Qt::Key_BraceRight:
            return Key::RBracket;
        case Qt::Key_Tab:
            return Key::Tab;
        case Qt::Key_Backspace:
            return Key::Backspace;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            return Key::Enter;
        case Qt::Key_Space:
            return Key::Space;
        case Qt::Key_Left:
            return Key::Left;
        case Qt::Key_Right:
            return Key::Right;
        case Qt::Key_Up:
            return Key::Up;
        case Qt::Key_Down:
            return Key::Down;
        case Qt::Key_PageUp:
            return Key::PageUp;
        case Qt::Key_PageDown:
            return Key::PageDown;
        case Qt::Key_Home:
            return Key::Home;
        case Qt::Key_End:
            return Key::End;
        case Qt::Key_Delete:
            return Key::Delete;
        case Qt::Key_Insert:
            return Key::Insert;
        case Qt::Key_F1:
            return Key::F1;
        case Qt::Key_F2:
            return Key::F2;
        case Qt::Key_F3:
            return Key::F3;
        case Qt::Key_F4:
            return Key::F4;
        case Qt::Key_F5:
            return Key::F5;
        case Qt::Key_F6:
            return Key::F6;
        case Qt::Key_F7:
            return Key::F7;
        case Qt::Key_F8:
            return Key::F8;
        case Qt::Key_F9:
            return Key::F9;
        case Qt::Key_F10:
            return Key::F10;
        case Qt::Key_F11:
            return Key::F11;
        case Qt::Key_F12:
            return Key::F12;
        case Qt::Key_Shift:
            return Key::LShift;
        case Qt::Key_Control:
            return Key::LControl;
        case Qt::Key_Alt:
            return Key::LAlt;
        case Qt::Key_Meta:
        case Qt::Key_Super_L:
        case Qt::Key_Super_R:
        case Qt::Key_Menu:
            return Key::LSystem;
        default:
            return Key::Unknown;
    }
}

void SFMLWidget::dragEnterEvent(QDragEnterEvent* event) {
    const QMimeData* mimeData = event->mimeData();
    if (!mimeData) {
        event->ignore();
        return;
    }

    if (mimeData->hasFormat(ui::mime::GECK_STAMP_PATTERN) && _editorWidget) {
        event->acceptProposedAction();
        return;
    }

    if (mimeData->hasFormat(ui::mime::GECK_OBJECT)) {
        QByteArray objectData = mimeData->data(ui::mime::GECK_OBJECT);
        QStringList parts = QString::fromUtf8(objectData).split(',');

        if (parts.size() == 2 && _editorWidget) {
            int objectIndex = parts[0].toInt();
            int categoryInt = parts[1].toInt();

            // Qt widget coordinates -> SFML world coordinates
            sf::Vector2f worldPos = mapToWorld(event->position());

            _editorWidget->startDragPreview(objectIndex, categoryInt, worldPos);
        }

        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void SFMLWidget::dragMoveEvent(QDragMoveEvent* event) {
    const QMimeData* mimeData = event->mimeData();
    if (!mimeData) {
        event->ignore();
        return;
    }

    if (mimeData->hasFormat(ui::mime::GECK_STAMP_PATTERN) && _editorWidget) {
        event->acceptProposedAction();
        return;
    }

    if (mimeData->hasFormat(ui::mime::GECK_OBJECT)) {
        if (_editorWidget) {
            sf::Vector2f worldPos = mapToWorld(event->position());
            _editorWidget->updateDragPreview(worldPos);
        }

        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void SFMLWidget::dragLeaveEvent(QDragLeaveEvent* event) {
    if (_editorWidget) {
        _editorWidget->cancelDragPreview();
    }
    event->accept();
}

void SFMLWidget::dropEvent(QDropEvent* event) {
    const QMimeData* mimeData = event->mimeData();
    if (!mimeData) {
        event->ignore();
        return;
    }

    if (mimeData->hasFormat(ui::mime::GECK_STAMP_PATTERN) && _editorWidget) {
        const QString path = QString::fromUtf8(mimeData->data(ui::mime::GECK_STAMP_PATTERN));
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            spdlog::warn("SFMLWidget: Couldn't open dragged stamp {}", path.toStdString());
            event->ignore();
            return;
        }
        auto stamp = pattern::PatternSerializer::deserialize(file.readAll());
        if (!stamp) {
            spdlog::warn("SFMLWidget: Couldn't read dragged stamp {}", path.toStdString());
            event->ignore();
            return;
        }

        _editorWidget->beginStampPattern(std::move(*stamp));
        _editorWidget->placeStampPatternAt(mapToWorld(event->position()));
        event->acceptProposedAction();
    } else if (mimeData->hasFormat(ui::mime::GECK_OBJECT)) {
        if (_editorWidget) {
            sf::Vector2f worldPos = mapToWorld(event->position());
            _editorWidget->finishDragPreview(worldPos);
        }

        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

} // namespace geck
