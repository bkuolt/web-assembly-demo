/**
 * @file NetworkFetcher.cpp
 * @brief Implementation of HTTP/HTTPS (libcurl / Emscripten Fetch), data:, file://, and local file fetching.
 */
#include "core/NetworkFetcher.hpp"
#include "core/Log.hpp"
#include "core/ThreadPool.hpp"
#include "core/Version.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <ranges>
#include <sstream>

#if defined(BGL_PLATFORM_WASM) && defined(__EMSCRIPTEN__)
#include <emscripten/fetch.h>
#elif defined(BGL_HAS_CURL)
#include <curl/curl.h>
#if defined(__linux__) || defined(__unix__)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif
#endif

#include "core/NetworkUriInternal.hpp"

namespace bgl::core {

using uri_detail::ContainsControlOrNul;
using uri_detail::ParseLocalFileUrlPath;
using uri_detail::StartsWithCaseInsensitive;
using uri_detail::TrimUriViewNoAlloc;

namespace {

#if defined(BGL_PLATFORM_WASM)
constexpr size_t kMaxAssetFileSize = 48ULL * 1024ULL * 1024ULL; // 48 MiB WASM safety limit
#else
constexpr size_t kMaxAssetFileSize = 256ULL * 1024ULL * 1024ULL; // 256 MiB native safety limit
#endif

thread_local bool t_allowLoopbackHttpForTests{false};

[[nodiscard]] Result<std::vector<uint8_t>> DecodeBase64(std::string_view encoded) {
    static constexpr std::array<int8_t, 256> kDecTable = []() constexpr {
        std::array<int8_t, 256> tab{};
        tab.fill(-1);
        for (int i{0}; i < 26; ++i) {
            tab[static_cast<size_t>('A') + static_cast<size_t>(i)] = static_cast<int8_t>(i);
            tab[static_cast<size_t>('a') + static_cast<size_t>(i)] = static_cast<int8_t>(i + 26);
        }
        for (int i{0}; i < 10; ++i) {
            tab[static_cast<size_t>('0') + static_cast<size_t>(i)] = static_cast<int8_t>(i + 52);
        }
        tab[static_cast<size_t>('+')] = 62;
        tab[static_cast<size_t>('/')] = 63;
        tab[static_cast<size_t>('-')] = 62;
        tab[static_cast<size_t>('_')] = 63;
        return tab;
    }();

    constexpr size_t kMaxBase64EncodedBytes{4u * ((kMaxAssetFileSize / 3u) + 2u)};
    if (encoded.size() > kMaxBase64EncodedBytes) {
        return std::unexpected("Base64 data URI exceeds maximum allowed asset size");
    }

    std::vector<uint8_t> out{};
    out.reserve((encoded.size() / 4u + 1u) * 3u);

    uint32_t val{0};
    int valb{-8};
    for (unsigned char c : encoded) {
        if (std::isspace(c))
            continue;
        if (c == '=')
            break;
        const int8_t decoded{kDecTable[c]};
        if (decoded == -1) {
            return std::unexpected("Invalid character encountered in base64 data URI");
        }
        val = (val << 6) | static_cast<uint32_t>(decoded);
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<uint8_t>((val >> valb) & 0xFFu));
            valb -= 8;
        }
    }
    return out;
}

#if defined(BGL_HAS_CURL)
void EnsureCurlGlobalInitialized() {
    static struct CurlGlobalGuard {
        CurlGlobalGuard() { curl_global_init(CURL_GLOBAL_DEFAULT); }
        ~CurlGlobalGuard() { curl_global_cleanup(); }
    } s_curlGuard{};
    (void)s_curlGuard;
}

