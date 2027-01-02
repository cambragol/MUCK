#include "FissionScriptDependencyAnalyzer.h"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <set>
#include <tuple>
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
    std::size_t physicalLineCount = 1;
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
    std::size_t pendingPhysicalLineCount = 0;
    bool continuing = false;

    while (std::getline(input, physical)) {
        ++lineNumber;
        if (!continuing) {
            pending.clear();
            firstLine = lineNumber;
            pendingPhysicalLineCount = 0;
        }
        ++pendingPhysicalLineCount;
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
        lines.push_back({ std::move(pending), firstLine, pendingPhysicalLineCount });
        pending.clear();
        pendingPhysicalLineCount = 0;
    }
    if (!pending.empty()) {
        lines.push_back({ std::move(pending), firstLine, pendingPhysicalLineCount });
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
    std::string_view suffix;
    std::optional<FissionScriptDependencyKind> kind;
    const auto match = [&](std::string_view prefix, FissionScriptDependencyKind candidate) {
        if (!startsWith(symbol, prefix)) return false;
        suffix = symbol.substr(prefix.size());
        kind = candidate;
        return true;
    };

    if (!match("PID_", FissionScriptDependencyKind::Prototype)
        && !match("GVAR_", FissionScriptDependencyKind::GlobalVariable)
        && !match("MVAR_", FissionScriptDependencyKind::MapVariable)
        && !match("MAP_", FissionScriptDependencyKind::Map)
        && !match("SID_", FissionScriptDependencyKind::Script)
        && !match("SCRIPT_", FissionScriptDependencyKind::Script)
        && !match("MSG_", FissionScriptDependencyKind::Message)
        && !match("MESSAGE_", FissionScriptDependencyKind::Message)
        && !match("AIPACKET_", FissionScriptDependencyKind::CombatAi)
        && !match("AI_PACKET_", FissionScriptDependencyKind::CombatAi)
        && !match("QUEST_", FissionScriptDependencyKind::Quest)
        && !match("QST_", FissionScriptDependencyKind::Quest)) {
        return std::nullopt;
    }

    // Resource identifiers begin with an uppercase character after the type prefix.
    // Remaining characters may be mixed-case (for example SCRIPT_AFCaptan), while
    // helper procedures such as PID_from_GVAR must not be mistaken for resources.
    if (suffix.empty() || !((suffix.front() >= 'A' && suffix.front() <= 'Z')
            || (suffix.front() >= '0' && suffix.front() <= '9') || suffix.front() == '_')
        || !std::all_of(suffix.begin(), suffix.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                || (c >= '0' && c <= '9') || c == '_';
        })) {
        return std::nullopt;
    }
    return kind;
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

std::size_t lineNumberForContents(const std::string& contents)
{
    if (contents.empty()) return 0;
    return static_cast<std::size_t>(std::count(contents.begin(), contents.end(), '\n'))
        + (contents.back() == '\n' ? 0U : 1U);
}

struct Scanner {
    FissionScriptDependencyAnalysis result;
    std::vector<std::filesystem::path> allowedRoots;
    FissionScriptDependencyAnalysisOptions options;
    std::unordered_set<std::string> visited;
    std::unordered_map<std::string, MacroDefinition> macros;
    std::unordered_map<std::string, std::vector<MacroDefinition>> macroDefinitions;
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

        // A preprocessor directive may continue onto following physical lines. Those
        // continuation lines do not begin with '#', but they are still macro text, not
        // executable SSL code. Mark the full physical span of each logical directive so
        // resource-like identifiers in multiline #define replacements are not reported
        // as dependencies merely because they appear on a continuation line.
        std::vector<bool> preprocessorLines(lineNumberForContents(contents), false);
        for (const LogicalLine& logicalLine : lines) {
            const std::string logicalText = trim(logicalLine.text);
            if (logicalText.empty() || logicalText.front() != '#') continue;
            const std::size_t first = logicalLine.firstLine;
            const std::size_t last = std::min(preprocessorLines.size(),
                first + logicalLine.physicalLineCount - 1);
            for (std::size_t physicalLine = first; physicalLine <= last; ++physicalLine) {
                preprocessorLines[physicalLine - 1] = true;
            }
        }

        const std::string sanitized = removeCommentsAndStrings(contents);
        std::istringstream codeInput(sanitized);
        std::string codeLine;
        std::size_t codeLineNumber = 0;
        while (std::getline(codeInput, codeLine)) {
            ++codeLineNumber;
            const std::string cleaned = trim(codeLine);
            if (cleaned.empty() || cleaned.front() == '#'
                || (codeLineNumber <= preprocessorLines.size() && preprocessorLines[codeLineNumber - 1])) continue;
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
                result.dependencies[it->second].locations.push_back({ canonical, codeLineNumber });
            }
        }

        for (const LogicalLine& line : lines) {
            std::string macroName;
            MacroDefinition definition;
            if (parseDefine(line.text, macroName, definition, canonical, line.firstLine)) {
                macros[macroName] = definition;
                macroDefinitions[macroName].push_back(std::move(definition));
            }
        }
    }
};


