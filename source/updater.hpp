#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include "json.hpp"
#include "preferences.hpp"

namespace star {

constexpr const char *UPDATE_REPO = "KothyNess/StarDockBN";
constexpr const char *UPDATE_FALLBACK_URL = "https://github.com/KothyNess/StarDockBN/releases/latest";
constexpr const char *UPDATE_SAFE_URL_PREFIX = "https://github.com/KothyNess/StarDockBN/";

struct UpdateResult {
    bool networkOk = false;
    bool hasUpdate = false;
    Str latestTag;
    Str releaseUrl;
};

inline Str utf8ToWideUpdate(const std::string &s) {
    if (s.empty()) {
        return {};
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) {
        return {};
    }
    Str w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

inline bool parseLatestReleaseJson(std::string_view body, std::string_view currentVersion,
                                   UpdateResult &out) {
    Json root;
    if (!Json::parse(body, root) || !root.isObject()) {
        return false;
    }
    if (const auto *draft = root.find("draft"); draft && draft->isBool() && draft->bval) {
        out.networkOk = true;
        out.hasUpdate = false;
        return true;
    }
    if (const auto *pre = root.find("prerelease"); pre && pre->isBool() && pre->bval) {
        out.networkOk = true;
        out.hasUpdate = false;
        return true;
    }
    const auto *tag = root.find("tag_name");
    if (!tag || !tag->isString() || tag->sval.empty()) {
        return false;
    }
    std::string cleanTag = sanitizeReleaseTag(tag->sval);
    if (cleanTag.empty()) {
        return false;
    }
    out.networkOk = true;
    out.latestTag = utf8ToWideUpdate(cleanTag);
    std::string url = UPDATE_FALLBACK_URL;
    if (const auto *html = root.find("html_url");
        html && html->isString() && isSafeReleaseUrl(html->sval, UPDATE_SAFE_URL_PREFIX)) {
        url = html->sval;
    }
    out.releaseUrl = utf8ToWideUpdate(url);
    out.hasUpdate = isNewerVersion(currentVersion, cleanTag);
    return true;
}

// Silently queries GitHub Releases API over HTTPS using WinHTTP (automatically respects Windows proxy).
inline UpdateResult checkLatestRelease(std::string_view currentVersion) {
    UpdateResult res;
    Str ua = L"StarDockBN/" + utf8ToWideUpdate(std::string(currentVersion));
    HINTERNET hSess = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSess) {
        return res;
    }
    WinHttpSetTimeouts(hSess, 5000, 5000, 5000, 8000);
    DWORD secProto = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | 0x00002000u; // TLS 1.2 + TLS 1.3
    WinHttpSetOption(hSess, WINHTTP_OPTION_SECURE_PROTOCOLS, &secProto, sizeof(secProto));

    HINTERNET hConn = WinHttpConnect(hSess, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConn) {
        WinHttpCloseHandle(hSess);
        return res;
    }

    Str apiPath = L"/repos/" + utf8ToWideUpdate(UPDATE_REPO) + L"/releases/latest";
    HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", apiPath.c_str(), nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hReq) {
        WinHttpCloseHandle(hConn);
        WinHttpCloseHandle(hSess);
        return res;
    }
    DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));

    const wchar_t *hdrs = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
    WinHttpAddRequestHeaders(hReq, hdrs, (DWORD)wcslen(hdrs), WINHTTP_ADDREQ_FLAG_ADD);

    bool sent = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                                   0) &&
                WinHttpReceiveResponse(hReq, nullptr);
    if (sent) {
        DWORD status = 0, stSz = sizeof(status);
        if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                                &status, &stSz, nullptr) &&
            status == 200) {
            std::string body;
            body.reserve(8192);
            for (;;) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(hReq, &avail) || avail == 0) {
                    break;
                }
                if (body.size() + avail > 262144) {
                    break;
                }
                size_t prev = body.size();
                body.resize(prev + avail);
                DWORD got = 0;
                if (!WinHttpReadData(hReq, body.data() + prev, avail, &got)) {
                    body.resize(prev);
                    break;
                }
                body.resize(prev + got);
            }
            parseLatestReleaseJson(body, currentVersion, res);
        }
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSess);
    return res;
}

} // namespace star
