// Built for speed (the plugin's C++ is otherwise built for size): the lookup screens' drawing.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2")
#endif
#include "core/lookup_view.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "core/kana.hpp"

namespace kt {

// ---------------------------------------------------------------------------
// Look (after Rubi for Vita: dark panel, white text, the word in yellow, its reading in blue)
// ---------------------------------------------------------------------------
static const Rgb kBg(15, 18, 22), kText(237, 237, 237), kDim(138, 144, 153), kWord(245, 197, 66),
    kWordBg(43, 49, 60), kReading(142, 197, 255), kConj(127, 178, 240), kSavedC(123, 216, 143),
    kRule(58, 63, 71), kButton(34, 40, 48), kButtonEdge(70, 78, 90),
    // the entry's links (cross-references), example sentences and tag chips (by kind)
    kLink(142, 197, 255), kExample(205, 210, 218), kChipPos(142, 197, 255), kChipMisc(232, 178, 112),
    kChipField(123, 216, 143), kChipDialect(226, 150, 200), kChipOther(170, 176, 186);

// touchscreen
// kTextSize is the line height the font's 30-px cell is scaled to: 27 makes full-width characters
// about 22 px wide, 13 to a row (big enough to tap with a finger). Text whose game lines are
// longer is shrunk so they fit, down to kMinTextSize (about 18 to a row); rows are 7 px taller.
static const int kMargin = 12, kTextSize = 27, kMinTextSize = 20, kRowGap = 7, kTextTop = 8, kTextBottom = 182;
static const int kStatusY = 186, kStatusSize = 14, kButtonY = 206, kButtonH = 30;
static const int kBlockGap = 12;
// top screen
static const int kTopMargin = 10, kHeadSize = 24, kSmall = 15, kSenseSize = 17, kSenseLine = 22;

static bool isWordChar(uint32_t cp) {
    return isKanaCp(cp) || isKanjiCp(cp) || cp == 0x30FC || cp == 0x3005 || (cp >= '0' && cp <= '9') ||
           (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= 0xFF10 && cp <= 0xFF19) ||
           (cp >= 0xFF21 && cp <= 0xFF3A) || (cp >= 0xFF41 && cp <= 0xFF5A);
}

// characters that must not start a row (kinsoku): they stay at the end of the row before
static bool noRowStart(uint32_t cp) {
    switch (cp) {
    case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case ',': case '.': case '!': case '?':
    case 0xFF01: case 0xFF1F: case 0x300D: case 0x300F: case 0xFF09: case ')': case 0x2026:
    case 0x30FC: case 0x3063: case 0x30C3: case 0x3083: case 0x3085: case 0x3087: case 0xFF5E: case 0x301C:
        return true;
    default:
        return false;
    }
}

int LookupView::textW() const { return textOnTop_ ? kTopW : kBottomW; }
int LookupView::textBottom() const { return textOnTop_ ? kTopH - 26 : kTextBottom; }
int LookupView::statusY() const { return textOnTop_ ? kTopH - 22 : kStatusY; }
int LookupView::entryW() const { return textOnTop_ ? kBottomW : kTopW; }
int LookupView::entryEnd() const { return textOnTop_ ? kButtonY - 4 : kTopH - 6; }

void LookupView::setTextOnTop(bool onTop) {
    if (onTop == textOnTop_) return;
    textOnTop_ = onTop;
    layout();
    if (selBlock_ >= 0) {
        buildEntry();
        keepVisible();
    }
}

void LookupView::layout() {
    cells_.clear();
    rows_.clear();
    const int maxW = textW() - 2 * kMargin;
    // the biggest text size that fits each of the game's lines on one row (lines too long even
    // at the smallest size don't count: they carry on in the next row, indented, at any size)
    struct Span { size_t block, from, to; };
    std::vector<Span> lines;
    auto width = [&](const Span &l, int size) {
        int x = 0;
        for (size_t i = l.from; i < l.to;) x += tr_.advance(utf8Next(blocks_[l.block], i), size);
        return x;
    };
    for (size_t b = 0; b < blocks_.size(); b++) {
        size_t from = 0;
        for (size_t k = 0; k <= breaks_[b].size(); k++) {
            Span l = {b, from, k < breaks_[b].size() ? breaks_[b][k] : blocks_[b].size()};
            if (width(l, kMinTextSize) <= maxW) lines.push_back(l);
            from = l.to;
        }
    }
    textSize_ = kTextSize;
    for (bool fits = false; !fits && textSize_ > kMinTextSize;) {
        fits = true;
        for (const Span &l : lines)
            if (width(l, textSize_) > maxW) { fits = false; textSize_--; break; }
    }
    rowH_ = textSize_ + kRowGap;
    const int indent = textSize_ / 2;  // rows that carry on a game line too long for one
    int y = 0;
    for (size_t b = 0; b < blocks_.size(); b++) {
        if (b > 0) y += kBlockGap;
        const std::string &t = blocks_[b];
        Row row;
        row.block = (int)b;
        row.y = y;
        row.first = (int)cells_.size();
        int x = 0;
        size_t k = 0;  // the next game line break
        for (size_t i = 0; i < t.size();) {
            Cell c;
            c.block = (int)b;
            c.byte = i;
            c.cp = utf8Next(t, i);
            c.len = i - c.byte;
            c.w = tr_.advance(c.cp, textSize_);
            if (k < breaks_[b].size() && breaks_[b][k] == c.byte) {  // the game's next line: a new row
                k++;
                if (x > 0) {
                    row.end = (int)cells_.size();
                    rows_.push_back(row);
                    y += rowH_;
                    row.y = y;
                    row.first = (int)cells_.size();
                    x = 0;
                }
            }
            // a new row when this one is full (closing punctuation may hang into the margin)
            if (x > 0 && x + c.w > maxW && !(noRowStart(c.cp) && x + c.w <= maxW + kMargin)) {
                // punctuation that can't hang takes the character before it along to the new row
                if (noRowStart(c.cp) && (int)cells_.size() - row.first > 1) {
                    Cell prev = cells_.back();
                    cells_.pop_back();
                    row.end = (int)cells_.size();
                    rows_.push_back(row);
                    y += rowH_;
                    row.y = y;
                    row.first = (int)cells_.size();
                    prev.x = kMargin + indent;
                    prev.row = (int)rows_.size();
                    x = indent + prev.w;
                    cells_.push_back(prev);
                    c.x = kMargin + x;
                    c.row = (int)rows_.size();
                    x += c.w;
                    cells_.push_back(c);
                    continue;
                }
                row.end = (int)cells_.size();
                rows_.push_back(row);
                y += rowH_;
                row.y = y;
                row.first = (int)cells_.size();
                x = indent;  // a game line too long for a row goes on, indented
            }
            c.x = kMargin + x;
            c.row = (int)rows_.size();
            x += c.w;
            cells_.push_back(c);
        }
        row.end = (int)cells_.size();
        rows_.push_back(row);
        y += rowH_;
    }
    contentH_ = y;
}

void LookupView::setText(const std::vector<std::string> &blocks) {
    // the game's line breaks out of the text, remembered as where rows start
    blocks_.clear();
    breaks_.clear();
    for (const std::string &raw : blocks) {
        std::string t;
        std::vector<size_t> br;
        for (size_t i = 0; i < raw.size(); i++) {
            if (raw[i] != '\n') { t += raw[i]; continue; }
            if (t.empty() || i + 1 >= raw.size() || raw[i + 1] == '\n') continue;
            // English words broken across lines get their space back
            unsigned char before = (unsigned char)t.back(), after = (unsigned char)raw[i + 1];
            if (before < 0x80 && after < 0x80 && before != ' ' && after != ' ') t += ' ';
            br.push_back(t.size());
        }
        blocks_.push_back(t);
        breaks_.push_back(br);
    }
    marks_.assign(blocks_.size(), {});
    redraw_ = false;
    saved_.clear();
    status_.clear();
    scrollY_ = 0;
    hidden_ = false;
    selBlock_ = -1;
    onHomeDict_ = true;  // a lookup starts in the first dictionary
    so_ = SearchOutput();
    layout_.clear(kTopMargin, entryW() - 2 * kTopMargin);
    cache_.clear();
    layout();
    // where words start is worked out later (splitWord(), from prefetch() while the player reads):
    // splitting all the text takes ~100 dictionary reads, and only the first word is needed now
    stops_.assign(blocks_.size(), {});
    stopsReady_.assign(blocks_.size(), 0);
    split_.assign(blocks_.size(), {});
    // start on the first word that has a dictionary entry (looking a few characters in)
    int first = -1, tries = 0;
    for (size_t i = 0; i < cells_.size() && tries < 6; i++) {
        if (!isWordChar(cells_[i].cp)) continue;
        if (first < 0) first = (int)i;
        tries++;
        selectAt(cells_[i].block, cells_[i].byte);
        if (hasResult()) break;
    }
    if (!hasResult() && first >= 0) selectAt(cells_[first].block, cells_[first].byte);
}

// MetaSet::find, remembered for this lookup (the same files, the same answer).
bool LookupView::metaFind(int i, const std::string &expression, const std::string &reading, char *out, size_t cap) {
    if (!cap) return false;
    std::string key = expression;
    key += '\t';
    key += reading;
    for (const MetaAnswer &a : metaMemo_)
        if (a.file == i && a.cap == cap && a.key == key) {
            if (a.found) memcpy(out, a.value.c_str(), a.value.size() + 1);  // as find() wrote it (< cap)
            return a.found;
        }
    MetaAnswer a;
    a.file = i;
    a.cap = cap;
    a.found = meta_->find(i, expression, reading, out, cap);
    if (a.found) a.value = out;
    a.key.swap(key);
    if (metaMemo_.size() >= kMetaMemoMax) metaMemo_.erase(metaMemo_.begin());
    metaMemo_.push_back(std::move(a));
    return metaMemo_.back().found;
}

// File i's value for entry e shown as expr: the pair, then the entry's own spelling when expr is another.
bool LookupView::metaFor(int i, const Entry &e, const std::string &expr, char *out, size_t cap) {
    return metaFind(i, expr, e.reading, out, cap) || (expr != e.expression && metaFind(i, e.expression, e.reading, out, cap));
}

// While the player reads: the pitch / frequency answers a move to (block, byte) will need (its first match, as
// selectAt shows it), asked now. False when they were asked already (or there is nothing to ask).
bool LookupView::warmMeta(int block, size_t byte) {
    if (!meta_ || !meta_->count()) return false;
    for (Cached &c : cache_) {
        if (c.block != block || c.byte != byte) continue;
        if (c.metaWarm) return false;
        c.metaWarm = true;
        if (c.so.results.empty()) return false;
        const Result &r = c.so.results[0];
        Entry e;
        if (!dict_.entry(r.entryId, e, false)) return false;
        const std::string expr = expressionFor(e, r.matchedKey);
        char val[160];  // addPitchAndFrequency's size: the answers are remembered by it
        for (int i = 0; i < meta_->count(); i++) metaFor(i, e, expr, val, sizeof(val));
        return true;
    }
    return false;
}

// Under the word: each pitch accent file's patterns (the reading with a line over its high morae, a mark where it
// drops, and Yomitan's number), then every frequency file's value on one line ("JPDBv2 1,234 · BCCWJ 2,050").
void LookupView::addPitchAndFrequency(const Entry &e, const std::string &expr) {
    if (!meta_ || !meta_->count()) return;
    char val[160];
    auto find = [&](int i) { return metaFor(i, e, expr, val, sizeof(val)); };
    const std::string &reading = e.reading.empty() ? expr : e.reading;
    // Pitch accent on one line: each file's patterns (valid downstep positions, in its order, at most 6); files that
    // give the same patterns share one group, their names joined: "Kanjium, NHK もり [0]   ·   NHK ..."
    struct Group { std::string names; int pos[6]; int n = 0; };
    Group groups[MetaSet::kMaxFiles];
    int groupCount = 0, pitchFiles = 0;
    const int morae = moraCount(reading);
    for (int i = 0; i < meta_->count(); i++) {
        if (meta_->file(i).kind() != MetaFile::PITCH) continue;
        pitchFiles++;
        if (!find(i)) continue;
        Group g;
        for (const char *p = val; *p && g.n < 6;) {
            char *end = nullptr;
            const long pos = strtol(p, &end, 10);
            if (end == p) break;
            p = *end == ',' ? end + 1 : end;
            bool dup = pos < 0 || pos > morae;
            for (int k = 0; k < g.n && !dup; k++) dup = g.pos[k] == pos;
            if (!dup) g.pos[g.n++] = (int)pos;
        }
        if (!g.n) continue;
        int same = -1;  // a group with the same patterns (in any order)
        for (int k = 0; k < groupCount && same < 0; k++) {
            if (groups[k].n != g.n) continue;
            bool all = true;
            for (int a = 0; a < g.n && all; a++) {
                bool has = false;
                for (int b = 0; b < g.n; b++) has |= groups[k].pos[b] == g.pos[a];
                all = has;
            }
            if (all) same = k;
        }
        if (same >= 0) {
            groups[same].names += ", " + meta_->file(i).title();
        } else {
            g.names = meta_->file(i).title();
            groups[groupCount++] = g;
        }
    }
    if (groupCount) {
        const int rowH = kSenseLine + 2;
        const int pitchSize = kSenseSize + 1;
        layout_.beginRow(rowH);
        for (int k = 0; k < groupCount; k++) {
            const Group &g = groups[k];
            const std::string label = pitchFiles > 1 ? g.names + " " : std::string();
            for (int j = 0; j < g.n; j++) {
                const std::string num = " [" + std::to_string(g.pos[j]) + "]";
                const std::string gap = j ? "  " : k ? "   \u00b7   " : "";
                int w = tr_.width(gap, kSmall) + tr_.width(reading, pitchSize) + tr_.width(num, kSmall);
                if (j == 0) w += tr_.width(label, kSmall);  // a group's names stay with its first pattern
                layout_.fitOrWrap(w, rowH);
                if (!gap.empty() && !layout_.atRowStart()) layout_.add(gap.data(), gap.size(), kSmall, EntryLayout::C_DIM);
                if (j == 0 && !label.empty()) layout_.add(label.data(), label.size(), kSmall, EntryLayout::C_DIM);
                PitchPiece pieces[16];
                const int n = pitchPieces(reading, g.pos[j], pieces, 16);
                for (int q = 0; q < n; q++)
                    layout_.add(reading.data() + pieces[q].off, pieces[q].len, pitchSize, EntryLayout::C_READING,
                                (uint8_t)((pieces[q].high ? EntryLayout::D_OVER : 0) | (pieces[q].drop ? EntryLayout::D_DROP : 0)));
                layout_.add(num.data(), num.size(), kSmall, EntryLayout::C_DIM);
            }
        }
        layout_.endRow();
    }
    std::string freq;
    for (int i = 0; i < meta_->count(); i++) {
        if (meta_->file(i).kind() != MetaFile::FREQ || !find(i)) continue;
        std::string v;  // "1234, 5678㋕" -> "1,234, 5,678㋕"
        for (const char *p = val; *p;) {
            const char *comma = strstr(p, ", ");
            const std::string part(p, comma ? comma - p : strlen(p));
            v += (v.empty() ? "" : ", ") + groupDigits(part);
            p = comma ? comma + 2 : p + part.size();
        }
        freq += (freq.empty() ? "" : " \u00b7 ") + meta_->file(i).title() + ": " + v;
    }
    // a little smaller than the other small lines, close under the pitch line
    if (!freq.empty()) layout_.addWrapped(freq.data(), freq.size(), kSmall - 2, EntryLayout::C_DIM);
}

void LookupView::setDictionaryPlace(int index, int count) {
    if (index == dictIndex_ && count == dictCount_) return;
    dictIndex_ = index;
    dictCount_ = count;
    if (selBlock_ >= 0) buildEntry();  // the name line shows it
}

void LookupView::dictionaryChanged() {
    cache_.clear();
    status_.clear();
    if (selBlock_ >= 0) {
        const int b = selBlock_;
        const size_t byte = selByte_;
        selectAt(b, byte);
    } else {
        buildEntry();
    }
}

void LookupView::splitAll() {
    for (size_t b = 0; b < blocks_.size(); b++) stops(b);
}

void LookupView::setOnHomeDictionary(bool home) {
    if (home == onHomeDict_) return;
    onHomeDict_ = home;
}

// Where words start in block b (the longest dictionary match from each word's end, chunkEnd): one more word of it.
void LookupView::splitWord(size_t b) const {
    if (stopsReady_[b]) return;
    const std::string &t = blocks_[b];
    Split &sp = split_[b];
    if (sp.at < t.size()) {
        const size_t at = sp.at;
        auto pieceEnd = [&](size_t k) {  // where the k-th match from here on ends
            while (sp.ahead.size() <= k) sp.ahead.push_back(chunkEnd(dict_, t, sp.ahead.empty() ? at : sp.ahead.back()));
            return sp.ahead[k];
        };
        size_t end = pieceEnd(0), pieces = 1, numBytes;
        std::string numKanji;
        // a number with the word it starts read as kanji (2人 as 二人): one word, not a stop at each piece, when
        // the longest match there ends where a piece ends
        if (kanjiNumberAt(t, at, numBytes, numKanji)) {
            size_t longest = 0;
            for (const Result &r : scanWordAt(dict_, t, at).results) longest = std::max(longest, r.surface.size());
            size_t e = end, k = 0;
            while (e - at < longest && e < t.size()) e = pieceEnd(++k);
            if (e - at == longest && k > 0) {
                end = e;
                pieces = k + 1;
            }
        }
        size_t i = at;
        if (isWordChar(utf8Next(t, i))) {
            stops_[b].push_back(at);
            sp.lens.push_back(end - at);
        }
        sp.at = end;
        sp.ahead.erase(sp.ahead.begin(), sp.ahead.begin() + pieces);
        if (end < t.size()) return;
    }
    // known words are looked for at every character, not only where the split starts words:
    // 天気 in いい天気, the second ケーキ in ケーキとケーキ
    size_t k = 0;
    for (size_t i = 0; i < t.size();) {
        Mark m;
        m.byte = i;
        bool word = isWordChar(utf8Next(t, i));
        while (k < stops_[b].size() && stops_[b][k] < m.byte) k++;
        m.stop = k < stops_[b].size() && stops_[b][k] == m.byte;
        if (m.stop) m.word = sp.lens[k];
        m.first = i - m.byte;
        if (word) marks_[b].push_back(m);
    }
    stopsReady_[b] = 1;
    sp = Split();
}

const std::vector<size_t> &LookupView::stops(size_t b) const {
    while (!stopsReady_[b]) splitWord(b);
    return stops_[b];
}

const std::string &LookupView::sentence() const {
    static const std::string none;
    return selBlock_ >= 0 ? blocks_[selBlock_] : none;
}

std::string LookupView::selectedText() const {
    if (selBlock_ < 0) return "";
    return blocks_[selBlock_].substr(selByte_, selLen_);
}

int LookupView::selectedCell() const {
    for (size_t i = 0; i < cells_.size(); i++)
        if (cells_[i].block == selBlock_ && cells_[i].byte == selByte_) return (int)i;
    return -1;
}

bool LookupView::selectAt(int block, size_t byte) {
    if (block < 0 || block >= (int)blocks_.size() || byte >= blocks_[block].size()) return false;
    selBlock_ = block;
    selByte_ = byte;
    so_ = lookup(block, byte);
    resultIdx_ = 0;
    buildEntry();
    keepVisible();
    return true;
}

// L/R pages through what is worth seeing: every match of the longest word here (homographs),
// then at most two of each shorter length; no one-kana matches when a longer word is there.
void LookupView::trimResults(SearchOutput &so) {
    size_t longest = 0;
    for (const Result &r : so.results) longest = std::max(longest, r.surface.size());
    std::vector<Result> kept;
    size_t lastLen = 0;
    unsigned ofLen = 0;
    for (const Result &r : so.results) {
        size_t len = r.surface.size();
        if (len < longest) {
            size_t i = 0;
            uint32_t cp = utf8Next(r.surface, i);
            if (i == len && isKanaCp(cp)) continue;  // a lone kana inside a longer word
            if (len != lastLen) { lastLen = len; ofLen = 0; }
            if (++ofLen > 2) continue;
        } else if (kept.size() >= 12) {
            continue;
        }
        kept.push_back(r);
    }
    // longest first (scanAt's order), shorter after
    std::stable_sort(kept.begin(), kept.end(),
                     [](const Result &a, const Result &b) { return a.surface.size() > b.surface.size(); });
    so.results.swap(kept);
}

void LookupView::buildEntry() {
    topScroll_ = 0;
    const int W = entryW() - 2 * kTopMargin;
    layout_.clear(kTopMargin, W);
    if (selBlock_ < 0 || selBlock_ >= (int)blocks_.size()) return;  // nothing selected (no word in the text)
    const std::string &t = blocks_[selBlock_];
    size_t i = selByte_;
    utf8Next(t, i);
    selLen_ = i - selByte_;  // one character when nothing matches
    auto small = [&](const std::string &text, EntryLayout::Color c) {
        layout_.addWrapped(text.data(), text.size(), kSmall, c);
    };
    if (so_.results.empty()) {
        const std::string where = dict_.title().empty() ? "the dictionary" : dict_.title();
        const std::string none = "Nothing in " + where + " starts at「" + t.substr(selByte_, selLen_) + "」";
        layout_.addWrapped(none.data(), none.size(), kSenseSize, EntryLayout::C_DIM);
        if (dictCount_ > 1) {
            const std::string next = std::to_string(dictIndex_ + 1) + "/" + std::to_string(dictCount_) +
                                     " \u00b7 SELECT for the next dictionary";
            small(next, EntryLayout::C_DIM);
        }
        return;
    }
    const Result &r = so_.results[resultIdx_];
    if (!r.surface.empty()) selLen_ = r.surface.size();
    Entry e;
    if (!dict_.entry(r.entryId, e, false)) {
        small("Could not read this entry.", EntryLayout::C_DIM);
        return;
    }
    const int maxW = W - 34;  // room for the 1/3 counter
    // headword (reading)
    std::string expr = expressionFor(e, r.matchedKey);
    const bool showReading = !e.reading.empty() && e.reading != expr;
    const std::string reading = showReading ? " (" + e.reading + ")" : "";
    // how common it is (JPDB rank, as Rubi shows it): "#1,234"
    std::string rank;
    if (e.freqRank && !(meta_ && meta_->count(MetaFile::FREQ) > 0)) {  // frequency files: their own line
        std::string n = std::to_string(e.freqRank);
        for (int k = (int)n.size() - 3; k > 0; k -= 3) n.insert((size_t)k, ",");
        rank = " #" + n;
    }
    int headW = tr_.width(expr + reading, kHeadSize) + tr_.width(rank, kSmall + 2);
    if (headW > maxW) {  // too long: reading (and rank) on a line of their own
        layout_.beginRow(kHeadSize + 8);
        layout_.add(expr.data(), expr.size(), kHeadSize, EntryLayout::C_WORD);
        layout_.endRow();
        if (showReading || !rank.empty()) {
            layout_.beginRow(kSenseLine + 2);
            if (showReading) layout_.add(e.reading.data(), e.reading.size(), kSenseSize + 2, EntryLayout::C_READING);
            const std::string rk = showReading ? rank : rank.empty() ? rank : rank.substr(1);
            if (!rk.empty()) layout_.add(rk.data(), rk.size(), kSmall + 2, EntryLayout::C_DIM);
            layout_.endRow();
        }
    } else {
        layout_.beginRow(kHeadSize + 8);
        layout_.add(expr.data(), expr.size(), kHeadSize, EntryLayout::C_WORD);
        if (showReading) layout_.add(reading.data(), reading.size(), kHeadSize, EntryLayout::C_READING);
        if (!rank.empty()) layout_.add(rank.data(), rank.size(), kSmall + 2, EntryLayout::C_DIM);
        layout_.endRow();
    }
    addPitchAndFrequency(e, expr);
    if (!r.reasons.empty()) {
        std::string conj = r.reasons;
        for (size_t p; (p = conj.find(" > ")) != std::string::npos;) conj.replace(p, 3, " → ");
        small("Conjugation: " + conj, EntryLayout::C_CONJ);
    }
    std::string others;
    for (const std::string &k : e.kanjiForms)
        if (k != expr && others.size() < 60) others += (others.empty() ? "" : "・") + k;
    if (!others.empty()) small("Also written " + others, EntryLayout::C_DIM);
    // the dictionary's name, then its entry as the PC laid it out (dict.bin: the sense lines)
    if (!dict_.title().empty()) {
        std::string name = dict_.title();
        if (dictCount_ > 1) name += "   " + std::to_string(dictIndex_ + 1) + "/" + std::to_string(dictCount_) + " \u00b7 SELECT";
        small(name, EntryLayout::C_DIM);
    }
    if (!layout_.addEntry(dict_, r.entryId) && layout_.truncated()) small("(the rest of this entry doesn't fit)", EntryLayout::C_DIM);
}

void LookupView::keepVisible() {
    int c = selectedCell();
    if (c < 0) return;
    const int areaH = textBottom() - kTextTop;
    int top = rows_[cells_[c].row].y;
    // the whole selection (it may run onto the next row)
    int lastRow = cells_[c].row;
    for (size_t i = c; i < cells_.size() && cells_[i].block == selBlock_ && cells_[i].byte < selByte_ + selLen_; i++)
        lastRow = cells_[i].row;
    int bottom = rows_[lastRow].y + rowH_;
    if (bottom - scrollY_ > areaH) scrollY_ = bottom - areaH;
    if (top < scrollY_) scrollY_ = top;
    if (scrollY_ < 0) scrollY_ = 0;
}

int LookupView::charAt(int x, int y) const {
    if (textOnTop_ || y < kTextTop || y >= textBottom()) return -1;
    int cy = y - kTextTop + scrollY_;
    for (const Row &r : rows_) {
        if (cy < r.y || cy >= r.y + rowH_) continue;
        int best = -1, bestD = 1 << 30;
        for (int i = r.first; i < r.end; i++) {
            const Cell &c = cells_[i];
            int d = x < c.x ? c.x - x : (x >= c.x + c.w ? x - (c.x + c.w) + 1 : 0);
            if (d < bestD) { bestD = d; best = i; }
        }
        return bestD <= 8 ? best : -1;
    }
    return -1;
}

bool LookupView::tap(int x, int y, Button &button) {
    button = kNone;
    if (y >= kButtonY - 4) {
        int w = (kBottomW - 16) / 3;
        int i = (x - 8) / w;
        if (x < 8 || i > 2) return false;
        button = i == 0 ? kSave : (i == 1 ? kHide : kClose);
        return false;
    }
    int c = charAt(x, y);
    if (c < 0 || !isWordChar(cells_[c].cp)) return false;
    if (cells_[c].block == selBlock_ && cells_[c].byte == selByte_) return false;  // already shown
    status_.clear();
    return selectAt(cells_[c].block, cells_[c].byte);
}

// The dictionary matches at a spot, remembered: moving back and forth costs no disk reads, and
// prefetch() looks the neighbours up while the player reads.
SearchOutput LookupView::lookup(int block, size_t byte) {
    for (const Cached &c : cache_)
        if (c.block == block && c.byte == byte) return c.so;
    Cached c;
    c.block = block;
    c.byte = byte;
    c.so = scanWordAt(dict_, blocks_[block], byte);  // a number also as kanji: 2人 -> 二人
    trimResults(c.so);
    if (!c.so.results.empty()) {  // read its entry too, so its disk blocks are in the cache
        Entry e;
        dict_.entry(c.so.results[0].entryId, e, false);
    }
    if (cache_.size() >= 64) cache_.erase(cache_.begin());
    cache_.push_back(c);
    return c.so;
}

bool LookupView::isCached(int block, size_t byte) const {
    for (const Cached &c : cache_)
        if (c.block == block && c.byte == byte) return true;
    return false;
}

bool LookupView::wordTarget(int dir, int &block, size_t &byte, bool *more) const {
    if (selBlock_ < 0) return false;
    if (dir > 0) {
        const size_t from = selByte_ + std::max<size_t>(selLen_, 1);
        for (size_t b = selBlock_; b < blocks_.size(); b++)
            for (size_t k = 0;; k++) {  // the text is split only as far as the answer
                while (k >= stops_[b].size() && !stopsReady_[b]) {
                    splitWord(b);
                    if (more) { *more = true; return false; }
                }
                if (k >= stops_[b].size()) break;
                if (b > (size_t)selBlock_ || stops_[b][k] >= from) { block = (int)b; byte = stops_[b][k]; return true; }
            }
    } else {
        for (int b = selBlock_; b >= 0; b--) {
            while (!stopsReady_[b] && (b < selBlock_ || split_[b].at < selByte_)) {
                splitWord(b);
                if (more) { *more = true; return false; }
            }
            for (size_t k = stops_[b].size(); k-- > 0;)
                if (b < selBlock_ || stops_[b][k] < selByte_) { block = b; byte = stops_[b][k]; return true; }
        }
    }
    return false;
}

bool LookupView::rowTarget(int dir, int &block, size_t &byte) const {
    int c = selectedCell();
    if (c < 0) return false;
    int target = cells_[c].row + dir;
    if (target < 0 || target >= (int)rows_.size()) return false;
    int cx = cells_[c].x + cells_[c].w / 2, best = -1, bestD = 1 << 30;
    for (int i = rows_[target].first; i < rows_[target].end; i++) {
        if (!isWordChar(cells_[i].cp)) continue;
        int d = std::abs(cells_[i].x + cells_[i].w / 2 - cx);
        if (d < bestD) { bestD = d; best = i; }
    }
    if (best < 0) return false;
    block = cells_[best].block;
    byte = cells_[best].byte;
    return true;
}

bool LookupView::moveWord(int dir) {
    int b;
    size_t at;
    if (!wordTarget(dir, b, at)) return false;
    status_.clear();
    return selectAt(b, at);
}

bool LookupView::moveRow(int dir) {
    int b;
    size_t at;
    if (!rowTarget(dir, b, at)) return false;
    status_.clear();
    return selectAt(b, at);
}

// One step: a word split off, a place looked up or a word's files asked, then back to the buttons.
bool LookupView::prefetch() {
    if (selBlock_ < 0) return false;
    int b;
    size_t at;
    bool more = false;
    // where the next press goes: the next and previous words, the rows below and above
    auto target = [&](int step) {
        return step == 0 ? wordTarget(1, b, at, &more) : step == 1 ? wordTarget(-1, b, at, &more) : rowTarget(step == 2 ? 1 : -1, b, at);
    };
    for (int step = 0; step < 4; step++) {
        const bool ok = target(step);
        if (more) return true;
        if (ok && !isCached(b, at)) { lookup(b, at); return true; }
    }
    // and their pitch accent / frequency answers (a step per word, every file)
    for (int step = 0; step < 4; step++)
        if (target(step) && warmMeta(b, at)) return true;
    // then a few words further on
    int ahead = 0;
    for (size_t bl = selBlock_; bl < blocks_.size() && ahead <= 6; bl++)
        for (size_t k = 0;; k++) {
            if (k >= stops_[bl].size()) {
                if (stopsReady_[bl]) break;
                splitWord(bl);
                return true;
            }
            const size_t st = stops_[bl][k];
            if (bl == (size_t)selBlock_ && st <= selByte_) continue;
            if (++ahead > 6) break;
            if (!isCached((int)bl, st)) { lookup((int)bl, st); return true; }
        }
    // then which words the player has already
    return checkKnown();
}

static bool hasKanji(const std::string &s) {
    for (size_t i = 0; i < s.size();)
        if (isKanjiCp(utf8Next(s, i))) return true;
    return false;
}

static bool hasKatakana(const std::string &s) {
    for (size_t i = 0; i < s.size();) {
        uint32_t cp = utf8Next(s, i);
        if (cp >= 0x30A1 && cp <= 0x30FA) return true;
    }
    return false;
}

static std::string toKatakana(const std::string &s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        uint32_t cp = utf8Next(s, i);
        utf8Append(out, cp >= 0x3041 && cp <= 0x3096 ? cp + 0x60 : cp);
    }
    return out;
}

