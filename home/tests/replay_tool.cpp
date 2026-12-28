// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// reader-replay: plays recordings (reader/core/recording.h) through their scripts with no game
// and no emulator, and says which scripts no longer produce what was recorded.
//
//   reader-replay [--scripts DIR]... [--instead DIR]... [--show] PATH...
//
// Each PATH is a recording (*.rec) or a folder searched for them, folders inside it too. A
// recording's script is looked for by its file name: beside the recording first, then under
// every folder given (PATH folders and --scripts ones). Data a script asks for
// (reader.data("NAME"), the file <ID>.NAME) is looked for in the same way. A file under an
// --instead folder is used before all of them, to try a changed copy of a script.
//
// One line a recording: "same", "CHANGED" with the first difference, "PARTIAL" for a recording
// with no end (cut short, or stopped at its size limit) that gave the same output as far as it
// goes, or "NOT RUN" with why. --show prints every text of a recording as the script produces it
// now. The exit status is 0 when every recording is whole and gave the same output, 1 when one
// did not, 2 for a wrong command.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "reader/core/recording_run.h"

namespace fs = std::filesystem;

namespace {

std::optional<std::string> ReadFile(const fs::path& path) {
    std::ifstream file{path, std::ios::binary};
    if (!file) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

/// Every file under the folders, by its name: the first found wins.
struct Files {
    std::map<std::string, fs::path> by_name;
    std::map<std::string, fs::path> instead; ///< These win over the file beside the recording too.
    void Add(const fs::path& folder) {
        Add(folder, by_name);
    }
    static void Add(const fs::path& folder, std::map<std::string, fs::path>& to) {
        std::error_code error;
        std::vector<fs::path> found;
        for (fs::recursive_directory_iterator it{folder, fs::directory_options::skip_permission_denied, error}, end;
             !error && it != end; it.increment(error)) {
            if (it->is_regular_file(error)) {
                found.push_back(it->path());
            }
        }
        std::sort(found.begin(), found.end());
        for (const fs::path& path : found) {
            to.emplace(path.filename().string(), path);
        }
    }
    [[nodiscard]] std::optional<std::string> Read(const fs::path& beside, const std::string& name) const {
        if (name.empty() || name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
            return std::nullopt;
        }
        if (const auto own = instead.find(name); own != instead.end()) {
            return ReadFile(own->second);
        }
        if (auto text = ReadFile(beside / name)) {
            return text;
        }
        const auto known = by_name.find(name);
        return known == by_name.end() ? std::nullopt : ReadFile(known->second);
    }
};

void ReplayOne(const fs::path& path, const Files& files, bool show, Reader::ReplayTotals& totals) {
    const auto text = ReadFile(path);
    const fs::path beside = path.parent_path();
    Reader::ReplayReport report;
    if (text) {
        report = Reader::ReplayRecording(path.string(), *text,
                                         [&](const std::string& name) { return files.Read(beside, name); });
    } else {
        report.text = "NOT RUN  " + path.string() + "\n         the file cannot be read\n";
    }
    std::fputs(report.text.c_str(), stdout);
    totals.Add(report.verdict);
    if (show) {
        for (const std::string& output : report.texts) {
            std::printf("         %s\n", output.c_str());
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    std::vector<fs::path> recordings;
    Files files;
    bool show = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--show") {
            show = true;
        } else if (argument == "--scripts" && i + 1 < argc) {
            files.Add(argv[++i]);
        } else if (argument == "--instead" && i + 1 < argc) {
            Files::Add(argv[++i], files.instead);
        } else if (argument.starts_with("--")) {
            std::fprintf(stderr, "reader-replay [--scripts DIR]... [--instead DIR]... [--show] PATH...\n");
            return 2;
        } else if (fs::is_directory(argument)) {
            files.Add(argument);
            std::error_code error;
            for (fs::recursive_directory_iterator it{argument, fs::directory_options::skip_permission_denied, error}, end;
                 !error && it != end; it.increment(error)) {
                if (it->is_regular_file(error) && it->path().extension() == ".rec") {
                    recordings.push_back(it->path());
                }
            }
        } else {
            recordings.push_back(argument);
        }
    }
    if (recordings.empty()) {
        std::fprintf(stderr, "no recording (*.rec) given or found\n");
        return 2;
    }
    std::sort(recordings.begin(), recordings.end());
    recordings.erase(std::unique(recordings.begin(), recordings.end()), recordings.end());
    Reader::ReplayTotals totals;
    for (const fs::path& path : recordings) {
        ReplayOne(path, files, show, totals);
    }
    std::printf("%s\n", totals.Text().c_str());
    return totals.AllSame() ? 0 : 1;
}
