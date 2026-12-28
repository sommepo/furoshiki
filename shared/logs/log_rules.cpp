// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "logs/log_rules.h"

#include <algorithm>
#include <initializer_list>
#include <unordered_map>
#include <vector>
#include "text/unicode.h"

// Read by hand and not with std::regex, which recurses for every character and can end the
// program on a long line.

namespace Logs {
namespace {

constexpr std::string_view Hidden = "[hidden]";
constexpr std::string_view None = {};
using Words = std::initializer_list<std::string_view>;

bool Space(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

bool Digit(char c) {
    return c >= '0' && c <= '9';
}

bool WordPart(char c) {
    return Digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

std::string AsciiLower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

bool HasOneOf(std::string_view text, Words words) {
    return std::any_of(words.begin(), words.end(), [&](std::string_view word) { return text.find(word) != text.npos; });
}

bool EndsWithOneOf(std::string_view text, Words words) {
    return std::any_of(words.begin(), words.end(), [&](std::string_view word) { return text.ends_with(word); });
}

std::string_view Trimmed(std::string_view text) {
    while (!text.empty() && Space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && Space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

// ---- Secrets in settings ----

bool SecretName(std::string_view name) {
    return HasOneOf(name, {"token", "password", "passwd", "secret", "apikey", "api_key", "auth"}) ||
           EndsWithOneOf(name, {"_key", "code"}) || name == "key";
}

/// An Anki note's field that an address is written to ("reader_anki_address_field") is no address.
bool AddressName(std::string_view name) {
    return !name.ends_with("_field") && (HasOneOf(name, {"address", "server", "host"}) || name.ends_with("url"));
}

/// Whether a value kept under a secret's name can be one: no path, no list, no address, no text.
bool LooksSecret(std::string_view value) {
    return value.size() >= 6 && std::none_of(value.begin(), value.end(), Space) && value.front() != '/' &&
           value.front() != '{' && value.front() != '[' && !HasOneOf(value, {"://", ":\\"});
}

/// The host, and the password if there is one, of each address in a list ("http://box.example:8642/x",
/// "192.168.1.9:8642, box.example:8642").
void TakeHosts(std::set<std::string>& found, std::string_view list) {
    const auto between = [](char c) { return c == ',' || c == ';' || Space(c); };
    for (std::size_t at = 0; at < list.size();) {
        if (between(list[at])) {
            ++at;
            continue;
        }
        const std::size_t end = static_cast<std::size_t>(std::find_if(list.begin() + static_cast<std::ptrdiff_t>(at), list.end(), between) - list.begin());
        std::string_view host = list.substr(at, end - at);
        at = end;
        if (const std::size_t scheme = host.find("://"); scheme != host.npos) {
            host.remove_prefix(scheme + 3);
        }
        host = host.substr(0, host.find_first_of("/?#"));
        if (const std::size_t user = host.rfind('@'); user != host.npos) {
            const std::string_view login = host.substr(0, user);
            if (const std::size_t colon = login.find(':'); colon != login.npos && login.size() - colon > 4) {
                found.emplace(login.substr(colon + 1));
            }
            host.remove_prefix(user + 1);
        }
        if (host.starts_with('[')) {
            host = host.substr(1, host.find(']') - 1);
        } else if (std::count(host.begin(), host.end(), ':') == 1) {
            host = host.substr(0, host.find(':'));
        }
        const std::string lower = AsciiLower(host);
        // The scheme alone, of an address typed without the rest: not a name to hide.
        const bool scheme_only = lower == "http" || lower == "https";
        const bool plain = std::all_of(host.begin(), host.end(), [](char c) {
            return (WordPart(c) && c != '_') || c == '.' || c == ':' || c == '-';
        });
        if (host.size() >= 4 && plain && !scheme_only && lower != "localhost" && !host.starts_with("127.") && host != "::1") {
            // As it was typed, and as an address is written by what connects to it.
            found.emplace(host);
            found.insert(lower);
        }
    }
}

void Take(std::set<std::string>& found, std::string_view name, std::string_view value) {
    if (const std::size_t slash = name.rfind('/'); slash != name.npos) {
        name.remove_prefix(slash + 1);
    }
    const std::string lower = AsciiLower(name);
    if (SecretName(lower)) {
        if (LooksSecret(value)) {
            found.emplace(value);
        }
    } else if (AddressName(lower)) {
        TakeHosts(found, value);
    }
}

void SecretsOfIni(std::set<std::string>& found, std::string_view text) {
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        const std::string_view line = Trimmed(text.substr(at, end - at));
        at = end + 1;
        const std::size_t equals = line.find('=');
        if (equals == line.npos) {
            continue;
        }
        const std::string_view name = Trimmed(line.substr(0, equals));
        std::string_view value = Trimmed(line.substr(equals + 1));
        // A value with a comma or a semicolon is kept in quotes.
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
            value = value.substr(1, value.size() - 2);
        }
        if (!name.empty() && std::none_of(name.begin(), name.end(), [](char c) { return Space(c) || c == '#' || c == ';'; })) {
            Take(found, name, value);
        }
    }
}

/// The end of the JSON string that starts at the quote `at` (its closing quote), or npos.
std::size_t StringEnd(std::string_view text, std::size_t at) {
    for (std::size_t i = at + 1; i < text.size(); ++i) {
        if (text[i] == '\\') {
            ++i;
        } else if (text[i] == '"') {
            return i;
        }
    }
    return text.npos;
}

/// What the inside of a JSON string says. Android's JSON writes "https:\/\/host".
std::string Unescaped(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size() && (text[i + 1] == '/' || text[i + 1] == '"' || text[i + 1] == '\\')) {
            ++i;
        }
        out += text[i];
    }
    return out;
}

void SecretsOfJson(std::set<std::string>& found, std::string_view text) {
    for (std::size_t at = text.find('"'); at != text.npos;) {
        const std::size_t end = StringEnd(text, at);
        if (end == text.npos) {
            return;
        }
        std::size_t next = end + 1;
        while (next < text.size() && Space(text[next])) {
            ++next;
        }
        if (next < text.size() && text[next] == ':') {
            ++next;
            while (next < text.size() && Space(text[next])) {
                ++next;
            }
            if (next < text.size() && text[next] == '"') {
                const std::size_t value_end = StringEnd(text, next);
                if (value_end == text.npos) {
                    return;
                }
                Take(found, text.substr(at + 1, end - at - 1), Unescaped(text.substr(next + 1, value_end - next - 1)));
                at = text.find('"', value_end + 1);
                continue;
            }
        }
        at = text.find('"', end + 1);
    }
}

void SecretsOfXml(std::set<std::string>& found, std::string_view text) {
    constexpr std::string_view Start = "<string name=\"";
    for (std::size_t at = text.find(Start); at != text.npos; at = text.find(Start, at + 1)) {
        const std::size_t name = at + Start.size();
        const std::size_t name_end = text.find('"', name);
        if (name_end == text.npos || !text.substr(name_end).starts_with("\">")) {
            continue;
        }
        const std::size_t end = text.find('<', name_end + 2);
        if (end == text.npos) {
            return;
        }
        std::string value(text.substr(name_end + 2, end - name_end - 2));
        for (const auto& [entity, character] : {std::pair{"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&amp;", '&'}}) {
            const std::string_view written = entity;
            for (std::size_t i = value.find(written); i != value.npos; i = value.find(written, i + 1)) {
                value.replace(i, written.size(), 1, character);
            }
        }
        Take(found, text.substr(name, name_end - name), value);
    }
}

// ---- Secrets in a log ----

/// Passes the characters `is` says, from `at`.
template <typename Is>
std::size_t Past(std::string_view text, std::size_t at, Is is) {
    while (at < text.size() && is(text[at])) {
        ++at;
    }
    return at;
}

/// "password: hunter2", "sspassword=...", "Authorization: Bearer ...", "Cookie: a=b; c=d",
/// "pairing code: 123456": what follows such a word.
std::string HideSaid(std::string_view text) {
    constexpr std::size_t Shortest = 6;
    const auto separator = [](char c) { return c == '"' || c == '\'' || c == ':' || c == '=' || Space(c); };
    const auto value_part = [](char c) { return !Space(c) && c != '"' && c != '\'' && c != '&' && c != ',' && c != ';'; };
    const auto line_part = [](char c) { return c != '\n' && c != '\r' && c != '"' && c != '\''; };
    const auto is_said = [&](std::size_t from, std::size_t to) {
        return std::any_of(text.begin() + static_cast<std::ptrdiff_t>(from), text.begin() + static_cast<std::ptrdiff_t>(to),
                           [](char c) { return c == ':' || c == '='; });
    };
    std::string out;
    std::string before; // the word before this one
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        if (!WordPart(text[at])) {
            out += text[at++];
            continue;
        }
        const std::size_t word_end = Past(text, at, WordPart);
        const std::string word = AsciiLower(text.substr(at, word_end - at));
        std::size_t value = word_end;
        std::size_t end = word_end;
        if (EndsWithOneOf(word, {"token", "password", "passwd", "secret", "apikey", "api_key"}) || word == "authorization" || word == "bearer") {
            value = Past(text, word_end, separator);
            if (value > word_end) {
                // The scheme ("Bearer", "Basic") goes with what follows it.
                std::size_t from = value;
                std::size_t shortest = Shortest;
                const std::size_t scheme_end = Past(text, value, WordPart);
                const std::string scheme = AsciiLower(text.substr(value, scheme_end - value));
                if ((scheme == "bearer" || scheme == "basic") && scheme_end < text.size() && Space(text[scheme_end])) {
                    from = Past(text, scheme_end, Space);
                    shortest = 1;
                }
                const std::size_t value_end = Past(text, from, value_part);
                end = value_end - from >= shortest ? value_end : word_end;
            }
        }
        if (word == "cookie") {
            // Several values, to the end of the line.
            value = Past(text, word_end, separator);
            end = is_said(word_end, value) ? Past(text, value, line_part) : word_end;
        } else if ((word == "code" && (before == "pairing" || before == "pair")) || EndsWithOneOf(word, {"pairing_code", "pair_code"})) {
            value = Past(text, word_end, separator);
            end = is_said(word_end, value) ? Past(text, value, value_part) : word_end;
        }
        before = word;
        if (end > word_end && end > value) {
            out += text.substr(at, value - at);
            out += Hidden;
        } else {
            out += text.substr(at, word_end - at);
            end = word_end;
        }
        at = end;
    }
    return out;
}

/// "?code=...", "&key=..." of an address, and the login in "http://name:password@host".
std::string HideInAddresses(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        if (text[at] == '?' || text[at] == '&') {
            const std::size_t name_end = Past(text, at + 1, WordPart);
            const std::string name = AsciiLower(text.substr(at + 1, name_end - at - 1));
            const std::size_t end = name_end < text.size() && text[name_end] == '='
                ? Past(text, name_end + 1, [](char c) { return c != '&' && c != '"' && c != '\'' && !Space(c); })
                : name_end;
            if (end > name_end + 1 && (EndsWithOneOf(name, {"token", "password", "passwd", "secret", "key"}) ||
                                       name == "code" || name == "pass" || name == "t")) {
                out += text.substr(at, name_end + 1 - at);
                out += Hidden;
                at = end;
                continue;
            }
        } else if (text.substr(at).starts_with("://")) {
            const std::size_t host = at + 3;
            const std::size_t end = Past(text, host, [](char c) { return c != '/' && c != '?' && c != '"' && c != '\'' && !Space(c); });
            const std::size_t login = text.substr(host, end - host).rfind('@');
            if (login != text.npos) {
                out += "://";
                out += Hidden;
                at = host + login;
                continue;
            }
        }
        out += text[at++];
    }
    return out;
}