// The spellings the word at a spot could have on a card, for the match a lookup there shows
// first (the others are mostly other words that happen to share the kana); len = its length.
// Written in kanji: the kanji spellings. Written in kana: the kana (a card for 帰る doesn't make
// every かえる green), and, for hiragana of two characters or more, the word's kanji spelling.
void LookupView::formsOf(const SearchOutput &so, std::vector<std::string> &forms, size_t &len, bool *kanjiSurface,
                         size_t word, const Result *pick) {
    forms.clear();
    len = 0;
    const Result *r = nullptr;
    if (pick) {
        r = pick;
    } else {
        for (const Result &x : so.results)
            if (word ? x.surface.size() == word && !r : !r || x.surface.size() > r->surface.size()) r = &x;
    }
    if (kanjiSurface) *kanjiSurface = false;
    if (!r) return;
    len = r->surface.size();
    size_t numBytes = 0;
    std::string numKanji;
    auto put = [&](const std::string &f) {
        if (!f.empty() && std::find(forms.begin(), forms.end(), f) == forms.end()) forms.push_back(f);
    };
    Entry e;
    const bool haveEntry = dict_.entry(r->entryId, e, false);  // the forms only: no sense lines
    // a number found as kanji (3つ as 三つ): its spellings are the kanji ones, as if it had been written so
    if (hasKanji(r->surface) || kanjiNumberAt(r->surface, 0, numBytes, numKanji)) {
        if (kanjiSurface) *kanjiSurface = true;
        if (haveEntry) {
            put(cardExpressionFor(e, r->matchedKey));
            put(expressionFor(e, r->matchedKey));
        }
        return;
    }
    put(r->matchedKey);  // the dictionary form in hiragana
    put(toKatakana(r->matchedKey));
    if (haveEntry && !hasKanji(e.expression)) put(e.expression);
    size_t i = 0, chars = 0;
    while (i < r->surface.size()) { utf8Next(r->surface, i); chars++; }
    if (haveEntry && chars >= 2 && !hasKatakana(r->surface)) put(cardExpressionFor(e, r->matchedKey));
}

