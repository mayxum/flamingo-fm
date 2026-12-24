// Where each service's window may go. No Windows here, so that test/unit.cpp can check it by itself.
#pragma once
#include <algorithm>
#include <string>
#include <wchar.h>
#include <vector>

namespace sites {
// hosts: ".site.com" is the site and everything under it, "accounts.google." is any country's Google sign-in.
struct Service { const wchar_t *id, *name, *home, *sign_in; std::vector<std::wstring> hosts; };
static const Service SERVICE[3] = {
    {L"youtube", L"YouTube Music", L"https://music.youtube.com/", L"https://accounts.google.com/ServiceLogin?service=youtube&continue=https%3A%2F%2Fwww.youtube.com%2Fsignin%3Faction_handle_signin%3Dtrue%26app%3Ddesktop%26next%3Dhttps%253A%252F%252Fmusic.youtube.com%252F",
        {L".youtube.com", L".google.com", L"accounts.google."}},
    {L"spotify", L"Spotify", L"https://open.spotify.com/", L"https://accounts.spotify.com/login?continue=https%3A%2F%2Fopen.spotify.com%2F",
        {L".spotify.com", L"accounts.google.", L"accounts.youtube.com", L"appleid.apple.com", L".facebook.com"}}, // Spotify's own other ways to sign in. Google's goes past accounts.youtube.com
    {L"apple", L"Apple Music", L"https://music.apple.com/", nullptr, {L".apple.com"}}, // signs in on its own page
};

// The host of an https address, in small letters, or nothing. What stands before an @ is not the host.
static inline std::wstring host_of(const wchar_t *uri) {
    if (!uri || wcsncmp(uri, L"https://", 8)) return L"";
    std::wstring h = uri + 8;
    h.resize(std::min(h.size(), h.find_first_of(L"/?#\\")));
    const size_t at = h.rfind(L'@');
    if (at != std::wstring::npos) h.erase(0, at + 1);
    h.resize(std::min(h.size(), h.find(L':')));
    for (wchar_t &c : h) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c + 32);
    return h;
}
// The part after the host, without what follows ? or #: that can hold secrets.
static inline std::wstring path_of(const wchar_t *uri) {
    if (host_of(uri).empty()) return L"";
    std::wstring s = uri + 8;
    s.resize(std::min(s.size(), s.find_first_of(L"?#")));
    const size_t slash = s.find(L'/');
    return slash == std::wstring::npos ? L"/" : s.substr(slash);
}
static inline bool allowed(const Service &s, const std::wstring &host) {
    for (const std::wstring &a : s.hosts) {
        if (a[0] == L'.') {
            if (host == a.substr(1) || (host.size() > a.size() && !host.compare(host.size() - a.size(), a.size(), a))) return true;
        } else if (a.back() == L'.') { // a country's ending: com, de, co.uk, com.br
            if (host.compare(0, a.size(), a)) continue;
            const std::wstring end = host.substr(a.size());
            const size_t dot = end.find(L'.');
            if (end == L"com" || (end.size() == 2 && dot == std::wstring::npos) || (dot != std::wstring::npos && end.size() == dot + 3 && (end.substr(0, dot) == L"co" || end.substr(0, dot) == L"com"))) return true;
        } else if (host == a) return true;
    }
    return false;
}
static inline bool is_music(const Service &s, const wchar_t *uri) { return uri && !wcsncmp(uri, s.home, wcslen(s.home)); }
// Pages of the account itself. Some sign-ins end there instead of at the music.
static inline bool after_sign_in(const Service &s, const wchar_t *uri) {
    const std::wstring host = host_of(uri), path = path_of(uri);
    auto ends = [&](const std::wstring &e) { return path.size() >= e.size() && !path.compare(path.size() - e.size(), e.size(), e); };
    if (std::wstring(s.id) == L"spotify") return (host == L"accounts.spotify.com" && (ends(L"/status") || ends(L"/status/"))) || (host == L"www.spotify.com" && path.find(L"/account/") != std::wstring::npos);
    return host == L"myaccount.google.com" && std::wstring(s.id) == L"youtube";
}
}