// ---- Lines ----

std::vector<std::string_view> LinesOf(std::string_view text) {
    std::vector<std::string_view> out;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        out.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    while (!out.empty() && Trimmed(out.back()).empty()) {
        out.pop_back();
    }
    return out;
}

std::string Joined(const std::vector<std::string>& lines) {
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out += (i == 0 ? "" : "\n") + lines[i];
    }
    return out;
}

/// A line without the time at its start ("21:26:14.715 "), and without logcat's date and process
/// ("12-10 21:26:14.715  4242  4250 ").
std::string_view WordsOf(std::string_view line) {
    const std::string_view whole = Trimmed(line);
    /// Passes what is written as `form` (0 a digit); nothing when it is not there.
    const auto pass = [](std::string_view& rest, std::string_view form) {
        if (rest.size() < form.size()) {
            return false;
        }
        for (std::size_t i = 0; i < form.size(); ++i) {
            if (form[i] == '0' ? !Digit(rest[i]) : rest[i] != form[i]) {
                return false;
            }
        }
        rest.remove_prefix(form.size());
        return true;
    };
    const auto pass_number = [](std::string_view& rest) {
        const std::size_t digits = Past(rest, 0, Digit);
        const std::size_t end = Past(rest, digits, Space);
        if (digits == 0 || end == digits) {
            return false;
        }
        rest.remove_prefix(end);
        return true;
    };
    std::string_view rest = line;
    (void)pass(rest, "00-00 ");
    if (!pass(rest, "00:00:00.") || !pass_number(rest)) {
        return whole;
    }
    std::string_view after = rest;
    if (pass_number(after) && pass_number(after)) {
        rest = after;
    }
    return Trimmed(rest);
}

