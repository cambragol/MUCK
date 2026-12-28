#pragma once

#include <QWidget>
#include <QString>

#include <string>
#include <vector>

QT_BEGIN_NAMESPACE
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
QT_END_NAMESPACE

namespace geck {

class ProjectDependenciesEditor final : public QWidget {
    Q_OBJECT

public:
    explicit ProjectDependenciesEditor(QWidget* parent = nullptr);

    void setDependencies(const std::vector<std::string>& dependencies);
    [[nodiscard]] std::vector<std::string> dependencies() const;
    void setProjectInternalName(const QString& internalName);

private:
    void addDependency();
    void updateButtons();
    void showError(const QString& message);

    QListWidget* _list = nullptr;
    QLineEdit* _nameEdit = nullptr;
    QLabel* _errorLabel = nullptr;
    QPushButton* _addButton = nullptr;
    QPushButton* _removeButton = nullptr;
    QString _projectInternalName;
};

} // namespace geck
