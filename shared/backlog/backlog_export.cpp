// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "backlog/backlog_export.h"

namespace BacklogExport {

namespace {

std::string OnOneLine(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (c == '\r') {
            continue;
        }
        out += c == '\n' ? ' ' : c;
    }
    return out;
}

std::string Quoted(std::string_view text) {
    if (text.find_first_of(",\"\r\n") == std::string_view::npos) {
        return std::string(text);
    }
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"') {
            out += '"';
        }
        out += c;
    }
    return out + '"';
}

} // namespace

std::string Text(std::string_view title, const std::vector<Line>& lines) {
    std::string out;
    if (!title.empty()) {
        out += OnOneLine(title) + '\n';
    }
    std::string_view day;
    for (const Line& line : lines) {
        if (line.day != day) {
            day = line.day;
            out += (out.empty() ? "" : "\n") + line.day + "\n\n";
        }
        out += line.time.substr(0, 5) + ' ';
        if (!line.speaker.empty()) {
            out += OnOneLine(line.speaker) + ": ";
        }
        out += OnOneLine(line.text) + '\n';
    }
    return out;
}

std::string Csv(const std::vector<Line>& lines) {
    std::string out = "\xEF\xBB\xBFTime,Speaker,Text,Characters,Counted,Starred\r\n";
    for (const Line& line : lines) {
        out += line.day + ' ' + line.time + ',' + Quoted(line.speaker) + ',' + Quoted(line.text) + ',' +
               std::to_string(line.characters) + ',' + (line.counted ? "yes" : "no") + ',' + (line.starred ? "yes" : "no") + "\r\n";
    }
    return out;
}

std::string FileName(std::string_view name, std::size_t limit) {
    std::string out;
    for (const char c : name) {
        const bool refused = static_cast<unsigned char>(c) < 0x20 || c == 0x7F || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos;
        if (!refused && c != ' ') {
            out += c;
        } else if (!out.empty() && out.back() != ' ') {
            out += ' ';
        }
    }
    if (out.size() > limit) {
        std::size_t end = limit;
        while (end > 0 && (static_cast<unsigned char>(out[end]) & 0xC0) == 0x80) {
            --end;
        }
        out.resize(end);
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
        out.pop_back();
    }
    return out;
}

} // namespace BacklogExport
