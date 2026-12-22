// search.hpp - turns what the player typed into a ranked result list.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/dict.hpp"

namespace kt {

struct Result {
    uint32_t entryId = 0;
    std::string matchedKey;   // normalized key that matched (dictionary form)
    std::string reasons;      // "passive > negative > past", empty for exact hits
    bool prefixOnly = false;  // only matched as "words starting with…"
    std::string surface;      // text as it appeared (scanAt only), e.g. 食べられなかった
};

struct SearchOutput {
    std::string query;        // normalized query that was searched (hiragana/kanji)
    std::vector<Result> results;
};

// `raw` may mix romaji, kana and kanji. maxResults caps the list (the UI shows them all).
SearchOutput search(Dictionary &dict, const std::string &raw, uint32_t maxResults = 60);

// Yomitan-style scan: words that start at byte offset `start` of `text` (e.g. an OCR'd line),
// longest match first, conjugated forms included. Stops at punctuation.
SearchOutput scanAt(Dictionary &dict, const std::string &text, size_t start, uint32_t maxChars = 14,
                    uint32_t maxResults = 40);

// A number written in digits at byte `start` of text (ASCII or full-width digits; thousands may be set off by commas,
// 1,000): sets bytes to its length and kanji to the number as kanji write it (2 -> 二, 20 -> 二十, 1000 -> 千,
// 10000 -> 一万, 0 -> 零). False when there is none, start is inside a number, it has a decimal part, or it's longer
// than 12 digits.
bool kanjiNumberAt(const std::string &text, size_t start, size_t &bytes, std::string &kanji);

// scanAt for the lookup screen: a word that starts with a number is also looked up with the number in kanji (2人 ->
// 二人, 20歳 -> 二十歳, 3つ -> 三つ). Those matches come first, those that cover the whole number only; their surface
// is the text as written (2人), their matchedKey the dictionary's (二人). The plain matches follow, once each.
SearchOutput scanWordAt(Dictionary &dict, const std::string &text, size_t start, uint32_t maxChars = 14,
                        uint32_t maxResults = 40);

// Splits text into words for the "tap a word" list: greedy longest dictionary
// match from each position, one character where nothing matches. The pieces join back to `text`.
std::vector<std::string> chunkText(Dictionary &dict, const std::string &text, uint32_t maxChars = 12);
// The piece of chunkText's that starts at i: where it ends.
size_t chunkEnd(Dictionary &dict, const std::string &text, size_t i, uint32_t maxChars = 12);

// Picks the spelling the player actually saw: if the matched key is one of the entry's
// kanji forms, use that form instead of the default headword.
std::string expressionFor(const Entry &e, const std::string &matchedKey);

// The spelling for the Anki card: the kanji form when the word has one, even if it was looked
// up in kana (ちょっと -> 一寸). Words with no kanji form stay in kana.
std::string cardExpressionFor(const Entry &e, const std::string &matchedKey);

// The spelling as the game wrote it, in its dictionary form: kanji when it was in kanji, else the
// kana (katakana when written in katakana): たべた -> たべる, 食べた -> 食べる, ケーキ -> ケーキ.
std::string writtenExpressionFor(const Entry &e, const Result &r);

// One line for the results list: "食べる【たべる】 to eat; to live on…"
std::string summaryLine(const Entry &e, const Result &r, size_t maxBytes = 110);

// Full text for the details box.
std::string detailText(const Entry &e, const Result &r);

// Definition for the Anki card: senses joined with <br>.
std::string ankiDefinition(const Entry &e);

// One TSV line for mined.tsv (no trailing newline). Tabs/newlines in fields are stripped.
// Columns: time, titleId, expression, reading, definition, screenshot, query, reasons, entryId,
//          sentence (OCR'd line, empty for manual lookups). The expression: the word's kanji form
//          (cardExpressionFor), or with kanjiForm false as it was written (writtenExpressionFor).
std::string mineLogLine(const std::string &timestamp, const std::string &titleId,
                        const Entry &e, const Result &r, const std::string &screenshot,
                        const std::string &query, const std::string &sentence = "", bool kanjiForm = true);

}  // namespace kt
