#include "FissionScriptDependencyAnalyzer.h"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace geck::fission {
namespace {

struct MacroDefinition {
    std::string expression;
    std::filesystem::path file;
    std::size_t line = 0;
    bool functionLike = false;
};

struct LogicalLine {
    std::string text;
    std::size_t firstLine = 0;
};

struct ResolvedPath {
    enum class Status { Found, Missing, Ambiguous, OutsideRoots };
    Status status = Status::Missing;
    std::filesystem::path path;
};

std::string trim(std::string_view value)
{
    const std::size_t first = value.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string_view::npos) {
        return {};
    }
    const std::size_t last = value.find_last_not_of(" \t\r\n\f\v");
    return std::string(value.substr(first, last - first + 1));
}

char asciiLower(char value) noexcept
{
    const unsigned char c = static_cast<unsigned char>(value);
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : value;
}

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](char c) { return asciiLower(c); });
    return value;
}

bool startsWith(std::string_view value, std::string_view prefix) noexcept
{
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool pathWithin(const std::filesystem::path& root, const std::filesystem::path& candidate)
{
    auto rootIt = root.begin();
    auto candidateIt = candidate.begin();
    for (; rootIt != root.end(); ++rootIt, ++candidateIt) {
        if (candidateIt == candidate.end() || *rootIt != *candidateIt) {
            return false;
        }
    }
    return true;
}

std::optional<std::filesystem::path> canonicalDirectory(const std::filesystem::path& path)
{
    std::error_code ec;
    const auto canonical = std::filesystem::canonical(path, ec);
    if (ec || !std::filesystem::is_directory(canonical, ec) || ec) {
        return std::nullopt;
    }
    return canonical;
}

bool isWithinRoots(const std::vector<std::filesystem::path>& roots,
    const std::filesystem::path& candidate)
{
    for (const auto& root : roots) {
        if (pathWithin(root, candidate)) {
            return true;
        }
    }
    return false;
}

ResolvedPath resolveCaseInsensitive(const std::filesystem::path& base,
    const std::filesystem::path& relative,
    const std::vector<std::filesystem::path>& allowedRoots)
{
    if (relative.empty() || relative.is_absolute() || relative.has_root_name()) {
        return { ResolvedPath::Status::OutsideRoots, {} };
    }

    std::error_code ec;
    std::filesystem::path current = std::filesystem::canonical(base, ec);
    if (ec || !isWithinRoots(allowedRoots, current)) {
        return { ResolvedPath::Status::OutsideRoots, {} };
    }

    for (const auto& component : relative) {
        const std::string part = component.string();
        if (part.empty() || part == ".") {
            continue;
        }
        if (part == "..") {
            current = current.parent_path();
            if (!isWithinRoots(allowedRoots, current)) {
                return { ResolvedPath::Status::OutsideRoots, {} };
            }
            continue;
        }

        std::vector<std::filesystem::path> matches;
        std::filesystem::directory_iterator it(current, ec);
        const std::filesystem::directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            if (lowerAscii(it->path().filename().string()) == lowerAscii(part)) {
                matches.push_back(it->path());
            }
        }
        if (ec || matches.empty()) {
            return { ResolvedPath::Status::Missing, {} };
        }
        if (matches.size() > 1) {
            return { ResolvedPath::Status::Ambiguous, {} };
        }

        current = std::filesystem::canonical(matches.front(), ec);
        if (ec || !isWithinRoots(allowedRoots, current)) {
            return { ResolvedPath::Status::OutsideRoots, {} };
        }
    }

    if (!std::filesystem::is_regular_file(current, ec) || ec) {
        return { ResolvedPath::Status::Missing, {} };
    }
    return { ResolvedPath::Status::Found, current };
}

