#include "FissionScriptSourceEditorDialog.h"

#include "ui/FissionScriptCompiler.h"

#include "project/FissionScriptProject.h"

#include <QByteArray>
#include <QColor>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPalette>
#include <QResizeEvent>
#include <QSyntaxHighlighter>
#include <QStringList>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextEdit>
#include <QTextFormat>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QTextDocument>
#include <QVBoxLayout>

#include <filesystem>
#include <system_error>
#include <algorithm>
#include <utility>

#include "ui/FissionScriptDiagnosticsDialog.h"

namespace geck {
namespace {

QString fromUtf8(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

QString pathText(const std::filesystem::path& path)
{
    const auto value = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(value.data()), static_cast<qsizetype>(value.size()));
}

QTextCharFormat syntaxFormat(const QColor& color, bool bold = false, bool italic = false)
{
    QTextCharFormat format;
    format.setForeground(color);
    if (bold) format.setFontWeight(QFont::Bold);
    if (italic) format.setFontItalic(true);
    return format;
}

bool isIdentifierStart(QChar character)
{
    return character.isLetter() || character == QLatin1Char('_');
}

bool isIdentifierPart(QChar character)
{
    return character.isLetterOrNumber() || character == QLatin1Char('_');
}

class SslSyntaxHighlighter final : public QSyntaxHighlighter {
public:
    SslSyntaxHighlighter(QTextDocument* document, const QPalette& palette)
        : QSyntaxHighlighter(document)
    {
        setObjectName(QStringLiteral("fissionSslSyntaxHighlighter"));
        const bool dark = qGray(palette.color(QPalette::Base).rgb()) < 128;
        _keyword = syntaxFormat(dark ? QColor(145, 185, 255) : QColor(45, 85, 175), true);
        _type = syntaxFormat(dark ? QColor(105, 205, 205) : QColor(0, 115, 135), true);
        _string = syntaxFormat(dark ? QColor(230, 180, 125) : QColor(150, 75, 20));
        _number = syntaxFormat(dark ? QColor(195, 165, 235) : QColor(115, 75, 155));
        _comment = syntaxFormat(dark ? QColor(135, 185, 140) : QColor(75, 125, 80), false, true);
        _preprocessor = syntaxFormat(dark ? QColor(220, 155, 220) : QColor(145, 75, 145), true);
        _function = syntaxFormat(dark ? QColor(145, 195, 225) : QColor(45, 100, 145));
        _constant = syntaxFormat(dark ? QColor(235, 145, 175) : QColor(145, 65, 95), true);
    }

protected:
    void highlightBlock(const QString& text) override
    {
        setCurrentBlockState(0);
        int first = 0;
        while (first < text.size() && text.at(first).isSpace()) ++first;
        if (first < text.size() && text.at(first) == QLatin1Char('#')) {
            setFormat(first, text.size() - first, _preprocessor);
            return;
        }

        static const QStringList keywords = {
            QStringLiteral("procedure"), QStringLiteral("begin"), QStringLiteral("end"),
            QStringLiteral("if"), QStringLiteral("then"), QStringLiteral("else"),
            QStringLiteral("endif"), QStringLiteral("while"), QStringLiteral("do"),
            QStringLiteral("endwhile"), QStringLiteral("for"), QStringLiteral("to"),
            QStringLiteral("step"), QStringLiteral("switch"), QStringLiteral("case"),
            QStringLiteral("default"), QStringLiteral("break"), QStringLiteral("continue"),
            QStringLiteral("return"), QStringLiteral("exit"), QStringLiteral("repeat"),
            QStringLiteral("until"), QStringLiteral("and"), QStringLiteral("or"),
            QStringLiteral("not"), QStringLiteral("call"), QStringLiteral("import"),
            QStringLiteral("export"), QStringLiteral("variables")
        };
        static const QStringList types = {
            QStringLiteral("int"), QStringLiteral("string"), QStringLiteral("float")
        };
        static const QStringList constants = {
            QStringLiteral("true"), QStringLiteral("false"), QStringLiteral("null"),
            QStringLiteral("NULL")
        };

        int index = 0;
        bool inBlockComment = previousBlockState() == 1;
        while (index < text.size()) {
            if (inBlockComment) {
                const int close = text.indexOf(QStringLiteral("*/"), index);
                if (close < 0) {
                    setFormat(index, text.size() - index, _comment);
                    setCurrentBlockState(1);
                    return;
                }
                setFormat(index, close + 2 - index, _comment);
                index = close + 2;
                inBlockComment = false;
                continue;
            }

            if (text.mid(index, 2) == QStringLiteral("//")) {
                setFormat(index, text.size() - index, _comment);
                break;
            }
            if (text.mid(index, 2) == QStringLiteral("/*")) {
                const int close = text.indexOf(QStringLiteral("*/"), index + 2);
                if (close < 0) {
                    setFormat(index, text.size() - index, _comment);
                    setCurrentBlockState(1);
                    return;
                }
                setFormat(index, close + 2 - index, _comment);
                index = close + 2;
                continue;
            }

            const QChar character = text.at(index);
            if (character == QLatin1Char('"') || character == QLatin1Char('\'')) {
                const QChar quote = character;
                const int start = index++;
                bool escaped = false;
                while (index < text.size()) {
                    const QChar current = text.at(index++);
                    if (escaped) {
                        escaped = false;
                    } else if (current == QLatin1Char('\\')) {
                        escaped = true;
                    } else if (current == quote) {
                        break;
                    }
                }
                setFormat(start, index - start, _string);
                continue;
            }

            if (isIdentifierStart(character)) {
                const int start = index++;
                while (index < text.size() && isIdentifierPart(text.at(index))) ++index;
                const QString word = text.mid(start, index - start);
                if (keywords.contains(word, Qt::CaseInsensitive)) {
                    setFormat(start, index - start, _keyword);
                } else if (types.contains(word, Qt::CaseInsensitive)) {
                    setFormat(start, index - start, _type);
                } else if (constants.contains(word, Qt::CaseInsensitive)) {
                    setFormat(start, index - start, _constant);
                } else {
                    int next = index;
                    while (next < text.size() && text.at(next).isSpace()) ++next;
                    if (next < text.size() && text.at(next) == QLatin1Char('(')) {
                        setFormat(start, index - start, _function);
                    }
                }
                continue;
            }

            if (character.isDigit()) {
                const int start = index++;
                if (character == QLatin1Char('0') && index < text.size()
                    && (text.at(index) == QLatin1Char('x') || text.at(index) == QLatin1Char('X'))) {
                    ++index;
                    while (index < text.size() && text.at(index).isDigit()) ++index;
                    while (index < text.size() && text.at(index).toLower() >= QLatin1Char('a')
                        && text.at(index).toLower() <= QLatin1Char('f')) ++index;
                } else {
                    while (index < text.size() && text.at(index).isDigit()) ++index;
                    if (index + 1 < text.size() && text.at(index) == QLatin1Char('.') && text.at(index + 1).isDigit()) {
                        ++index;
                        while (index < text.size() && text.at(index).isDigit()) ++index;
                    }
                }
                setFormat(start, index - start, _number);
                continue;
            }
            ++index;
        }
    }

private:
    QTextCharFormat _keyword;
    QTextCharFormat _type;
    QTextCharFormat _string;
    QTextCharFormat _number;
    QTextCharFormat _comment;
    QTextCharFormat _preprocessor;
    QTextCharFormat _function;
    QTextCharFormat _constant;
};

class SslCodeEditor;

class LineNumberArea final : public QWidget {
public:
    explicit LineNumberArea(SslCodeEditor* editor);
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent* event) override;
private:
    SslCodeEditor* _editor;
};

class SslCodeEditor final : public QPlainTextEdit {
public:
    explicit SslCodeEditor(QWidget* parent = nullptr)
        : QPlainTextEdit(parent)
    {
        _lineNumberArea = new LineNumberArea(this);
        _lineNumberArea->setObjectName(QStringLiteral("fissionScriptLineNumberArea"));
        new SslSyntaxHighlighter(document(), palette());

        connect(this, &QPlainTextEdit::blockCountChanged, this,
            [this](int) { updateLineNumberAreaWidth(); });
        connect(this, &QPlainTextEdit::updateRequest, this,
            [this](const QRect& rect, int dy) { updateLineNumberArea(rect, dy); });
        connect(this, &QPlainTextEdit::cursorPositionChanged, this,
            [this] { highlightCurrentLine(); });
        updateLineNumberAreaWidth();
        highlightCurrentLine();
    }

