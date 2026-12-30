#include "ProjectDependenciesEditor.h"

#include <QAbstractItemView>
#include <QByteArray>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

#include "project/ProjectDescriptor.h"

namespace geck {
namespace {

bool equalsIgnoreCase(const QString& left, const QString& right)
{
    return left.compare(right, Qt::CaseInsensitive) == 0;
}

} // namespace

ProjectDependenciesEditor::ProjectDependenciesEditor(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    _list = new QListWidget(this);
    _list->setSelectionMode(QAbstractItemView::SingleSelection);
    _list->setMaximumHeight(104);
    _list->setMinimumHeight(58);
    _list->setObjectName(QStringLiteral("projectDependenciesList"));
    layout->addWidget(_list);

    auto* editRow = new QHBoxLayout();
    _nameEdit = new QLineEdit(this);
    _nameEdit->setPlaceholderText(tr("Mod internal name"));
    _nameEdit->setMaxLength(static_cast<int>(project::kMaximumFissionDependencyNameLength));
    _nameEdit->setObjectName(QStringLiteral("projectDependencyName"));
    _addButton = new QPushButton(tr("Add"), this);
    _addButton->setObjectName(QStringLiteral("addProjectDependency"));
    editRow->addWidget(_nameEdit, 1);
    editRow->addWidget(_addButton);
    layout->addLayout(editRow);

    _removeButton = new QPushButton(tr("Remove Selected"), this);
    _removeButton->setObjectName(QStringLiteral("removeProjectDependency"));
    _removeButton->setEnabled(false);
    layout->addWidget(_removeButton, 0, Qt::AlignLeft);

    _errorLabel = new QLabel(this);
    _errorLabel->setWordWrap(true);
    _errorLabel->setStyleSheet(QStringLiteral("color: #b3261e;"));
    _errorLabel->hide();
    layout->addWidget(_errorLabel);

    connect(_addButton, &QPushButton::clicked, this, &ProjectDependenciesEditor::addDependency);
    connect(_nameEdit, &QLineEdit::returnPressed, this, &ProjectDependenciesEditor::addDependency);
    connect(_removeButton, &QPushButton::clicked, this, [this] {
        delete _list->takeItem(_list->currentRow());
        showError({});
        updateButtons();
    });
    connect(_list, &QListWidget::currentRowChanged, this, [this] { updateButtons(); });
    connect(_nameEdit, &QLineEdit::textChanged, this, [this] { showError({}); });
}

void ProjectDependenciesEditor::setDependencies(const std::vector<std::string>& dependencies)
{
    _list->clear();
    for (const std::string& dependency : dependencies) {
        _list->addItem(QString::fromStdString(dependency));
    }
    showError({});
    updateButtons();
}

std::vector<std::string> ProjectDependenciesEditor::dependencies() const
{
    std::vector<std::string> result;
    result.reserve(static_cast<std::size_t>(_list->count()));
    for (int row = 0; row < _list->count(); ++row) {
        result.push_back(_list->item(row)->text().toStdString());
    }
    return result;
}

void ProjectDependenciesEditor::setProjectInternalName(const QString& internalName)
{
    _projectInternalName = internalName;
}

void ProjectDependenciesEditor::addDependency()
{
    const QString name = _nameEdit->text().trimmed();
    const QByteArray utf8 = name.toUtf8();
    if (!project::isValidFissionModName(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())))) {
        showError(tr("Use 1-63 ASCII letters, digits or underscores."));
        return;
    }
    if (_list->count() >= static_cast<int>(project::kMaximumFissionDependencies)) {
        showError(tr("FISSION supports at most 16 dependencies."));
        return;
    }
    if (!_projectInternalName.isEmpty() && equalsIgnoreCase(name, _projectInternalName)) {
        showError(tr("A project cannot depend on itself."));
        return;
    }
    for (int row = 0; row < _list->count(); ++row) {
        if (equalsIgnoreCase(name, _list->item(row)->text())) {
            showError(tr("That dependency has already been added."));
            return;
        }
    }

    _list->addItem(name);
    _list->setCurrentRow(_list->count() - 1);
    _nameEdit->clear();
    showError({});
    updateButtons();
}

void ProjectDependenciesEditor::updateButtons()
{
    _removeButton->setEnabled(_list->currentRow() >= 0);
    _addButton->setEnabled(_list->count() < static_cast<int>(project::kMaximumFissionDependencies));
}

void ProjectDependenciesEditor::showError(const QString& message)
{
    _errorLabel->setText(message);
    _errorLabel->setVisible(!message.isEmpty());
}

} // namespace geck
