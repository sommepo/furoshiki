// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>
#include "text/cast.h"

namespace {

// Made-up titles: "one" with its sequels "one-2" and "one-3", and four others.
const char* const CastFile = R"({
 "actors": {"s1": "声 一", "s2": "声 二", "s3": "声 三"},
 "titles": {
  "one": {"c1": "s1", "c2": "s2", "c4": "s3"},
  "one-2": {"c1": "s1"},
  "one-3": {"c91": "s1"},
  "two": {"c5": "s1", "c6": "s2", "c10": "s3"},
  "three": {"c8": "s1"},
  "four": {"c9": "s1"},
  "five": {"c7": "s1", "c11": "s1"}
 }})";

const char* const One = R"({"entries": [
 {"id": "c1", "kind": "person", "name": "山田 花子", "family": "山田", "given": "花子", "aliases": [{"text": "仮面の女"}], "spoiler": 0},
 {"id": "c2", "kind": "person", "name": "山田 太郎", "family": "山田", "given": "太郎", "aliases": [], "spoiler": 0},
 {"id": "c4", "kind": "person", "name": "影", "aliases": [], "spoiler": 2},
 {"id": "place:x", "kind": "place", "name": "花子坂", "aliases": []}]})";
const char* const OneTwo = R"({"entries": [
 {"id": "c1", "kind": "person", "name": "山田 花子", "family": "山田", "given": "花子", "aliases": [], "spoiler": 0}]})";
const char* const OneThree = R"({"entries": [
 {"id": "c91", "kind": "person", "name": "山田 花子", "family": "山田", "given": "花代", "aliases": [], "spoiler": 0}]})";
const char* const Two = R"({"entries": [
 {"id": "c5", "kind": "person", "name": "鈴木 雪", "family": "鈴木", "given": "雪", "aliases": [], "spoiler": 0},
 {"id": "c6", "kind": "person", "name": "佐藤 春", "family": "佐藤", "given": "春", "aliases": [], "spoiler": 0},
 {"id": "c10", "kind": "person", "name": "夏", "aliases": [], "spoiler": 0}]})";
const char* const Three = R"({"entries": [
 {"id": "c8", "kind": "person", "name": "アンナ・ベル", "aliases": [{"text": "女王"}], "spoiler": 0}]})";
const char* const Four = R"({"entries": [
 {"id": "c9", "kind": "person", "name": "謎", "aliases": [], "spoiler": 1}]})";
const char* const Five = R"({"entries": [
 {"id": "c7", "kind": "person", "name": "黒猫", "aliases": [], "spoiler": 0},
 {"id": "c11", "kind": "person", "name": "覆面", "aliases": [], "spoiler": 0}]})";

Cast::Book Made() {
    Cast::Book book;
    REQUIRE(book.ReadCast(CastFile));
    book.ReadNames("one", One);
    book.ReadNames("one-2", OneTwo);
    book.ReadNames("one-3", OneThree);
    book.ReadNames("two", Two);
    book.ReadNames("three", Three);
    book.ReadNames("four", Four);
    book.ReadNames("five", Five);
    return book;
}

} // namespace

TEST_CASE("A speaker is found by each way of writing the name", "[cast]") {
    const Cast::Book book = Made();
    const auto id = [&](const char* title, const char* speaker) {
        const auto found = book.PersonOf(title, speaker);
        return found ? found->person->id : std::string();
    };
    REQUIRE(id("one", "山田 花子") == "c1");
    REQUIRE(id("one", "山田花子") == "c1");
    REQUIRE(id("one", "【花子】") == "c1");
    REQUIRE(id("one", "花子　") == "c1");
    REQUIRE(id("three", "アンナベル") == "c8");
    REQUIRE_FALSE(book.PersonOf("one", "花子")->by_alias);
    REQUIRE(book.PersonOf("one", "仮面の女")->by_alias);
    // Two people have this family name, and a line of two speakers has no one speaker.
    REQUIRE(id("one", "山田").empty());
    REQUIRE(id("one", "花子＆太郎").empty());
    REQUIRE(id("one", "花子坂").empty()); // a place
    REQUIRE(id("none", "花子").empty());
}