// Checks one more word stop against the known words. False when all are checked.
bool LookupView::checkKnown() {
    // only in the first dictionary: another one (Select) would split the text and spell the words its own way
    if (!known_ || !onHomeDict_ || !showKnown_) return false;
    for (size_t b = 0; b < blocks_.size(); b++) {
        if (!stopsReady_[b]) { splitWord(b); return true; }
        for (Mark &m : marks_[b]) {
            if (m.state) continue;
            SearchOutput so;
            bool cached = false;
            for (const Cached &c : cache_)
                if (c.block == (int)b && c.byte == m.byte) { so = c.so; cached = true; break; }
            if (!cached) {  // looked up without taking a place in the cache the moves use
                so = scanWordAt(dict_, blocks_[b], m.byte);
                trimResults(so);
            }
            bool kanji = false;
            formsOf(so, m.forms, m.len, &kanji, m.stop ? m.word : 0);  // at a word: the word as split
            m.state = 1;
            // inside a word the split found, only words in kanji (天気 in いい天気, not した in 倒した)
            m.counts = m.stop || (kanji && m.len > m.first);
            if (m.counts)
                for (const std::string &f : m.forms)
                    if (known_->has(f)) { m.state = 2; redraw_ = true; break; }
            return true;
        }
    }
    return false;
}