#if defined(__linux__) || defined(__unix__)
[[nodiscard]] bool IsBlockedIpv4HostOrder(uint32_t ip, bool allowLoopback) noexcept {
    if ((ip & 0xFF000000u) == 0x7F000000u) { // 127.0.0.0/8 (Loopback)
        return !allowLoopback;
    }
    return (ip & 0xFF000000u) == 0x00000000u || // 0.0.0.0/8 (this network)
           (ip & 0xFF000000u) == 0x0A000000u || // 10.0.0.0/8 (RFC1918)
           (ip & 0xFFC00000u) == 0x64400000u || // 100.64.0.0/10 (CGNAT)
           (ip & 0xFFFF0000u) == 0xA9FE0000u || // 169.254.0.0/16 (Link-local / IMDS)
           (ip & 0xFFF00000u) == 0xAC100000u || // 172.16.0.0/12 (RFC1918)
           (ip & 0xFFFF0000u) == 0xC0000000u || // 192.0.0.0/24 (IETF)
           (ip & 0xFFFF0000u) == 0xC0A80000u || // 192.168.0.0/16 (RFC1918)
           (ip & 0xFFFE0000u) == 0xC6120000u || // 198.18.0.0/15 (Benchmark)
           (ip >= 0xE0000000u);                 // 224.0.0.0/4 multicast + 240.0.0.0/4 reserved
}

[[nodiscard]] bool IsBlockedSocketAddress(const struct sockaddr* addr, bool allowLoopback) noexcept {
    if (!addr) {
        return true;
    }
    if (addr->sa_family == AF_INET) {
        const auto* sin{reinterpret_cast<const struct sockaddr_in*>(addr)};
        return IsBlockedIpv4HostOrder(ntohl(sin->sin_addr.s_addr), allowLoopback);
    }
    if (addr->sa_family == AF_INET6) {
        const auto* sin6{reinterpret_cast<const struct sockaddr_in6*>(addr)};
        const uint8_t* b{sin6->sin6_addr.s6_addr};
        bool prefixZero12{true};
        for (size_t i{0}; i < 12u; ++i) {
            if (b[i] != 0u) {
                prefixZero12 = false;
                break;
            }
        }
        if (prefixZero12) {
            const uint32_t tail{(static_cast<uint32_t>(b[12]) << 24u) | (static_cast<uint32_t>(b[13]) << 16u) |
                                (static_cast<uint32_t>(b[14]) << 8u) | static_cast<uint32_t>(b[15])};
            if (tail == 0u) {
                return true; // ::
            }
            if (tail == 1u) {
                return !allowLoopback; // ::1
            }
            return true; // Deprecated IPv4-compatible IPv6 ::0.0.0.0/96
        }
        if ((b[0] & 0xFEu) == 0xFCu ||                                      // fc00::/7 ULA
            (b[0] == 0xFEu && (b[1] & 0xC0u) == 0x80u) ||                   // fe80::/10 link-local
            b[0] == 0xFFu ||                                                // ff00::/8 multicast
            (b[0] == 0x20u && b[1] == 0x02u) ||                             // 2002::/16 6to4
            (b[0] == 0x20u && b[1] == 0x01u && b[2] == 0u && b[3] == 0u)) { // 2001::/32 Teredo
            return true;
        }
        // NAT64: 64:ff9b::/96 and local-use 64:ff9b:1::/48
        if (b[0] == 0x00u && b[1] == 0x64u && b[2] == 0xFFu && b[3] == 0x9Bu) {
            if (b[4] == 0x00u && b[5] == 0x01u) {
                return true;
            }
            bool nat64WellKnownZero{true};
            for (size_t i{4}; i < 12u; ++i) {
                if (b[i] != 0u) {
                    nat64WellKnownZero = false;
                    break;
                }
            }
            if (nat64WellKnownZero) {
                const uint32_t v4Host{(static_cast<uint32_t>(b[12]) << 24u) | (static_cast<uint32_t>(b[13]) << 16u) |
                                      (static_cast<uint32_t>(b[14]) << 8u) | static_cast<uint32_t>(b[15])};
                return IsBlockedIpv4HostOrder(v4Host, allowLoopback);
            }
        }
        // IPv4-mapped IPv6 ::ffff:0:0/96
        bool v4Mapped{b[10] == 0xFFu && b[11] == 0xFFu};
        for (size_t i{0}; i < 10u; ++i) {
            if (b[i] != 0u) {
                v4Mapped = false;
                break;
            }
        }
        if (v4Mapped) {
            const uint32_t v4Host{(static_cast<uint32_t>(b[12]) << 24u) | (static_cast<uint32_t>(b[13]) << 16u) |
                                  (static_cast<uint32_t>(b[14]) << 8u) | static_cast<uint32_t>(b[15])};
            return IsBlockedIpv4HostOrder(v4Host, allowLoopback);
        }
        return false;
    }
    return true;
}