std::vector<LogicalLine> logicalLines(const std::string& contents)
{
    std::vector<LogicalLine> lines;
    std::istringstream input(contents);
    std::string physical;
    std::string pending;
    std::size_t lineNumber = 0;
    std::size_t firstLine = 1;
    bool continuing = false;

    while (std::getline(input, physical)) {
        ++lineNumber;
        if (!continuing) {
            pending.clear();
            firstLine = lineNumber;
        }
        if (!physical.empty() && physical.back() == '\r') {
            physical.pop_back();
        }
        const bool hasContinuation = !physical.empty() && physical.back() == '\\';
        if (hasContinuation) {
            physical.pop_back();
        }
        pending += physical;
        if (hasContinuation) {
            continuing = true;
            pending.push_back(' ');
            continue;
        }
        continuing = false;
        lines.push_back({ std::move(pending), firstLine });
        pending.clear();
    }
    if (!pending.empty()) {
        lines.push_back({ std::move(pending), firstLine });
    }
    return lines;
}

std::string removeCommentsPreserveStrings(const std::string& contents)
{
    enum class State { Code, LineComment, BlockComment, String, Character };
    State state = State::Code;
    bool escaped = false;
    std::string output;
    output.reserve(contents.size());

    for (std::size_t i = 0; i < contents.size(); ++i) {
        const char c = contents[i];
        const char next = i + 1 < contents.size() ? contents[i + 1] : '\0';
        switch (state) {
        case State::Code:
            if (c == '/' && next == '/') {
                output += "  ";
                ++i;
                state = State::LineComment;
            } else if (c == '/' && next == '*') {
                output += "  ";
                ++i;
                state = State::BlockComment;
            } else if (c == '"') {
                output.push_back(c);
                state = State::String;
                escaped = false;
            } else if (c == '\'') {
                output.push_back(c);
                state = State::Character;
                escaped = false;
            } else {
                output.push_back(c);
            }
            break;
        case State::LineComment:
            if (c == '\n') {
                output.push_back('\n');
                state = State::Code;
            } else {
                output.push_back(' ');
            }
            break;
        case State::BlockComment:
            if (c == '*' && next == '/') {
                output += "  ";
                ++i;
                state = State::Code;
            } else {
                output.push_back(c == '\n' ? '\n' : ' ');
            }
            break;
        case State::String:
        case State::Character:
            output.push_back(c);
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if ((state == State::String && c == '"')
                || (state == State::Character && c == '\'')) {
                state = State::Code;
            }
            break;
        }
    }
    return output;
}

std::string removeCommentsAndStrings(const std::string& contents)
{
    enum class State { Code, LineComment, BlockComment, String, Character };
    State state = State::Code;
    bool escaped = false;
    std::string output;
    output.reserve(contents.size());

    for (std::size_t i = 0; i < contents.size(); ++i) {
        const char c = contents[i];
        const char next = i + 1 < contents.size() ? contents[i + 1] : '\0';
        switch (state) {
        case State::Code:
            if (c == '/' && next == '/') {
                output += "  ";
                ++i;
                state = State::LineComment;
            } else if (c == '/' && next == '*') {
                output += "  ";
                ++i;
                state = State::BlockComment;
            } else if (c == '"') {
                output.push_back(' ');
                state = State::String;
                escaped = false;
            } else if (c == '\'') {
                output.push_back(' ');
                state = State::Character;
                escaped = false;
            } else {
                output.push_back(c);
            }
            break;
        case State::LineComment:
            if (c == '\n') {
                output.push_back('\n');
                state = State::Code;
            } else {
                output.push_back(' ');
            }
            break;
        case State::BlockComment:
            if (c == '*' && next == '/') {
                output += "  ";
                ++i;
                state = State::Code;
            } else {
                output.push_back(c == '\n' ? '\n' : ' ');
            }
            break;
        case State::String:
        case State::Character:
            if (c == '\n') {
                output.push_back('\n');
                state = State::Code;
                escaped = false;
            } else {
                output.push_back(' ');
                if (escaped) {
                    escaped = false;
                } else if (c == '\\') {
                    escaped = true;
                } else if ((state == State::String && c == '"')
                    || (state == State::Character && c == '\'')) {
                    state = State::Code;
                }
            }
            break;
        }
    }
    return output;
}