    int lineNumberAreaWidth() const
    {
        const int digits = QString::number(qMax(1, blockCount())).size();
        return 10 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
    }

    void paintLineNumberArea(QPaintEvent* event)
    {
        QPainter painter(_lineNumberArea);
        painter.fillRect(event->rect(), palette().alternateBase());
        QTextBlock block = firstVisibleBlock();
        int blockNumber = block.blockNumber();
        int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
        int bottom = top + qRound(blockBoundingRect(block).height());
        while (block.isValid() && top <= event->rect().bottom()) {
            if (block.isVisible() && bottom >= event->rect().top()) {
                painter.setPen(palette().color(QPalette::PlaceholderText));
                painter.drawText(0, top, _lineNumberArea->width() - 5, fontMetrics().height(),
                    Qt::AlignRight, QString::number(blockNumber + 1));
            }
            block = block.next();
            top = bottom;
            bottom = top + qRound(blockBoundingRect(block).height());
            ++blockNumber;
        }
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QPlainTextEdit::resizeEvent(event);
        const QRect rect = contentsRect();
        _lineNumberArea->setGeometry(QRect(rect.left(), rect.top(), lineNumberAreaWidth(), rect.height()));
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Tab && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
            QTextCursor cursor = textCursor();
            cursor.insertText(QStringLiteral("    "));
            setTextCursor(cursor);
            return;
        }
        if (event->key() == Qt::Key_Backtab) {
            QTextCursor cursor = textCursor();
            const int position = cursor.positionInBlock();
            const QString line = cursor.block().text();
            int spaces = 0;
            while (spaces < 4 && spaces < line.size() && line.at(spaces) == QLatin1Char(' ')) ++spaces;
            if (spaces > 0 && position >= spaces) {
                cursor.movePosition(QTextCursor::StartOfBlock);
                cursor.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, spaces);
                cursor.removeSelectedText();
                setTextCursor(cursor);
            }
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            const QString line = textCursor().block().text();
            int indentLength = 0;
            while (indentLength < line.size()
                && (line.at(indentLength) == QLatin1Char(' ') || line.at(indentLength) == QLatin1Char('\t'))) {
                ++indentLength;
            }
            QString indentation = line.left(indentLength);
            const QString trimmed = line.trimmed();
            if (trimmed.endsWith(QStringLiteral("begin"), Qt::CaseInsensitive)
                || trimmed.endsWith(QStringLiteral("then"), Qt::CaseInsensitive)
                || trimmed.endsWith(QStringLiteral("do"), Qt::CaseInsensitive)) {
                indentation += QStringLiteral("    ");
            }
            QTextCursor cursor = textCursor();
            cursor.insertText(QStringLiteral("\n") + indentation);
            setTextCursor(cursor);
            return;
        }
        QPlainTextEdit::keyPressEvent(event);
    }