curl_socket_t CurlOpenSocketCallback(void* clientp, curlsocktype purpose, struct curl_sockaddr* address) {
    const bool allowLoopback = clientp != nullptr && *static_cast<const bool*>(clientp);
    if (purpose != CURLSOCKTYPE_IPCXN || !address || IsBlockedSocketAddress(&address->addr, allowLoopback)) {
        return CURL_SOCKET_BAD;
    }
    return ::socket(address->family, address->socktype, address->protocol);
}
#endif

[[nodiscard]] bool HasUrlCredentials(std::string_view url) noexcept {
    const size_t schemePos = url.find("://");
    if (schemePos == std::string_view::npos) {
        return false;
    }
    std::string_view authority = url.substr(schemePos + 3u);
    const size_t delim = authority.find_first_of("/?#");
    if (delim != std::string_view::npos) {
        authority = authority.substr(0, delim);
    }
    return authority.find('@') != std::string_view::npos;
}

[[nodiscard]] bool IsLoopbackHttpLiteral(std::string_view url) noexcept {
    if (!StartsWithCaseInsensitive(url, "http://")) {
        return false;
    }
    std::string_view host = url.substr(7);
    const size_t slashPos = host.find_first_of("/?#");
    if (slashPos != std::string_view::npos) {
        host = host.substr(0, slashPos);
    }
    if (host.starts_with('[')) {
        const size_t endBracket = host.find(']');
        if (endBracket == std::string_view::npos) {
            return false;
        }
        const std::string_view afterBracket = host.substr(endBracket + 1u);
        if (!afterBracket.empty() && afterBracket.front() != ':') {
            return false;
        }
        host = host.substr(0, endBracket + 1u);
    } else if (const size_t colonPos = host.rfind(':'); colonPos != std::string_view::npos) {
        host = host.substr(0, colonPos);
    }
    return (host.size() == 9u && StartsWithCaseInsensitive(host, "127.0.0.1")) ||
           (host.size() == 9u && StartsWithCaseInsensitive(host, "localhost")) || host == "[::1]";
}

size_t CurlWriteCallback(void* contents, size_t size, size_t nmemb, void* userp) {
    auto* buffer{static_cast<std::vector<uint8_t>*>(userp)};
    const size_t remaining{buffer->size() < kMaxAssetFileSize ? (kMaxAssetFileSize - buffer->size()) : 0};
    if (nmemb > 0 && size > remaining / nmemb) {
        return 0; // Exceeded limit or multiplication overflow; abort download safely with CURLE_WRITE_ERROR
    }
    const size_t totalBytes{size * nmemb};
    const auto* bytePtr{static_cast<const uint8_t*>(contents)};
    buffer->insert(buffer->end(), bytePtr, bytePtr + totalBytes);
    return totalBytes;
}

struct CurlProgressContext {
    const FetchProgressCallback* callback{nullptr};
    bool cancelled{false};
    std::chrono::steady_clock::time_point lastReport{};
};

int CurlXferInfoCallback(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t /*ultotal*/,
                         curl_off_t /*ulnow*/) {
    auto* ctx{static_cast<CurlProgressContext*>(clientp)};
    if (!ctx || !ctx->callback || !(*ctx->callback)) {
        return 0;
    }
    const auto now = std::chrono::steady_clock::now();
    const bool finished = (dltotal > 0 && dlnow >= dltotal);
    if (!finished && (now - ctx->lastReport) < std::chrono::milliseconds(30)) {
        return 0;
    }
    ctx->lastReport = now;
    const size_t received = (dlnow > 0) ? static_cast<size_t>(dlnow) : 0u;
    const size_t total = (dltotal > 0) ? static_cast<size_t>(dltotal) : 0u;
    if (!(*ctx->callback)(FetchProgress{.bytesReceived = received, .totalBytes = total})) {
        ctx->cancelled = true;
        return 1;
    }
    return 0;
}
#endif

