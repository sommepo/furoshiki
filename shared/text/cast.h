// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Who speaks a character, and which other characters of that voice actor the player has met in other
// games. The two files read here are docs/titles.md's: titles/cast/vndb.json (each title's
// characters and their actors) and titles/names/<key>.json (how a character's name is written).

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Cast {

/// A person of a title's names file.
struct Person {
    std::string id;   ///< VNDB's "c6487"
    std::string name; ///< "牧瀬 紅莉栖"
    std::string family;
    std::string given;
    std::vector<std::string> aliases;
    bool spoiler{};   ///< That they are in the title at all gives something away
};

/// A speaker the player has read, as the game writes the name.
struct Met {
    std::string title;   ///< The title's key ("steins-gate")
    std::string speaker; ///< "紅莉栖"
    std::int64_t lines{}; ///< How many of their lines were read
    std::int64_t last{};  ///< Rises with time: the newest of those lines
};

/// Somebody else with the same voice, whom the player knows from another game.
struct Heard {
    std::string title;
    std::string speaker; ///< Under the name that game showed
    std::string id;
    bool operator==(const Heard&) const = default;
};

struct Voice {
    std::string actor;    ///< "今井 麻美"
    std::string id;       ///< The character that was asked about
    /// The name asked about is one of the character's other names. The full name is then not to be
    /// shown: the game may not have told it yet.
    bool by_alias{};
    std::vector<Heard> heard; ///< Never empty; the one read last comes first
};

class Book {
public:
    /// Reads titles/cast/vndb.json. False for text that is not that file; the book is then empty.
    bool ReadCast(std::string_view json);
    /// Reads a title's names file.
    void ReadNames(const std::string& title, std::string_view json);
    /// Whether the cast of a title is known: only then are its names of use.
    [[nodiscard]] bool Knows(const std::string& title) const {
        return voices.contains(title);
    }

    /// The titles with a character of an actor who is in `title` too, that one left out.
    [[nodiscard]] std::vector<std::string> SharingVoices(const std::string& title) const;
    /// Whether the actor of this person of a title is known.
    [[nodiscard]] bool HasVoice(const std::string& title, const std::string& id) const;

    /**
     * The person a title writes as `speaker`: by the full name (with or without its space), the
     * family name, the given name or another name. Nothing for a hidden name (？？？), for several
     * people at once, for a name that two of them share, and for a person who is a spoiler.
     */
    struct Found {
        const Person* person{};
        bool by_alias{};
    };
    [[nodiscard]] std::optional<Found> PersonOf(const std::string& title, std::string_view speaker) const;

    /**
     * Whose voice `speaker` of `title` has, and who else in `met` has it. Nothing unless there is
     * somebody: a person of another title, met there under a name that says who they are, and who
     * is not the same character again (a sequel has them under the same id or the same name). One
     * for each title. Nobody whose actor speaks two people of a title is told of or named: that
     * would tell who a masked person is, or that two of them are one.
     */
    [[nodiscard]] std::optional<Voice> VoiceOf(const std::string& title, std::string_view speaker,
                                               const std::vector<Met>& met) const;
    /// The same for a person's id, as a names card has it.
    [[nodiscard]] std::optional<Voice> VoiceOfPerson(const std::string& title, const std::string& id,
                                                     const std::vector<Met>& met) const;

    static constexpr std::size_t MostHeard = 3;

private:
    /// Whether this person of a title has an actor who speaks nobody else there.
    [[nodiscard]] bool OnlyVoice(const std::string& title, const std::string& id) const;
    [[nodiscard]] std::optional<Voice> Answer(const std::string& title, const Person& person,
                                              const std::vector<Met>& met) const;

    std::map<std::string, std::string> actors;                         ///< id → name
    std::map<std::string, std::map<std::string, std::string>> voices;  ///< title → person → actor
    std::map<std::string, std::vector<Person>> people;                 ///< title → its people
};

} // namespace Cast