bool parseInclude(const std::string& line, std::string& requested, bool& angled)
{
    std::string_view view(line);
    const std::size_t first = view.find_first_not_of(" \t");
    if (first == std::string_view::npos || view[first] != '#') {
        return false;
    }
    view.remove_prefix(first + 1);
    const std::size_t directiveStart = view.find_first_not_of(" \t");
    if (directiveStart == std::string_view::npos) {
        return false;
    }
    view.remove_prefix(directiveStart);
    if (!startsWith(view, "include")) {
        return false;
    }
    view.remove_prefix(7);
    if (!view.empty() && (std::isalnum(static_cast<unsigned char>(view.front())) || view.front() == '_')) {
        return false;
    }
    const std::size_t pathStart = view.find_first_not_of(" \t");
    if (pathStart == std::string_view::npos) {
        return false;
    }
    view.remove_prefix(pathStart);
    if (view.front() != '"' && view.front() != '<') {
        return false;
    }
    angled = view.front() == '<';
    const char closing = angled ? '>' : '"';
    view.remove_prefix(1);
    const std::size_t end = view.find(closing);
    if (end == std::string_view::npos) {
        return false;
    }
    requested = std::string(view.substr(0, end));
    std::replace(requested.begin(), requested.end(), '\\', '/');
    return !requested.empty();
}

bool beginsIncludeDirective(const std::string& line)
{
    std::string_view view(line);
    const std::size_t first = view.find_first_not_of(" \t");
    if (first == std::string_view::npos || view[first] != '#') return false;
    view.remove_prefix(first + 1);
    const std::size_t directive = view.find_first_not_of(" \t");
    if (directive == std::string_view::npos) return false;
    view.remove_prefix(directive);
    if (!startsWith(view, "include")) return false;
    view.remove_prefix(7);
    return view.empty() || !(std::isalnum(static_cast<unsigned char>(view.front())) || view.front() == '_');
}

bool isConditionalDirective(const std::string& line)
{
    std::string_view view(line);
    const std::size_t first = view.find_first_not_of(" \t");
    if (first == std::string_view::npos || view[first] != '#') return false;
    view.remove_prefix(first + 1);
    const std::size_t directiveStart = view.find_first_not_of(" \t");
    if (directiveStart == std::string_view::npos) return false;
    view.remove_prefix(directiveStart);
    std::size_t directiveEnd = 0;
    while (directiveEnd < view.size()
        && (std::isalnum(static_cast<unsigned char>(view[directiveEnd])) || view[directiveEnd] == '_')) {
        ++directiveEnd;
    }
    const std::string_view directive = view.substr(0, directiveEnd);
    return directive == "if" || directive == "ifdef" || directive == "ifndef"
        || directive == "elif" || directive == "elifdef" || directive == "elifndef"
        || directive == "else" || directive == "endif";
}