[[nodiscard]] Result<std::vector<uint8_t>> ReadLocalFileBytes(const std::filesystem::path& filePath,
                                                              const FetchProgressCallback& progressCb = {}) {
    std::error_code ec{};
    if (!std::filesystem::exists(filePath, ec) || !std::filesystem::is_regular_file(filePath, ec)) {
        return std::unexpected("File does not exist or is not a regular file: " + filePath.string());
    }

    std::ifstream file{filePath, std::ios::binary | std::ios::ate};
    if (!file.is_open()) {
        return std::unexpected("Failed to open local file: " + filePath.string());
    }

    const std::streamsize size{file.tellg()};
    if (size < 0) {
        return std::unexpected("Failed to determine size of local file: " + filePath.string());
    }
    if (static_cast<uint64_t>(size) > kMaxAssetFileSize) {
        return std::unexpected("Local file exceeds maximum allowed asset size: " + filePath.string());
    }
    file.seekg(0, std::ios::beg);

    const size_t totalBytes{static_cast<size_t>(size)};
    std::vector<uint8_t> buffer(totalBytes);
    if (totalBytes == 0) {
        if (progressCb && !progressCb(FetchProgress{.bytesReceived = 0, .totalBytes = 0})) {
            return std::unexpected("Loading cancelled");
        }
        return buffer;
    }

    if (!progressCb) {
        if (!file.read(reinterpret_cast<char*>(buffer.data()), size)) {
            return std::unexpected("Failed to read local file: " + filePath.string());
        }
        return buffer;
    }

    constexpr size_t kChunkBytes = 512ULL * 1024ULL;
    size_t offset{0};
    while (offset < totalBytes) {
        const size_t toRead{std::min(kChunkBytes, totalBytes - offset)};
        if (!file.read(reinterpret_cast<char*>(buffer.data() + offset), static_cast<std::streamsize>(toRead))) {
            return std::unexpected("Failed to read local file: " + filePath.string());
        }
        offset += toRead;
        if (!progressCb(FetchProgress{.bytesReceived = offset, .totalBytes = totalBytes})) {
            return std::unexpected("Loading cancelled");
        }
    }
    return buffer;
}

} // namespace

NetworkFetcher::ScopedAllowLoopbackHttpForTests::ScopedAllowLoopbackHttpForTests() noexcept
    : prev_{t_allowLoopbackHttpForTests} {
    t_allowLoopbackHttpForTests = true;
}

NetworkFetcher::ScopedAllowLoopbackHttpForTests::~ScopedAllowLoopbackHttpForTests() {
    t_allowLoopbackHttpForTests = prev_;
}

bool NetworkFetcher::IsCurlSupported() noexcept {
#if defined(BGL_HAS_CURL) || (defined(BGL_PLATFORM_WASM) && defined(__EMSCRIPTEN__))
    return true;
#else
    return false;
#endif
}

Result<std::vector<uint8_t>> NetworkFetcher::FetchSync(std::string_view url) {
    return FetchSync(url, FetchProgressCallback{});
}