/// The first `count` characters.
std::string_view Start(std::string_view text, int count) {
    std::size_t at = 0;
    for (int i = 0; i < count && at < text.size(); ++i) {
        (void)Text::Next(text, at);
    }
    return text.substr(0, at);
}

} // namespace

bool PrivateName(std::string_view name) {
    const std::string lower = AsciiLower(name);
    return SecretName(lower) || AddressName(lower);
}

std::set<std::string> SecretsIn(std::string_view text) {
    std::set<std::string> found;
    SecretsOfIni(found, text);
    SecretsOfJson(found, text);
    SecretsOfXml(found, text);
    return found;
}

std::string Redact(std::string_view text, const std::set<std::string>& secrets) {
    // The longest first: one may be a part of another.
    std::vector<std::string_view> ordered(secrets.begin(), secrets.end());
    std::stable_sort(ordered.begin(), ordered.end(), [](std::string_view a, std::string_view b) { return a.size() > b.size(); });
    std::string out(text);
    for (const std::string_view secret : ordered) {
        if (secret.empty() || out.find(secret) == out.npos) {
            continue;
        }
        std::string next;
        next.reserve(out.size());
        std::size_t from = 0;
        for (std::size_t at = out.find(secret); at != out.npos; at = out.find(secret, from)) {
            next.append(out, from, at - from);
            next += Hidden;
            from = at + secret.size();
        }
        next.append(out, from);
        out = std::move(next);
    }
    return HideInAddresses(HideSaid(out));
}

