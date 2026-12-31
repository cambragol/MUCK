#include "FissionScriptCompiler.h"

#include "project/FissionScriptProject.h"

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QStringList>

#include <filesystem>
#include <system_error>
#include <utility>

namespace geck {
namespace {

QString pathText(const std::filesystem::path& path)
{
    return QString::fromStdString(path.string());
}

void setError(FissionScriptCompileResult& result, const QString& message)
{
    result.error = message.toUtf8().toStdString();
    FissionScriptDiagnostic diagnostic;
    diagnostic.severity = FissionScriptDiagnosticSeverity::Error;
    diagnostic.scriptName = result.scriptName;
    diagnostic.message = result.error;
    result.diagnostics.push_back(std::move(diagnostic));
}

bool safeRegularFile(const project::Project& project, const std::filesystem::path& path,
    bool allowMissing, QString* error)
{
    if (!project.workspace().isSafeContentPath(path)) {
        *error = QObject::tr("The script path is not safely contained inside the project workspace.");
        return false;
    }

    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory
        || (!ec && status.type() == std::filesystem::file_type::not_found)) {
        if (allowMissing) {
            return true;
        }
        *error = QObject::tr("The script source file does not exist.");
        return false;
    }
    if (ec || status.type() != std::filesystem::file_type::regular) {
        *error = QObject::tr("The script path must be a regular file, not a directory or symbolic link.");
        return false;
    }
    return true;
}

std::vector<FissionScriptDiagnostic> parseDiagnostics(const std::string& output, const std::string& scriptName)
{
    std::vector<FissionScriptDiagnostic> diagnostics;
    const QString text = QString::fromUtf8(output.data(), static_cast<qsizetype>(output.size()));
    static const QRegularExpression locationPattern(
        QStringLiteral("^\\[(Error|Warning|Message)\\]\\s+(?:<Semantic>\\s+)?<(.+?)>:(-?\\d+)(?::(\\d+))?:\\s*(.*)$"));
    static const QRegularExpression simpleWarningPattern(QStringLiteral("^Warning:\\s*(.*)$"));

    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString lineText : lines) {
        lineText.remove(QLatin1Char('\r'));
        const auto match = locationPattern.match(lineText);
        FissionScriptDiagnostic diagnostic;
        diagnostic.scriptName = scriptName;
        if (match.hasMatch()) {
            const QString severity = match.captured(1);
            diagnostic.severity = severity == QStringLiteral("Error")
                ? FissionScriptDiagnosticSeverity::Error
                : severity == QStringLiteral("Warning")
                    ? FissionScriptDiagnosticSeverity::Warning
                    : FissionScriptDiagnosticSeverity::Message;
            diagnostic.file = match.captured(2).toUtf8().toStdString();
            diagnostic.line = match.captured(3).toInt();
            if (!match.captured(4).isEmpty()) {
                diagnostic.column = match.captured(4).toInt();
            }
            diagnostic.message = match.captured(5).toUtf8().toStdString();
            diagnostics.push_back(std::move(diagnostic));
            continue;
        }

        const auto warningMatch = simpleWarningPattern.match(lineText);
        if (warningMatch.hasMatch()) {
            diagnostic.severity = FissionScriptDiagnosticSeverity::Warning;
            diagnostic.message = warningMatch.captured(1).toUtf8().toStdString();
            diagnostics.push_back(std::move(diagnostic));
        }
    }
    return diagnostics;
}

} // namespace

