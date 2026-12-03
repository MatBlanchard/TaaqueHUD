#pragma once

#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace profileFile {
inline constexpr std::size_t maxBytes = 32 * 1024;
inline constexpr std::size_t maxNameUnits = 80;

namespace detail {
inline bool highSurrogate(char32_t point) { return point >= 0xd800 && point <= 0xdbff; }
inline bool lowSurrogate(char32_t point) { return point >= 0xdc00 && point <= 0xdfff; }

inline char32_t surrogatePair(char32_t high, char32_t low) {
    return 0x10000 + ((high - 0xd800) << 10) + (low - 0xdc00);
}

inline void appendUtf8(std::string& text, char32_t point) {
    if (point <= 0x7f) {
        text.push_back(static_cast<char>(point));
        return;
    }
    const auto continuation = [&text](char32_t bits) {
        text.push_back(static_cast<char>(0x80 | (bits & 0x3f)));
    };
    if (point <= 0x7ff) {
        text.push_back(static_cast<char>(0xc0 | (point >> 6)));
    } else if (point <= 0xffff) {
        text.push_back(static_cast<char>(0xe0 | (point >> 12)));
        continuation(point >> 6);
    } else {
        text.push_back(static_cast<char>(0xf0 | (point >> 18)));
        continuation(point >> 12);
        continuation(point >> 6);
    }
    continuation(point);
}

inline std::optional<char32_t> readUtf8(std::string_view input, std::size_t& index) {
    const auto first = static_cast<unsigned char>(input[index++]);
    if (first < 0x80) return first;
    if (first < 0xc2 || first > 0xf4) return std::nullopt;
    const int length = first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
    char32_t point = first & (0x7f >> length);
    for (int i = 1; i < length; ++i) {
        if (index == input.size()) return std::nullopt;
        const auto byte = static_cast<unsigned char>(input[index++]);
        if ((byte & 0xc0) != 0x80) return std::nullopt;
        point = (point << 6) | (byte & 0x3f);
    }
    const char32_t minimum = length == 2 ? 0x80 : length == 3 ? 0x800 : 0x10000;
    if (point < minimum || point > 0x10ffff || highSurrogate(point) || lowSurrogate(point)) return std::nullopt;
    return point;
}

inline void appendWide(std::wstring& text, char32_t point) {
    if (sizeof(wchar_t) == 2 && point > 0xffff) {
        point -= 0x10000;
        text.push_back(static_cast<wchar_t>(0xd800 + (point >> 10)));
        point = 0xdc00 + (point & 0x3ff);
    }
    text.push_back(static_cast<wchar_t>(point));
}
} // namespace detail

inline std::optional<std::string> quoteName(std::wstring_view name) {
    std::string quoted = "\"";
    std::size_t units = 0;
    bool hasText = false;
    for (std::size_t i = 0; i < name.size(); ++i) {
        auto point = static_cast<char32_t>(name[i]);
        if (sizeof(wchar_t) == 2 && detail::highSurrogate(point)) {
            if (++i == name.size() || !detail::lowSurrogate(name[i])) return std::nullopt;
            point = detail::surrogatePair(point, name[i]);
        }
        if (point < 0x20 || (point >= 0x7f && point <= 0x9f) || point > 0x10ffff ||
            detail::highSurrogate(point) || detail::lowSurrogate(point)) return std::nullopt;
        units += point > 0xffff ? 2 : 1;
        if (units > maxNameUnits) return std::nullopt;
        if (point != ' ') hasText = true;
        if (point == '"' || point == '\\') quoted.push_back('\\');
        detail::appendUtf8(quoted, point);
    }
    if (!hasText) return std::nullopt;
    quoted.push_back('"');
    return quoted;
}

namespace detail { class Parser; }

struct Layout {
    std::optional<std::wstring> name;
    std::string source;

    std::optional<bool> option(const char* key) const {
        if (const auto value = field<bool>(key)) return *value;
        return std::nullopt;
    }

    std::optional<double> number(const char* key) const {
        if (const auto value = field<double>(key)) return *value;
        return std::nullopt;
    }

    const std::vector<double>* position(const char* key) const { return field<std::vector<double>>(key); }
    const std::wstring* text(const char* key) const { return field<std::wstring>(key); }

private:
    using Value = std::variant<std::monostate, bool, double, std::wstring, std::vector<double>>;
    std::unordered_map<std::wstring, Value> fields_;
    std::size_t objectStart_ = 0;
    std::size_t nameStart_ = 0, nameEnd_ = 0;
    friend class detail::Parser;
    friend std::optional<std::string> withName(const Layout&, std::wstring_view);

    template <typename T>
    const T* field(const char* key) const {
        const auto found = fields_.find(std::wstring(key, key + std::char_traits<char>::length(key)));
        return found != fields_.end() ? std::get_if<T>(&found->second) : nullptr;
    }
};

inline std::optional<std::string> withName(const Layout& layout, std::wstring_view name) {
    const auto quoted = quoteName(name);
    if (!quoted || layout.source.empty()) return std::nullopt;
    auto result = layout.source;
    if (layout.name) {
        result.replace(layout.nameStart_, layout.nameEnd_ - layout.nameStart_, *quoted);
    } else {
        result.insert(layout.objectStart_, "\n  \"profileName\": " + *quoted + (layout.fields_.empty() ? "\n" : ","));
    }
    return result.size() <= maxBytes ? std::optional<std::string>(std::move(result)) : std::nullopt;
}