struct PreprocessorLineMarker {
    std::size_t line = 1;
    std::filesystem::path file;
    bool pseudoFile = false;
};

std::optional<PreprocessorLineMarker> parsePreprocessorLineMarker(const std::string& line)
{
    std::string_view view(line);
    const std::size_t first = view.find_first_not_of(" \t");
    if (first == std::string_view::npos || view[first] != '#') return std::nullopt;
    view.remove_prefix(first + 1);
    const std::size_t directiveStart = view.find_first_not_of(" \t");
    if (directiveStart == std::string_view::npos) return std::nullopt;
    view.remove_prefix(directiveStart);
    if (startsWith(view, "line")) {
        view.remove_prefix(4);
    }
    const std::size_t numberStart = view.find_first_not_of(" \t");
    if (numberStart == std::string_view::npos) return std::nullopt;
    view.remove_prefix(numberStart);
    std::size_t numberEnd = 0;
    while (numberEnd < view.size() && view[numberEnd] >= '0' && view[numberEnd] <= '9') ++numberEnd;
    if (numberEnd == 0) return std::nullopt;
    std::size_t lineNumber = 0;
    for (std::size_t i = 0; i < numberEnd; ++i) {
        const unsigned digit = static_cast<unsigned>(view[i] - '0');
        if (lineNumber > (std::numeric_limits<std::size_t>::max() - digit) / 10) return std::nullopt;
        lineNumber = lineNumber * 10 + digit;
    }
    view.remove_prefix(numberEnd);
    const std::size_t quoteStart = view.find('"');
    if (quoteStart == std::string_view::npos) return std::nullopt;
    view.remove_prefix(quoteStart + 1);
    std::string fileText;
    bool escaped = false;
    bool closed = false;
    for (const char c : view) {
        if (escaped) {
            fileText.push_back(c);
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == '"') {
            closed = true;
            break;
        } else {
            fileText.push_back(c);
        }
    }
    if (!closed || fileText.empty()) return std::nullopt;

    const bool pseudoFile = fileText.size() >= 2 && fileText.front() == '<' && fileText.back() == '>';
    if (pseudoFile) {
        return PreprocessorLineMarker{ lineNumber, std::filesystem::path(fileText), true };
    }

    std::filesystem::path file(fileText);
    std::error_code ec;
    if (!file.is_absolute()) {
        file = std::filesystem::absolute(file, ec);
        if (ec) return std::nullopt;
    }
    auto canonical = std::filesystem::canonical(file, ec);
    if (!ec) file = std::move(canonical);
    else file = file.lexically_normal();
    return PreprocessorLineMarker{ lineNumber, std::move(file), false };
}

std::string sourceLocationKey(const std::filesystem::path& file, std::size_t line)
{
    return file.lexically_normal().generic_string() + "#" + std::to_string(line);
}

struct ActiveIncludeFrame {
    std::filesystem::path parentFile;
    std::filesystem::path childFile;
    std::size_t includeLine = 0;
};

std::optional<std::pair<std::size_t, std::string>> parseDependencyProbeLine(const std::string& line)
{
    const std::string cleaned = trim(line);
    constexpr std::string_view prefix = "__MUCK_DEPENDENCY_VALUE_";
    if (!startsWith(cleaned, prefix)) return std::nullopt;
    std::string_view view(cleaned);
    view.remove_prefix(prefix.size());
    std::size_t numberEnd = 0;
    while (numberEnd < view.size() && view[numberEnd] >= '0' && view[numberEnd] <= '9') ++numberEnd;
    if (numberEnd == 0 || view.substr(numberEnd, 2) != "__") return std::nullopt;
    std::size_t index = 0;
    for (std::size_t i = 0; i < numberEnd; ++i) {
        const unsigned digit = static_cast<unsigned>(view[i] - '0');
        if (index > (std::numeric_limits<std::size_t>::max() - digit) / 10) return std::nullopt;
        index = index * 10 + digit;
    }
    view.remove_prefix(numberEnd + 2);
    return std::make_pair(index, trim(view));
}

std::optional<std::int64_t> evaluatePreprocessedInteger(std::string_view expression)
{
    const std::unordered_map<std::string, MacroDefinition> noMacros;
    std::unordered_set<std::string> resolving;
    IntegerExpressionParser parser(expression, noMacros, resolving);
    return parser.parse();
}