Result<std::vector<uint8_t>> NetworkFetcher::FetchSync(std::string_view url, const FetchProgressCallback& progressCb) {
    const std::string cleanedUri{SanitizeUri(url)};
    if (cleanedUri.empty()) {
        return std::unexpected("Cannot fetch empty URI");
    }
    if (ContainsControlOrNul(cleanedUri)) {
        return std::unexpected("Rejected URI containing control or NUL characters");
    }

    // 1. RFC 2397 inline data:[<mediatype>][;base64],<data>
    if (IsDataUri(cleanedUri)) {
        const size_t commaPos{cleanedUri.find(',')};
        if (commaPos == std::string::npos) {
            return std::unexpected("Malformed data: URI (missing comma separator)");
        }
        const std::string_view header{std::string_view{cleanedUri}.substr(5, commaPos - 5)};
        const std::string_view payload{std::string_view{cleanedUri}.substr(commaPos + 1)};

        const bool isBase64{header.find(";base64") != std::string_view::npos ||
                            header.find(";BASE64") != std::string_view::npos};
        if (isBase64) {
            return DecodeBase64(payload);
        }
        const std::string decoded{DecodeUrlPercent(payload)};
        if (decoded.size() > kMaxAssetFileSize) {
            return std::unexpected("Decoded data: URI exceeds maximum allowed asset size");
        }
        return std::vector<uint8_t>{decoded.begin(), decoded.end()};
    }

    // 2. Local file:// URI
    if (IsFileUrl(cleanedUri)) {
        auto parsedFile = ParseLocalFileUrlPath(cleanedUri);
        if (!parsedFile) {
            return std::unexpected(parsedFile.error());
        }
        return ReadLocalFileBytes(std::filesystem::path{*parsedFile}, progressCb);
    }

    // 3. Remote HTTP / HTTPS URL (HTTPS required for remote transfers)
    if (IsHttpUrl(cleanedUri)) {
        if (HasUrlCredentials(cleanedUri)) {
            return std::unexpected("Rejected HTTP(S) URL containing embedded credentials");
        }
        const bool allowLoopbackTest = t_allowLoopbackHttpForTests;
        const bool isAllowedTestHttp = allowLoopbackTest && IsLoopbackHttpLiteral(cleanedUri);
        if (!StartsWithCaseInsensitive(cleanedUri, "https://") && !isAllowedTestHttp) {
            return std::unexpected("Rejected insecure cleartext http:// URL (https:// required): " + cleanedUri);
        }
#if defined(BGL_PLATFORM_WASM) && defined(__EMSCRIPTEN__)
        emscripten_fetch_attr_t attr{};
        emscripten_fetch_attr_init(&attr);
        std::strcpy(attr.requestMethod, "GET");
        attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY | EMSCRIPTEN_FETCH_SYNCHRONOUS;

        emscripten_fetch_t* fetch{emscripten_fetch(&attr, cleanedUri.c_str())};
        if (!fetch) {
            return std::unexpected("Emscripten fetch failed to initialize for URL: " + cleanedUri);
        }
        if (fetch->status >= 200 && fetch->status < 300 && fetch->data && fetch->numBytes > 0 &&
            static_cast<uint64_t>(fetch->numBytes) <= kMaxAssetFileSize) {
            const auto* bytePtr{reinterpret_cast<const uint8_t*>(fetch->data)};
            std::vector<uint8_t> buffer{bytePtr, bytePtr + fetch->numBytes};
            emscripten_fetch_close(fetch);
            return buffer;
        }
        const uint16_t status{fetch->status};
        emscripten_fetch_close(fetch);
        return std::unexpected("HTTP request failed or exceeded size cap (status " + std::to_string(status) +
                               ") for URL: " + cleanedUri);

#elif defined(BGL_HAS_CURL)
        EnsureCurlGlobalInitialized();

        std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl{curl_easy_init(), &curl_easy_cleanup};
        if (!curl) {
            return std::unexpected("Failed to initialize libcurl easy handle");
        }

        std::vector<uint8_t> responseBuffer{};
        responseBuffer.reserve(64 * 1024);

        std::array<char, CURL_ERROR_SIZE> errBuf{};
        errBuf.fill('\0');

        curl_easy_setopt(curl.get(), CURLOPT_URL, cleanedUri.c_str());
        curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, CurlWriteCallback);
        curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &responseBuffer);
        curl_easy_setopt(curl.get(), CURLOPT_ERRORBUFFER, errBuf.data());
        curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl.get(), CURLOPT_MAXREDIRS, 5L);
#if defined(__linux__) || defined(__unix__)
        bool sockAllowLoopback = allowLoopbackTest;
        curl_easy_setopt(curl.get(), CURLOPT_OPENSOCKETFUNCTION, CurlOpenSocketCallback);
        curl_easy_setopt(curl.get(), CURLOPT_OPENSOCKETDATA, &sockAllowLoopback);
#endif
#if defined(CURLOPT_PROTOCOLS_STR) && defined(CURLOPT_REDIR_PROTOCOLS_STR)
        curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, isAllowedTestHttp ? "http,https" : "https");
        curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS_STR, "https");
