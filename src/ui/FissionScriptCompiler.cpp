#include "FissionScriptCompiler.h"

#include "project/FissionScriptProject.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QStringList>

#include <filesystem>
#include <algorithm>
#include <cctype>
#include <unordered_set>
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


FissionScriptPreprocessResult FissionScriptCompiler::preprocessForDependencyAnalysis(
    const std::filesystem::path& sourceFile,
    const std::vector<std::filesystem::path>& includeRoots,
    const std::vector<std::string>& resourceSymbols)
{
    FissionScriptPreprocessResult result;
    std::error_code ec;
    const auto canonicalSource = std::filesystem::canonical(sourceFile, ec);
    if (ec || !std::filesystem::is_regular_file(canonicalSource, ec) || ec) {
        result.error = "The external SSL source is missing or is not a regular file.";
        return result;
    }
    const std::string sourcePathText = canonicalSource.generic_string();
    if (sourcePathText.find('\n') != std::string::npos || sourcePathText.find('\r') != std::string::npos) {
        result.error = "The SSL source path contains a line break and cannot be represented safely in a preprocessor include.";
        return result;
    }
    constexpr std::size_t maximumProbeSymbols = 16384;
    if (resourceSymbols.size() > maximumProbeSymbols) {
        result.error = "The SSL source contains too many candidate resource symbols for one analysis pass.";
        return result;
    }

    QString compilerPath = QCoreApplication::applicationDirPath()
        + QLatin1Char('/') + QStringLiteral("sslc");
#ifdef Q_OS_WIN
    compilerPath += QStringLiteral(".exe");
#endif
    if (!QFile::exists(compilerPath)) {
        result.error = QObject::tr("The bundled SSL compiler was not found beside MUCK: %1")
            .arg(compilerPath).toUtf8().toStdString();
        return result;
    }

    QTemporaryDir temporaryDirectory;
    if (!temporaryDirectory.isValid()) {
        result.error = QObject::tr("Could not create a temporary directory for SSL analysis: %1")
            .arg(temporaryDirectory.errorString()).toUtf8().toStdString();
        return result;
    }

    const auto includePathText = [](const std::filesystem::path& path) {
        QString value = QDir::fromNativeSeparators(pathText(path));
        value.replace(QLatin1Char('\\'), QLatin1Char('/'));
        value.replace(QLatin1Char('"'), QStringLiteral("\\\""));
        return value;
    };

    QString wrapperText = QStringLiteral("#include \"%1\"\n")
        .arg(includePathText(canonicalSource));
    for (std::size_t index = 0; index < resourceSymbols.size(); ++index) {
        const std::string& symbol = resourceSymbols[index];
        if (symbol.empty()
            || !((symbol.front() >= 'A' && symbol.front() <= 'Z')
                || (symbol.front() >= 'a' && symbol.front() <= 'z') || symbol.front() == '_')
            || !std::all_of(symbol.begin() + 1, symbol.end(), [](unsigned char c) {
                return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                    || (c >= '0' && c <= '9') || c == '_';
            })) {
            continue;
        }
        wrapperText += QStringLiteral("#ifdef %1\n__MUCK_DEPENDENCY_VALUE_%2__ %1\n#endif\n")
            .arg(QString::fromStdString(symbol))
            .arg(static_cast<qulonglong>(index));
    }

    const QString wrapperPath = QDir(temporaryDirectory.path()).filePath(QStringLiteral("dependency_scan.ssl"));
    QFile wrapperFile(wrapperPath);
    if (!wrapperFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        result.error = QObject::tr("Could not create the temporary SSL analysis wrapper: %1")
            .arg(wrapperFile.errorString()).toUtf8().toStdString();
        return result;
    }
    const QByteArray wrapperBytes = wrapperText.toUtf8();
    if (wrapperFile.write(wrapperBytes) != wrapperBytes.size()) {
        result.error = QObject::tr("Could not write the temporary SSL analysis wrapper: %1")
            .arg(wrapperFile.errorString()).toUtf8().toStdString();
        return result;
    }
    wrapperFile.close();

    QTemporaryFile preprocessedFile(QDir(temporaryDirectory.path()).filePath(
        QStringLiteral("muck_preprocessed_XXXXXX.ssl")));
    preprocessedFile.setAutoRemove(true);
    if (!preprocessedFile.open()) {
        result.error = QObject::tr("Could not create the temporary preprocessor output: %1")
            .arg(preprocessedFile.errorString()).toUtf8().toStdString();
        return result;
    }
    const QString preprocessedPath = preprocessedFile.fileName();
    preprocessedFile.close();

    std::vector<std::filesystem::path> searchDirectories;
    searchDirectories.push_back(canonicalSource.parent_path());
    searchDirectories.insert(searchDirectories.end(), includeRoots.begin(), includeRoots.end());
    std::unordered_set<std::string> seenDirectories;

    QStringList arguments{
        QStringLiteral("-q"),
        QStringLiteral("-l"),
        QStringLiteral("-P"),
        QStringLiteral("-F")
    };
    for (const auto& directory : searchDirectories) {
        const auto canonicalDirectory = std::filesystem::canonical(directory, ec);
        if (ec || !std::filesystem::is_directory(canonicalDirectory, ec) || ec) {
            ec.clear();
            continue;
        }
        const std::string key = canonicalDirectory.generic_string();
        if (!seenDirectories.insert(key).second) {
            continue;
        }
        arguments.push_back(QStringLiteral("-I") + pathText(canonicalDirectory));
    }
    arguments << wrapperPath << QStringLiteral("-o") << preprocessedPath;

    QProcess process;
    process.setProgram(compilerPath);
    process.setWorkingDirectory(temporaryDirectory.path());
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.setArguments(arguments);
    process.start();
    if (!process.waitForStarted(10000)) {
        result.error = QObject::tr("Could not start the SSL preprocessor: %1")
            .arg(process.errorString()).toUtf8().toStdString();
        return result;
    }
    if (!process.waitForFinished(120000)) {
        process.kill();
        process.waitForFinished();
        result.error = QObject::tr("SSL dependency preprocessing timed out after two minutes.")
            .toUtf8().toStdString();
        return result;
    }

    result.exitCode = process.exitCode();
    const QByteArray processOutput = process.readAllStandardOutput() + process.readAllStandardError();
    if (process.exitStatus() != QProcess::NormalExit || result.exitCode != 0) {
        result.error = QString::fromUtf8(processOutput).toUtf8().toStdString();
        if (result.error.empty()) {
            result.error = "The SSL preprocessor failed without producing diagnostics.";
        }
        return result;
    }

    QFile outputFile(preprocessedPath);
    if (!outputFile.open(QIODevice::ReadOnly)) {
        result.error = QObject::tr("The SSL preprocessor reported success but produced no readable output: %1")
            .arg(outputFile.errorString()).toUtf8().toStdString();
        return result;
    }
    constexpr qint64 maximumOutputBytes = 64LL * 1024LL * 1024LL;
    if (outputFile.size() > maximumOutputBytes) {
        result.error = "The preprocessed SSL output exceeded the 64 MiB analysis limit.";
        return result;
    }
    const QByteArray outputBytes = outputFile.readAll();
    if (outputFile.error() != QFileDevice::NoError || outputBytes.isEmpty()) {
        result.error = QObject::tr("The SSL preprocessor output could not be read or was empty.")
            .toUtf8().toStdString();
        return result;
    }

    result.output = outputBytes.toStdString();
    result.success = true;
    return result;
}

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