private:
    void updateLineNumberAreaWidth()
    {
        setViewportMargins(lineNumberAreaWidth(), 0, 0, 0);
    }

    void updateLineNumberArea(const QRect& rect, int dy)
    {
        if (dy != 0) {
            _lineNumberArea->scroll(0, dy);
        } else {
            _lineNumberArea->update(0, rect.y(), _lineNumberArea->width(), rect.height());
        }
        // The gutter width changes only when the document's block count changes.
        // Resetting viewport margins from updateRequest can trigger another full-viewport
        // updateRequest and keep the event queue busy indefinitely on some Qt platforms.
    }

    void highlightCurrentLine()
    {
        QList<QTextEdit::ExtraSelection> selections;
        if (!isReadOnly()) {
            QTextEdit::ExtraSelection selection;
            selection.format.setBackground(palette().alternateBase());
            selection.format.setProperty(QTextFormat::FullWidthSelection, true);
            selection.cursor = textCursor();
            selection.cursor.clearSelection();
            selections.append(selection);
        }
        setExtraSelections(selections);
    }

    LineNumberArea* _lineNumberArea = nullptr;
};

LineNumberArea::LineNumberArea(SslCodeEditor* editor)
    : QWidget(editor)
    , _editor(editor)
{
}

QSize LineNumberArea::sizeHint() const
{
    return QSize(_editor->lineNumberAreaWidth(), 0);
}

void LineNumberArea::paintEvent(QPaintEvent* event)
{
    _editor->paintLineNumberArea(event);
}

} // namespace