void removeInactiveIncludeWarning(FissionScriptDependencyAnalysis& analysis,
    const FissionScriptInclude& include)
{
    std::string warning;
    switch (include.status) {
    case FissionScriptInclude::Status::Resolved:
        return;
    case FissionScriptInclude::Status::Missing:
        warning = "Missing include '" + include.requestedPath + "' referenced by "
            + include.includingFile.generic_string();
        break;
    case FissionScriptInclude::Status::Ambiguous:
        warning = "Ambiguous include '" + include.requestedPath + "' from "
            + include.includingFile.generic_string();
        break;
    case FissionScriptInclude::Status::OutsideSourceRoots:
        warning = "Include '" + include.requestedPath + "' escapes the configured source roots.";
        break;
    case FissionScriptInclude::Status::UnsupportedDirective:
        warning = "Only literal quoted or angled include paths can be analyzed in "
            + include.includingFile.generic_string();
        break;
    }
    analysis.warnings.erase(std::remove(analysis.warnings.begin(), analysis.warnings.end(), warning),
        analysis.warnings.end());
}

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
        const auto definitions = scanner.macroDefinitions.find(dependency.symbol);
        if (definitions != scanner.macroDefinitions.end() && !definitions->second.empty()) {
            const auto& candidates = definitions->second;
            const bool oneDefinition = candidates.size() == 1;
            const bool equivalentDefinitions = std::all_of(candidates.begin() + 1, candidates.end(),
                [&candidates](const MacroDefinition& candidate) {
                    return candidate.expression == candidates.front().expression;
                });
            if (oneDefinition || equivalentDefinitions) {
                dependency.definitionExpression = candidates.front().expression;
                dependency.definitionFile = candidates.front().file;
                dependency.definitionLine = candidates.front().line;
                if (!oneDefinition) {
                    // The current importer can rewrite only one physical definition.
                    // Identical duplicate definitions are still multiple rewrite sites.
                    dependency.definitionLocationAmbiguous = true;
                }
            } else {
                dependency.definitionLocationAmbiguous = true;
            }
        }
        dependency.numericValue = evaluateMacro(dependency.symbol, scanner.macros);
    }

    std::sort(scanner.result.dependencies.begin(), scanner.result.dependencies.end(),
        [](const auto& left, const auto& right) { return left.symbol < right.symbol; });
    scanner.result.complete = scanner.result.sourceReadable && scanner.result.warnings.empty();
    return scanner.result;
}