std::vector<std::string> LookupView::selectedForms() {
    std::vector<std::string> forms;
    size_t len;
    if (selBlock_ >= 0) formsOf(so_, forms, len, nullptr, 0, result());  // the match on screen (L/R)
    return forms;
}

void LookupView::refreshKnown() {
    if (!known_) return;
    for (std::vector<Mark> &ms : marks_)
        for (Mark &m : ms) {
            if (!m.state) continue;
            m.state = 1;
            if (m.counts)
                for (const std::string &f : m.forms)
                    if (known_->has(f)) { m.state = 2; break; }
        }
}

bool LookupView::isKnown(const Cell &c) const {
    if (!showKnown_ || (size_t)c.block >= marks_.size()) return false;
    for (const Mark &m : marks_[c.block])
        if (m.state == 2 && c.byte >= m.byte && c.byte < m.byte + m.len) return true;
    return false;
}

bool LookupView::page(int dir) {
    size_t n = so_.results.size();
    if (n < 2) return false;
    resultIdx_ = (resultIdx_ + n + (dir > 0 ? 1 : n - 1)) % n;
    buildEntry();
    keepVisible();
    return true;
}

int LookupView::topLinesFit() const {  // from topScroll_
    int y = kTopMargin, n = 0;
    for (int i = topScroll_; i < layout_.rowCount(); i++, n++) {
        if (y + layout_.row(i).height > entryEnd()) break;
        y += layout_.row(i).height;
    }
    return n;
}

