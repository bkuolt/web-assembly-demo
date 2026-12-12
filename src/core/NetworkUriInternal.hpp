/**
 * @file NetworkUriInternal.hpp
 * @brief Internal string/URI classification and normalization helpers shared by NetworkFetcher and NetworkUri.
 */
#ifndef BGL_CORE_NETWORK_URI_INTERNAL_HPP
#define BGL_CORE_NETWORK_URI_INTERNAL_HPP

#include "core/NetworkFetcher.hpp"
#include <algorithm>
#include <cctype>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace bgl::core::uri_detail {

[[nodiscard]] inline bool StartsWithCaseInsensitive(std::string_view str, std::string_view prefix) noexcept {
    if (str.size() < prefix.size())
        return false;
    return std::ranges::equal(str.substr(0, prefix.size()), prefix, [](unsigned char a, unsigned char b) noexcept {
        return std::tolower(a) == std::tolower(b);
    });
}

[[nodiscard]] inline int HexVal(char c) noexcept {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

[[nodiscard]] inline bool ContainsControlOrNul(std::string_view text) noexcept {
    for (unsigned char ch : text) {
        if (ch < 0x20u || ch == 0x7Fu) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline std::string NormalizeUrlPath(std::string_view path) {
    std::vector<std::string_view> segments{};
    const bool leadingSlash{!path.empty() && path.front() == '/'};
    const bool trailingSlash{path.size() > 1 && path.back() == '/'};

    size_t start{0};
    while (start <= path.size()) {
        const size_t pos{path.find('/', start)};
        const size_t len{(pos == std::string_view::npos) ? (path.size() - start) : (pos - start)};
        const std::string_view seg{path.substr(start, len)};

        if (seg == "..") {
            if (!segments.empty() && segments.back() != "..") {
                segments.pop_back();
            }
        } else if (!seg.empty() && seg != ".") {
            segments.push_back(seg);
        }

        if (pos == std::string_view::npos)
            break;
        start = pos + 1;
    }

    std::string result{};
    if (leadingSlash)
        result.push_back('/');
    for (size_t i{0}; i < segments.size(); ++i) {
        if (i > 0)
            result.push_back('/');
        result.append(segments[i]);
    }
    if (trailingSlash && (result.empty() || result.back() != '/')) {
        result.push_back('/');
    }
    if (result.empty() && leadingSlash) {
        return "/";
    }
    return result;
}

[[nodiscard]] inline std::string_view TrimUriViewNoAlloc(std::string_view s) noexcept {
    auto trimWs = [](std::string_view v) noexcept -> std::string_view {
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t' || v.front() == '\r' || v.front() == '\n')) {
            v.remove_prefix(1);
        }
        while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r' || v.back() == '\n')) {
            v.remove_suffix(1);
        }
        return v;
    };
    std::string_view cur = trimWs(s);
    if (cur.find('\n') != std::string_view::npos || cur.find('\r') != std::string_view::npos) {
        size_t pos{0};
        bool found{false};
        while (pos < cur.size()) {
            const size_t nl = cur.find_first_of("\r\n", pos);
            const std::string_view line =
                trimWs(cur.substr(pos, nl == std::string_view::npos ? cur.size() - pos : nl - pos));
            if (!line.empty() && line.front() != '#') {
                cur = line;
                found = true;
                break;
            }
            if (nl == std::string_view::npos) {
                break;
            }
            pos = nl + 1;
        }
        if (!found) {
            return {};
        }
    }
    if (cur.size() >= 2 && ((cur.front() == '"' && cur.back() == '"') || (cur.front() == '\'' && cur.back() == '\'') ||
                            (cur.front() == '<' && cur.back() == '>'))) {
        cur = trimWs(cur.substr(1, cur.size() - 2));
    }
    return cur;
}

[[nodiscard]] inline Result<std::string> ParseLocalFileUrlPath(std::string_view fileUrl) {
    if (!StartsWithCaseInsensitive(fileUrl, "file://")) {
        return std::string{fileUrl};
    }
    std::string_view rest = fileUrl.substr(7);
    if (!rest.empty() && rest.front() != '/') {
        const size_t slashPos = rest.find('/');
        if (slashPos == std::string_view::npos || !StartsWithCaseInsensitive(rest.substr(0, slashPos), "localhost") ||
            slashPos != 9u) {
            return std::unexpected("Rejected file:// URI with non-local authority");
        }
        rest.remove_prefix(slashPos);
    }
    std::string decodedPath{NetworkFetcher::DecodeUrlPercent(rest)};
    if (ContainsControlOrNul(decodedPath)) {
        return std::unexpected("Rejected file:// URI with control or NUL characters");
    }
    return decodedPath;
}

} // namespace bgl::core::uri_detail

#endif // BGL_CORE_NETWORK_URI_INTERNAL_HPP