bool parseDefine(const std::string& line, std::string& name, MacroDefinition& definition,
    const std::filesystem::path& file, std::size_t lineNumber)
{
    std::string_view view(line);
    const std::size_t first = view.find_first_not_of(" \t");
    if (first == std::string_view::npos || view[first] != '#') {
        return false;
    }
    view.remove_prefix(first + 1);
    const std::size_t directiveStart = view.find_first_not_of(" \t");
    if (directiveStart == std::string_view::npos) {
        return false;
    }
    view.remove_prefix(directiveStart);
    if (!startsWith(view, "define")) {
        return false;
    }
    view.remove_prefix(6);
    if (!view.empty() && (std::isalnum(static_cast<unsigned char>(view.front())) || view.front() == '_')) {
        return false;
    }
    const std::size_t nameStart = view.find_first_not_of(" \t");
    if (nameStart == std::string_view::npos) {
        return false;
    }
    view.remove_prefix(nameStart);
    std::size_t nameEnd = 0;
    while (nameEnd < view.size()
        && (std::isalnum(static_cast<unsigned char>(view[nameEnd])) || view[nameEnd] == '_')) {
        ++nameEnd;
    }
    if (nameEnd == 0) {
        return false;
    }
    name = std::string(view.substr(0, nameEnd));
    definition.functionLike = nameEnd < view.size() && view[nameEnd] == '(';
    std::size_t expressionStart = nameEnd;
    if (definition.functionLike) {
        const std::size_t closing = view.find(')', nameEnd);
        if (closing == std::string_view::npos) {
            return false;
        }
        expressionStart = closing + 1;
    }
    definition.expression = trim(view.substr(expressionStart));
    if (const std::size_t lineComment = definition.expression.find("//"); lineComment != std::string::npos) {
        definition.expression = trim(std::string_view(definition.expression).substr(0, lineComment));
    }
    if (const std::size_t blockComment = definition.expression.find("/*"); blockComment != std::string::npos) {
        definition.expression = trim(std::string_view(definition.expression).substr(0, blockComment));
    }
    definition.file = file;
    definition.line = lineNumber;
    return true;
}

