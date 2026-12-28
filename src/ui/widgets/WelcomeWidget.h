#pragma once

#include <QWidget>
#include <QLabel>
#include <QVBoxLayout>
#include <QList>
#include <QPair>
#include <QString>

class QSvgRenderer;
class QPushButton;
class QToolButton;
class QMenu;

namespace geck {

/**
 * @brief Welcome screen widget shown when no map is loaded
 *
 * Displays the Vault Boy image in the center of the editing area
 * when no map is currently loaded in the editor.
 */
class WelcomeWidget : public QWidget {
    Q_OBJECT

public:
    explicit WelcomeWidget(QWidget* parent = nullptr);
    ~WelcomeWidget() = default;

signals:
    /// The user asked to create a new map from the welcome screen.
    void newMapRequested();
    /// The user asked to create a new MUCK project from the welcome screen.
    void newProjectRequested();
    /// The user asked to open an existing MUCK project from the welcome screen.
    void openProjectRequested();
    /// The user selected a project from the recent-project list.
    void recentProjectRequested(const QString& workspaceRoot);
    /// The user asked to open the map browser from the welcome screen.
    void browseMapsRequested();
    /// The user asked to open the world map from the welcome screen.
    void worldMapRequested();
    /// The user asked to open the preferences dialog from the welcome screen.
    void preferencesRequested();

private:
    void setupUI();
    void renderSvgToLabel(QSvgRenderer& svgRenderer);
    void createVersionLabel();
    void createActionButtons();

public:
    /// Update the quick-access list shown on the welcome screen. Entries are (display name, workspace root).
    void setRecentProjects(const QList<QPair<QString, QString>>& projects);

private:

    QVBoxLayout* _layout;
    QLabel* _imageLabel;
    QLabel* _versionLabel;
    QPushButton* _newMapButton;
    QPushButton* _newProjectButton;
    QPushButton* _openProjectButton;
    QPushButton* _openLastProjectButton;
    QToolButton* _recentProjectsButton;
    QMenu* _recentProjectsMenu;
    QWidget* _recentProjectsRow;
    QString _lastProjectRoot;
    QPushButton* _browseButton;
    QPushButton* _worldMapButton;
    QPushButton* _preferencesButton;
};

} // namespace geck