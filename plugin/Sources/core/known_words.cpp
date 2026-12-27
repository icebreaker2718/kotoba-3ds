#include "core/known_words.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <new>

namespace kt {

void KnownWords::clear() {
    extra_.clear();
    file_ = nullptr;
    fileSize_ = 0;
    fileCount_ = 0;
    std::vector<uint32_t>().swap(blockStart_);
    std::vector<uint32_t>().swap(keyOff_);
    std::string().swap(keys_);
    std::vector<std::string>().swap(spill_);
    spillDropped_ = 0;
    std::vector<char>().swap(block_);
    blockIdx_ = -1;
}

namespace {
// A line's word: spaces and a '\r' trimmed; empty for a blank line or a '#' comment.
void lineWord(const char *s, size_t n, const char *&w, size_t &wn) {
    size_t a = 0, b = n;
    while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == '\r' || s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    w = s + a;
    wn = (b > a && s[a] != '#') ? b - a : 0;
}
// strcmp of (a, an) and the '\0'-ended b, by unsigned bytes
int cmpWord(const char *a, size_t an, const char *b) {
    size_t bn = strlen(b);
    int c = memcmp(a, b, an < bn ? an : bn);
    if (c) return c;
    return an < bn ? -1 : an > bn ? 1 : 0;
}
}  // namespace

bool KnownWords::openFile(Reader *r, size_t blockBytes) {
    clear();
    if (!r) return false;
    const uint32_t size = r->size();
    // big pieces: each read from the SD card costs milliseconds, however small. Short of memory, small ones
    size_t chunkBytes = 32 * 1024;
    std::unique_ptr<char[]> chunk;
    while (!(chunk = std::unique_ptr<char[]>(new (std::nothrow) char[chunkBytes])) && chunkBytes > 1024) chunkBytes /= 2;
    if (!chunk) return false;
    std::string carry, prev;  // a line cut by the chunk's end; the last word in order
    bool havePrev = false;
    uint32_t lineStart = 0, maxBlock = 0;
    auto startBlock = [&](uint32_t at, const char *key, size_t kn, bool after) {
        if (!blockStart_.empty()) maxBlock = std::max(maxBlock, at - blockStart_.back());
        blockStart_.push_back(at);
        keyOff_.push_back((uint32_t)keys_.size());
        keys_.append(key, kn);
        if (after) keys_.push_back('\x01');  // just after that word: it stays in the block before
        keys_.push_back('\0');
    };
    auto line = [&](const char *s, size_t n, uint32_t at) {
        const char *w;
        size_t wn;
        lineWord(s, n, w, wn);
        if (!wn) return;
        if (havePrev) {
            const int c = cmpWord(w, wn, prev.c_str());
            if (c == 0) return;  // the same word again
            if (c < 0) {         // out of order: in memory
                if (spill_.size() < kMaxSpill) spill_.emplace_back(w, wn);
                else spillDropped_++;
                // a long run of them (an unsorted list, many cards' words appended) still ends blocks, so no block
                // grows past ~blockBytes: its key is just after the last word in order, which the run doesn't change
                if (at - blockStart_.back() >= blockBytes) startBlock(at, prev.data(), prev.size(), true);
                return;
            }
        }
        prev.assign(w, wn);
        havePrev = true;
        fileCount_++;
        if (blockStart_.empty() || at - blockStart_.back() >= blockBytes) startBlock(at, w, wn, false);
    };
    for (uint32_t off = 0; off < size;) {
        const uint32_t n = std::min<uint32_t>((uint32_t)chunkBytes, size - off);
        if (!r->read(off, chunk.get(), n)) { clear(); return false; }
        size_t s = 0;
        for (size_t i = 0; i < n; i++) {
            if (chunk[i] != '\n') continue;
            if (!carry.empty()) {
                carry.append(chunk.get() + s, i - s);
                line(carry.data(), carry.size(), lineStart);
                carry.clear();
            } else {
                line(chunk.get() + s, i - s, lineStart);
            }
            s = i + 1;
            lineStart = off + (uint32_t)s;
        }
        carry.append(chunk.get() + s, n - s);
        // a line longer than any block may be means it isn't a word list: refused before it fills the memory
        if (carry.size() > kMaxBlockBytes) { clear(); return false; }
        off += n;
    }
    if (!carry.empty()) line(carry.data(), carry.size(), lineStart);
    if (!blockStart_.empty()) maxBlock = std::max(maxBlock, size - blockStart_.back());
    std::sort(spill_.begin(), spill_.end());
    spill_.erase(std::unique(spill_.begin(), spill_.end()), spill_.end());
    blockStart_.shrink_to_fit();
    keyOff_.shrink_to_fit();
    keys_.shrink_to_fit();
    spill_.shrink_to_fit();
    // a block is ~blockBytes plus its last line; a list with a line this long isn't one (and the block buffer must
    // never be a big allocation: in the 5 MiB heap a failed one aborts the plugin)
    if (maxBlock > kMaxBlockBytes) { clear(); return false; }
    block_.resize(maxBlock);
    file_ = r;
    fileSize_ = size;
    return true;
}

bool KnownWords::hasInFile(const char *w) const {
    if (!file_ || blockStart_.empty()) return false;
    // the last block whose first word is <= w
    size_t lo = 0, hi = blockStart_.size();
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (strcmp(keys_.c_str() + keyOff_[mid], w) <= 0) lo = mid + 1;
        else hi = mid;
    }
    if (lo == 0) return false;
    const size_t b = lo - 1;
    const uint32_t start = blockStart_[b], end = b + 1 < blockStart_.size() ? blockStart_[b + 1] : fileSize_;
    if (end - start > block_.size()) return false;
    if (blockIdx_ != (int)b) {
        blockIdx_ = -1;
        if (!file_->read(start, block_.data(), end - start)) return false;
        blockIdx_ = (int)b;
    }
    const char *p = block_.data(), *e = p + (end - start);
    while (p < e) {
        const char *nl = (const char *)memchr(p, '\n', e - p);
        const char *le = nl ? nl : e;
        const char *lw;
        size_t ln;
        lineWord(p, le - p, lw, ln);
        if (ln && cmpWord(lw, ln, w) == 0) return true;
        if (!nl) break;
        p = nl + 1;
    }
    return false;
}

void KnownWords::add(const std::string &word) {
    if (word.empty()) return;
    auto at = std::lower_bound(extra_.begin(), extra_.end(), word);
    if (at == extra_.end() || *at != word) extra_.insert(at, word);
}

void KnownWords::add(const std::vector<std::string> &words) {
    for (const std::string &w : words)
        if (!w.empty()) extra_.push_back(w);
    std::sort(extra_.begin(), extra_.end());
    extra_.erase(std::unique(extra_.begin(), extra_.end()), extra_.end());
}

void KnownWords::remove(const std::string &word) {
    auto it = std::lower_bound(extra_.begin(), extra_.end(), word);
    if (it != extra_.end() && *it == word) extra_.erase(it);
}

bool KnownWords::has(const std::string &word) const {
    if (word.empty()) return false;
    if (std::binary_search(extra_.begin(), extra_.end(), word)) return true;
    if (std::binary_search(spill_.begin(), spill_.end(), word)) return true;
    return hasInFile(word.c_str());
}

}  // namespace kt
