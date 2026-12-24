// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/desktop/catalog.h"
#include "reader/core/console.h"
#include "scripts/script_store.h"

namespace ReaderApp::Catalog {

ProfileInfo Describe(const QString& title_id, const QString& source, bool own) {
    const ScriptStore::Description said = ScriptStore::Describe(source.toStdString());
    const auto text = [](const std::string& value) { return QString::fromStdString(value); };
    return ProfileInfo{title_id, said.title.empty() ? title_id : text(said.title), text(said.reads),
                       text(said.version), own, text(said.audio), text(said.touch), text(said.console)};
}

std::optional<QString> TitleIdOf(const QString& file_name) {
    const auto id = ScriptStore::TitleIdOf(file_name.toStdString(), Reader::ConsoleTraits::GameIdPattern);
    return id ? std::optional(QString::fromStdString(*id)) : std::nullopt;
}

} // namespace ReaderApp::Catalog