FissionScriptSourceEditorDialog::FissionScriptSourceEditorDialog(
    const project::Project& project,
    std::string scriptName,
    QWidget* parent,
    std::optional<std::string> initialSourceContents)
    : QDialog(parent)
    , _project(project)
    , _scriptName(std::move(scriptName))
    , _initialSourceContents(std::move(initialSourceContents))
{
    setWindowTitle(tr("Edit %1.ssl").arg(fromUtf8(_scriptName)));
    setModal(true);
    resize(900, 680);

    const auto relativePath = project::fissionScriptSourceRelativePath(_scriptName);
    if (relativePath) {
        const auto resolved = _project.workspace().resolveContentPath(*relativePath);
        if (resolved) {
            _sourcePath = *resolved;
        }
    }

    auto* layout = new QVBoxLayout(this);
    auto* note = new QLabel(
        tr("Edit the project's SSL source here. Save writes the .ssl file. Use Compile to build its .int program."),
        this);
    note->setWordWrap(true);
    layout->addWidget(note);

    _statusLabel = new QLabel(this);
    _statusLabel->setObjectName(QStringLiteral("fissionScriptSourcePathLabel"));
    _statusLabel->setText(_sourcePath.empty() ? tr("Invalid script source path") : pathText(_sourcePath));
    _statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(_statusLabel);

    _editor = new SslCodeEditor(this);
    _editor->setObjectName(QStringLiteral("fissionScriptSourceTextEdit"));
    _editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    _editor->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    _editor->setTabStopDistance(_editor->fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4.0);
    layout->addWidget(_editor, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    auto* saveButton = buttons->button(QDialogButtonBox::Save);
    if (saveButton != nullptr) {
        saveButton->setObjectName(QStringLiteral("saveFissionScriptSourceButton"));
        saveButton->setDefault(true);
    }
    auto* compileButton = new QPushButton(tr("Compile"), this);
    compileButton->setObjectName(QStringLiteral("compileFissionScriptSourceButton"));
    buttons->addButton(compileButton, QDialogButtonBox::ActionRole);

    connect(buttons, &QDialogButtonBox::accepted, this, &FissionScriptSourceEditorDialog::saveSource);
    connect(buttons, &QDialogButtonBox::rejected, this, &FissionScriptSourceEditorDialog::reject);
    connect(compileButton, &QPushButton::clicked, this, &FissionScriptSourceEditorDialog::compileSource);
    connect(_editor, &QPlainTextEdit::textChanged, this, &FissionScriptSourceEditorDialog::updateModifiedState);
    layout->addWidget(buttons);

    _loadSucceeded = loadSource();
    if (!_loadSucceeded) {
        if (saveButton != nullptr) {
            saveButton->setEnabled(false);
        }
        compileButton->setEnabled(false);
    }
}

bool FissionScriptSourceEditorDialog::isSafeSourcePath(std::string* error) const
{
    if (_sourcePath.empty() || !_project.workspace().isSafeContentPath(_sourcePath)) {
        if (error != nullptr) {
            *error = "The script source path is not a safe path inside this project workspace.";
        }
        return false;
    }

    std::error_code ec;
    const std::filesystem::file_status status = std::filesystem::symlink_status(_sourcePath, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        return true;
    }
    if (ec) {
        if (error != nullptr) {
            *error = "Could not inspect the script source path: " + ec.message();
        }
        return false;
    }
    if (status.type() == std::filesystem::file_type::not_found) {
        return true;
    }
    if (status.type() != std::filesystem::file_type::regular) {
        if (error != nullptr) {
            *error = "The script source path already exists but is not a regular file.";
        }
        return false;
    }
    return true;
}

bool FissionScriptSourceEditorDialog::loadSource()
{
    std::string error;
    if (!isSafeSourcePath(&error)) {
        QMessageBox::warning(this, tr("Cannot Open Script Source"), fromUtf8(error));
        return false;
    }

    std::error_code ec;
    const auto status = std::filesystem::symlink_status(_sourcePath, ec);
    if (ec == std::errc::no_such_file_or_directory
        || (!ec && status.type() == std::filesystem::file_type::not_found)) {
        if (_initialSourceContents) {
            _editor->setPlainText(QString::fromUtf8(
                _initialSourceContents->data(), static_cast<qsizetype>(_initialSourceContents->size())));
            _editor->document()->setModified(false);
            _statusLabel->setText(tr("Loaded from mounted resources. Saving creates a project-owned copy.  %1")
                .arg(pathText(_sourcePath)));
        } else {
            _editor->setPlainText(QStringLiteral("// %1.ssl\n// Add FISSION script procedures here.\n\n")
                .arg(fromUtf8(_scriptName)));
            _editor->document()->setModified(false);
            _statusLabel->setText(tr("New source file - it will be created when you save.  %1").arg(pathText(_sourcePath)));
        }
        return true;
    }
    if (ec) {
        QMessageBox::warning(this, tr("Cannot Open Script Source"),
            tr("Could not inspect the source file:\n%1").arg(QString::fromStdString(ec.message())));
        return false;
    }

    QFile input(pathText(_sourcePath));
    if (!input.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Cannot Open Script Source"),
            tr("Could not read the source file:\n%1\n\n%2")
                .arg(pathText(_sourcePath), input.errorString()));
        return false;
    }

    const QByteArray contents = input.readAll();
    if (input.error() != QFileDevice::NoError) {
        QMessageBox::warning(this, tr("Cannot Read Script Source"),
            tr("Reading the source file failed:\n%1\n\n%2")
                .arg(pathText(_sourcePath), input.errorString()));
        return false;
    }
    _editor->setPlainText(QString::fromUtf8(contents.constData(), contents.size()));
    _editor->document()->setModified(false);
    _statusLabel->setText(pathText(_sourcePath));
    return true;
}