bool LookupView::scroll(int lines) {
    int before = topScroll_;
    // the furthest down that still fills the screen
    int maxScroll = layout_.rowCount();
    for (int h = 0; maxScroll > 0 && h + layout_.row(maxScroll - 1).height <= entryEnd() - kTopMargin;)
        h += layout_.row(--maxScroll).height;
    topScroll_ = std::max(0, std::min(topScroll_ + lines, maxScroll));
    return topScroll_ != before;
}

const LookupView::Saved *LookupView::savedHere() const {
    const Result *r = result();
    if (!r) return nullptr;
    for (const Saved &s : saved_)
        if (s.block == selBlock_ && s.byte == selByte_ && s.dict == dictIndex_ && s.entryId == r->entryId) return &s;
    return nullptr;
}

const std::string *LookupView::savedTag() const {
    const Saved *s = savedHere();
    return s ? &s->tag : nullptr;
}

const std::vector<std::string> *LookupView::savedForms() const {
    const Saved *s = savedHere();
    return s ? &s->forms : nullptr;
}

void LookupView::unmarkSaved() {
    const Saved *s = savedHere();
    if (s) saved_.erase(saved_.begin() + (s - saved_.data()));
}

void LookupView::markSaved(const std::string &tag) {
    const Result *r = result();
    if (selBlock_ < 0 || !r) return;
    std::vector<std::string> forms;
    size_t len;
    formsOf(so_, forms, len, nullptr, 0, r);
    saved_.push_back({selBlock_, selByte_, selLen_, dictIndex_, r->entryId, tag, forms});
    if (!known_ || forms.empty()) return;
    // the word is known now: wherever else it is in the text, it turns green too
    for (const std::string &f : forms) known_->add(f);
    for (std::vector<Mark> &ms : marks_)
        for (Mark &m : ms)
            if (m.state == 1 && m.counts)
                for (const std::string &f : m.forms)
                    if (std::find(forms.begin(), forms.end(), f) != forms.end()) { m.state = 2; break; }
}