TEST_CASE("A voice is told by a character met in another game", "[cast]") {
    const Cast::Book book = Made();
    const auto voice = book.VoiceOf("one", "花子", {{"two", "雪", 12, 40}});
    REQUIRE(voice);
    REQUIRE(voice->actor == "声 一");
    REQUIRE(voice->id == "c1");
    REQUIRE_FALSE(voice->by_alias);
    REQUIRE(voice->heard == std::vector<Cast::Heard>{{"two", "雪", "c5"}});
    // The same from a names card.
    const auto card = book.VoiceOfPerson("one", "c1", {{"two", "雪", 12, 40}});
    REQUIRE(card);
    REQUIRE(card->heard == voice->heard);
    // By another name of theirs: the full name is not to be shown.
    REQUIRE(book.VoiceOf("one", "仮面の女", {{"two", "雪", 12, 40}})->by_alias);
}

TEST_CASE("Nothing is said about a hidden speaker", "[cast]") {
    const Cast::Book book = Made();
    const std::vector<Cast::Met> met{{"two", "雪", 12, 40}};
    for (const char* hidden : {"？？？", "???", "", "　", "【？？？】", "・・・", "―――"}) {
        CAPTURE(hidden);
        REQUIRE_FALSE(book.VoiceOf("one", hidden, met));
    }
}

TEST_CASE("Nothing is said about somebody not met, or met without a name", "[cast]") {
    const Cast::Book book = Made();
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {}));
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {{"two", "春", 5, 1}}));     // another actor
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {{"two", "？？？", 5, 1}})); // who that was is not known
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {{"other", "雪", 5, 1}}));   // a title without a cast
    REQUIRE_FALSE(book.VoiceOf("two", "雪", {{"two", "鈴木", 5, 1}}));     // the same game
}

TEST_CASE("Spoilers are left out on both sides", "[cast]") {
    const Cast::Book book = Made();
    REQUIRE_FALSE(book.VoiceOf("one", "影", {{"two", "夏", 12, 40}}));
    REQUIRE_FALSE(book.VoiceOfPerson("one", "c4", {{"two", "夏", 12, 40}}));
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {{"four", "謎", 12, 40}}));
}

TEST_CASE("Two people of one game with one voice are told of nowhere", "[cast]") {
    const Cast::Book book = Made();
    // The answer would tell who the masked one is.
    REQUIRE_FALSE(book.VoiceOf("five", "覆面", {{"two", "雪", 12, 40}}));
    REQUIRE_FALSE(book.VoiceOf("five", "黒猫", {{"two", "雪", 12, 40}}));
    REQUIRE_FALSE(book.VoiceOfPerson("five", "c11", {{"two", "雪", 12, 40}}));
    // Nor in another game of the same actor.
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {{"five", "黒猫", 12, 40}}));
}

TEST_CASE("The same character in a sequel is nobody else", "[cast]") {
    const Cast::Book book = Made();
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {{"one-2", "山田", 9, 9}}));
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {{"one-2", "花子", 9, 9}}));
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {{"one-3", "花代", 9, 9}})); // another id, the same name
    // Met in both games: said once, for the game read last.
    const auto voice = book.VoiceOf("two", "雪", {{"one", "花子", 3, 10}, {"one-2", "花子", 30, 20}});
    REQUIRE(voice);
    REQUIRE(voice->heard == std::vector<Cast::Heard>{{"one-2", "花子", "c1"}});
}

TEST_CASE("One character of each game, the game read last first", "[cast]") {
    const Cast::Book book = Made();
    const auto voice = book.VoiceOf("one", "花子", {{"two", "鈴木", 2, 90}, {"two", "雪", 12, 40}, {"three", "女王", 1, 50}});
    REQUIRE(voice);
    // Read under two names in one game: only the one read most is said.
    REQUIRE(voice->heard == std::vector<Cast::Heard>{{"three", "女王", "c8"}, {"two", "雪", "c5"}});
}

TEST_CASE("The titles worth asking about share an actor", "[cast]") {
    const Cast::Book book = Made();
    REQUIRE(book.SharingVoices("one") == std::vector<std::string>{"five", "four", "one-2", "one-3", "three", "two"});
    REQUIRE(book.SharingVoices("none").empty());
    REQUIRE(book.HasVoice("one", "c1"));
    REQUIRE_FALSE(book.HasVoice("one", "c5"));
}

TEST_CASE("A file that is not a cast gives no voices", "[cast]") {
    Cast::Book book;
    REQUIRE_FALSE(book.ReadCast("not json"));
    REQUIRE_FALSE(book.ReadCast("[]"));
    REQUIRE_FALSE(book.ReadCast(R"({"actors": [], "titles": {}})"));
    book.ReadNames("one", "{\"entries\": 3}");
    REQUIRE_FALSE(book.VoiceOf("one", "花子", {{"two", "雪", 1, 1}}));
}
