/**
 * @file NetworkUri.cpp
 * @brief URI classification, sanitization, percent-decoding, and safe subresource path resolution.
 */
#include "core/NetworkFetcher.hpp"
#include "core/NetworkUriInternal.hpp"
#include <filesystem>
#include <string>
#include <string_view>

namespace bgl::core {

using uri_detail::ContainsControlOrNul;
using uri_detail::HexVal;
using uri_detail::NormalizeUrlPath;
using uri_detail::StartsWithCaseInsensitive;
using uri_detail::TrimUriViewNoAlloc;

bool NetworkFetcher::IsHttpUrl(std::string_view uri) noexcept {
    const std::string_view cleaned{TrimUriViewNoAlloc(uri)};
    return StartsWithCaseInsensitive(cleaned, "http://") || StartsWithCaseInsensitive(cleaned, "https://");
}

bool NetworkFetcher::IsFileUrl(std::string_view uri) noexcept {
    const std::string_view cleaned{TrimUriViewNoAlloc(uri)};
    return StartsWithCaseInsensitive(cleaned, "file://");
}

bool NetworkFetcher::IsDataUri(std::string_view uri) noexcept {
    const std::string_view cleaned{TrimUriViewNoAlloc(uri)};
    return StartsWithCaseInsensitive(cleaned, "data:");
}

bool NetworkFetcher::IsUrl(std::string_view uri) noexcept {
    return IsHttpUrl(uri) || IsFileUrl(uri) || IsDataUri(uri);
}

std::string NetworkFetcher::SanitizeUri(std::string_view rawUri) {
    return std::string{TrimUriViewNoAlloc(rawUri)};
}

std::string NetworkFetcher::DecodeUrlPercent(std::string_view input) {
    std::string out{};
    out.reserve(input.size());
    for (size_t i{0}; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
            const int hi{HexVal(input[i + 1])};
            const int lo{HexVal(input[i + 2])};
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

std::string NetworkFetcher::ResolveRelativeUri(std::string_view baseUri, std::string_view relativeUri) {
    std::string cleanRel{SanitizeUri(relativeUri)};
    if (cleanRel.empty())
        return SanitizeUri(baseUri);

    // If relativeUri is already an absolute URL (http://, https://, file://, data:), return it directly
    if (IsUrl(cleanRel)) {
        return cleanRel;
    }

    const std::string cleanBase{SanitizeUri(baseUri)};
    if (cleanBase.empty() || IsDataUri(cleanBase)) {
        return cleanRel;
    }

    if (IsHttpUrl(cleanBase) || IsFileUrl(cleanBase)) {
        // Strip query and fragment from base URL before resolving relative path
        const size_t qPos{cleanBase.find_first_of("?#")};
        const std::string_view baseNoQuery{(qPos == std::string::npos) ? std::string_view{cleanBase}
                                                                       : std::string_view{cleanBase}.substr(0, qPos)};

        const size_t schemePos{baseNoQuery.find("://")};
        if (schemePos == std::string_view::npos) {
            return cleanRel;
        }
        const size_t authorityStart{schemePos + 3};
        const size_t pathStart{baseNoQuery.find('/', authorityStart)};

        const std::string_view origin{(pathStart == std::string_view::npos) ? baseNoQuery
                                                                            : baseNoQuery.substr(0, pathStart)};

        // Split relative URI into path and optional query/fragment
        const size_t relQueryPos{cleanRel.find_first_of("?#")};
        const std::string_view relPath{(relQueryPos == std::string::npos)
                                           ? std::string_view{cleanRel}
                                           : std::string_view{cleanRel}.substr(0, relQueryPos)};
        const std::string_view relSuffix{
            (relQueryPos == std::string::npos) ? std::string_view{} : std::string_view{cleanRel}.substr(relQueryPos)};

        if (!relPath.empty() && relPath.front() == '/') {
            return std::string{origin} + NormalizeUrlPath(relPath) + std::string{relSuffix};
        }

        std::string_view baseDirPath{"/"};
        if (pathStart != std::string_view::npos) {
            const size_t lastSlash{baseNoQuery.rfind('/')};
            if (lastSlash != std::string_view::npos && lastSlash >= pathStart) {
                baseDirPath = baseNoQuery.substr(pathStart, lastSlash - pathStart + 1);
            }
        }

        const std::string combinedPath{std::string{baseDirPath} + std::string{relPath}};
        return std::string{origin} + NormalizeUrlPath(combinedPath) + std::string{relSuffix};
    }

    // Local filesystem path resolution
    const std::filesystem::path relPath{cleanRel};
    if (relPath.is_absolute()) {
        return relPath.lexically_normal().string();
    }

    const std::filesystem::path basePath{cleanBase};
    const std::filesystem::path parentDir{basePath.parent_path()};
    if (parentDir.empty()) {
        return relPath.lexically_normal().string();
    }
    return (parentDir / relPath).lexically_normal().string();
}

Result<std::string> NetworkFetcher::ResolveExternalAssetUri(std::string_view baseUri, std::string_view relativeUri) {
    const std::string cleanRel{SanitizeUri(relativeUri)};
    if (cleanRel.empty()) {
        return std::unexpected("Empty external subresource URI");
    }
    if (ContainsControlOrNul(cleanRel)) {
        return std::unexpected("External URI contains invalid control or NUL characters");
    }

    const std::string cleanBase{SanitizeUri(baseUri)};
    std::string resolved{ResolveRelativeUri(cleanBase, cleanRel)};
    if (resolved.empty() || ContainsControlOrNul(resolved)) {
        return std::unexpected("Resolved external URI is invalid or contains control/NUL characters");
    }
    if (!IsDataUri(resolved) && ContainsControlOrNul(DecodeUrlPercent(resolved))) {
        return std::unexpected("Percent-decoded external URI contains invalid control or NUL characters");
    }

    if (IsHttpUrl(cleanBase)) {
        if (!IsHttpUrl(resolved) && !IsDataUri(resolved)) {
            return std::unexpected("Remote asset may only reference http(s):// or data: subresources");
        }
        if (StartsWithCaseInsensitive(cleanBase, "https://") && StartsWithCaseInsensitive(resolved, "http://")) {
            return std::unexpected("HTTPS asset may not downgrade subresource to plaintext http://");
        }
        return resolved;
    }

    if (cleanBase.empty() || IsDataUri(cleanBase) || StartsWithCaseInsensitive(cleanBase, "memory://")) {
        if (!IsDataUri(resolved)) {
            return std::unexpected("Inline data or memory-buffered asset may only reference data: subresources");
        }
        return resolved;
    }

    if (IsDataUri(resolved)) {
        return resolved;
    }

    if (IsHttpUrl(cleanRel) || IsHttpUrl(resolved)) {
        return std::unexpected("Local asset may not reference remote http(s):// subresources");
    }

    auto stripFileUrl = [](std::string_view s) -> Result<std::string> {
        if (!StartsWithCaseInsensitive(s, "file://")) {
            return std::string{s};
        }
        std::string_view rest = s.substr(7);
        if (!rest.empty() && rest.front() != '/') {
            const size_t slashPos = rest.find('/');
            if (slashPos != 9u || !StartsWithCaseInsensitive(rest.substr(0, slashPos), "localhost")) {
                return std::unexpected("Rejected file:// URI with non-local authority");
            }
            rest.remove_prefix(slashPos);
        }
        return NetworkFetcher::DecodeUrlPercent(rest);
    };

    if (!IsFileUrl(cleanBase) && IsFileUrl(cleanRel)) {
        return std::unexpected("Local filesystem asset may not use explicit file:// subresource");
    }
    if (!IsFileUrl(cleanBase) && std::filesystem::path{cleanRel}.is_absolute()) {
        return std::unexpected("Local filesystem asset subresource path must be relative");
    }

    auto baseFsRes = stripFileUrl(cleanBase);
    auto targetFsRes = stripFileUrl(resolved);
    if (!baseFsRes || !targetFsRes) {
        return std::unexpected(!baseFsRes ? baseFsRes.error() : targetFsRes.error());
    }

    std::error_code ec{};
    const std::filesystem::path rawParent{std::filesystem::path{*baseFsRes}.parent_path()};
    const std::filesystem::path baseDir{
        std::filesystem::weakly_canonical(rawParent.empty() ? std::filesystem::current_path(ec) : rawParent, ec)};
    const std::filesystem::path targetPath{std::filesystem::weakly_canonical(std::filesystem::path{*targetFsRes}, ec)};
    if (ec || baseDir.empty() || targetPath.empty()) {
        return std::unexpected("Failed to resolve canonical subresource path safely");
    }
    const std::filesystem::path relToBase{targetPath.lexically_relative(baseDir)};
    if (relToBase.empty() || relToBase == "." || *relToBase.begin() == ".." || relToBase.is_absolute()) {
        return std::unexpected("Rejected external subresource escaping asset base directory");
    }

    return resolved;
}

std::string NetworkFetcher::ExtractDisplayName(std::string_view uri) {
    const std::string cleaned{SanitizeUri(uri)};
    if (cleaned.empty())
        return "None";
    if (IsDataUri(cleaned))
        return "EmbeddedData";

    const size_t qPos{cleaned.find_first_of("?#")};
    std::string_view withoutQuery{(qPos == std::string::npos) ? std::string_view{cleaned}
                                                              : std::string_view{cleaned}.substr(0, qPos)};

    while (withoutQuery.size() > 1 && (withoutQuery.back() == '/' || withoutQuery.back() == '\\')) {
        withoutQuery.remove_suffix(1);
    }

    const size_t lastSlash{withoutQuery.find_last_of("/\\")};
    const std::string_view filename{(lastSlash == std::string_view::npos) ? withoutQuery
                                                                          : withoutQuery.substr(lastSlash + 1)};

    const std::string decoded{DecodeUrlPercent(filename)};
    return decoded.empty() ? cleaned : decoded;
}

} // namespace bgl::core