void FissionScriptSourceEditorDialog::reject()
{
    if (_editor != nullptr && _editor->document()->isModified()) {
        const auto choice = QMessageBox::question(this, tr("Discard Script Changes?"),
            tr("The script source has unsaved changes. Discard them?"),
            QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
        if (choice != QMessageBox::Discard) {
            return;
        }
    }
    QDialog::reject();
}

void FissionScriptSourceEditorDialog::updateModifiedState()
{
    if (_editor == nullptr || _statusLabel == nullptr) {
        return;
    }
    const QString path = pathText(_sourcePath);
    _statusLabel->setText(_editor->document()->isModified()
        ? tr("Modified - not saved  %1").arg(path)
        : path);
}

bool FissionScriptSourceEditorDialog::saveSourceFile(QString* errorMessage)
{
    if (!_loadSucceeded) {
        if (errorMessage != nullptr) *errorMessage = tr("The source file could not be loaded safely.");
        return false;
    }

    std::string error;
    if (!isSafeSourcePath(&error)) {
        if (errorMessage != nullptr) *errorMessage = fromUtf8(error);
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(_sourcePath.parent_path(), ec);
    if (ec) {
        if (errorMessage != nullptr) {
            *errorMessage = tr("Could not create the scripts directory:\n%1\n\n%2")
                .arg(pathText(_sourcePath.parent_path()), QString::fromStdString(ec.message()));
        }
        return false;
    }

    QSaveFile output(pathText(_sourcePath));
    if (!output.open(QIODevice::WriteOnly)) {
        if (errorMessage != nullptr) {
            *errorMessage = tr("Could not write the source file:\n%1\n\n%2")
                .arg(pathText(_sourcePath), output.errorString());
        }
        return false;
    }

    const QByteArray contents = _editor->toPlainText().toUtf8();
    if (output.write(contents) != contents.size()) {
        output.cancelWriting();
        if (errorMessage != nullptr) {
            *errorMessage = tr("Writing the source file failed:\n%1\n\n%2")
                .arg(pathText(_sourcePath), output.errorString());
        }
        return false;
    }
    if (!output.commit()) {
        if (errorMessage != nullptr) {
            *errorMessage = tr("Could not finish saving the source file:\n%1\n\n%2")
                .arg(pathText(_sourcePath), output.errorString());
        }
        return false;
    }

    _editor->document()->setModified(false);
    _statusLabel->setText(pathText(_sourcePath));
    return true;
}

void FissionScriptSourceEditorDialog::saveSource()
{
    QString error;
    if (!saveSourceFile(&error)) {
        QMessageBox::warning(this, tr("Cannot Save Script Source"), error);
        return;
    }
    accept();
}

void FissionScriptSourceEditorDialog::compileSource()
{
    QString saveError;
    if (!saveSourceFile(&saveError)) {
        QMessageBox::warning(this, tr("Cannot Compile Script"), saveError);
        return;
    }

    const auto result = FissionScriptCompiler::compile(_project, _scriptName);
    QString compilerOutput = QString::fromUtf8(
        result.output.data(), static_cast<qsizetype>(result.output.size()));
    if (!result.error.empty()) {
        if (!compilerOutput.isEmpty()) compilerOutput += QStringLiteral("\n");
        compilerOutput += QString::fromUtf8(
            result.error.data(), static_cast<qsizetype>(result.error.size()));
    }

    if (result.success) {
        Q_EMIT compiledOutputChanged();
        const auto relative = project::fissionScriptProgramRelativePath(_scriptName);
        const auto path = relative ? _project.workspace().resolveContentPath(*relative) : std::nullopt;
        _statusLabel->setText(path ? tr("Compiled successfully  %1").arg(pathText(*path))
                                   : tr("Compiled successfully."));
    } else {
        _statusLabel->setText(tr("Compilation failed."));
    }

    const QString summary = result.success
        ? tr("Script '%1' compiled successfully.").arg(QString::fromStdString(_scriptName))
        : tr("Script '%1' failed to compile.").arg(QString::fromStdString(_scriptName));
    FissionScriptDiagnosticsDialog dialog(summary, result.diagnostics, compilerOutput, this);
    dialog.exec();
}

} // namespace geck