#elif defined(CURLOPT_PROTOCOLS) && defined(CURLOPT_REDIR_PROTOCOLS)
        curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS,
                         isAllowedTestHttp ? (CURLPROTO_HTTP | CURLPROTO_HTTPS) : CURLPROTO_HTTPS);
        curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
#endif
        curl_easy_setopt(curl.get(), CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl.get(), CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(curl.get(), CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
        curl_easy_setopt(curl.get(), CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(kMaxAssetFileSize));
        curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
        const std::string userAgent = std::string("bgl-engine/") + std::string(kEngineVersion) + " (libcurl)";
        curl_easy_setopt(curl.get(), CURLOPT_USERAGENT, userAgent.c_str());
        curl_easy_setopt(curl.get(), CURLOPT_ACCEPT_ENCODING, "");
        curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, 120L);
        curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_LIMIT, 1024L);
        curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_TIME, 30L);

        CurlProgressContext progressCtx{&progressCb, false, std::chrono::steady_clock::now()};
        if (progressCb) {
            if (!progressCb(FetchProgress{.bytesReceived = 0, .totalBytes = 0})) {
                return std::unexpected("Download cancelled");
            }
            curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, CurlXferInfoCallback);
            curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, &progressCtx);
        }

        BGL_LOG_INFO("[NetworkFetcher] Downloading via libcurl: '{}'", SanitizeForLog(cleanedUri));
        const CURLcode res{curl_easy_perform(curl.get())};
        if (res != CURLE_OK) {
            if (progressCtx.cancelled || res == CURLE_ABORTED_BY_CALLBACK) {
                return std::unexpected("Download cancelled");
            }
            const std::string detail{errBuf[0] != '\0' ? errBuf.data() : curl_easy_strerror(res)};
            return std::unexpected("libcurl download failed for '" + cleanedUri + "': " + detail);
        }

        long httpCode{0};
        curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &httpCode);

        if (httpCode < 200 || httpCode >= 300) {
            return std::unexpected("HTTP error " + std::to_string(httpCode) + " when fetching URL: " + cleanedUri);
        }

        if (progressCb) {
            (void)progressCb(
                FetchProgress{.bytesReceived = responseBuffer.size(), .totalBytes = responseBuffer.size()});
        }

        BGL_LOG_INFO("[NetworkFetcher] Downloaded {} bytes ({:.2f} MB) from '{}' (HTTP {})", responseBuffer.size(),
                     static_cast<double>(responseBuffer.size()) / (1024.0 * 1024.0), SanitizeForLog(cleanedUri),
                     httpCode);
        return responseBuffer;
#else
        return std::unexpected("HTTP/HTTPS URL fetching is not enabled in this build: " + cleanedUri);
#endif
    }

    // 4. Local filesystem path (with automatic percent-decoding fallback)
    auto localRes = ReadLocalFileBytes(std::filesystem::path{cleanedUri}, progressCb);
    if (localRes) {
        return localRes;
    }
    if (cleanedUri.find('%') != std::string::npos) {
        const std::string decodedPath{DecodeUrlPercent(cleanedUri)};
        if (ContainsControlOrNul(decodedPath)) {
            return std::unexpected("Rejected local path containing control or NUL characters");
        }
        auto decodedRes = ReadLocalFileBytes(std::filesystem::path{decodedPath}, progressCb);
        if (decodedRes) {
            return decodedRes;
        }
    }
    return std::unexpected(localRes.error());
}

void NetworkFetcher::FetchAsync(std::string_view url, FetchCallback callback) {
#if defined(BGL_HAS_CURL)
    // Ensure static CurlGlobalGuard outlives ThreadPool's static workers (constructed earlier -> destroyed later).
    EnsureCurlGlobalInitialized();
#endif
    std::string urlStr{url};
    ThreadPool::Instance().Enqueue([url = std::move(urlStr), cb = std::move(callback)]() mutable {
        auto res = FetchSync(url);
        if (cb) {
            cb(std::move(res));
        }
    });
}

} // namespace bgl::core