FissionScriptCompileResult FissionScriptCompiler::compile(
    const project::Project& project,
    const std::string& scriptName)
{
    FissionScriptCompileResult result;
    result.scriptName = scriptName;
    if (!project.isFissionMod()) {
        setError(result, QObject::tr("The bundled SSL compiler is only available for FISSION mod projects."));
        return result;
    }

    const auto sourceRelative = project::fissionScriptSourceRelativePath(scriptName);
    const auto programRelative = project::fissionScriptProgramRelativePath(scriptName);
    if (!sourceRelative || !programRelative) {
        setError(result, QObject::tr("The script name is not valid."));
        return result;
    }

    const auto sourcePath = project.workspace().resolveContentPath(*sourceRelative);
    const auto programPath = project.workspace().resolveContentPath(*programRelative);
    if (!sourcePath || !programPath) {
        setError(result, QObject::tr("Could not resolve the script paths inside the project workspace."));
        return result;
    }

    QString pathError;
    if (!safeRegularFile(project, *sourcePath, false, &pathError)) {
        setError(result, pathError);
        return result;
    }
    if (!safeRegularFile(project, *programPath, true, &pathError)) {
        setError(result, pathError);
        return result;
    }

    const std::filesystem::path scriptsDirectory = sourcePath->parent_path();
    std::error_code ec;
    std::filesystem::create_directories(scriptsDirectory, ec);
    if (ec) {
        setError(result, QObject::tr("Could not create the scripts directory: %1")
            .arg(QString::fromStdString(ec.message())));
        return result;
    }

    QString compilerPath = QCoreApplication::applicationDirPath()
        + QLatin1Char('/') + QStringLiteral("sslc");
#ifdef Q_OS_WIN
    compilerPath += QStringLiteral(".exe");
#endif
    if (!QFile::exists(compilerPath)) {
        setError(result, QObject::tr("The bundled SSL compiler was not found beside MUCK: %1").arg(compilerPath));
        return result;
    }

    QTemporaryFile temporaryOutput(pathText(scriptsDirectory / ".muck-sslc-XXXXXX"));
    temporaryOutput.setAutoRemove(true);
    if (!temporaryOutput.open()) {
        setError(result, QObject::tr("Could not create a temporary compiler output file: %1")
            .arg(temporaryOutput.errorString()));
        return result;
    }
    const QString temporaryOutputPath = temporaryOutput.fileName();
    temporaryOutput.close();

    QProcess process;
    process.setProgram(compilerPath);
    process.setWorkingDirectory(pathText(scriptsDirectory));
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.setArguments({
        QStringLiteral("-q"),
        QStringLiteral("-l"),
        QStringLiteral("-I") + pathText(scriptsDirectory),
        pathText(*sourcePath),
        QStringLiteral("-o"),
        temporaryOutputPath
    });
    process.start();
    if (!process.waitForStarted(10000)) {
        setError(result, QObject::tr("Could not start the bundled SSL compiler: %1").arg(process.errorString()));
        return result;
    }
    if (!process.waitForFinished(120000)) {
        process.kill();
        process.waitForFinished();
        setError(result, QObject::tr("SSL compilation timed out after two minutes."));
        return result;
    }

    result.exitCode = process.exitCode();
    const QByteArray standardOutput = process.readAllStandardOutput();
    const QByteArray standardError = process.readAllStandardError();
    result.output = QString::fromUtf8(standardOutput + standardError).toUtf8().toStdString();
    result.diagnostics = parseDiagnostics(result.output, scriptName);
    if (process.exitStatus() != QProcess::NormalExit || result.exitCode != 0) {
        if (result.output.empty()) {
            setError(result, QObject::tr("The SSL compiler failed without producing diagnostics."));
        }
        return result;
    }

    QFile compiledOutput(temporaryOutputPath);
    if (!compiledOutput.open(QIODevice::ReadOnly)) {
        setError(result, QObject::tr("The compiler reported success but did not produce an output file."));
        return result;
    }
    const QByteArray bytecode = compiledOutput.readAll();
    if (compiledOutput.error() != QFileDevice::NoError || bytecode.isEmpty()) {
        setError(result, QObject::tr("The compiler output could not be read or was empty."));
        return result;
    }
    compiledOutput.close();

    QSaveFile destination(pathText(*programPath));
    if (!destination.open(QIODevice::WriteOnly)) {
        setError(result, QObject::tr("Could not replace the compiled script: %1").arg(destination.errorString()));
        return result;
    }
    if (destination.write(bytecode) != bytecode.size()) {
        destination.cancelWriting();
        setError(result, QObject::tr("Could not write the compiled script: %1").arg(destination.errorString()));
        return result;
    }
    if (!destination.commit()) {
        setError(result, QObject::tr("Could not finish writing the compiled script: %1").arg(destination.errorString()));
        return result;
    }

    result.success = true;
    return result;
}

} // namespace geck
