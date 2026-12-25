// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The tokenizer's words.bin as part of the program. It is taken in by the assembler, so that the
// system reads only the pages that are used and processes share them.

#include "reader/lookup/tokenizer.h"

#ifdef READER_WORDS_FILE

#if defined(_WIN32)
#define WORDS_SECTION ".section .rdata,\"dr\"\n"
#elif defined(__APPLE__)
#define WORDS_SECTION ".const_data\n"
#else
#define WORDS_SECTION ".section .rodata,\"a\"\n"
#endif
#if defined(__APPLE__) || (defined(_WIN32) && !defined(_WIN64))
#define WORDS_NAME(name) "_" name
#else
#define WORDS_NAME(name) name
#endif

__asm__(WORDS_SECTION ".balign 16\n"
        ".globl " WORDS_NAME("reader_words_begin") "\n" WORDS_NAME("reader_words_begin") ":\n"
        ".incbin \"" READER_WORDS_FILE "\"\n"
        ".globl " WORDS_NAME("reader_words_end") "\n" WORDS_NAME("reader_words_end") ":\n"
        ".byte 0\n.text\n");

extern "C" {
#if defined(_WIN32)
extern const unsigned char reader_words_begin[];
extern const unsigned char reader_words_end[];
#else
__attribute__((visibility("hidden"))) extern const unsigned char reader_words_begin[];
__attribute__((visibility("hidden"))) extern const unsigned char reader_words_end[];
#endif
}

#endif

namespace ReaderLookup {

const Tokenizer* Tokenizer::BuiltIn() {
#ifdef READER_WORDS_FILE
    static const std::unique_ptr<Tokenizer> words =
        Open(reader_words_begin, static_cast<std::size_t>(reader_words_end - reader_words_begin));
    return words.get();
#else
    return nullptr;
#endif
}

} // namespace ReaderLookup
