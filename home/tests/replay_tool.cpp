// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// reader-replay: plays recordings (reader/core/recording.h) through their scripts with no game
// and no emulator, and says which scripts no longer produce what was recorded.
//
//   reader-replay [--scripts DIR]... [--instead DIR]... [--show] [--choices] PATH...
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
// now. --choices prints every choice, and the answer that the backlog's Choices page would show as
// given: by the script's cursor, by the next line that repeats it, or not known. The exit status is 0 when every recording is whole and gave the same output, 1 when one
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
#include "backlog/choice_map.h"
#include "reader/core/engine.h"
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

/// The choices of one recording, and how the answer to each is known: the rule of
/// ReaderSession::FollowChoices and KeepChoice.
class Choices {
public:
    int asked{}, by_cursor{}, by_screen{}, by_next{}, unknown{}, unanswered{};

    void OnText(const Reader::TextEvent& event) {
        if (event.channel == "menu") {
            return;
        }
        const bool choice = event.channel == "choice";
        const auto now = choice ? ChoiceMap::Answers(event.text) : std::vector<std::string>{};
        if (const int left = open && choice ? ChoiceMap::AnswerLeft(answers, now) : -1; left >= 0) {
            ++by_screen;
            Print("\"" + answers[static_cast<std::size_t>(left)] + "\" left on the screen");
            open = false;
            return;
        }
        if (open && choice && (ChoiceMap::Grew(answers, now) || ChoiceMap::Grew(now, answers))) {
            answers = now;
            return;
        }
        if (open && event.answered) {
            int answer = *event.answered < static_cast<int>(answers.size()) ? *event.answered : -1;
            const bool from_cursor = answer >= 0;
            if (answer < 0 && !choice) {
                answer = ChoiceMap::AnswerFromNext(answers, event.text);
            }
            ++(answer < 0 ? unknown : from_cursor ? by_cursor : by_next);
            Print(answer < 0 ? "not known" : "\"" + answers[static_cast<std::size_t>(answer)] + (from_cursor ? "\" by the cursor" : "\" by the next line"));
            open = false;
        }
        if (choice) {
            Close();
            answers = now;
            open = true;
            ++asked;
        }
    }
    /// The recording is over.
    void Close() {
        if (open) {
            ++unanswered;
            Print("the recording ends before it");
        }
        open = false;
    }

private:
    void Print(const std::string& given) const {
        std::string all;
        for (const std::string& answer : answers) {
            all += (all.empty() ? "" : " / ") + answer;
        }
        std::printf("         choice: %s\n           given: %s\n", all.c_str(), given.c_str());
    }
    bool open{};
    std::vector<std::string> answers;
};

void ReplayOne(const fs::path& path, const Files& files, bool show, Choices* choices, Reader::ReplayTotals& totals) {
    const auto text = ReadFile(path);
    const fs::path beside = path.parent_path();
    Reader::ReplayReport report;
    if (choices) {
        Reader::Engine::Instance().SetEventCallback([choices](const Reader::TextEvent& event) { choices->OnText(event); });
        std::printf("%s\n", path.filename().string().c_str());
    }
    if (text) {
        report = Reader::ReplayRecording(path.string(), *text,
                                         [&](const std::string& name) { return files.Read(beside, name); });
    } else {
        report.text = "NOT RUN  " + path.string() + "\n         the file cannot be read\n";
    }
    if (choices) {
        choices->Close();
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
    bool show = false, list_choices = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--show") {
            show = true;
        } else if (argument == "--choices") {
            list_choices = true;
        } else if (argument == "--scripts" && i + 1 < argc) {
            files.Add(argv[++i]);
        } else if (argument == "--instead" && i + 1 < argc) {
            Files::Add(argv[++i], files.instead);
        } else if (argument.starts_with("--")) {
            std::fprintf(stderr, "reader-replay [--scripts DIR]... [--instead DIR]... [--show] [--choices] PATH...\n");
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
    Choices choices;
    for (const fs::path& path : recordings) {
        ReplayOne(path, files, show, list_choices ? &choices : nullptr, totals);
    }
    if (list_choices) {
        std::printf("%d choices: %d answers by the cursor, %d left on the screen, %d by the next line, %d not known, %d not answered in the recording\n",
                    choices.asked, choices.by_cursor, choices.by_screen, choices.by_next, choices.unknown, choices.unanswered);
    }
    std::printf("%s\n", totals.Text().c_str());
    return totals.AllSame() ? 0 : 1;
}