namespace detail {
// Profiles use a flat JSON object. Widget coordinates are the only array values.
class Parser {
    std::string_view input_;
    std::size_t index_ = 0;

    char next() const { return index_ < input_.size() ? input_[index_] : '\0'; }

    void space() {
        while (next() == ' ' || next() == '\r' || next() == '\n' || next() == '\t') ++index_;
    }

    bool take(char character) {
        if (next() != character) return false;
        ++index_;
        return true;
    }

    bool takeWord(std::string_view word) {
        if (input_.substr(index_, word.size()) != word) return false;
        index_ += word.size();
        return true;
    }

    std::optional<char32_t> hexPoint() {
        char32_t point = 0;
        for (int digit = 0; digit < 4; ++digit) {
            const auto c = next();
            if (c >= '0' && c <= '9') point = (point << 4) | (c - '0');
            else if (c >= 'a' && c <= 'f') point = (point << 4) | (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') point = (point << 4) | (c - 'A' + 10);
            else return std::nullopt;
            ++index_;
        }
        return point;
    }

    std::optional<char32_t> unicodeEscape() {
        const auto first = hexPoint();
        if (!first || lowSurrogate(*first)) return std::nullopt;
        if (!highSurrogate(*first)) return first;
        if (!takeWord("\\u")) return std::nullopt;
        const auto second = hexPoint();
        if (!second || !lowSurrogate(*second)) return std::nullopt;
        return surrogatePair(*first, *second);
    }

    std::optional<char32_t> escape() {
        if (index_ == input_.size()) return std::nullopt;
        switch (input_[index_++]) {
        case '"': return '"';
        case '\\': return '\\';
        case '/': return '/';
        case 'b': return '\b';
        case 'f': return '\f';
        case 'n': return '\n';
        case 'r': return '\r';
        case 't': return '\t';
        case 'u': return unicodeEscape();
        default: return std::nullopt;
        }
    }

    std::optional<std::wstring> string() {
        if (!take('"')) return std::nullopt;
        std::wstring result;
        while (index_ < input_.size()) {
            if (take('"')) return result;
            std::optional<char32_t> point;
            if (take('\\')) {
                point = escape();
            } else {
                point = readUtf8(input_, index_);
                if (point && *point < 0x20) return std::nullopt;
            }
            if (!point) return std::nullopt;
            appendWide(result, *point);
        }
        return std::nullopt;
    }

    bool digits() {
        const auto first = index_;
        while (next() >= '0' && next() <= '9') ++index_;
        return index_ != first;
    }

    std::optional<double> number() {
        const auto first = index_;
        take('-');
        if (!take('0') && !digits()) return std::nullopt;
        if (take('.') && !digits()) return std::nullopt;
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            if (!digits()) return std::nullopt;
        }
        const auto end = input_.data() + index_;
        double value = 0;
        const auto parsed = std::from_chars(input_.data() + first, end, value);
        if (parsed.ec != std::errc() || parsed.ptr != end || !std::isfinite(value)) return std::nullopt;
        return value;
    }

    std::optional<Layout::Value> array() {
        std::vector<double> result;
        space();
        if (take(']')) return Layout::Value{std::move(result)};
        for (;;) {
            const auto element = number();
            if (!element) return std::nullopt;
            result.push_back(*element);
            space();
            if (take(']')) return Layout::Value{std::move(result)};
            if (!take(',')) return std::nullopt;
            space();
        }
    }

    std::optional<Layout::Value> value() {
        if (take('[')) return array();
        if (next() == '"') {
            if (auto text = string()) return Layout::Value{std::move(*text)};
            return std::nullopt;
        }
        if (takeWord("true")) return Layout::Value{true};
        if (takeWord("false")) return Layout::Value{false};
        if (takeWord("null")) return Layout::Value{std::monostate{}};
        if (const auto numeric = number()) return Layout::Value{*numeric};
        return std::nullopt;
    }

public:
    explicit Parser(std::string_view input) : input_(input) {}

    std::optional<Layout> parse() {
        Layout result;
        takeWord("\xef\xbb\xbf");
        space();
        if (!take('{')) return std::nullopt;
        result.objectStart_ = index_;
        space();
        if (!take('}')) {
            for (;;) {
                auto key = string();
                if (!key) return std::nullopt;
                space();
                if (!take(':')) return std::nullopt;
                space();
                const auto valueStart = index_;
                auto entry = value();
                if (!entry) return std::nullopt;
                if (*key == L"profileName") {
                    const auto name = std::get_if<std::wstring>(&*entry);
                    if (!name || !quoteName(*name)) return std::nullopt;
                    result.name = *name;
                    result.nameStart_ = valueStart;
                    result.nameEnd_ = index_;
                }
                if (!result.fields_.emplace(std::move(*key), std::move(*entry)).second) return std::nullopt;
                space();
                if (take('}')) break;
                if (!take(',')) return std::nullopt;
                space();
            }
        }
        space();
        if (index_ != input_.size()) return std::nullopt;
        result.source = input_;
        return result;
    }
};
} // namespace detail

inline std::optional<Layout> parse(std::string_view input) {
    return input.size() <= maxBytes ? detail::Parser(input).parse() : std::nullopt;
}

inline std::optional<Layout> read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    std::string bytes(maxBytes + 1, '\0');
    file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (file.bad()) return std::nullopt;
    bytes.resize(static_cast<std::size_t>(file.gcount()));
    return parse(bytes);
}
} // namespace profileFile