bool isIdentifierStart(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool isIdentifierContinue(char c) noexcept
{
    return isIdentifierStart(c) || (c >= '0' && c <= '9');
}

std::optional<FissionScriptDependencyKind> classifySymbol(std::string_view symbol)
{
    if (startsWith(symbol, "PID_")) return FissionScriptDependencyKind::Prototype;
    if (startsWith(symbol, "GVAR_")) return FissionScriptDependencyKind::GlobalVariable;
    if (startsWith(symbol, "MVAR_")) return FissionScriptDependencyKind::MapVariable;
    if (startsWith(symbol, "MAP_")) return FissionScriptDependencyKind::Map;
    if (startsWith(symbol, "SID_") || startsWith(symbol, "SCRIPT_")) return FissionScriptDependencyKind::Script;
    if (startsWith(symbol, "MSG_") || startsWith(symbol, "MESSAGE_")) return FissionScriptDependencyKind::Message;
    if (startsWith(symbol, "AIPACKET_") || startsWith(symbol, "AI_PACKET_")) return FissionScriptDependencyKind::CombatAi;
    if (startsWith(symbol, "QUEST_") || startsWith(symbol, "QST_")) return FissionScriptDependencyKind::Quest;
    return std::nullopt;
}

class IntegerExpressionParser final {
public:
    IntegerExpressionParser(std::string_view expression,
        const std::unordered_map<std::string, MacroDefinition>& macros,
        std::unordered_set<std::string>& resolving)
        : _text(expression), _macros(macros), _resolving(resolving) {}

    std::optional<std::int64_t> parse()
    {
        const auto value = parseBitOr();
        skipSpace();
        return value && _position == _text.size() ? value : std::nullopt;
    }

private:
    void skipSpace()
    {
        while (_position < _text.size() && std::isspace(static_cast<unsigned char>(_text[_position]))) {
            ++_position;
        }
    }

    bool consume(std::string_view token)
    {
        skipSpace();
        if (_text.substr(_position, token.size()) == token) {
            _position += token.size();
            return true;
        }
        return false;
    }

    std::optional<std::int64_t> parseBitOr()
    {
        auto left = parseBitXor();
        while (left) {
            skipSpace();
            if (_text.substr(_position, 2) == "||" || _position >= _text.size() || _text[_position] != '|') {
                break;
            }
            ++_position;
            const auto right = parseBitXor();
            if (!right) return std::nullopt;
            left = *left | *right;
        }
        return left;
    }

    std::optional<std::int64_t> parseBitXor()
    {
        auto left = parseBitAnd();
        while (left && consume("^")) {
            const auto right = parseBitAnd();
            if (!right) return std::nullopt;
            left = *left ^ *right;
        }
        return left;
    }

    std::optional<std::int64_t> parseBitAnd()
    {
        auto left = parseShift();
        while (left) {
            skipSpace();
            if (_text.substr(_position, 2) == "&&" || _position >= _text.size() || _text[_position] != '&') break;
            ++_position;
            const auto right = parseShift();
            if (!right) return std::nullopt;
            left = *left & *right;
        }
        return left;
    }

    std::optional<std::int64_t> parseShift()
    {
        auto left = parseAdd();
        while (left) {
            if (consume("<<")) {
                const auto right = parseAdd();
                if (!right || *right < 0 || *right >= 63) return std::nullopt;
                const long double shifted = static_cast<long double>(*left) * static_cast<long double>(uint64_t{1} << *right);
                if (shifted > static_cast<long double>(std::numeric_limits<std::int64_t>::max())
                    || shifted < static_cast<long double>(std::numeric_limits<std::int64_t>::min())) return std::nullopt;
                left = static_cast<std::int64_t>(shifted);
            } else if (consume(">>")) {
                const auto right = parseAdd();
                if (!right || *right < 0 || *right >= 63) return std::nullopt;
                left = *left >> *right;
            } else {
                break;
            }
        }
        return left;
    }

    std::optional<std::int64_t> parseAdd()
    {
        auto left = parseMultiply();
        while (left) {
            if (consume("+")) {
                const auto right = parseMultiply();
                if (!right) return std::nullopt;
                const long double value = static_cast<long double>(*left) + static_cast<long double>(*right);
                if (value > static_cast<long double>(std::numeric_limits<std::int64_t>::max())
                    || value < static_cast<long double>(std::numeric_limits<std::int64_t>::min())) return std::nullopt;
                left = static_cast<std::int64_t>(value);
            } else if (consume("-")) {
                const auto right = parseMultiply();
                if (!right) return std::nullopt;
                const long double value = static_cast<long double>(*left) - static_cast<long double>(*right);
                if (value > static_cast<long double>(std::numeric_limits<std::int64_t>::max())
                    || value < static_cast<long double>(std::numeric_limits<std::int64_t>::min())) return std::nullopt;
                left = static_cast<std::int64_t>(value);
            } else {
                break;
            }
        }
        return left;
    }

    std::optional<std::int64_t> parseMultiply()
    {
        auto left = parseUnary();
        while (left) {
            if (consume("*")) {
                const auto right = parseUnary();
                if (!right) return std::nullopt;
                const long double value = static_cast<long double>(*left) * static_cast<long double>(*right);
                if (value > static_cast<long double>(std::numeric_limits<std::int64_t>::max())
                    || value < static_cast<long double>(std::numeric_limits<std::int64_t>::min())) return std::nullopt;
                left = static_cast<std::int64_t>(value);
            } else if (consume("/")) {
                const auto right = parseUnary();
                if (!right || *right == 0 || (*left == std::numeric_limits<std::int64_t>::min() && *right == -1)) return std::nullopt;
                left = *left / *right;
            } else if (consume("%")) {
                const auto right = parseUnary();
                if (!right || *right == 0 || (*left == std::numeric_limits<std::int64_t>::min() && *right == -1)) return std::nullopt;
                left = *left % *right;
            } else {
                break;
            }
        }
        return left;
    }

    std::optional<std::int64_t> parseUnary()
    {
        if (consume("+")) return parseUnary();
        if (consume("-")) {
            const auto value = parseUnary();
            if (!value || *value == std::numeric_limits<std::int64_t>::min()) return std::nullopt;
            return -*value;
        }
        if (consume("~")) {
            const auto value = parseUnary();
            return value ? std::optional<std::int64_t>(~*value) : std::nullopt;
        }
        if (consume("!")) {
            const auto value = parseUnary();
            return value ? std::optional<std::int64_t>(*value == 0 ? 1 : 0) : std::nullopt;
        }
        return parsePrimary();
    }

    std::optional<std::int64_t> parsePrimary()
    {
        skipSpace();
        if (consume("(")) {
            const auto value = parseBitOr();
            if (!value || !consume(")")) return std::nullopt;
            return value;
        }
        if (_position >= _text.size()) return std::nullopt;

        if (isIdentifierStart(_text[_position])) {
            const std::size_t start = _position++;
            while (_position < _text.size() && isIdentifierContinue(_text[_position])) ++_position;
            const std::string name(_text.substr(start, _position - start));
            const auto found = _macros.find(name);
            if (found == _macros.end() || found->second.functionLike || found->second.expression.empty()
                || !_resolving.insert(name).second) return std::nullopt;
            IntegerExpressionParser nested(found->second.expression, _macros, _resolving);
            const auto value = nested.parse();
            _resolving.erase(name);
            return value;
        }

        const std::size_t start = _position;
        while (_position < _text.size()) {
            const char c = _text[_position];
            if (std::isalnum(static_cast<unsigned char>(c)) || c == 'x' || c == 'X') {
                ++_position;
            } else {
                break;
            }
        }
        if (start == _position) return std::nullopt;
        std::string literal(_text.substr(start, _position - start));
        while (!literal.empty() && (literal.back() == 'u' || literal.back() == 'U'
            || literal.back() == 'l' || literal.back() == 'L')) {
            literal.pop_back();
        }
        if (literal.empty()) return std::nullopt;
        char* end = nullptr;
        errno = 0;
        const long long value = std::strtoll(literal.c_str(), &end, 0);
        if (errno != 0 || end == literal.c_str() || *end != '\0') return std::nullopt;
        return static_cast<std::int64_t>(value);
    }

    std::string_view _text;
    const std::unordered_map<std::string, MacroDefinition>& _macros;
    std::unordered_set<std::string>& _resolving;
    std::size_t _position = 0;
};

std::optional<std::int64_t> evaluateMacro(const std::string& name,
    const std::unordered_map<std::string, MacroDefinition>& macros)
{
    const auto found = macros.find(name);
    if (found == macros.end() || found->second.functionLike || found->second.expression.empty()) {
        return std::nullopt;
    }
    std::unordered_set<std::string> resolving{name};
    IntegerExpressionParser parser(found->second.expression, macros, resolving);
    return parser.parse();
}

void addWarning(FissionScriptDependencyAnalysis& result, const std::string& message)
{
    result.warnings.push_back(message);
    result.complete = false;
}

struct Scanner {
    FissionScriptDependencyAnalysis result;
    std::vector<std::filesystem::path> allowedRoots;
    FissionScriptDependencyAnalysisOptions options;
    std::unordered_set<std::string> visited;
    std::unordered_map<std::string, MacroDefinition> macros;
    std::unordered_map<std::string, std::size_t> dependencyByName;

    void scanFile(const std::filesystem::path& file)
    {
        std::error_code ec;
        const auto canonical = std::filesystem::canonical(file, ec);
        if (ec) {
            addWarning(result, "Could not resolve source file: " + file.generic_string());
            return;
        }
        const std::string key = canonical.generic_string();
        if (visited.contains(key)) return;
        if (visited.size() >= options.maximumFiles) {
            addWarning(result, "Source analysis stopped after reaching the maximum included-file count.");
            return;
        }

        std::ifstream input(canonical, std::ios::binary);
        if (!input) {
            addWarning(result, "Could not read source file: " + canonical.generic_string());
            return;
        }
        std::string contents((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        if (!input.eof() && input.fail()) {
            addWarning(result, "An I/O error occurred while reading: " + canonical.generic_string());
            return;
        }
        if (contents.size() > options.maximumFileBytes
            || contents.size() > options.maximumTotalBytes - std::min(result.totalBytes, options.maximumTotalBytes)) {
            addWarning(result, "Source analysis stopped because a file or the total include tree exceeded the size limit: "
                + canonical.generic_string());
            return;
        }

        visited.insert(key);
        ++result.filesVisited;
        result.totalBytes += contents.size();

        // Preserve quoted include paths while removing comments from preprocessor directives.
        const std::string directiveText = removeCommentsPreserveStrings(contents);
        const std::vector<LogicalLine> lines = logicalLines(directiveText);
        for (const LogicalLine& line : lines) {
            if (isConditionalDirective(line.text)) {
                result.hasConditionalCompilation = true;
            }
            std::string requested;
            bool angled = false;
            if (!parseInclude(line.text, requested, angled)) {
                if (beginsIncludeDirective(line.text)) {
                    FissionScriptInclude unsupported;
                    unsupported.includingFile = canonical;
                    unsupported.line = line.firstLine;
                    unsupported.status = FissionScriptInclude::Status::UnsupportedDirective;
                    result.includes.push_back(std::move(unsupported));
                    addWarning(result, "Only literal quoted or angled include paths can be analyzed in "
                        + canonical.generic_string());
                }
                continue;
            }

            FissionScriptInclude include;
            include.includingFile = canonical;
            include.requestedPath = requested;
            include.line = line.firstLine;

            std::vector<std::filesystem::path> bases;
            if (!angled) bases.push_back(canonical.parent_path());
            bases.insert(bases.end(), allowedRoots.begin(), allowedRoots.end());
            ResolvedPath::Status resolution = ResolvedPath::Status::Missing;
            std::filesystem::path resolved;
            for (const auto& base : bases) {
                const ResolvedPath candidate = resolveCaseInsensitive(base, requested, allowedRoots);
                if (candidate.status == ResolvedPath::Status::Found
                    || candidate.status == ResolvedPath::Status::Ambiguous) {
                    resolution = candidate.status;
                    resolved = candidate.path;
                    break; // Quoted includes search the including directory before include roots.
                }
                if (candidate.status == ResolvedPath::Status::OutsideRoots) {
                    resolution = ResolvedPath::Status::OutsideRoots;
                }
            }

            if (resolution == ResolvedPath::Status::Found) {
                include.status = FissionScriptInclude::Status::Resolved;
                include.resolvedFile = resolved;
                result.includes.push_back(include);
                scanFile(resolved);
            } else if (resolution == ResolvedPath::Status::Ambiguous) {
                include.status = FissionScriptInclude::Status::Ambiguous;
                result.includes.push_back(include);
                addWarning(result, "Ambiguous include '" + requested + "' from " + canonical.generic_string());
            } else if (resolution == ResolvedPath::Status::OutsideRoots) {
                include.status = FissionScriptInclude::Status::OutsideSourceRoots;
                result.includes.push_back(include);
                addWarning(result, "Include '" + requested + "' escapes the configured source roots.");
            } else {
                include.status = FissionScriptInclude::Status::Missing;
                result.includes.push_back(include);
                addWarning(result, "Missing include '" + requested + "' referenced by " + canonical.generic_string());
            }
        }

        const std::string sanitized = removeCommentsAndStrings(contents);
        std::istringstream codeInput(sanitized);
        std::string codeLine;
        std::size_t lineNumber = 0;
        while (std::getline(codeInput, codeLine)) {
            ++lineNumber;
            const std::string cleaned = trim(codeLine);
            if (cleaned.empty() || cleaned.front() == '#') continue;
            for (std::size_t i = 0; i < codeLine.size();) {
                if (!isIdentifierStart(codeLine[i])) {
                    ++i;
                    continue;
                }
                const std::size_t start = i++;
                while (i < codeLine.size() && isIdentifierContinue(codeLine[i])) ++i;
                const std::string symbol = codeLine.substr(start, i - start);
                const auto kind = classifySymbol(symbol);
                if (!kind) continue;
                auto [it, inserted] = dependencyByName.emplace(symbol, result.dependencies.size());
                if (inserted) {
                    FissionScriptDependencyReference dependency;
                    dependency.symbol = symbol;
                    dependency.kind = *kind;
                    result.dependencies.push_back(std::move(dependency));
                }
                result.dependencies[it->second].locations.push_back({ canonical, lineNumber });
            }
        }

        for (const LogicalLine& line : lines) {
            std::string macroName;
            MacroDefinition definition;
            if (parseDefine(line.text, macroName, definition, canonical, line.firstLine)) {
                macros[macroName] = std::move(definition);
            }
        }
    }
};

} // namespace

FissionScriptDependencyAnalysis FissionScriptDependencyAnalyzer::analyze(
    const std::filesystem::path& sourceFile,
    const std::filesystem::path& sourceRoot,
    const std::vector<std::filesystem::path>& additionalIncludeRoots,
    const FissionScriptDependencyAnalysisOptions& options)
{
    Scanner scanner;
    scanner.options = options;
    scanner.result.sourceFile = sourceFile;
    scanner.result.complete = true;

    std::vector<std::filesystem::path> requestedRoots;
    if (!sourceRoot.empty()) requestedRoots.push_back(sourceRoot);
    else requestedRoots.push_back(sourceFile.parent_path());
    requestedRoots.insert(requestedRoots.end(), additionalIncludeRoots.begin(), additionalIncludeRoots.end());

    for (const auto& root : requestedRoots) {
        if (const auto canonical = canonicalDirectory(root)) {
            if (!isWithinRoots(scanner.allowedRoots, *canonical)) {
                scanner.allowedRoots.push_back(*canonical);
            }
        } else {
            addWarning(scanner.result, "Configured include root is not an accessible directory: " + root.generic_string());
        }
    }

    std::error_code ec;
    const auto canonicalSource = std::filesystem::canonical(sourceFile, ec);
    if (ec || !std::filesystem::is_regular_file(canonicalSource, ec) || ec) {
        addWarning(scanner.result, "The SSL source file is missing or is not a regular file.");
        return scanner.result;
    }
    scanner.result.sourceFile = canonicalSource;
    scanner.result.sourceRoot = scanner.allowedRoots.empty() ? canonicalSource.parent_path() : scanner.allowedRoots.front();
    if (!isWithinRoots(scanner.allowedRoots, canonicalSource)) {
        addWarning(scanner.result, "The SSL source file is outside the configured source roots.");
        return scanner.result;
    }

    scanner.scanFile(canonicalSource);
    scanner.result.sourceReadable = scanner.visited.contains(canonicalSource.generic_string());

    for (auto& dependency : scanner.result.dependencies) {
        const auto definition = scanner.macros.find(dependency.symbol);
        if (definition != scanner.macros.end()) {
            dependency.definitionExpression = definition->second.expression;
            dependency.definitionFile = definition->second.file;
            dependency.definitionLine = definition->second.line;
            dependency.numericValue = evaluateMacro(dependency.symbol, scanner.macros);
        }
    }

    std::sort(scanner.result.dependencies.begin(), scanner.result.dependencies.end(),
        [](const auto& left, const auto& right) { return left.symbol < right.symbol; });
    scanner.result.complete = scanner.result.sourceReadable && scanner.result.warnings.empty();
    return scanner.result;
}

const char* fissionScriptDependencyKindName(FissionScriptDependencyKind kind) noexcept
{
    switch (kind) {
    case FissionScriptDependencyKind::Prototype: return "Prototype ID";
    case FissionScriptDependencyKind::GlobalVariable: return "Global variable";
    case FissionScriptDependencyKind::MapVariable: return "Map variable";
    case FissionScriptDependencyKind::Map: return "Map ID";
    case FissionScriptDependencyKind::Script: return "Script ID";
    case FissionScriptDependencyKind::Message: return "Message ID";
    case FissionScriptDependencyKind::CombatAi: return "Combat AI";
    case FissionScriptDependencyKind::Quest: return "Quest";
    }
    return "Unknown";
}

} // namespace geck::fission