FissionScriptDependencyAnalysis FissionScriptDependencyAnalyzer::analyzePreprocessed(
    const std::filesystem::path& sourceFile,
    const std::filesystem::path& sourceRoot,
    const std::vector<std::filesystem::path>& additionalIncludeRoots,
    const std::vector<std::string>& probeSymbols,
    const std::string& preprocessedOutput,
    const FissionScriptDependencyAnalysisOptions& options)
{
    FissionScriptDependencyAnalysis analysis = analyze(sourceFile, sourceRoot, additionalIncludeRoots, options);
    analysis.preprocessingAttempted = true;
    if (preprocessedOutput.empty()) {
        addWarning(analysis, "The bundled SSL preprocessor returned empty output.");
        return analysis;
    }

    std::unordered_set<std::string> activeCodeLocations;
    std::unordered_set<std::string> activeFiles;
    std::unordered_set<std::string> preprocessedFiles;
    std::unordered_set<std::string> knownSourceFiles;
    std::unordered_set<std::string> warnedUnknownFiles;
    knownSourceFiles.insert(analysis.sourceFile.generic_string());
    for (const auto& include : analysis.includes) {
        knownSourceFiles.insert(include.includingFile.generic_string());
        if (!include.resolvedFile.empty()) knownSourceFiles.insert(include.resolvedFile.generic_string());
    }
    std::filesystem::path wrapperFile;
    std::set<std::tuple<std::string, std::size_t, std::string>> activeIncludeEdges;
    std::unordered_map<std::size_t, std::string> probeExpressions;
    std::vector<ActiveIncludeFrame> includeStack;
    std::filesystem::path currentFile;
    std::size_t currentLine = 1;
    std::istringstream input(preprocessedOutput);
    std::string line;
    bool sawSourceLocation = false;

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (const auto marker = parsePreprocessorLineMarker(line)) {
            if (marker->pseudoFile) {
                currentFile.clear();
                currentLine = marker->line;
                continue;
            }
            const std::filesystem::path nextFile = marker->file;
            if (!currentFile.empty() && currentFile != nextFile) {
                if (!includeStack.empty()
                    && includeStack.back().parentFile == nextFile
                    && includeStack.back().childFile == currentFile) {
                    const auto frame = includeStack.back();
                    includeStack.pop_back();
                    activeIncludeEdges.emplace(frame.parentFile.generic_string(),
                        frame.includeLine, frame.childFile.generic_string());
                } else {
                    const auto include = std::find_if(analysis.includes.begin(), analysis.includes.end(),
                        [&currentFile, &nextFile, &currentLine](const FissionScriptInclude& candidate) {
                            return candidate.status == FissionScriptInclude::Status::Resolved
                                && candidate.includingFile == currentFile
                                && candidate.resolvedFile == nextFile
                                && candidate.line == currentLine;
                        });
                    if (include != analysis.includes.end()) {
                        includeStack.push_back({ currentFile, nextFile, currentLine });
                    }
                }
            }
            currentFile = nextFile;
            currentLine = marker->line;
            const std::string currentFileKey = currentFile.generic_string();
            if (knownSourceFiles.contains(currentFileKey)) {
                preprocessedFiles.insert(currentFileKey);
                sawSourceLocation = true;
            } else if (wrapperFile.empty()) {
                // The first non-source marker is the temporary wrapper generated by
                // MUCK. It is an implementation detail, not an external dependency.
                wrapperFile = currentFile;
            } else if (currentFile != wrapperFile && warnedUnknownFiles.insert(currentFileKey).second) {
                addWarning(analysis, "The compiler preprocessor traversed an include outside the analyzed source tree: "
                    + currentFile.generic_string());
            }
            continue;
        }

        if (const auto probe = parseDependencyProbeLine(line)) {
            probeExpressions[probe->first] = probe->second;
        } else if (!currentFile.empty() && !trim(line).empty()) {
            const std::string cleaned = trim(line);
            if ((cleaned.empty() || cleaned.front() != '#')
                && knownSourceFiles.contains(currentFile.generic_string())) {
                activeCodeLocations.insert(sourceLocationKey(currentFile, currentLine));
                activeFiles.insert(currentFile.generic_string());
            }
        }
        ++currentLine;
    }

    if (!sawSourceLocation) {
        addWarning(analysis, "The preprocessed output did not contain source file locations; active references could not be mapped safely.");
        return analysis;
    }

    analysis.preprocessingSucceeded = true;
    analysis.conditionalCompilationEvaluated = true;
    analysis.activeFilesVisited = activeFiles.size();

    for (auto& include : analysis.includes) {
        const auto key = std::make_tuple(include.includingFile.generic_string(), include.line,
            include.resolvedFile.generic_string());
        const bool edgeWasObserved = activeIncludeEdges.contains(key);
        const bool includedFileWasObserved = !include.resolvedFile.empty()
            && preprocessedFiles.contains(include.resolvedFile.generic_string());
        if (edgeWasObserved) {
            include.activityKnown = true;
            include.active = true;
        } else if (include.status == FissionScriptInclude::Status::Resolved && includedFileWasObserved) {
            // The compiler confirms this file participated, but its exact parent edge
            // was not represented by a line-marker transition (for example #pragma once).
            include.activityKnown = false;
            include.active = true;
        } else {
            // A successful preprocessor pass cannot have traversed a missing or
            // ambiguous include. If no marker for this resolved file was emitted,
            // this literal directive belonged to an inactive conditional branch.
            include.activityKnown = true;
            include.active = false;
            removeInactiveIncludeWarning(analysis, include);
        }
    }

    for (auto& dependency : analysis.dependencies) {
        dependency.locations.erase(std::remove_if(dependency.locations.begin(), dependency.locations.end(),
            [&activeCodeLocations](const FissionScriptDependencyLocation& location) {
                return !activeCodeLocations.contains(sourceLocationKey(location.file, location.line));
            }), dependency.locations.end());
    }
    analysis.dependencies.erase(std::remove_if(analysis.dependencies.begin(), analysis.dependencies.end(),
        [](const FissionScriptDependencyReference& dependency) { return dependency.locations.empty(); }),
        analysis.dependencies.end());

    for (auto& dependency : analysis.dependencies) {
        dependency.numericValue.reset();
    }

    for (std::size_t index = 0; index < probeSymbols.size(); ++index) {
        const auto expression = probeExpressions.find(index);
        if (expression == probeExpressions.end()) continue;
        const auto dependency = std::find_if(analysis.dependencies.begin(), analysis.dependencies.end(),
            [&probeSymbols, index](const FissionScriptDependencyReference& candidate) {
                return candidate.symbol == probeSymbols[index];
            });
        if (dependency == analysis.dependencies.end()) continue;
        dependency->numericValue = evaluatePreprocessedInteger(expression->second);
        if (!dependency->numericValue && dependency->definitionExpression.empty()) {
            dependency->definitionExpression = expression->second;
        }
    }

    const bool activeIncludesResolved = std::all_of(analysis.includes.begin(), analysis.includes.end(),
        [](const FissionScriptInclude& include) {
            return !include.activityKnown || !include.active
                || include.status == FissionScriptInclude::Status::Resolved;
        });
    analysis.complete = analysis.sourceReadable && activeIncludesResolved && analysis.warnings.empty();
    return analysis;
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