bool LookupView::isSaved(const Cell &c) const {
    for (const Saved &s : saved_)
        if (s.block == c.block && c.byte >= s.byte && c.byte < s.byte + s.len) return true;
    return false;
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
static void frame(Canvas &c, int x, int y, int w, int h, Rgb fill, Rgb edge) {
    c.fill(x, y, w, h, edge);
    c.fill(x + 1, y + 1, w - 2, h - 2, fill);
}

void LookupView::drawTop(Canvas &c, Panel p, bool bandShaded) {
    if (textOnTop_) drawTextPanel(c, p);
    else drawEntryPanel(c, p, bandShaded);
}

void LookupView::drawBottom(Canvas &c, Panel p, bool bandShaded) {
    if (p == Panel::Hidden) return;
    if (textOnTop_) drawEntryPanel(c, p, bandShaded);
    else drawTextPanel(c, p);
    drawButtons(c);
}

// The text that was read, a row at a time (whole rows only), the selection highlighted.
void LookupView::drawTextPanel(Canvas &c, Panel p) {
    if (p == Panel::Hidden) return;
    const int W = textW(), bottomY = textBottom(), areaH = bottomY - kTextTop;
    if (p == Panel::Shown) c.fill(0, 0, W, textOnTop_ ? kTopH : kBottomH, kBg);
    // block separators
    for (size_t r = 1; r < rows_.size(); r++)
        if (rows_[r].block != rows_[r - 1].block) {
            int y = kTextTop + rows_[r].y - scrollY_ - kBlockGap / 2 - 1;
            if (y >= kTextTop && y < bottomY) c.fill(kMargin, y, W - 2 * kMargin, 1, kRule);
        }
    for (const Row &r : rows_) {
        int y = r.y - scrollY_;
        if (y < 0 || y + rowH_ > areaH) continue;  // only whole rows
        y += kTextTop;
        for (int i = r.first; i < r.end; i++) {
            const Cell &cl = cells_[i];
            bool sel = cl.block == selBlock_ && cl.byte >= selByte_ && cl.byte < selByte_ + selLen_;
            if (sel) c.fill(cl.x - 1, y + 1, cl.w + 2, rowH_ - 2, kWordBg);
        }
        for (int i = r.first; i < r.end; i++) {
            const Cell &cl = cells_[i];
            bool sel = cl.block == selBlock_ && cl.byte >= selByte_ && cl.byte < selByte_ + selLen_;
            Rgb col = sel ? kWord : (isSaved(cl) || isKnown(cl) ? kSavedC : kText);
            tr_.drawChar(c, cl.x, y + (rowH_ - textSize_) / 2, cl.cp, textSize_, col);
        }
    }
    // more text above / below
    if (scrollY_ > 0) tr_.draw(c, W - 14, kTextTop - 4, "▲", 12, kDim);
    if (contentH_ - scrollY_ > areaH) tr_.draw(c, W - 14, bottomY - 10, "▼", 12, kDim);
    // status, or the controls
    if (!status_.empty()) {
        std::vector<std::string> s = tr_.wrap(status_, kStatusSize, W - 2 * kMargin);
        if (!s.empty()) tr_.draw(c, kMargin, statusY(), s[0], kStatusSize, statusColor_);
    } else {
        std::string hint = "\uE049 words  \uE079\uE07A scroll  \uE07B\uE07C\uE052\uE053 meanings  \uE003 known";
        int w = tr_.width(hint, 13);
        tr_.draw(c, (W - w) / 2, statusY() + 1, hint, 13, kDim);
    }
}

void LookupView::drawButtons(Canvas &c) {
    const int bw = (kBottomW - 16) / 3;
    const char *labels[3] = {savedTag() ? "\uE000 Undo" : "\uE000 Save", hidden_ ? "\uE002 Show" : "\uE002 Hide",
                             "\uE001 Close"};
    for (int i = 0; i < 3; i++) {
        int x = 8 + i * bw;
        frame(c, x + 2, kButtonY, bw - 4, kButtonH, kButton, kButtonEdge);
        Rgb col = (i == 0 && !hasResult()) ? kDim : kText;
        int w = tr_.width(labels[i], 16);
        tr_.draw(c, x + (bw - w) / 2, kButtonY + (kButtonH - 16) / 2, labels[i], 16, col);
    }
}

int LookupView::entryBand() const {
    int h = kTopMargin;
    for (int i = topScroll_; i < layout_.rowCount() && h + layout_.row(i).height <= entryEnd(); i++) h += layout_.row(i).height;
    return std::min(h + 6, textOnTop_ ? kButtonY - 4 : kTopH);
}

void LookupView::drawEntryPanel(Canvas &c, Panel p, bool bandShaded) {
    if (p == Panel::Hidden) return;
    const int W = entryW(), end = entryEnd();
    if (p == Panel::Shown) {
        // a darker band behind the entry, so it reads over a bright speech bubble too
        const int h = entryBand();
        if (!bandShaded) c.shade(0, 0, W, h, kBandShade);
        if (h < (textOnTop_ ? kBottomH : kTopH)) c.fill(0, h, W, 1, kRule);
    }
    // what each role is drawn in (EntryLayout::Color order)
    static const Rgb kColors[EntryLayout::C_COUNT] = {kText, kDim, kWord, kReading, kConj, kLink, kExample,
                                                      kChipPos, kChipMisc, kChipField, kChipDialect, kChipOther};
    int y = kTopMargin;
    for (int i = topScroll_; i < layout_.rowCount(); i++) {
        const EntryLayout::Row &row = layout_.row(i);
        if (y + row.height > end) break;
        for (int k = row.first; k < row.first + row.count; k++) {
            const EntryLayout::Span &s = layout_.span(k);
            const Rgb col = kColors[s.color < EntryLayout::C_COUNT ? s.color : 0];
            if (s.kind == EntryLayout::K_CHIP) {  // the tag on a box of its colour, darkened
                const int h = EntryLayout::kChip + 4;
                c.fill(s.x, y + s.y, s.w, h, Rgb(col.r / 4 + 18, col.g / 4 + 20, col.b / 4 + 24));
                tr_.draw(c, s.x + EntryLayout::kChipPad, y + s.y + 2, layout_.text(s), s.len, s.size, col);
            } else {
                const int end = tr_.draw(c, s.x, y + s.y, layout_.text(s), s.len, s.size, col);
                if (s.deco & EntryLayout::D_OVER) c.fill(s.x, y + s.y + 1, end - s.x, 1, col);  // high pitch
                if (s.deco & EntryLayout::D_DROP) c.fill(end - 1, y + s.y + 1, 1, s.size / 3, col);  // the downstep
            }
        }
        y += row.height;
    }
    // which match of how many (L/R for the others)
    if (so_.results.size() > 1) {
        char b[24];
        snprintf(b, sizeof(b), "%u/%u", (unsigned)resultIdx_ + 1, (unsigned)so_.results.size());
        std::string t = std::string("\uE052") + b + "\uE053";
        int w = tr_.width(t, kSmall);
        tr_.draw(c, W - kTopMargin - w, kTopMargin + 4, t, kSmall, kDim);
    }
    if (topScroll_ > 0) tr_.draw(c, W - 18, end - 34, "▲", 12, kDim);
    if (topScroll_ + topLinesFit() < layout_.rowCount()) tr_.draw(c, W - 18, end - 14, "▼", 12, kDim);
}

}  // namespace kt