std::string LastLines(std::string_view text, int count) {
    const std::vector<std::string_view> lines = LinesOf(text);
    const std::size_t left_out = lines.size() > static_cast<std::size_t>(std::max(count, 0)) ? lines.size() - static_cast<std::size_t>(std::max(count, 0)) : 0;
    std::vector<std::string> out;
    if (left_out > 0) {
        out.push_back("(the first " + std::to_string(left_out) + " lines left out)");
    }
    out.insert(out.end(), lines.begin() + static_cast<std::ptrdiff_t>(left_out), lines.end());
    return Joined(out);
}

std::string Folded(std::string_view text, int keep) {
    constexpr int Shown = 160;
    constexpr std::size_t Listed = 20;
    const std::vector<std::string_view> lines = LinesOf(text);
    std::unordered_map<std::string_view, int> seen;
    for (const std::string_view line : lines) {
        ++seen[WordsOf(line)];
    }
    seen.erase(None);
    std::unordered_map<std::string_view, int> met;
    std::vector<std::string_view> repeated; // in the order they first came
    std::vector<std::string> out;
    for (const std::string_view line : lines) {
        const std::string_view words = WordsOf(line);
        const auto total = seen.find(words);
        if (total == seen.end() || total->second <= keep) {
            out.emplace_back(line);
            continue;
        }
        const int count = ++met[words];
        if (count > total->second - keep) {
            out.emplace_back(line);
        } else if (count == 1) {
            repeated.push_back(words);
            out.push_back("(this line keeps coming; the earlier ones are left out and counted at the end: " + std::string(Start(words, Shown)) + ")");
        }
    }
    if (!repeated.empty()) {
        std::stable_sort(repeated.begin(), repeated.end(), [&](std::string_view a, std::string_view b) { return seen[a] > seen[b]; });
        out.emplace_back("(lines left out because they repeat)");
        for (std::size_t i = 0; i < std::min(Listed, repeated.size()); ++i) {
            out.push_back("  " + std::to_string(seen[repeated[i]] - keep) + " more: " + std::string(Start(repeated[i], Shown)));
        }
    }
    return Joined(out);
}

} // namespace Logs
