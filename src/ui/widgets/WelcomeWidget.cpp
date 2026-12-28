#include "WelcomeWidget.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QToolButton>
#include <QMenu>
#include <QSvgRenderer>
#include <QPainter>
#include <QCoreApplication>
#include <QFont>
#include <spdlog/spdlog.h>

#include "Application.h"
#include "ui/IconHelper.h"
#include "ui/theme/ThemeManager.h"
#include "version.h"

namespace geck {

WelcomeWidget::WelcomeWidget(QWidget* parent)
    : QWidget(parent)
    , _layout(nullptr)
    , _imageLabel(nullptr)
    , _versionLabel(nullptr)
    , _newMapButton(nullptr)
    , _newProjectButton(nullptr)
    , _openProjectButton(nullptr)
    , _openLastProjectButton(nullptr)
    , _recentProjectsButton(nullptr)
    , _recentProjectsMenu(nullptr)
    , _recentProjectsRow(nullptr)
    , _browseButton(nullptr)
    , _preferencesButton(nullptr) {
    setupUI();
}

void WelcomeWidget::setupUI() {
    _layout = new QVBoxLayout(this);
    _layout->setContentsMargins(0, 0, ui::theme::spacing::MARGIN_NORMAL, 0);
    _layout->setSpacing(0);

    _imageLabel = new QLabel();
    _imageLabel->setAlignment(Qt::AlignCenter);
    _imageLabel->setStyleSheet(ui::theme::styles::transparentWidget());

    std::filesystem::path svgPath = Application::getResourcesPath() / "images" / "vault-boy.svg";
    QString svgPathStr = QString::fromStdString(svgPath.string());

    QByteArray svgData = loadThemedSvg(svgPathStr);
    if (!svgData.isEmpty()) {
        QSvgRenderer svgRenderer(svgData);
        renderSvgToLabel(svgRenderer);
    }
    createVersionLabel();

    _layout->addStretch();
    _layout->addWidget(_imageLabel, 0, Qt::AlignCenter);
    if (_versionLabel) {
        _layout->addWidget(_versionLabel, 0, Qt::AlignCenter);
    }
    createActionButtons();
    _layout->addStretch();
}

void WelcomeWidget::createActionButtons() {
    // The welcome screen exposes project creation and the common map actions without requiring a map to be open.
    _newProjectButton = new QPushButton(createIcon(":/icons/actions/new.svg"), "New Project...", this);
    _openProjectButton = new QPushButton(createIcon(":/icons/actions/open.svg"), "Open Project Folder...", this);
    _openLastProjectButton = new QPushButton(createIcon(":/icons/actions/open.svg"), "Open Last Project", this);
    _recentProjectsButton = new QToolButton(this);
    _recentProjectsButton->setText(tr("Recent Projects"));
    _recentProjectsButton->setPopupMode(QToolButton::InstantPopup);
    _recentProjectsButton->setCursor(Qt::PointingHandCursor);
    _recentProjectsButton->setMinimumWidth(150);
    _openLastProjectButton->setCursor(Qt::PointingHandCursor);
    _openLastProjectButton->setMinimumWidth(150);
    _recentProjectsMenu = new QMenu(_recentProjectsButton);
    _recentProjectsButton->setMenu(_recentProjectsMenu);
    _recentProjectsRow = new QWidget(this);
    _newMapButton = new QPushButton(createIcon(":/icons/actions/new.svg"), "New Map", this);
    _browseButton = new QPushButton(createIcon(":/icons/actions/open.svg"), "Browse Maps…", this);
    // The world map needs mounted game data but no open map, so it belongs on this screen too.
    _worldMapButton = new QPushButton(createIcon(":/icons/actions/world-map.svg"), "World Map", this);
    _preferencesButton = new QPushButton(createIcon(":/icons/actions/settings.svg"), "Preferences…", this);
    for (QPushButton* button : { _newProjectButton, _openProjectButton, _newMapButton, _browseButton, _worldMapButton, _preferencesButton }) {
        button->setCursor(Qt::PointingHandCursor);
        button->setMinimumWidth(150);
    }

    connect(_newProjectButton, &QPushButton::clicked, this, &WelcomeWidget::newProjectRequested);
    connect(_openProjectButton, &QPushButton::clicked, this, &WelcomeWidget::openProjectRequested);
    connect(_openLastProjectButton, &QPushButton::clicked, this, [this] {
        if (!_lastProjectRoot.isEmpty()) {
            Q_EMIT recentProjectRequested(_lastProjectRoot);
        }
    });
    connect(_newMapButton, &QPushButton::clicked, this, &WelcomeWidget::newMapRequested);
    connect(_browseButton, &QPushButton::clicked, this, &WelcomeWidget::browseMapsRequested);
    connect(_worldMapButton, &QPushButton::clicked, this, &WelcomeWidget::worldMapRequested);
    connect(_preferencesButton, &QPushButton::clicked, this, &WelcomeWidget::preferencesRequested);

    auto* projectRow = new QHBoxLayout();
    projectRow->addStretch();
    projectRow->addWidget(_newProjectButton);
    projectRow->addSpacing(ui::theme::spacing::NORMAL);
    projectRow->addWidget(_openProjectButton);
    projectRow->addStretch();

    auto* recentLayout = new QHBoxLayout(_recentProjectsRow);
    recentLayout->setContentsMargins(0, 0, 0, 0);
    recentLayout->addStretch();
    recentLayout->addWidget(_openLastProjectButton);
    recentLayout->addSpacing(ui::theme::spacing::NORMAL);
    recentLayout->addWidget(_recentProjectsButton);
    recentLayout->addStretch();
    _recentProjectsRow->setVisible(false);

    auto* actionRow = new QHBoxLayout();
    actionRow->addStretch();
    actionRow->addWidget(_newMapButton);
    actionRow->addSpacing(ui::theme::spacing::NORMAL);
    actionRow->addWidget(_browseButton);
    actionRow->addSpacing(ui::theme::spacing::NORMAL);
    actionRow->addWidget(_worldMapButton);
    actionRow->addSpacing(ui::theme::spacing::NORMAL);
    actionRow->addWidget(_preferencesButton);
    actionRow->addStretch();

    _layout->addSpacing(ui::theme::spacing::LOOSE);
    _layout->addLayout(projectRow);
    _layout->addWidget(_recentProjectsRow);
    _layout->addSpacing(ui::theme::spacing::NORMAL);
    _layout->addLayout(actionRow);
}

void WelcomeWidget::setRecentProjects(const QList<QPair<QString, QString>>& projects) {
    _recentProjectsMenu->clear();
    _lastProjectRoot.clear();

    for (const auto& project : projects) {
        if (_lastProjectRoot.isEmpty()) {
            _lastProjectRoot = project.second;
        }
        QAction* action = _recentProjectsMenu->addAction(project.first);
        action->setToolTip(project.second);
        connect(action, &QAction::triggered, this, [this, root = project.second] {
            Q_EMIT recentProjectRequested(root);
        });
    }

    const bool hasRecentProjects = !projects.isEmpty();
    _recentProjectsRow->setVisible(hasRecentProjects);
    _openLastProjectButton->setEnabled(hasRecentProjects);
    _recentProjectsButton->setEnabled(hasRecentProjects);
    if (hasRecentProjects) {
        _openLastProjectButton->setToolTip(tr("Open %1").arg(projects.front().first));
        _recentProjectsButton->setToolTip(tr("Choose from your recently opened projects"));
    }
}

void WelcomeWidget::renderSvgToLabel(QSvgRenderer& svgRenderer) {
    QSize svgSize = svgRenderer.defaultSize();

    // Source SVG is 210mm x 297mm (portrait); scale to max 400px height, keeping aspect ratio
    int maxHeight = 400;
    QSize renderSize = svgSize.scaled(QSize(maxHeight * svgSize.width() / svgSize.height(), maxHeight), Qt::KeepAspectRatio);

    QPixmap pixmap(renderSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    svgRenderer.render(&painter);

    _imageLabel->setPixmap(pixmap);
    _imageLabel->setScaledContents(false);
    // Remove size constraints so the label can center properly
    _imageLabel->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    _imageLabel->setMinimumSize(0, 0);
}

void WelcomeWidget::createVersionLabel() {
    _versionLabel = new QLabel();
    _versionLabel->setText(QString("Welcome to %1 v%2")
            .arg(geck::version::displayName)
            .arg(geck::version::string));
    _versionLabel->setAlignment(Qt::AlignCenter);

    QFont font("Monaco, Consolas, 'Courier New', monospace");
    font.setBold(true);
    font.setPointSize(ui::constants::fonts::SIZE_TITLE);
    _versionLabel->setFont(font);

    _versionLabel->setStyleSheet(
        "QLabel { "
        "background-color: transparent; "
        "}");
}

} // namespace geck