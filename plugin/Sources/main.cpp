// Kotoba3DS - in-game Japanese dictionary + Anki mining log, as a Luma3DS (CTRPF) plugin.
//
// In a game, press a hotkey (default ZL+ZR: the top screen; the touchscreen and both screens can
// have their own): the game pauses, the 3DS reads the screen itself (on-device OCR,
// plugin/Sources/vocr) and shows the text: tap a word (or move with the Circle Pad) and its entry
// shows over the dimmed game (the layout follows Rubi for Vita's overlay). Saved words go to
// SD:/3ds/kotoba3ds/mined.tsv with a screenshot; "Make Anki cards" in the menu sends them
// to tools/ocr_server.py on the PC (or tools/mine.py reads them later).
#include <3ds.h>
#include <CTRPluginFramework.hpp>
#include <csvc.h>  // Luma's extra system calls (cache maintenance for the memory patches)

#include <algorithm>
#include <deque>
#include <iterator>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include <malloc.h>
#include <unistd.h>

#include "core/bmp.hpp"
#include "core/dict.hpp"
#include "core/correct.hpp"
#include "core/hotkeys.hpp"
#ifdef KT_ALPHA_DIAG
#include "core/game_code.hpp"
#endif
#include "core/known_words.hpp"
#include "core/local_ocr.hpp"
#include "core/mem_share.hpp"
#include "core/lookup_view.hpp"
#include "core/menu_view.hpp"
#include "core/net.hpp"
#include "core/search.hpp"
#include "core/swap_version.hpp"
#include "core/textbox.hpp"
#include "core/textlines.hpp"
#include "screen_ui.hpp"
#include <new>

extern "C" u32 __ctru_heap_size;  // libctru: the plugin's heap (what Luma gave it, minus code and CTRPF's own)

namespace CTRPluginFramework {
extern FS_Archive _sdmcArchive;  // CTRPF's SD card archive (File uses it)
// CTRPF's own record of the system's sleep request (the lid closed), as its menus use it: in
// libctrpf, though its header isn't installed with it.
class SystemImpl {
public:
    static bool WantsToSleep(void);
    static void ReadyToSleep(void);
    static u32 RosalinaHotkey;  // the buttons that open Luma's Rosalina menu (0: not known)
};

// ---------------------------------------------------------------------------
// Paths & settings
// ---------------------------------------------------------------------------
static const char *kRootDir = "/3ds/kotoba3ds";
static const char *kDictPath = "/3ds/kotoba3ds/dict.bin";
static const char *kDictsDir = "/3ds/kotoba3ds/dicts";  // one file per dictionary (.ktd, version 3); dict.bin without
static const char *kLogPath = "/3ds/kotoba3ds/mined.tsv";
static const char *kShotDir = "/3ds/kotoba3ds/shots";
static const char *kSettingsPath = "/3ds/kotoba3ds/settings.txt";
static const char *kModelDir = "/3ds/kotoba3ds/ocr/";
static const char *kKnownPath = "/3ds/kotoba3ds/known.txt";
static const char *kMarkedPath = "/3ds/kotoba3ds/marked.txt";  // words marked known with Y

// What a read covers. Each has its own hotkey (0 = off).
enum ReadMode { kReadTop = 0, kReadBottom = 1, kReadBoth = 2, kModes = 3 };
static const char *const kModeNames[kModes] = {"Read the top screen", "Read the touchscreen", "Read both screens"};
// The hotkeys: one for each kind of read, then the menu's, which is never off (nothing could be set any more).
enum { kMenuKey = kModes, kHotkeys };
static const char *const kHotkeyNames[kHotkeys] = {kModeNames[0], kModeNames[1], kModeNames[2], "Open this menu"};
static u32 g_combo[kHotkeys] = {Key::ZL | Key::ZR, 0, 0, Key::Select};
static bool g_kanjiForm = true;  // saved words in their kanji form (or as the game wrote them)
static bool g_showKnown = true;  // words the player has already drawn green in lookups
static bool g_textOnTop = false;  // the touchscreen was read: show its text on the top screen
enum HideMode { kHideSeeThrough = 0, kHideHidden = 1, kHideCycle = 2 };
static int g_hideMode = kHideHidden;  // what X does to the screen(s) that were read
static std::string *g_serverPtr = nullptr;  // "192.168.1.20:7331", empty = find automatically
static const int kPcPort = 7331;

template <typename T>
static T &Leaky(T *&slot);
#define g_server Leaky(g_serverPtr)

// Long-lived state is created on first use and deliberately never destroyed. When the game
// closes, the plugin's memory can already be in the middle of being torn down, and freeing
// anything at that point crashes in free() (seen in StreetPass Mii Plaza). The console
// reclaims all plugin memory when the game ends, so nothing is lost by not freeing it.
template <typename T>
static T &Leaky(T *&slot) {
    if (!slot) slot = new T();
    return *slot;
}

static bool ReadWholeFile(const std::string &path, std::string &out, u32 maxBytes = 1024 * 1024) {
    File f;
    if (File::Open(f, path, File::READ) != File::SUCCESS) return false;
    u64 sz = f.GetSize();
    if (sz > maxBytes) {  // a part of it is no use to anyone who writes it back
        f.Close();
        return false;
    }
    out.assign((size_t)sz, '\0');
    bool ok = sz == 0 || f.Read(&out[0], (u32)sz) == File::SUCCESS;
    f.Close();
    return ok;
}

// Puts the finished file `tmp` in `path`'s place. The old file stays as path.bak until the new one is in place, so
// a crash, a flat battery or a full card at any point leaves one whole copy (RecoverFile puts it back).
static bool ReplaceFile(const std::string &tmp, const std::string &path) {
    const std::string bak = path + ".bak";
    File::Remove(bak);
    const bool had = File::Exists(path) == 1;
    if (had && File::Rename(path, bak) != File::SUCCESS) {
        File::Remove(tmp);
        return false;
    }
    if (File::Rename(tmp, path) != File::SUCCESS) {
        if (had) File::Rename(bak, path);
        File::Remove(tmp);
        return false;
    }
    if (had) File::Remove(bak);
    return true;
}

// At start: a replacement cut short leaves path.bak; it's the whole old file when path itself is missing.
static void RecoverFile(const std::string &path) {
    const std::string bak = path + ".bak";
    if (File::Exists(bak) != 1) return;
    if (File::Exists(path) != 1) File::Rename(bak, path);
    else File::Remove(bak);  // the new file got into place: the old one is no longer needed
}

// Writes path whole: to path.tmp first, then in path's place (never a half-written file under its name).
static bool WriteWholeFile(const std::string &path, const std::string &data) {
    const std::string tmp = path + ".tmp";
    File f;
    if (File::Open(f, tmp, File::WRITE | File::CREATE | File::TRUNCATE | File::SYNC) != File::SUCCESS)
        return false;
    bool ok = data.empty() || f.Write(data.data(), data.size()) == File::SUCCESS;
    f.Close();
    if (!ok) {
        File::Remove(tmp);
        return false;
    }
    return ReplaceFile(tmp, path);
}

// Room to read a file through in pieces: 16 KB (each read from the SD card costs milliseconds, however small), less
// when memory is short.
struct FileBuffer {
    u32 size = 16 * 1024;
    char *p = nullptr;
    FileBuffer() {
        while (!(p = (char *)malloc(size)) && size > 1024) size /= 2;
    }
    ~FileBuffer() { free(p); }
    FileBuffer(const FileBuffer &) = delete;
    FileBuffer &operator=(const FileBuffer &) = delete;
};

// Calls fn(line) for each non-empty line of a file ('\r' at the end trimmed), read in pieces: never the whole
// file in memory. fn returns false to stop. False when the file couldn't be opened or read, or has a line too long to
// be one of ours (a saved word's is a few KB at most; a damaged file may have no line ends at all): it stops there.
template <typename F>
static bool ForEachLine(const char *path, F fn) {
    constexpr size_t kMaxLine = 60 * 1024;
    File f;
    if (File::Open(f, path, File::READ) != File::SUCCESS) return false;
    const u64 size = f.GetSize();
    FileBuffer buf;
    std::string line;
    bool ok = buf.p != nullptr, more = ok;
    for (u64 off = 0; off < size && more;) {
        const u32 n = (u32)std::min<u64>(buf.size, size - off);
        if (f.Read(buf.p, n) != File::SUCCESS) { ok = false; break; }
        off += n;
        for (u32 i = 0; i < n && more; i++) {
            if (buf.p[i] != '\n') {
                if (line.size() >= kMaxLine) { ok = more = false; break; }
                line += buf.p[i];
                continue;
            }
            while (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) more = fn(line);
            line.clear();
        }
    }
    while (!line.empty() && line.back() == '\r') line.pop_back();
    if (ok && more && !line.empty()) fn(line);
    f.Close();
    return ok;
}

// A setting changed in the menu is written once, when the menu has closed and the game goes on (ResumeGame): a
// write takes several steps on the SD card, and each change waited for it.
static bool g_settingsChanged = false;

static void SaveSettings() {
    g_settingsChanged = false;
    WriteWholeFile(kSettingsPath, Utils::Format("key_top=%lu\nkey_bottom=%lu\nkey_both=%lu\nkey_menu=%lu\ntext_on_top=%d\nhide=%d\n"
                                                "kanji_form=%d\nknown_green=%d\nserver=",
                                                (unsigned long)g_combo[0], (unsigned long)g_combo[1],
                                                (unsigned long)g_combo[2], (unsigned long)g_combo[kMenuKey],
                                                g_textOnTop ? 1 : 0, g_hideMode,
                                                g_kanjiForm ? 1 : 0, g_showKnown ? 1 : 0) +
                                      g_server + "\n");
}

static std::string SettingValue(const std::string &s, const char *key) {
    std::string k = std::string(key) + "=";
    size_t p = s.find(k);
    while (p != std::string::npos && p > 0 && s[p - 1] != '\n') p = s.find(k, p + 1);  // at a line start
    if (p == std::string::npos) return "";
    size_t e = s.find('\n', p);
    std::string v = s.substr(p + k.size(), e == std::string::npos ? std::string::npos : e - p - k.size());
    while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
    return v;
}

static void LoadSettings() {
    std::string s;
    if (!ReadWholeFile(kSettingsPath, s, 4096)) return;
    static const char *const kKeys[kModes] = {"key_top", "key_bottom", "key_both"};
    bool any = false;
    for (int m = 0; m < kModes; m++) {
        std::string v = SettingValue(s, kKeys[m]);
        if (v.empty()) continue;
        g_combo[m] = (u32)strtoul(v.c_str(), nullptr, 10) & kt::keys::Usable;
        any = true;
    }
    if (!any) {  // settings from before: "hotkey=" picked one of a few combinations
        static const u32 kOld[] = {Key::ZL | Key::ZR, Key::L | Key::R | Key::DPadDown, Key::R | Key::DPadDown,
                                   Key::Start | Key::Select, 0};
        std::string v = SettingValue(s, "hotkey");
        int h = v.empty() ? 0 : atoi(v.c_str());
        if (h >= 0 && h < 5) g_combo[0] = kOld[h] & kt::keys::Usable;
    }
    std::string v = SettingValue(s, "key_menu");  // none in settings from before: Select
    g_combo[kMenuKey] = kt::menuCombo((u32)strtoul(v.c_str(), nullptr, 10), System::IsNew3DS());
    for (int m = 0; m < kModes; m++)  // two can't share one hotkey: the menu keeps it
        if (g_combo[m] == g_combo[kMenuKey]) g_combo[m] = 0;
    v = SettingValue(s, "text_on_top");
    if (!v.empty()) g_textOnTop = v == "1";
    v = SettingValue(s, "hide");
    if (!v.empty()) g_hideMode = std::max(0, std::min(2, atoi(v.c_str())));
    v = SettingValue(s, "kanji_form");
    if (!v.empty()) g_kanjiForm = v != "0";
    v = SettingValue(s, "known_green");
    if (!v.empty()) g_showKnown = v != "0";
    g_server = SettingValue(s, "server");
}

// ---------------------------------------------------------------------------
// Dictionary on the SD card
// ---------------------------------------------------------------------------
class SdReader : public kt::Reader {
public:
    bool open(const std::string &path) {
        close();
        if (File::Open(file_, path, File::READ) != File::SUCCESS) return false;
        size_ = (u32)file_.GetSize();
        open_ = true;
        return true;
    }
    bool read(uint32_t off, void *dst, uint32_t len) override {
        return file_.Seek(off, File::SET) == File::SUCCESS && file_.Read(dst, len) == File::SUCCESS;
    }
    uint32_t size() override { return size_; }
    void close() {
        if (open_) file_.Close();
        open_ = false;
        size_ = 0;
    }
private:
    File file_;
    u32 size_ = 0;
    bool open_ = false;
};

// Adds lines at the end of a file, on a line of their own even when the file's last line has no '\n' (a list
// edited by hand), and on the card before it returns.
static bool AppendLines(const char *path, const std::string &lines) {
    std::string text = lines;
    {
        SdReader r;
        char last = '\n';
        if (r.open(path) && r.size() > 0 && r.read(r.size() - 1, &last, 1) && last != '\n') text.insert(0, "\n");
    }
    File f;
    if (File::Open(f, path, File::WRITE | File::CREATE | File::APPEND | File::SYNC) != File::SUCCESS) return false;
    const bool ok = f.Write(text.data(), text.size()) == File::SUCCESS;
    f.Close();
    return ok;
}

static SdReader *g_readerPtr = nullptr;
static kt::Dictionary *g_dictPtr = nullptr;
static std::string *g_dictErrorPtr = nullptr;
static std::vector<std::string> *g_lastBlocksPtr = nullptr;  // the text of the last lookup
#define g_reader Leaky(g_readerPtr)
#define g_dict Leaky(g_dictPtr)
#define g_dictError Leaky(g_dictErrorPtr)
#define g_lastBlocks Leaky(g_lastBlocksPtr)
static bool g_lastTextOnTop = false;  // how the last lookup was laid out

static void LogOcr(const std::string &line);
static u32 HeapFree();
static void OpenMeta();

// The dictionaries: the .ktd files in dicts/ (full entries), by name; the first that opens is the one reads and
// lookups use, Select on the lookup screen opens the next for that lookup (one file open at a time: a second
// dictionary kept open would cost its block cache and recent answers, ~240 KB). Without one, dict.bin.
static std::vector<std::string> *g_dictFilesPtr = nullptr;
#define g_dictFiles Leaky(g_dictFilesPtr)
static int g_dictHome = -1;  // the file reads use (-1: dict.bin)
static int g_dictNow = -1;   // the file open now

static bool OpenDictFile(int i, std::string &error) {
    const std::string path = std::string(kDictsDir) + "/" + g_dictFiles[i];
    error.clear();
    if (g_reader.open(path) && g_dict.open(&g_reader, error)) {
        g_dictNow = i;
        return true;
    }
    g_reader.close();
    if (error.empty()) error = "can't be opened";
    return false;
}

static bool OpenDict() {
    if (g_dict.isOpen()) return true;
    {
        g_dictFiles.clear();
        Directory dir(kDictsDir);
        dir.ListFiles(g_dictFiles, ".ktd");
    }
    std::sort(g_dictFiles.begin(), g_dictFiles.end());
    std::string firstError;
    for (int i = 0; i < (int)g_dictFiles.size(); i++) {
        std::string error;
        if (OpenDictFile(i, error)) {
            g_dictHome = i;
            OpenMeta();
            LogOcr(Utils::Format("dictionary: dicts/%s (%s, version %lu, %lu entries, %lu tags; %lu file(s) in dicts/)",
                                 g_dictFiles[i].c_str(), g_dict.title().c_str(), (unsigned long)g_dict.version(),
                                 (unsigned long)g_dict.entryCount(), (unsigned long)g_dict.tagCount(),
                                 (unsigned long)g_dictFiles.size()));
            return true;
        }
        if (firstError.empty()) firstError = "dicts/" + g_dictFiles[i] + ": " + error;
        g_dictFiles.erase(g_dictFiles.begin() + i--);  // not counted, not tried again by Select
    }
    g_dictHome = g_dictNow = -1;
    if (!g_reader.open(kDictPath)) {
        g_dictError = firstError.empty() ? std::string("The dictionary isn't on the SD card: ") + kDictsDir +
                                               "/jitendex.ktd\n\nExtract Kotoba3DS-SD.zip from the Kotoba3DS "
                                               "release to the root of the SD card."
                                         : firstError;
    } else if (!g_dict.open(&g_reader, g_dictError)) {
        if (!firstError.empty()) g_dictError = firstError;  // say what's wrong with the newer file
    } else {
        LogOcr(Utils::Format("dictionary: dict.bin (version %lu, %lu entries)%s", (unsigned long)g_dict.version(),
                             (unsigned long)g_dict.entryCount(), firstError.empty() ? "" : (", " + firstError).c_str()));
        OpenMeta();  // pitch accent and frequency files in dicts/ go with dict.bin too
    }
    return g_dict.isOpen();
}

// Pitch accent and frequency files (.ktm in dicts/), shown under the word in every lookup: all opened with the
// dictionary, each with its own file kept open, in file-name order.
static kt::MetaSet *g_metaPtr = nullptr;
#define g_meta Leaky(g_metaPtr)
static bool g_metaOpened = false;

static void OpenMeta() {
    if (g_metaOpened) return;
    g_metaOpened = true;
    std::vector<std::string> files;
    {
        Directory dir(kDictsDir);
        dir.ListFiles(files, ".ktm");
    }
    std::sort(files.begin(), files.end());
    for (const std::string &f : files) {
        const u64 t0 = osGetTime();
        SdReader *r = new SdReader();
        std::string error;
        if (!r->open(std::string(kDictsDir) + "/" + f) || !g_meta.add(r, error)) {
            LogOcr("meta: dicts/" + f + ": " + (error.empty() ? "can't be opened" : error));
            delete r;
            continue;
        }
        const kt::MetaFile &m = g_meta.file(g_meta.count() - 1);
        LogOcr(Utils::Format("meta: dicts/%s (%s, %s, %lu records, %lu KB in memory) in %lu ms, heap free %lu KB",
                             f.c_str(), m.title().c_str(), m.kind() == kt::MetaFile::PITCH ? "pitch accent" : "frequency",
                             (unsigned long)m.records(), (unsigned long)(m.memoryBytes() / 1024),
                             (unsigned long)(osGetTime() - t0), (unsigned long)(HeapFree() / 1024)));
    }
}

// How many dictionaries Select goes through, and where the open one is among them.
static int DictCount() { return g_dictHome >= 0 ? (int)g_dictFiles.size() : 1; }
static int DictPlace() { return g_dictNow >= 0 ? g_dictNow : 0; }

// Select: the next dictionary file that opens (wrapping round). The one open stays when none other does.
static void NextDictionary(kt::LookupView &v) {
    if (DictCount() < 2) {
        v.setStatus("Only one dictionary: add .ktd files to /3ds/kotoba3ds/dicts/", kt::Rgb(232, 178, 112));
        return;
    }
    const u64 t0 = osGetTime();
    // the text's word starts come from the first dictionary: all of them now, before another one is open
    if (g_dictNow == g_dictHome) v.splitAll();
    const int from = g_dictNow, n = (int)g_dictFiles.size();
    std::string error, failed;
    std::vector<int> bad;
    for (int k = 1; k < n; k++) {
        const int i = (from + k) % n;
        if (OpenDictFile(i, error)) break;
        if (failed.empty()) failed = g_dictFiles[i] + ": " + error;
        bad.push_back(i);
    }
    if (g_dictNow == from || !g_dict.isOpen()) {  // none other opened (OpenDictFile closed the one open): back to it
        if (!OpenDictFile(from, error)) {
            LogOcr("dictionary: couldn't open " + g_dictFiles[from] + " again: " + error);
            g_dictHome = g_dictNow = -1;
        }
    }
    // files that don't open leave the list (and the count shown), so Select doesn't try them each time
    std::sort(bad.rbegin(), bad.rend());
    for (int b : bad) {
        g_dictFiles.erase(g_dictFiles.begin() + b);
        if (g_dictHome > b) g_dictHome--;
        if (g_dictNow > b) g_dictNow--;
    }
    const u64 ms = osGetTime() - t0;
    LogOcr(Utils::Format("dictionary: Select -> dicts/%s (%s) in %lu ms, heap free %lu KB%s",
                         g_dictNow >= 0 ? g_dictFiles[g_dictNow].c_str() : "?", g_dict.title().c_str(), (unsigned long)ms,
                         (unsigned long)(HeapFree() / 1024), failed.empty() ? "" : (", " + failed).c_str()));
    v.setDictionaryPlace(DictPlace(), DictCount());
    v.setOnHomeDictionary(g_dictNow == g_dictHome);
    v.dictionaryChanged();
    if (!failed.empty()) v.setStatus("Couldn't open " + failed, kt::Rgb(232, 120, 112));
}

// After a lookup: back to the first dictionary (Select lasts for one lookup; reads use the first).
static void HomeDictionary() {
    if (g_dictHome < 0 || g_dictNow == g_dictHome) return;
    std::string error;
    if (!OpenDictFile(g_dictHome, error)) {
        LogOcr("dictionary: couldn't open " + g_dictFiles[g_dictHome] + " again: " + error);
        g_dictHome = g_dictNow = -1;
        OpenDict();  // the next in dicts/, or dict.bin
    }
}

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
static std::string Timestamp() {
    // osGetTime: ms since 1900-01-01, console local time
    time_t t = (time_t)(osGetTime() / 1000ULL - 2208988800ULL);
    struct tm *tm = gmtime(&t);
    if (!tm) return "0000-00-00 00:00:00";
    return Utils::Format("%04d-%02d-%02d %02d:%02d:%02d", tm->tm_year + 1900, tm->tm_mon + 1,
                         tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec);
}

static std::string TitleIdHex() {
    std::string tid;
    Process::GetTitleID(tid);
    return tid;
}

// While the player waits (button to lookup, the idle work after it, the lookup's close), log lines wait here and are
// written in one go when nothing is waited for: each line written at once was its own open/write/close of the SD card.
// A static buffer: nothing allocated among the read's buffers.
static char g_logHeld[3072];
static size_t g_logHeldLen = 0;
static bool g_logHold = false;

static const char *kOcrLogPath = "/3ds/kotoba3ds/ocr_log.txt", *kOcrLogOldPath = "/3ds/kotoba3ds/ocr_log.old.txt";

// At game start: a log past 512 KB becomes ocr_log.old.txt (the one before it goes), so the card keeps at most
// about 1 MB of it.
static void RotateLog() {
    File f;
    if (File::Open(f, kOcrLogPath, File::READ) != File::SUCCESS) return;
    const u64 size = f.GetSize();
    f.Close();
    if (size <= 512 * 1024) return;
    File::Remove(kOcrLogOldPath);
    File::Rename(kOcrLogPath, kOcrLogOldPath);
}

static void WriteLog(const char *text, size_t len) {
    File f;
    if (File::Open(f, kOcrLogPath, File::WRITE | File::CREATE | File::APPEND) == File::SUCCESS) {
        f.Write(text, len);
        f.Close();
    }
}

static void FlushLog() {  // the held lines, and lines are written at once again
    g_logHold = false;
    if (g_logHeldLen) WriteLog(g_logHeld, g_logHeldLen);
    g_logHeldLen = 0;
}

static void LogOcr(const std::string &line) {  // each read's timing, for troubleshooting
    if (g_logHold) {
        if (g_logHeldLen + line.size() + 1 > sizeof(g_logHeld)) {  // full: out with what's there
            WriteLog(g_logHeld, g_logHeldLen);
            g_logHeldLen = 0;
        }
        if (line.size() + 1 <= sizeof(g_logHeld)) {
            memcpy(g_logHeld + g_logHeldLen, line.data(), line.size());
            g_logHeldLen += line.size();
            g_logHeld[g_logHeldLen++] = '\n';
            return;
        }
    }
    std::string l = line + "\n";
    WriteLog(l.data(), l.size());
}

// Free heap: what malloc has free inside the heap plus what it hasn't claimed yet (nothing is
// allocated to find out).
extern "C" char *fake_heap_end;
static u32 HeapFree() {
    struct mallinfo mi = mallinfo();
    char *top = (char *)sbrk(0);
    return (u32)mi.fordblks + (top && top < fake_heap_end ? (u32)(fake_heap_end - top) : 0);
}

// The biggest block malloc can give now (KB): the free memory may be in pieces.
static uint64_t OsTimeMs() { return osGetTime(); }  // for the reader's timings

static u32 LargestFreeKB() {
    u32 lo = 0, hi = HeapFree() / 1024;  // never ask for more than there is
    while (lo < hi) {
        u32 mid = (lo + hi + 1) / 2;
        void *p = malloc((size_t)mid * 1024);
        if (p) { free(p); lo = mid; } else hi = mid - 1;
    }
    return lo;
}

// New 3DS: 804 MHz + L2 cache while a lookup is open (the game is paused), then back to what the
// game had. Old titles run at 268 MHz without L2; this is what Rosalina's "New 3DS menu" sets.
static s64 g_cpuBefore = -1;  // svcKernelSetState(10) bits: 1 = 804 MHz, 2 = L2 cache

static void BoostCpu() {
    if (!System::IsNew3DS() || g_cpuBefore >= 0) return;
    s64 clk = 0, l2 = 0;
    if (R_FAILED(svcGetSystemInfo(&clk, 0x10001, 0)) || R_FAILED(svcGetSystemInfo(&l2, 0x10001, 2))) return;
    g_cpuBefore = (l2 ? 2 : 0) | (clk > 268 ? 1 : 0);
    if (g_cpuBefore != 3) svcKernelSetState(10, 3u);
}

static void RestoreCpu() {
    if (g_cpuBefore < 0) return;
    if (g_cpuBefore != 3) svcKernelSetState(10, (u32)g_cpuBefore);
    g_cpuBefore = -1;
}

static int CpuMHz() {
    s64 clk = 0;
    return R_SUCCEEDED(svcGetSystemInfo(&clk, 0x10001, 0)) ? (int)clk : 0;
}

// ---------------------------------------------------------------------------
// Drawing: the system font at any size (core/ui_text), the screens' framebuffers
// ---------------------------------------------------------------------------
static SystemFont *g_fontPtr = nullptr;
#define g_font Leaky(g_fontPtr)
static kt::TextRenderer *g_textPtr = nullptr;

static kt::TextRenderer &Text() {
    if (!g_textPtr) g_textPtr = new kt::TextRenderer(g_font);
    return *g_textPtr;
}

static const Screen &ScreenOf(int i) { return i == 0 ? OSD::GetTopScreen() : OSD::GetBottomScreen(); }
static u32 ScreenW(int i) { return i == 0 ? 400 : 320; }
static u8 *Column(const Screen &s, u32 x) { return s.GetFramebuffer(x, 239); }  // its pixel at y = 239

extern "C" bool g_showWithoutWaiting;  // framework_fixes.cpp

// Shows what was drawn, and copies it into the other buffers (CTRPF alternates between two per
// screen; the right eye's too when the game's 3D is on), so one drawing serves them all.
// wait: return only once the screens show it, at their next refresh (up to 17 ms). Until then the buffer to draw on
// next is still the one on screen: without waiting, nothing may be drawn for that long.
static void Present(bool wait = true) {
    const Screen &t = OSD::GetTopScreen(), &b = OSD::GetBottomScreen();
    u8 *top = (u8 *)t.LeftFramebuffer, *bottom = (u8 *)b.LeftFramebuffer;
    const u32 topBytes = 400 * t.Stride, bottomBytes = 320 * b.Stride;
    if (t.Is3DEnabled && t.RightFramebuffer && (u8 *)t.RightFramebuffer != top) kt::copyWords((u8 *)t.RightFramebuffer, top, topBytes);
    g_showWithoutWaiting = !wait;
    OSD::SwapBuffers();
    g_showWithoutWaiting = false;
    const Screen &t2 = OSD::GetTopScreen(), &b2 = OSD::GetBottomScreen();
    if ((u8 *)t2.LeftFramebuffer != top && t2.Stride * 400 == topBytes) kt::copyWords((u8 *)t2.LeftFramebuffer, top, topBytes);
    if (t2.Is3DEnabled && t2.RightFramebuffer && (u8 *)t2.RightFramebuffer != top) kt::copyWords((u8 *)t2.RightFramebuffer, top, topBytes);
    if ((u8 *)b2.LeftFramebuffer != bottom && b2.Stride * 320 == bottomBytes) kt::copyWords((u8 *)b2.LeftFramebuffer, bottom, bottomBytes);
}

static const kt::Rgb kPanel(15, 18, 22), kPanelEdge(70, 78, 90), kInk(237, 237, 237), kGreyInk(138, 144, 153),
    kGood(123, 216, 143), kWarn(255, 170, 90);

// "Reading the screen..." in a box in the middle of the touchscreen. The read goes on without waiting for it to appear
// (the next thing drawn comes much later than that). line2: a later box of the same read (LocalProgress), so all but the
// box is in both of the screen's buffers already.
static u64 g_busyShownAt = 0;
static void ShowBusy(const std::string &line1, const std::string &line2 = "") {
    constexpr int kX = 16, kY = 84, kW = 288, kH = 68;
    const Screen &b = OSD::GetBottomScreen();
    ScreenCanvas c(b);
    c.fill(kX, kY, kW, kH, kPanelEdge);
    c.fill(kX + 1, kY + 1, kW - 2, kH - 2, kPanel);
    kt::TextRenderer &tr = Text();
    tr.draw(c, 30, line2.empty() ? 107 : 95, line1, 18, kInk);
    if (line2.empty()) {
        Present(false);
    } else {
        tr.draw(c, 30, 121, line2, 15, kGreyInk);
        const u8 *drawn = (const u8 *)b.LeftFramebuffer;
        g_showWithoutWaiting = true;
        OSD::SwapBuffers();
        g_showWithoutWaiting = false;
        u8 *other = (u8 *)b.LeftFramebuffer;  // (b is CTRPF's own record: the next buffer to draw on now)
        const size_t bottomRow = (size_t)(240 - kY - kH) * b.BytesPerPixel;
        for (int x = kX; other != drawn && x < kX + kW; x++) {  // columns, bottom to top
            const size_t at = x * b.Stride + bottomRow;
            memcpy(other + at, drawn + at, kH * b.BytesPerPixel);
        }
    }
    g_busyShownAt = osGetTime();
}

// ---------------------------------------------------------------------------
// The paused game's screens, kept while a lookup is open: drawn (dimmed) under the text and the
// entry, saved as the card's screenshot. In the framebuffer's column order (each column bottom to
// top), as R, G, B, or RGB565 when both screens are kept (less memory: the OCR reads the
// framebuffers themselves, before anything is drawn on them).
// ---------------------------------------------------------------------------
struct Picture {
    bool valid = false;
    bool owned = false;  // px malloc'd for it (the pool was missing or too small): freed with it
    u32 w = 0, bytes = 3;
    u8 *px = nullptr;  // in g_picPool, or malloc'd; short of memory, there is just no picture (no abort)
};
static Picture *g_picPtr[2] = {nullptr, nullptr};
static Picture &Pic(int i) { return Leaky(g_picPtr[i]); }

// The pictures' memory: one block, taken once while the plugin's memory is still in one piece and kept for the
// session (~300 KB taken and freed each read could no longer be had in one piece after a long session). Room for
// both screens at 2 bytes a pixel, more than the top screen alone at 3; a read's colour copy (ScreenGrey) goes in
// it first. In use until the screenshot thread is done (FinishScreenshot): only ReadScreens and Settings use it,
// both after.
static const size_t kPicPoolBytes = (size_t)(400 + 320) * 240 * 2;  // 345,600 >= 400 * 240 * 3
static u8 *g_picPool = nullptr;

static void ReservePictures() {
    static bool tried = false;
    if (g_picPool || tried) return;
    tried = true;
    g_picPool = (u8 *)malloc(kPicPoolBytes);
    if (!g_picPool)
        LogOcr(Utils::Format("pictures: no %u KB block to keep for them (heap free %lu KB): taken each read instead",
                             (unsigned)(kPicPoolBytes / 1024), (unsigned long)(HeapFree() / 1024)));
}

// The OCR's grey copies of the screens (top 400x240, touchscreen 320x240), kept for the session from the first read
// on, beside the pictures: taken each read (94 KB + 75 KB), the heap's free memory was soon too scattered for the
// second. Short of memory at the first read, they are taken each read.
static const size_t kGreyTopBytes = (size_t)400 * 240;
static const size_t kGreyPoolBytes = kGreyTopBytes + (size_t)320 * 240;  // 172,800
static u8 *g_greyPool = nullptr;

static void ReserveGreys() {
    static bool tried = false;
    if (g_greyPool || tried) return;
    tried = true;
    g_greyPool = (u8 *)malloc(kGreyPoolBytes);
    LogOcr(g_greyPool ? Utils::Format("grey copies: %u KB kept for them, heap free %lu KB", (unsigned)(kGreyPoolBytes / 1024),
                                      (unsigned long)(HeapFree() / 1024))
                      : Utils::Format("grey copies: no %u KB block to keep for them (heap free %lu KB): taken each read instead",
                                      (unsigned)(kGreyPoolBytes / 1024), (unsigned long)(HeapFree() / 1024)));
}

static void ReleasePicture(Picture &p) {
    if (p.owned) free(p.px);
    p.px = nullptr;
    p.owned = false;
    p.valid = false;
}

static void TakePicture(int i, u32 bytes) {  // call while the game is paused and nothing is drawn on it
    Picture &p = Pic(i);
    const Screen &s = ScreenOf(i);
    ReleasePicture(p);
    if (s.BytesPerPixel < 2 || s.BytesPerPixel > 4) {
        LogOcr(Utils::Format("picture: %s not kept (%u bytes a pixel)", i == 0 ? "top screen" : "touchscreen",
                             (unsigned)s.BytesPerPixel));
        return;
    }
    p.w = ScreenW(i);
    p.bytes = bytes;
    const size_t at = i == 0 ? 0 : (size_t)400 * 240 * bytes;  // the touchscreen's after the top screen's
    if (g_picPool && at + (size_t)p.w * 240 * bytes <= kPicPoolBytes) p.px = g_picPool + at;
    if (!p.px) {  // no pool: a block of its own, or at 2 bytes a pixel if 3 don't fit
        p.px = (u8 *)malloc((size_t)p.w * 240 * bytes);
        if (!p.px && bytes == 3) p.px = (u8 *)malloc((size_t)p.w * 240 * (p.bytes = 2));
        p.owned = p.px != nullptr;
    }
    if (!p.px) {
        LogOcr(Utils::Format("picture: %s not kept: no %u KB block (heap free %lu KB, largest %lu KB)",
                             i == 0 ? "top screen" : "touchscreen", (unsigned)(p.w * 240 * bytes / 1024),
                             (unsigned long)(HeapFree() / 1024), (unsigned long)LargestFreeKB()));
        return;
    }
    for (u32 x = 0; x < p.w; x++)
        kt::framebufferColumnToPicture(Column(s, x), 240, (int)s.Format, s.BytesPerPixel, p.bytes,
                                       &p.px[(size_t)x * 240 * p.bytes]);
    p.valid = true;
}

static void DropPictures() {
    for (int i = 0; i < 2; i++) ReleasePicture(Pic(i));
}

// The kept picture onto screen i's draw buffer: tone 0 as it was, 1 dimmed (behind the lookup),
// 2 half (see-through); its top `band` rows darkened further. False (nothing drawn) without one.
static bool PaintScreen(int i, int tone, int band = 0, unsigned shade = 0) {
    Picture &p = Pic(i);
    const Screen &s = ScreenOf(i);
    if (!p.valid || p.w != ScreenW(i) || s.BytesPerPixel < 2) return false;
    const u32 from = band > 0 ? 240 - (u32)std::min(band, 240) : 240, keep = 255 - shade;
    for (u32 x = 0; x < p.w; x++)
        kt::pictureColumnToFramebuffer(&p.px[(size_t)x * 240 * p.bytes], 240, p.bytes, tone, from, keep, (int)s.Format,
                                       s.BytesPerPixel, Column(s, x));
    return true;
}

static void RestoreScreens() {  // the paused game as it was, where it was kept
    bool any = PaintScreen(0, 0);
    any |= PaintScreen(1, 0);
    if (any) Present();
}

// ---------------------------------------------------------------------------
// The plugin's own screens (core/menu_view): a list on the touchscreen, its explanation above
// ---------------------------------------------------------------------------
static void DrawMenu(kt::MenuView &m) {
    ScreenCanvas top(OSD::GetTopScreen()), bottom(OSD::GetBottomScreen());
    m.drawTop(top);
    m.drawBottom(bottom);
    Present();
}

// What happened on a menu screen.
struct MenuEvent {
    enum Type { kChoose, kButton, kKey } type = kKey;
    int index = -1;  // kChoose: the row; kButton: the button
    u32 key = 0;     // kKey: B, Y, Left, Right, or a key from `keys`
};

// Shows the screen and waits: A or a tapped row chooses, a tapped button, or B / Left / Right /
// any of `keys`. Up / down (held: repeating) move the highlight.
// The lid was closed (the system wants to sleep): the game must go on to answer it, or the
// console hangs with the screens off. Every screen of the plugin closes, as if B were pressed.
// The paused game can't answer the system's sleep query (that takes its main thread, which the
// pause holds), so the lid itself is watched: closed, and the plugin lets the game go on at once.
static bool LidClosed() {
    static bool ptmOk = R_SUCCEEDED(ptmuInit());
    static u64 lastAt = 0;
    static bool closed = false;
    const u64 now = osGetTime();
    if (ptmOk && now - lastAt >= 30) {  // a quick question to the power service, ~30 times a second at most
        lastAt = now;
        u8 shell = 1;
        closed = R_SUCCEEDED(PTMU_GetShellState(&shell)) && shell == 0;
    }
    return closed;
}
static bool SleepRequested() { return LidClosed() || SystemImpl::WantsToSleep(); }

static MenuEvent MenuInput(kt::MenuView &m, u32 keys = 0) {
    DrawMenu(m);
    bool touchWas = true;  // a touch held from before doesn't count
    u32 repeatKey = 0;
    u64 repeatAt = 0;
    const u32 kUp = Key::DPadUp | Key::CPadUp, kDown = Key::DPadDown | Key::CPadDown;
    while (true) {
        Controller::Update();
        u32 down = Controller::GetKeysPressed(), held = Controller::GetKeysDown();
        u64 now = osGetTime();
        MenuEvent ev;
        if (SleepRequested()) {
            ev.key = Key::B;
            return ev;
        }
        if (down & Key::A) {
            if (m.selected() >= 0) {
                ev.type = MenuEvent::kChoose;
                ev.index = m.selected();
                return ev;
            }
        }
        u32 k = down & (Key::B | Key::Y | Key::DPadLeft | Key::DPadRight | Key::CPadLeft | Key::CPadRight | keys);
        if (k) {
            ev.key = k;
            return ev;
        }
        u32 mv = down & (kUp | kDown);
        if (mv) {
            repeatKey = mv;
            repeatAt = now + 300;
        } else if (repeatKey && (held & repeatKey) && now >= repeatAt) {
            mv = held & repeatKey;
            repeatAt = now + 90;
        } else if (!(held & repeatKey)) {
            repeatKey = 0;
        }
        bool moved = false;
        if (mv & kDown) moved = m.move(1);
        else if (mv & kUp) moved = m.move(-1);
        bool touch = Touch::IsDown();
        if (touch && !touchWas) {
            UIntVector p = Touch::GetPosition();
            int button = -1, row = m.tap((int)p.x, (int)p.y, button);
            if (button >= 0) {
                ev.type = MenuEvent::kButton;
                ev.index = button;
                return ev;
            }
            if (row >= 0) {
                m.select(row);
                DrawMenu(m);
                ev.type = MenuEvent::kChoose;
                ev.index = row;
                return ev;
            }
        }
        touchWas = touch;
        if (moved) DrawMenu(m);
        else Sleep(Milliseconds(16));
    }
}

// A message with a Close button (B or A also close it).
static void Notice(const std::string &title, const std::string &text, const std::string &help = "") {
    kt::MenuView m(Text());
    m.setTitle(title);
    m.setMessage(text);
    m.setHelp(help);
    m.setButtons({" Close"});
    while (true) {
        MenuEvent ev = MenuInput(m, Key::A);
        if (ev.type == MenuEvent::kButton || (ev.key & (Key::A | Key::B))) return;
    }
}

// A question: the choices as rows (A or a tap picks one). -1 for B.
static int Ask(const std::string &title, const std::string &question, const std::vector<std::string> &choices) {
    kt::MenuView m(Text());
    m.setTitle(title);
    m.setHelp(question);
    std::vector<kt::MenuItem> items;
    for (const std::string &c : choices) {
        kt::MenuItem it;
        it.label = c;
        items.push_back(it);
    }
    m.setItems(items);
    m.setButtons({" Choose", " Back"});
    while (true) {
        MenuEvent ev = MenuInput(m);
        if (ev.type == MenuEvent::kChoose) return ev.index;
        if ((ev.type == MenuEvent::kButton && ev.index == 1) || (ev.key & Key::B)) return -1;
        if (ev.type == MenuEvent::kButton && ev.index == 0) return m.selected();
    }
}

// ---------------------------------------------------------------------------
// Saving words
// ---------------------------------------------------------------------------
static bool g_readTop = true, g_readBottom = false;  // what the open lookup read
// The screens that were read all have their picture (else nothing to show behind the lookup).
static bool PicturesKept() { return (!g_readTop || Pic(0).valid) && (!g_readBottom || Pic(1).valid); }

static void SplitTabs(const std::string &line, std::vector<std::string> &cols) {
    cols.clear();
    size_t s = 0;
    while (true) {
        size_t p = line.find('\t', s);
        cols.push_back(line.substr(s, p == std::string::npos ? std::string::npos : p - s));
        if (p == std::string::npos) break;
        s = p + 1;
    }
}

// mined.tsv written again through mined.tsv.tmp, line by line: keep(index, line) says which lines stay (index:
// the line's place among the file's non-empty lines, from 0, as ForEachLine counts them).
template <typename F>
static bool RewriteMined(F keep) {
    const std::string tmp = std::string(kLogPath) + ".tmp";
    File out;
    if (File::Open(out, tmp, File::WRITE | File::CREATE | File::TRUNCATE | File::SYNC) != File::SUCCESS) return false;
    std::string pending;
    size_t index = 0;
    bool ok = true;
    const bool read = ForEachLine(kLogPath, [&](const std::string &l) {
        if (keep(index++, l)) {
            pending += l;
            pending += '\n';
            if (pending.size() >= 8192) {
                ok = out.Write(pending.data(), pending.size()) == File::SUCCESS;
                pending.clear();
            }
        }
        return ok;
    });
    if (ok && !pending.empty()) ok = out.Write(pending.data(), pending.size()) == File::SUCCESS;
    out.Close();
    if (!ok || !read) {
        File::Remove(tmp);
        return false;
    }
    return ReplaceFile(tmp, kLogPath);
}

// Whether any saved word (mined.tsv's expression column) is one of these spellings.
static bool SavedAny(const std::vector<std::string> &forms) {
    bool found = false;
    std::string expr;
    ForEachLine(kLogPath, [&](const std::string &l) {
        if (l[0] == '#') return true;
        const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
        if (b == std::string::npos) return true;
        const size_t c = l.find('\t', b + 1);
        expr.assign(l, b + 1, (c == std::string::npos ? l.size() : c) - b - 1);
        found = std::find(forms.begin(), forms.end(), expr) != forms.end();
        return !found;
    });
    return found;
}

// The words the player has already, green in lookups: known.txt (the words of their Anki cards,
// from the PC), searched on the SD card (a few KB of index whatever its size), and the words saved
// and marked here. Opened once, kept (opened again after it changes; CloseKnown() before writing it).
static kt::KnownWords *g_knownPtr = nullptr;
#define g_known Leaky(g_knownPtr)
static SdReader *g_knownFilePtr = nullptr;
#define g_knownFile Leaky(g_knownFilePtr)
static bool g_knownLoaded = false;
static size_t g_knownFromAnki = 0;  // words in known.txt
static int g_savedCount = 0;  // words in mined.tsv: counted by LoadKnown, kept up to date by SaveWord and UndoSave
static std::vector<std::string> *g_markedPtr = nullptr;  // marked.txt's words
#define g_marked Leaky(g_markedPtr)

static std::vector<std::string> FileLines(const char *path) {
    std::vector<std::string> lines;
    ForEachLine(path, [&](const std::string &line) {
        std::string l = line;
        while (!l.empty() && l.back() == ' ') l.pop_back();
        if (!l.empty() && l[0] != '#') lines.push_back(l);
        return true;
    });
    return lines;
}
static const char *kKnownTmpPath = "/3ds/kotoba3ds/known.tmp";

// "Get them from my PC": the PC's answer ("KNOWN1\n" + the list) written to known.tmp as it arrives, through a
// 16 KB buffer: nothing the size of the list in memory.
struct KnownFileSink : kt::ReplySink {
    File f;
    bool opened = false, oldServer = false, failed = false;
    char head[8] = {0};
    size_t headLen = 0, used = 0;
    uint64_t written = 0;
    char buf[16 * 1024];
    bool flush() {
        if (used && f.Write(buf, used) != File::SUCCESS) failed = true;
        written += used;
        used = 0;
        return !failed;
    }
    bool write(const char *p, size_t n) override {
        while (headLen < 7 && n) {  // the answer's first line
            head[headLen++] = *p++;
            n--;
            if (headLen == 7 && memcmp(head, "KNOWN1\n", 7) != 0) {
                oldServer = true;
                return false;
            }
        }
        if (!n) return true;
        if (!opened) {
            if (File::Open(f, kKnownTmpPath, File::WRITE | File::CREATE | File::TRUNCATE) != File::SUCCESS) {
                failed = true;
                return false;
            }
            opened = true;
        }
        while (n) {
            const size_t k = std::min(n, sizeof(buf) - used);
            memcpy(buf + used, p, k);
            used += k;
            p += k;
            n -= k;
            if (used == sizeof(buf) && !flush()) return false;
        }
        return true;
    }
    bool abandon() {  // the download failed: the file (if begun) closed, never made just to be removed
        if (opened) f.Close();
        opened = false;
        return false;
    }
    bool finish() {  // the rest out and the file closed
        if (!opened) {  // an empty list: an empty file
            if (File::Open(f, kKnownTmpPath, File::WRITE | File::CREATE | File::TRUNCATE) != File::SUCCESS) return false;
            opened = true;
        }
        const bool ok = flush();
        f.Close();
        opened = false;
        return ok && !failed;
    }
};

static void CloseKnown() {  // before known.txt is written or removed
    g_known.clear();
    g_knownFile.close();
    g_knownLoaded = false;
}

static void LoadKnown() {
    if (g_knownLoaded) return;
    g_knownLoaded = true;
    g_known.clear();
    g_knownFile.close();
    g_knownFromAnki = 0;
    if (g_knownFile.open(kKnownPath)) {
        const u64 t = osGetTime();
        if (g_known.openFile(&g_knownFile)) {
            g_knownFromAnki = g_known.size();
            LogOcr(Utils::Format("known.txt: %u words (%lu KB), searched on the SD card: %u blocks indexed in %lu ms, "
                                 "%u out of order kept in memory%s, heap free %lu KB",
                                 (unsigned)g_knownFromAnki, (unsigned long)(g_knownFile.size() / 1024),
                                 (unsigned)g_known.fileBlocks(), (unsigned long)(osGetTime() - t),
                                 (unsigned)(g_knownFromAnki - g_known.fileWords()),
                                 g_known.spillDropped() ? Utils::Format(" (%u more left out)", (unsigned)g_known.spillDropped()).c_str() : "",
                                 (unsigned long)(HeapFree() / 1024)));
        } else {
            g_knownFile.close();
            LogOcr("known.txt not used: couldn't read it, or no memory for its index");
        }
    }
    std::vector<std::string> cols, saved;
    g_savedCount = 0;
    ForEachLine(kLogPath, [&](const std::string &l) {
        if (l[0] == '#') return true;
        g_savedCount++;
        SplitTabs(l, cols);
        if (cols.size() > 2) saved.push_back(cols[2]);
        return true;
    });
    g_marked = FileLines(kMarkedPath);
    g_marked.reserve(g_marked.size() + 64);
    // room for this lookup session's saves and marks: nothing allocated for them later, among
    // the pictures and the read's buffers
    g_known.reserve(saved.size() + g_marked.size() + 128);
    g_known.add(saved);
    g_known.add(g_marked);
}

// Y in a lookup: marks the selected word known without saving it (a grammar point, a word you
// know already), or takes the mark back. The spellings go to marked.txt, which mine.py known and
// "Known words" leave alone.
static void MarkKnown(kt::LookupView &v) {
    std::vector<std::string> forms = v.selectedForms();
    if (forms.empty()) {
        v.setStatus("No word here to mark.", kWarn);
        return;
    }
    const std::string word = forms[0];
    bool marked = false;
    for (const std::string &f : forms)
        marked = marked || std::find(g_marked.begin(), g_marked.end(), f) != g_marked.end();
    if (marked) {  // Y again: unmark
        std::vector<std::string> rest;
        for (const std::string &w : g_marked)
            if (std::find(forms.begin(), forms.end(), w) == forms.end()) rest.push_back(w);
        std::string out = "# Kotoba3DS: words marked known with Y (one per line)\n";
        for (const std::string &w : rest) out += w + "\n";
        if (!WriteWholeFile(kMarkedPath, out)) {
            v.setStatus(std::string("Could not write ") + kMarkedPath, kWarn);
            return;
        }
        g_marked.swap(rest);
        for (const std::string &f : forms)
            if (!SavedAny({f})) g_known.remove(f);  // a saved word stays known (green)
        v.refreshKnown();
        v.setStatus(word + " is no longer marked known.", kGreyInk);
        return;
    }
    for (const std::string &f : forms)
        if (g_known.has(f)) {
            v.setStatus(word + " is known already (saved, or an Anki card).", kGreyInk);
            return;
        }
    std::string add = File::Exists(kMarkedPath) == 1 ? "" : "# Kotoba3DS: words marked known with Y (one per line)\n";
    for (const std::string &f : forms) add += f + "\n";
    const bool ok = AppendLines(kMarkedPath, add);
    if (ok)
        for (const std::string &f : forms) {
            g_marked.push_back(f);
            g_known.add(f);
        }
    v.refreshKnown();
    v.setStatus(ok ? "Marked " + word + " known (Y again to undo)." : std::string("Could not write ") + kMarkedPath,
                ok ? kGood : kWarn);
}

// The screenshot of the current lookup: the screen(s) that were read (top 400x240, touchscreen
// 320x240, both 400x480 with the touchscreen centred under the top screen), as a QOI image (a
// third of a BMP). Saving a word only picks its name; the file is written from the kept pictures
// once the lookup closes, on another CPU core while the game plays (the SD card is slow to write
// to, and the lookup's dictionary reads would wait behind it). FinishScreenshot() waits for it.
static std::string *g_lookupShotPtr = nullptr;
#define g_lookupShot Leaky(g_lookupShotPtr)
static bool g_shotKept = false;  // Start in the lookup: keep its screenshot even with no word saved

struct ShotJob {
    char path[96];
    bool top, bottom, ok;
    u32 ms, bytes;
    Picture pic[2];  // handed over by the lookup: freed when written
    File *file;
};
static ShotJob g_shotJob;
static Thread g_shotThread = nullptr;
static bool g_shotDeferred = false;  // a screenshot to write once the console is awake again
// Guards g_shotThread and g_shotDeferred: the plugin's own thread starts and frees the writer, CTRPF's event thread
// (OnProcessEvent) waits for it when the game exits. Held for a moment only, never while waiting for the writer.
static LightLock g_shotLock;
struct ShotLock {
    ShotLock() { LightLock_Lock(&g_shotLock); }
    ~ShotLock() { LightLock_Unlock(&g_shotLock); }
};

static bool ShotSink(const uint8_t *data, size_t n, void *) {
    g_shotJob.bytes += n;
    return g_shotJob.file->Write(data, n) == File::SUCCESS;
}

static void WriteShot(void *) {
    ShotJob &j = g_shotJob;
    const u64 t0 = osGetTime();
    const bool top = j.top, bottom = j.bottom;
    const u32 W = top ? 400 : 320, H = top && bottom ? 480 : 240;
    const size_t kBuf = 16 * 1024;
    uint8_t *buf = (uint8_t *)malloc(kBuf);
    // written under another name and renamed when whole: never a cut-off picture under the name mined.tsv uses
    char part[sizeof(j.path) + 8];
    snprintf(part, sizeof(part), "%s.part", j.path);
    File f;
    j.ok = buf && File::Open(f, part, File::WRITE | File::CREATE | File::TRUNCATE) == File::SUCCESS;
    if (j.ok) {
        j.file = &f;
        kt::QoiEncoder q(W, H, ShotSink, nullptr, buf, kBuf);
        for (u32 y = 0; y < H; y++) {
            // rows from the top: the top screen's, then the touchscreen's (centred, black beside it)
            const bool fromBottom = bottom && (!top || y >= 240);
            const Picture &p = j.pic[fromBottom ? 1 : 0];
            const u32 k = 239 - y % 240, x0 = (fromBottom && top) ? 40 : 0;
            for (u32 x = 0; x < W; x++) {
                uint8_t rgb[3] = {0, 0, 0};
                if (x >= x0 && x - x0 < p.w) kt::picturePixelRGB(p.px + ((size_t)(x - x0) * 240 + k) * p.bytes, p.bytes, rgb);
                q.push(rgb[0], rgb[1], rgb[2]);
            }
        }
        j.ok = q.finish();
        f.Close();
        if (j.ok) {
            File::Remove(j.path);
            j.ok = File::Rename(part, j.path) == File::SUCCESS;
        }
        if (!j.ok) File::Remove(part);
    }
    free(buf);
    for (Picture &p : j.pic) ReleasePicture(p);
    j.ms = (u32)(osGetTime() - t0);
}

static void ShotDone(u64 waitedMs) {
    LogOcr(Utils::Format("screenshot %s: %lu KB in %lu ms (waited %lu ms for it)", g_shotJob.ok ? "written" : "FAILED",
                         (unsigned long)(g_shotJob.bytes / 1024), (unsigned long)g_shotJob.ms, (unsigned long)waitedMs));
}

// Starts writing the screenshot in g_shotJob. onlyDeferred: only one put off by a lid close, if there is one
// (whichever thread asks first starts it, once). No memory for the writer's thread: written here and now, but only on
// the plugin's own thread (hereToo). CTRPF's event thread has a 4 KB stack, too small for it, and the plugin's thread
// could start on the next screenshot meanwhile: from there it stays put off, for the plugin's thread to try again.
static void StartScreenshotThread(bool onlyDeferred = false, bool hereToo = true) {
    {
        ShotLock lock;
        if (onlyDeferred && !g_shotDeferred) return;
        g_shotThread = threadCreate(WriteShot, nullptr, 32 * 1024, 0x3F, -2, false);
        if (!g_shotThread && !hereToo) return;
        g_shotDeferred = false;
        if (g_shotThread) return;
    }
    WriteShot(nullptr);  // no thread: now, then
    ShotDone(0);
}

// Waits for the screenshot being written (if any). On the plugin's own thread, the only one that frees the writer.
static void FinishScreenshot() {
    StartScreenshotThread(true);  // still waiting for the console to wake: written now
    Thread writer;
    {
        ShotLock lock;
        writer = g_shotThread;
    }
    if (!writer) return;
    const u64 t0 = osGetTime();
    threadJoin(writer, U64_MAX);
    {
        ShotLock lock;
        g_shotThread = nullptr;
    }
    threadFree(writer);
    ShotDone(osGetTime() - t0);
}

// The screenshot's file name for a word saved now: picked the first time, written at the close.
static std::string SaveScreenshot() {
    if (!g_lookupShot.empty()) return g_lookupShot;
    const bool top = g_readTop && Pic(0).valid, bottom = g_readBottom && Pic(1).valid;
    if (!top && !bottom) return "";
    std::string ts = Timestamp();  // "2026-10-24 14:30:05"
    std::string name;
    for (char c : ts) name += (c == ' ') ? '_' : (c == ':' ? '-' : c);
    g_lookupShot = name + ".qoi";
    return g_lookupShot;
}

// At the lookup's close: when a word was saved, its screenshot goes to the SD card in the
// background, the pictures with it; otherwise they are just freed.
static void WriteScreenshotLater() {
    const bool top = g_readTop && Pic(0).valid, bottom = g_readBottom && Pic(1).valid;
    if (g_lookupShot.empty() || (!top && !bottom)) {
        DropPictures();
        return;
    }
    FinishScreenshot();
    ShotJob &j = g_shotJob;
    snprintf(j.path, sizeof(j.path), "%s/%s", kShotDir, g_lookupShot.c_str());
    j.top = top;
    j.bottom = bottom;
    j.ok = false;
    j.ms = j.bytes = 0;
    for (int i = 0; i < 2; i++) {  // the pictures move to the job
        j.pic[i] = Pic(i);
        Pic(i).px = nullptr;
        Pic(i).owned = false;
        Pic(i).valid = false;
    }
    // its own thread with room on its stack (CTRPF's tasks have 4 KB), below the game's priority so
    // the game goes on as usual; on the game's core: it mostly waits for the SD card
    if (SleepRequested()) {  // the lid is closing: not now (the SD card and the system are busy with that)
        ShotLock lock;
        g_shotDeferred = true;
        return;
    }
    StartScreenshotThread();
}

// Saves a word to mined.tsv. `status` gets the line to show.
static bool SaveWord(const kt::Entry &e, const kt::Result &r, const std::string &query, const std::string &sentence,
                     std::string &status, std::string &line) {
    const u64 t0 = osGetTime();
    std::string shot = SaveScreenshot();
    std::string text;
    if (File::Exists(kLogPath) != 1)
        text += "#time\ttitle_id\texpression\treading\tdefinition\tscreenshot\tquery\tinflection\tentry\tsentence\n";
    line = kt::mineLogLine(Timestamp(), TitleIdHex(), e, r, shot, query, sentence, g_kanjiForm);
    text += line + "\n";
    if (!AppendLines(kLogPath, text)) {  // a line of its own, also after one a power cut or an editor left without its end
        status = "Could not save to mined.tsv (is the SD card full?)";
        return false;
    }
    const int n = ++g_savedCount;
    status = "Saved " + (g_kanjiForm ? kt::cardExpressionFor(e, r.matchedKey) : kt::writtenExpressionFor(e, r)) +
             (shot.empty() && (g_readTop || g_readBottom)  // read from the game, but its picture couldn't be kept
                  ? std::string(" (no screenshot: out of memory)")
                  : Utils::Format(" (%d word%s saved)", n, n == 1 ? "" : "s"));
    LogOcr(Utils::Format("saved a word in %lu ms", (unsigned long)(osGetTime() - t0)));
    return true;
}

// ---------------------------------------------------------------------------
// The lookup screens (core/lookup_view): the text that was read, and the selected word's entry
// ---------------------------------------------------------------------------
static kt::LookupView *g_viewPtr = nullptr;

static kt::LookupView &View() {
    if (!g_viewPtr) g_viewPtr = new kt::LookupView(g_dict, Text());
    return *g_viewPtr;
}

// Frees the lookup screens and their caches of matches when they close: left in place, their
// many small blocks would split the free memory the next reads need whole. The scaled glyphs stay
// (two blocks, allocated once): the next lookup draws its text without making them again.
static void DropView() {
    delete g_viewPtr;
    g_viewPtr = nullptr;
}

// X / Hide: what the screen(s) that were read show. 0 the lookup, 1 see-through, 2 the game.
static int g_hide = 0;
static int NextHide(int h) {
    if (g_hideMode == kHideSeeThrough) return h ? 0 : 1;
    if (g_hideMode == kHideHidden) return h ? 0 : 2;
    return (h + 1) % 3;
}

// X / Hide pressed: without the game's picture there is nothing to uncover, so it says so.
static void ToggleHide(kt::LookupView &v) {
    if (g_hide == 0 && !PicturesKept()) {
        v.setStatus("Can't show the game: there was no memory to keep its picture", kWarn);
        return;
    }
    g_hide = NextHide(g_hide);
}

static kt::LookupView::Panel PanelFor(int screen) {
    const bool read = screen == 0 ? g_readTop : g_readBottom;
    if (!read || g_hide == 0) return kt::LookupView::Panel::Shown;
    return g_hide == 1 ? kt::LookupView::Panel::SeeThrough : kt::LookupView::Panel::Hidden;
}

// Draws both screens once and shows them. Returns the milliseconds it took.
static u32 DrawLookup(kt::LookupView &v) {
    using Panel = kt::LookupView::Panel;
    u64 t0 = osGetTime();
    v.setHidden(g_hide != 0);
    for (int s = 0; s < 2; s++) {
        const Panel p = PanelFor(s);
        const bool entryHere = (s == 0) != v.textOnTop();
        ScreenCanvas c(ScreenOf(s));
        bool bandDone = false;
        if (p == Panel::Hidden) {
            PaintScreen(s, 0);
        } else if (p == Panel::SeeThrough) {
            if (!PaintScreen(s, 2)) c.fill(0, 0, ScreenW(s), 240, kPanel);
        } else if (entryHere) {  // the game dimmed under the entry, the band behind it darker still
            bandDone = PaintScreen(s, 1, v.entryBand(), kt::LookupView::kBandShade);
            if (!bandDone) c.fill(0, 0, ScreenW(s), 240, kPanel);
        }
        if (s == 0) v.drawTop(c, p, bandDone);
        else v.drawBottom(c, p, bandDone);
    }
    Present();
    return (u32)(osGetTime() - t0);
}

static void SaveSelected(kt::LookupView &v) {
    const kt::Result *r = v.result();
    if (!r) return;
    kt::Entry e;
    std::string status;
    if (!g_dict.entry(r->entryId, e)) {
        v.setStatus("Could not read this entry.", kWarn);
        return;
    }
    std::string line;
    bool ok = SaveWord(e, *r, r->surface.empty() ? v.query() : r->surface, v.sentence(), status, line);
    if (ok) v.markSaved(line);
    v.setStatus(status, ok ? kGood : kWarn);
}

// A (or Undo) on a word saved in this lookup: the save is taken back (saved by mistake).
static void UndoSave(kt::LookupView &v, const std::string line) {
    // the last line that is this save (in a pass over the file: it may be too big to hold)
    size_t at = 0, index = 0;
    bool found = false;
    ForEachLine(kLogPath, [&](const std::string &l) {
        if (l == line) { at = index; found = true; }
        index++;
        return true;
    });
    const std::vector<std::string> *savedForms = v.savedForms();  // what that save made known
    std::vector<std::string> forms = savedForms ? *savedForms : v.selectedForms();
    std::vector<char> still(forms.size(), 0);  // each spelling: still a saved word's
    std::vector<std::string> cols;
    int n = 0;
    auto keep = [&](size_t i, const std::string &l) {
        if (found && i == at) return false;
        if (l[0] == '#') return true;
        n++;
        SplitTabs(l, cols);
        for (size_t k = 0; k < forms.size(); k++)
            if (cols.size() > 2 && cols[2] == forms[k]) still[k] = 1;
        return true;
    };
    if (found) {
        if (!RewriteMined(keep)) {
            v.setStatus(std::string("Could not write ") + kLogPath, kWarn);
            return;
        }
    } else {
        ForEachLine(kLogPath, [&](const std::string &l) { keep(SIZE_MAX, l); return true; });
    }
    g_savedCount = n;
    // no longer known, unless saved before or marked with Y
    for (size_t k = 0; k < forms.size(); k++)
        if (!still[k] && std::find(g_marked.begin(), g_marked.end(), forms[k]) == g_marked.end())
            g_known.remove(forms[k]);
    v.unmarkSaved();
    v.refreshKnown();
    if (!v.anySaved() && !g_shotKept) g_lookupShot = "";  // nothing saved or kept: no screenshot
    v.setStatus("Took back " + (forms.empty() ? std::string("the word") : forms[0]) +
                    Utils::Format(" (%d word%s saved)", n, n == 1 ? "" : "s"),
                kGreyInk);
}

// A / Save: saves the selected word, or takes back its save from this lookup.
static void SaveOrUndo(kt::LookupView &v) {
    if (const std::string *tag = v.savedTag()) UndoSave(v, *tag);
    else SaveSelected(v);
}

// Start: keeps this lookup's screenshot without saving a word (to look at the screen later), or
// takes that back. A word saved from the lookup keeps the screenshot either way.
static void KeepScreenshot(kt::LookupView &v) {
    if (g_shotKept) {
        g_shotKept = false;
        if (v.anySaved()) {
            v.setStatus("The screenshot stays: a word was saved with it", kGreyInk);
        } else {
            g_lookupShot = "";
            v.setStatus("Screenshot won't be saved", kGreyInk);
        }
        return;
    }
    const std::string name = SaveScreenshot();
    if (name.empty()) {
        v.setStatus("No picture of the screen to save", kWarn);
        return;
    }
    g_shotKept = true;
    LogOcr("screenshot kept without a word: " + name);
    v.setStatus("Screenshot will be saved: shots/" + name + " (Start: undo)", kGood);
}

// Runs the lookup screens until B / Close. Tap a character (text on the touchscreen); Circle Pad:
// words and rows; D-pad up/down (or C-stick): scroll the entry; D-pad left/right or L/R: the other
// matches; A save (again on a word just saved: undo), X hide, Y mark known, Start keep the
// screenshot without saving a word, Select the next dictionary in dicts/ (for this lookup).
static u64 g_viewOpenedAt = 0;  // when the read finished, for the log
static void RunLookupView(kt::LookupView &v) {
    g_hide = 0;
    v.setDictionaryPlace(DictPlace(), DictCount());
    v.setMeta(&g_meta);  // pitch accent and frequency files, from the first lookup on
    DrawLookup(v);
    u64 openMs = g_viewOpenedAt ? osGetTime() - g_viewOpenedAt : 0;
    g_viewOpenedAt = 0;
    u32 moves = 0, draws = 0;
    u64 drawSum = 0;
    bool touchWas = true;  // a touch held from before doesn't count
    u32 repeatKey = 0;
    u64 repeatAt = 0;
    const u32 kScrollUp = Key::DPadUp | Key::CStickUp, kScrollDown = Key::DPadDown | Key::CStickDown,
              kScroll = kScrollUp | kScrollDown,
              kMoves = Key::CPadLeft | Key::CPadRight | Key::CPadUp | Key::CPadDown | kScroll;
    u64 lastDraw = 0;
    while (true) {
        Controller::Update();
        u32 down = Controller::GetKeysPressed(), held = Controller::GetKeysDown();
        bool changed = false, moved = false;
        u64 t0 = osGetTime();
        if ((down & Key::B) || SleepRequested()) break;
        if (down & Key::A) { SaveOrUndo(v); changed = true; }
        if (down & Key::X) { ToggleHide(v); changed = true; }
        if (down & Key::Y) { MarkKnown(v); changed = true; }
        if (down & Key::Start) { KeepScreenshot(v); changed = true; }
        if (down & Key::Select) { NextDictionary(v); changed = true; }
        if (down & (Key::L | Key::DPadLeft)) moved |= v.page(-1);
        if (down & (Key::R | Key::DPadRight)) moved |= v.page(1);
        // moving: on the press, then repeating while held
        u32 k = down & kMoves;
        if (k) {
            repeatKey = k;
            repeatAt = t0 + 300;
        } else if (repeatKey && (held & repeatKey)) {
            if (t0 >= repeatAt) {
                k = held & repeatKey;
                repeatAt = t0 + ((repeatKey & kScroll) ? 50 : 90);
            }
        } else {
            repeatKey = 0;
        }
        if (k & Key::CPadRight) moved |= v.moveWord(1);
        else if (k & Key::CPadLeft) moved |= v.moveWord(-1);
        if (k & Key::CPadDown) moved |= v.moveRow(1);
        else if (k & Key::CPadUp) moved |= v.moveRow(-1);
        if (k & kScrollDown) changed |= v.scroll(1);
        else if (k & kScrollUp) changed |= v.scroll(-1);
        // touch: acts on the press
        bool touch = Touch::IsDown();
        if (touch && !touchWas) {
            if (PanelFor(1) == kt::LookupView::Panel::Hidden) {  // the touchscreen shows the game: a tap brings the lookup back
                g_hide = 0;
                changed = true;
            } else {
                UIntVector p = Touch::GetPosition();
                kt::LookupView::Button b = kt::LookupView::kNone;
                moved |= v.tap((int)p.x, (int)p.y, b);
                if (b == kt::LookupView::kClose) break;
                if (b == kt::LookupView::kSave) { SaveOrUndo(v); changed = true; }
                if (b == kt::LookupView::kHide) { ToggleHide(v); changed = true; }
            }
        }
        touchWas = touch;
        if (moved) moves++;
        if (moved || changed) {
            drawSum += DrawLookup(v);
            draws++;
            lastDraw = osGetTime();
            continue;  // straight back to the buttons
        }
        // idle: look up the words the next press could go to, one per pass, then which words of
        // the text the player has already (green: drawn when done, or every half second)
        const bool more = !held && v.prefetch();
        if (v.takeRedraw()) {
            if (more && osGetTime() - lastDraw < 500) v.setRedraw();
            else { DrawLookup(v); lastDraw = osGetTime(); }
        }
        if (more) continue;
        if (!held) FlushLog();  // the read's log lines, now that nothing is left to look up for the next press
        Sleep(Milliseconds(10));
    }
    g_logHold = true;  // written once the game goes on (ResumeGame)
    RestoreScreens();
    HomeDictionary();
    static const char *kFormats[5] = {"RGBA8", "BGR8", "RGB565", "RGB5A1", "RGBA4"};
    const int f0 = (int)ScreenOf(0).Format, f1 = (int)ScreenOf(1).Format;
    LogOcr(Utils::Format("view: opened in %lu ms, %lu moves, draw avg %lu ms (screens %s / %s)", (unsigned long)openMs,
                         (unsigned long)moves, (unsigned long)(draws ? drawSum / draws : 0),
                         f0 >= 0 && f0 < 5 ? kFormats[f0] : "?", f1 >= 0 && f1 < 5 ? kFormats[f1] : "?"));
}

// ---------------------------------------------------------------------------
// Reading areas: for a game whose text always shows in one place, a part of a screen that is read
// instead of the whole screen (no text-box search: quicker, and nothing else on the screen gets
// in). Per game and per screen, in /3ds/kotoba3ds/areas.txt: "<title ID> top|touch x y w h".
// ---------------------------------------------------------------------------
struct ReadArea {
    bool set = false;
    unsigned x = 0, y = 0, w = 0, h = 0;
};
static const char *kAreasPath = "/3ds/kotoba3ds/areas.txt";
static ReadArea g_area[2];
static std::string *g_areaTitlePtr = nullptr;  // the game they are for
#define g_areaTitle Leaky(g_areaTitlePtr)
static const unsigned kAreaMinW = 24, kAreaMinH = 16;

static bool AreaFits(const ReadArea &a, int screen) {  // written so that no number in a damaged areas.txt wraps around
    const unsigned W = ScreenW(screen), H = 240;
    return a.w >= kAreaMinW && a.h >= kAreaMinH && a.w <= W && a.h <= H && a.x <= W - a.w && a.y <= H - a.h;
}

static void LoadAreas() {
    const std::string tid = TitleIdHex();
    if (g_areaTitle == tid && !tid.empty()) return;
    g_areaTitle = tid;
    g_area[0] = g_area[1] = ReadArea();
    std::string all;
    if (!ReadWholeFile(kAreasPath, all, 64 * 1024)) return;
    size_t p = 0;
    while (p < all.size()) {
        size_t e = all.find('\n', p);
        if (e == std::string::npos) e = all.size();
        char id[40] = {0}, scr[8] = {0};
        unsigned x, y, w, h;
        if (sscanf(all.substr(p, e - p).c_str(), "%39s %7s %u %u %u %u", id, scr, &x, &y, &w, &h) == 6 && tid == id) {
            const int i = !strcmp(scr, "touch") ? 1 : 0;
            ReadArea a;
            a.set = true;
            a.x = x, a.y = y, a.w = w, a.h = h;
            if (AreaFits(a, i)) g_area[i] = a;
        }
        p = e + 1;
    }
}

static bool SaveAreas() {
    const std::string tid = TitleIdHex();
    std::string all, out;
    // other games' areas are in it: written again only when it was read whole (missing is fine)
    if (File::Exists(kAreasPath) == 1 && !ReadWholeFile(kAreasPath, all, 64 * 1024)) {
        LogOcr("areas: couldn't read areas.txt, nothing saved");
        return false;
    }
    size_t p = 0;
    while (p < all.size()) {  // other games' lines stay
        size_t e = all.find('\n', p);
        if (e == std::string::npos) e = all.size();
        const std::string line = all.substr(p, e - p);
        if (!line.empty() && line.compare(0, tid.size() + 1, tid + " ") != 0) out += line + "\n";
        p = e + 1;
    }
    for (int i = 0; i < 2; i++)
        if (g_area[i].set)
            out += Utils::Format("%s %s %u %u %u %u\n", tid.c_str(), i ? "touch" : "top", g_area[i].x, g_area[i].y,
                                 g_area[i].w, g_area[i].h);
    return WriteWholeFile(kAreasPath, out);
}

static std::string AreaSummary() {
    if (!g_area[0].set && !g_area[1].set) return "whole screen";
    if (g_area[0].set && g_area[1].set) return "set (both screens)";
    return g_area[0].set ? "set (top screen)" : "set (touchscreen)";
}

// The editor: the paused game's screen with the area on it. D-Pad moves it, L + D-Pad changes
// its size (R held: in bigger steps); on the touchscreen it can also be drawn with the stylus.
// X: the other screen. A: save, Y: whole screen again, B: back without saving.
static void EditReadArea() {
    ReadArea area[2] = {g_area[0], g_area[1]};
    for (int i = 0; i < 2; i++)
        if (!area[i].set) {  // a start: a dialogue box's usual place, the bottom third
            area[i].x = 8;
            area[i].y = 156;
            area[i].w = ScreenW(i) - 16;
            area[i].h = 76;
        }
    bool changed[2] = {false, false};
    int scr = 0;
    auto draw = [&]() {
        const ReadArea &a = area[scr];
        const Screen &s = ScreenOf(scr);
        ScreenCanvas c(s);
        if (!PaintScreen(scr, 0)) c.fill(0, 0, ScreenW(scr), 240, kPanel);
        const int x = (int)a.x, y = (int)a.y, w = (int)a.w, h = (int)a.h, W = (int)ScreenW(scr);
        c.shade(0, 0, W, y, 150);
        c.shade(0, y + h, W, 240 - y - h, 150);
        c.shade(0, y, x, h, 150);
        c.shade(x + w, y, W - x - w, h, 150);
        const kt::Rgb edge = (area[scr].set || changed[scr]) ? kGood : kWarn;
        c.fill(x, y, w, 2, edge);
        c.fill(x, y + h - 2, w, 2, edge);
        c.fill(x, y, 2, h, edge);
        c.fill(x + w - 2, y, 2, h, edge);
        // the help on the other screen
        ScreenCanvas o(ScreenOf(1 - scr));
        const int ow = (int)ScreenW(1 - scr);
        o.fill(0, 0, ow, 240, kPanel);
        kt::TextRenderer &tr = Text();
        tr.draw(o, 12, 10, scr == 0 ? "Reading area: top screen" : "Reading area: touchscreen", 18, kInk);
        static const char *const kLines[] = {
            "Only this part of the screen is read",
            "(for this game). The rest is ignored.",
            "",
            "D-Pad: move     L + D-Pad: size",
            "Hold R: bigger steps",
            "X: the other screen",
            "A: save   Y: whole screen   B: back",
        };
        int ly = 40;
        for (const char *l : kLines) {
            tr.draw(o, 12, ly, l, 15, kGreyInk);
            ly += 22;
        }
        if (scr == 1) tr.draw(o, 12, ly + 4, "Or draw it with the stylus.", 15, kGreyInk);
        tr.draw(o, 12, 214, Utils::Format("x %u  y %u  %u x %u%s", a.x, a.y, a.w, a.h,
                                          (area[scr].set || changed[scr]) ? "" : "  (not set)"), 15, kInk);
        Present();
    };
    draw();
    u32 repeatKey = 0;
    u64 repeatAt = 0;
    bool touchWas = true;
    unsigned tx0 = 0, ty0 = 0;
    const u32 kDirs = Key::DPadUp | Key::DPadDown | Key::DPadLeft | Key::DPadRight;
    while (true) {
        Controller::Update();
        const u32 down = Controller::GetKeysPressed(), held = Controller::GetKeysDown();
        const u64 now = osGetTime();
        if (SleepRequested() || (down & Key::B)) return;
        if (down & Key::A) {
            for (int i = 0; i < 2; i++)
                if (changed[i]) {
                    area[i].set = true;
                    g_area[i] = area[i];
                }
            if (!SaveAreas()) Notice("Reading area", std::string("Could not save it: ") + kAreasPath + " couldn't be read or written.");
            return;
        }
        if (down & Key::Y) {
            g_area[scr] = ReadArea();
            area[scr].set = false;
            changed[scr] = false;
            SaveAreas();
            draw();
            continue;
        }
        if (down & Key::X) {
            scr = 1 - scr;
            draw();
            continue;
        }
        u32 mv = down & kDirs;
        if (mv) {
            repeatKey = mv;
            repeatAt = now + 250;
        } else if (repeatKey && (held & repeatKey) && now >= repeatAt) {
            mv = held & repeatKey;
            repeatAt = now + 40;
        } else if (!(held & repeatKey)) {
            repeatKey = 0;
        }
        bool moved = false;
        if (mv) {
            ReadArea &a = area[scr];
            const int step = (held & Key::R) ? 8 : 2, W = (int)ScreenW(scr);
            int x = (int)a.x, y = (int)a.y, w = (int)a.w, h = (int)a.h;
            const int dx = (mv & Key::DPadLeft) ? -step : (mv & Key::DPadRight) ? step : 0;
            const int dy = (mv & Key::DPadUp) ? -step : (mv & Key::DPadDown) ? step : 0;
            if (held & Key::L) {
                w = std::max((int)kAreaMinW, std::min(W - x, w + dx));
                h = std::max((int)kAreaMinH, std::min(240 - y, h + dy));
            } else {
                x = std::max(0, std::min(W - w, x + dx));
                y = std::max(0, std::min(240 - h, y + dy));
            }
            a.x = (unsigned)x, a.y = (unsigned)y, a.w = (unsigned)w, a.h = (unsigned)h;
            changed[scr] = moved = true;
        }
        const bool touch = Touch::IsDown();
        if (scr == 1 && touch) {  // drawn with the stylus: from where it touched to where it is
            UIntVector p = Touch::GetPosition();
            if (!touchWas) {
                tx0 = std::min(p.x, 319u);
                ty0 = std::min(p.y, 239u);
            }
            const unsigned tx = std::min(p.x, 319u), ty = std::min(p.y, 239u);
            ReadArea &a = area[1];
            const unsigned x0 = std::min(tx0, tx), x1 = std::max(tx0, tx), y0 = std::min(ty0, ty), y1 = std::max(ty0, ty);
            if (x1 - x0 + 1 >= kAreaMinW && y1 - y0 + 1 >= kAreaMinH) {
                a.x = x0, a.y = y0, a.w = x1 - x0 + 1, a.h = y1 - y0 + 1;
                changed[1] = moved = true;
            }
        }
        touchWas = touch;
        if (moved) draw();
        else Sleep(Milliseconds(16));
    }
}

// ---------------------------------------------------------------------------
// Reading the screen on the 3DS (VOCR): no PC, no internet. Needs the model on the SD card.
// ---------------------------------------------------------------------------
static const char *const kModelNames[] = {"VOCR6.2_N_w8g2.vocr", "VOCR5_N_w8.vocr", "VOCR5_S_w8.vocr",
                                          "VOCR5_L_w8.vocr", "model.vocr"};
// The text spotter (vita-vn-ocr's textspot8): finds the screen's lines, in place of the text-box
// search and the line finder. Without the file the screen is read as before.
static const char *const kSpotterName = "textspot8_t64n8c16_w8.vtsp";
static kt::TextSpotter *g_spotterPtr = nullptr;
#define g_spotter Leaky(g_spotterPtr)
static int g_spotterState = 0;  // 0 not tried, 1 loaded, -1 missing or failed (not tried again)
static kt::LocalOcr *g_localOcrPtr = nullptr;
#define g_localOcr Leaky(g_localOcrPtr)
static std::string *g_modelNamePtr = nullptr;  // file the loaded model came from
#define g_modelName Leaky(g_modelNamePtr)

static std::string FindModel() {
    for (const char *n : kModelNames)  // VOCR6 first; VOCR5 when VOCR6 isn't on the SD card
        if (File::Exists(std::string(kModelDir) + n) == 1) return n;
    return "";
}

// Not for every line: drawing the box takes a few ms on an Old 3DS (the only console that reads the lines one at a
// time). Twice a second says as much.
static void LocalProgress(unsigned i, unsigned n) {
    if (osGetTime() - g_busyShownAt < 500) return;
    ShowBusy("Reading the screen...", Utils::Format("line %u of %u", i + 1, n));
}

// OCR misreads the dictionary can fix: 造跡 -> 遺跡 (遺 was the recognizer's second guess).
static unsigned g_fixedChars = 0;
static void FixLine(std::string &text, const std::vector<kt::OcrAlt> &alts, void *) {
    g_fixedChars += kt::fixOcrLine(g_dict, text, alts);
}

// Runs job(arg) on n CPU cores at once (CTRPF tasks: the New 3DS's extra app core 2, and core 0,
// where the paused game leaves room) and waits for all of them.
struct CoreJob { void (*job)(void *); void *arg; };
static s32 CoreTask(void *a) {
    CoreJob *j = (CoreJob *)a;
    j->job(j->arg);
    return 0;
}
// A third worker can go on the New 3DS's core 3, when the kernel lets this process start a thread
// there (it may refuse: then 2 workers do all the lines, as they share them out as they go). The thread
// is made once, at the first read, and then waits for each read's lines: not made and freed each read
// (with its 16 KB stack from the plugin's heap, in the middle of the read's buffers).
static int g_core3 = -1;  // -1 not tried yet, 0 refused, 1 works
static Thread g_core3Thread = nullptr;
static LightEvent g_core3Go, g_core3Done;
static void (*volatile g_core3Job)(void *) = nullptr;
static void *volatile g_core3Arg = nullptr;
static void Core3Loop(void *) {
    for (;;) {
        LightEvent_Wait(&g_core3Go);
        void (*job)(void *) = g_core3Job;
        if (job) job(g_core3Arg);
        LightEvent_Signal(&g_core3Done);
    }
}
static void RunOnCores(unsigned n, void (*job)(void *), void *arg) {
    static const s32 kAffinity[] = {Task::NewAppCore, Task::AppCore};
    CoreJob cj = {job, arg};
    const bool third = n >= 3 && g_core3Thread;
    if (third) {
        g_core3Job = job;
        g_core3Arg = arg;
        LightEvent_Signal(&g_core3Go);
    }
    std::vector<Task> tasks;
    for (unsigned i = 0; i < n && i < 2; i++) tasks.emplace_back(CoreTask, &cj, kAffinity[i]);
    for (Task &t : tasks) t.Start();
    for (Task &t : tasks) t.Wait();
    if (third) LightEvent_Wait(&g_core3Done);
}
static unsigned OcrWorkers() {  // as many as this console has: New 3DS 2 or 3, Old 1
    if (!System::IsNew3DS()) return 1;
    if (g_core3 < 0) {  // once: may this process run a thread on core 3? Then it stays, waiting.
        LightEvent_Init(&g_core3Go, RESET_ONESHOT);
        LightEvent_Init(&g_core3Done, RESET_ONESHOT);
        g_core3Thread = threadCreate(Core3Loop, nullptr, 16 * 1024, 0x18, 3, true);
        g_core3 = g_core3Thread ? 1 : 0;
    }
    return g_core3 ? 3 : 2;
}

// The spotter's working memory (~208 KB: the top screen's, enough for the touchscreen's too), kept from the first
// read on, whatever the mode (reading areas need ~10-20 KB of their own): taken each read, it
// was often not to be had in one piece ("not enough memory to look for text").
static void KeepSpotterMemory(bool wanted) {
    static int logged = 0;  // 1 kept, -1 couldn't: logged once per change
    if (!wanted || g_spotter.keptBytes()) return;
    // first choice: the recognizer's workers' memory (the spotter is done before they start on the lines)
    void *block;
    size_t blockBytes;
    if (g_localOcr.scratch(block, blockBytes) && g_spotter.lendMemory(block, blockBytes, 400, 240)) {
        LogOcr(Utils::Format("spotter: works in the recognizer's memory (%lu KB, needs %lu KB), heap free %lu KB",
                             (unsigned long)(blockBytes / 1024), (unsigned long)(g_spotter.arenaBytes(400, 240) / 1024),
                             (unsigned long)(HeapFree() / 1024)));
        logged = 1;
        return;
    }
    const bool ok = g_spotter.keepMemory(400, 240);
    if (ok && logged != 1)
        LogOcr(Utils::Format("spotter: %lu KB kept for its working memory, heap free %lu KB",
                             (unsigned long)(g_spotter.keptBytes() / 1024), (unsigned long)(HeapFree() / 1024)));
    else if (!ok && logged != -1)
        LogOcr(Utils::Format("spotter: no %lu KB block to keep for its working memory (heap free %lu KB, largest %lu KB): "
                             "taken each read instead",
                             (unsigned long)(g_spotter.arenaBytes(400, 240) / 1024), (unsigned long)(HeapFree() / 1024),
                             (unsigned long)LargestFreeKB()));
    logged = ok ? 1 : -1;
}

// The recognizer's workers' memory (one block, idle between reads) lent to the socket service for Make Anki cards /
// Get known words. Before the first read loads the model there is none: netStart then takes a block of the moment
// and gives it back.
static void LendReaderMemory() {
    static bool lent = false;
    if (lent) return;
    void *block;
    size_t bytes;
    if (!g_localOcr.scratch(block, bytes)) {
        LogOcr("net: the recognizer's memory isn't in one piece: networking takes a block when needed");
        lent = true;
        return;
    }
    kt::netLend(block, (u32)bytes);
    lent = true;
    LogOcr(Utils::Format("net: will use %lu KB of the recognizer's memory", (unsigned long)(kt::netBufferSize() / 1024)));
}

static bool LoadSpotter() {
    if (g_spotterState) return g_spotterState > 0;
    SdReader f;
    std::string error;
    if (!f.open(std::string(kModelDir) + kSpotterName)) {
        error = "no file";
    } else if (g_spotter.load(f, error)) {
        g_spotterState = 1;
        LogOcr(Utils::Format("spotter: %s loaded, heap free %lu KB", kSpotterName, (unsigned long)(HeapFree() / 1024)));
        return true;
    }
    g_spotterState = -1;
    LogOcr(Utils::Format("spotter: %s not used (%s): text boxes and the line finder instead", kSpotterName,
                         error.c_str()));
    return false;
}

static bool LoadModel(const std::string &name, std::string &error) {
    SdReader mf;
    if (!mf.open(kModelDir + name)) { error = "could not open " + name; return false; }
    // another model in the loaded one's memory: freed and taken again, 1.2 MB in one piece would
    // soon not be found any more (the pictures of each read come and go above it)
    if (g_localOcr.loaded()) {
        std::string e;
        if (g_localOcr.reloadInPlace(mf, e)) {
            g_modelName = name;
            return true;
        }
        LogOcr(Utils::Format("%s: not loaded in place (%s), heap free %lu KB", name.c_str(), e.c_str(),
                             (unsigned long)(HeapFree() / 1024)));
        g_localOcr.unload();
    }
    if (!g_localOcr.load(mf, error)) {
        LogOcr(Utils::Format("%s: load failed (%s), heap free %lu KB", name.c_str(), error.c_str(),
                             (unsigned long)(HeapFree() / 1024)));
        return false;
    }
    g_modelName = name;
    return true;
}

// The OCR's input for screen i, straight from its framebuffer (call before anything is drawn on
// it): the text boxes found by their colour, and the grey picture (in g_greyPool, or malloc'd with owned set;
// nullptr on failure).
static u64 g_boxSearchMs[2] = {0, 0};  // the last ScreenGrey's text-box search, per screen
static size_t g_boxSearchShort[2] = {0, 0};  // its piece of working memory that couldn't be had (0: none short)
static bool g_boxSearchLent[2] = {false, false};  // it ran in the recognizer's memory

static uint8_t *ScreenGrey(int i, std::vector<kt::TextBox> &boxes, bool &owned, bool wantBoxes = true) {
    owned = false;
    const Screen &s = ScreenOf(i);
    const u32 W = ScreenW(i), bpp = s.BytesPerPixel;
    if (bpp < 2 || bpp > 4) return nullptr;
    if (!wantBoxes && W > 1 && Column(s, 1) - Column(s, 0) == (int)(240 * bpp)) {
        // no text boxes to look for (the spotter, a reading area): the grey picture straight from the screen, no
        // colour copy in between (the same bytes, a third fewer ARM11 instructions: 1.6 M for the top screen)
        boxes.clear();
        g_boxSearchShort[i] = 0;
        g_boxSearchLent[i] = false;
        g_boxSearchMs[i] = 0;
        uint8_t *grey = nullptr;
        if (g_greyPool && (size_t)W * 240 <= (i == 0 ? kGreyTopBytes : kGreyPoolBytes - kGreyTopBytes)) {
            grey = g_greyPool + (i == 0 ? 0 : kGreyTopBytes);
        } else {
            grey = (uint8_t *)malloc((size_t)W * 240);
            owned = grey != nullptr;
        }
        if (grey) kt::framebufferColumnsToGrey(Column(s, 0), W, 240, (int)s.Format, bpp, grey);
        return grey;
    }
    // the colour copy in the pictures' memory (the pictures are taken after it, from the screens
    // themselves): no ~300 KB block to find each read, and only that much more while boxes are searched
    const bool inPool = g_picPool && (size_t)W * 240 * 3 <= kPicPoolBytes;
    uint8_t *rgb = inPool ? g_picPool : (uint8_t *)malloc((size_t)W * 240 * 3);
    if (!rgb) return nullptr;
    u8 *base = Column(s, 0);
    if (W > 1 && Column(s, 1) - base == (int)(240 * bpp)) {  // columns back to back: in one go
        kt::framebufferColumnsToRGB(base, W, 240, (int)s.Format, bpp, rgb);
    } else {
        for (u32 x = 0; x < W; x++) {
            const u8 *col = Column(s, x);
            for (u32 k = 0; k < 240; k++) kt::framebufferToRGB(col + k * bpp, 1, (int)s.Format, bpp, &rgb[((239 - k) * W + x) * 3]);
        }
    }
    const u64 tb = osGetTime();
    boxes.clear();
    g_boxSearchShort[i] = 0;
    g_boxSearchLent[i] = false;
    if (wantBoxes) {
        // its ~260-320 KB of working memory in the recognizer's block (idle until the lines are read; the
        // socket service is stopped and the spotter isn't running): from the heap it often wasn't to be had,
        // and the search then found no box without a word
        kt::BoxSearchMemory mem;
        void *block;
        size_t blockBytes;
        if (g_localOcr.scratch(block, blockBytes) && blockBytes >= kt::textBoxMemoryBytes(W, 240)) {
            mem.p = block;
            mem.bytes = blockBytes;
            g_boxSearchLent[i] = true;
        }
        boxes = kt::findTextBoxes(rgb, W, 240, 3, &mem);
        g_boxSearchShort[i] = mem.shortBytes;
    }
    g_boxSearchMs[i] = osGetTime() - tb;
    uint8_t *grey = nullptr;
    if (g_greyPool && (size_t)W * 240 <= (i == 0 ? kGreyTopBytes : kGreyPoolBytes - kGreyTopBytes)) {
        grey = g_greyPool + (i == 0 ? 0 : kGreyTopBytes);
        kt::greyFromRGBInto(rgb, W, 240, grey);
        if (!inPool) free(rgb);
        return grey;
    }
    grey = kt::greyFromRGB(rgb, W, 240);
    if (!inPool) free(rgb);
    owned = grey != nullptr;
    return grey;
}

// One screen read: the reading area (if set), else the text spotter, else (no spotter) the text boxes.
// grey/w/h: the whole screen.
static bool ReadOneScreen(int s, const uint8_t *grey, const std::vector<kt::TextBox> &boxes, bool spot,
                          std::vector<std::string> &paras, std::string &err) {
    const u64 tc0 = osGetTime();
    if (g_area[s].set) {  // the game's reading area: that part alone, cut out of the screen
        const ReadArea &a = g_area[s];
        uint8_t *crop = (uint8_t *)malloc((size_t)a.w * a.h);
        bool ok = false;
        if (crop) {
            for (unsigned y = 0; y < a.h; y++) memcpy(crop + (size_t)y * a.w, grey + (size_t)(a.y + y) * ScreenW(s) + a.x, a.w);
            // the line finder on the area: what it was made for, a region chosen around the text (as right as
            // the spotter there on the console, ~70 ms quicker)
            ok = kt::localReadScreen(g_localOcr, crop, a.w, a.h, std::vector<kt::TextBox>(), paras, err, LocalProgress);
            free(crop);
        } else {
            err = "not enough memory for the picture";
        }
        LogOcr(Utils::Format("area reader (line finder): %s %ux%u at %u,%u: %lu ms", s == 0 ? "top" : "touchscreen",
                             a.w, a.h, a.x, a.y, (unsigned long)(osGetTime() - tc0)));
        return ok;
    }
    if (spot) {
        kt::SpotReadStats sst;
        sst.clock = OsTimeMs;
        const bool ok = kt::readScreenSpot(g_localOcr, g_spotter, &g_dict, grey, ScreenW(s), 240, paras, err, LocalProgress, &sst);
        LogOcr(Utils::Format("spotter reader: %s %lu ms: spotter %lu ms (%u lines, %u furigana, %u vertical), "
                             "read %u in %lu ms, kept %u, joined %u, dictionary %u checks %lu ms",
                             s == 0 ? "top" : "touchscreen", (unsigned long)(osGetTime() - tc0), (unsigned long)sst.spotMs,
                             sst.boxes, sst.ruby, sst.vertical, sst.read, (unsigned long)sst.readMs, sst.kept, sst.joined, sst.dictChecks,
                             (unsigned long)sst.dictMs));
        return ok;
    }
    const bool ok = kt::localReadScreen(g_localOcr, grey, ScreenW(s), 240, boxes, paras, err, LocalProgress);
    LogOcr(Utils::Format("box reader: %s %lu ms + box search %lu ms (%u boxes%s%s)",
                         s == 0 ? "top" : "touchscreen", (unsigned long)(osGetTime() - tc0), (unsigned long)g_boxSearchMs[s],
                         (unsigned)boxes.size(), boxes.empty() ? ", read whole" : "",
                         g_boxSearchLent[s] ? ", in the recognizer's memory" : ""));
    if (g_boxSearchShort[s])
        LogOcr(Utils::Format("box search: %s: no %lu KB of working memory (heap free %lu KB, largest %lu KB): "
                             "no box looked for, the whole screen read instead",
                             s == 0 ? "top" : "touchscreen", (unsigned long)((g_boxSearchShort[s] + 1023) / 1024),
                             (unsigned long)(HeapFree() / 1024), (unsigned long)LargestFreeKB()));
    return ok;
}

// Reads the screens of `mode` -> text blocks (the top screen's first; with the text spotter in its
// reading order, else each screen's text boxes top to bottom). Call with the game paused and
// nothing drawn yet.
static bool ReadScreens(int mode, std::vector<std::string> &blocks, std::string &error) {
    u64 t0 = osGetTime();
    // the model loaded at the first read stays: no SD card check for it each read
    std::string name = g_localOcr.loaded() && !g_modelName.empty() ? g_modelName : FindModel();
    if (name.empty()) {
        error = "No OCR model found.\nUnzip Kotoba3DS-ocr-model.zip to the root of the SD card (it goes to /3ds/kotoba3ds/ocr/).";
        return false;
    }
    // What stays for the whole session goes first, while the plugin's memory is still in one
    // piece, side by side: the glyph cache, then the model with the workers' working memory
    // (loaded at the first read and kept: 1.2 MB from the SD card each time was 150-250 ms).
    // A read's pictures then come and go above them.
    Text().reserve();
    g_localOcr.setParallel(OcrWorkers(), RunOnCores);
    g_localOcr.setFixer(FixLine, nullptr);
    if (kt::netUp()) kt::netStop();  // never: the socket service would own the workers' memory the read uses
    if ((!g_localOcr.loaded() || g_modelName != name) && !LoadModel(name, error)) return false;
    LendReaderMemory();  // the workers' memory, idle between reads, to Make Anki cards' networking
    ReservePictures();  // kept from the first read on, beside the model
    ReserveGreys();     // and the grey copies, next to them
    // the spotter (model and working memory) taken at the first read, even when a reading area is set, and kept:
    // given back while an area was read, its block was soon in pieces and couldn't be had again
    const bool spot = LoadSpotter();
    if (spot) g_spotter.setParallel(OcrWorkers(), RunOnCores);  // its rows on every core (the same boxes)
    LoadAreas();
    KeepSpotterMemory(spot);
    u64 t1 = osGetTime();
    const u32 largestBefore = LargestFreeKB();  // for the log: room for the read's buffers?
    const u64 tMem = osGetTime();
    // the screens' pictures for the OCR, before anything is drawn on them
    const bool screens[2] = {mode != kReadBottom, mode != kReadTop};
    uint8_t *grey[2] = {nullptr, nullptr};
    bool greyOwned[2] = {false, false};
    std::vector<kt::TextBox> boxes[2];
    DropPictures();  // the last lookup's (written out by now): their memory is the colour copies' first
    for (int s = 0; s < 2; s++)
        if (screens[s])  // the spotter and an area need no boxes
            grey[s] = ScreenGrey(s, boxes[s], greyOwned[s], !g_area[s].set && !spot);
    const u64 tBoxes = osGetTime();
    // then the game's screens as they are, for drawing under the lookup and the card's
    // screenshot (after the colour copies above are freed: the pictures take their place): the
    // top screen always (the entry goes over it), the touchscreen when it is read
    const u32 bytes = g_readBottom ? 2 : 3;
    TakePicture(0, bytes);
    if (g_readBottom) TakePicture(1, bytes);
    u64 t2 = osGetTime();
    ShowBusy("Reading the screen...");
    g_fixedChars = 0;
    bool any = false;
    std::string firstError;
    std::vector<std::string> shown[2];
    for (int s = 0; s < 2; s++) {
        if (!screens[s]) continue;
        if (!grey[s]) {
            if (firstError.empty()) firstError = "not enough memory for the picture";
            continue;
        }
        std::string err;
        if (ReadOneScreen(s, grey[s], boxes[s], spot, shown[s], err)) {
            blocks.insert(blocks.end(), shown[s].begin(), shown[s].end());
            any = true;
        } else if (firstError.empty()) {
            firstError = err;
        }
    }
    u64 t3 = osGetTime();
    if (!any) error = firstError.empty() ? "no text found" : firstError;
    std::string first = any ? blocks[0] : error;
    for (char &c : first) if (c == '\n') c = '/';
    // in pieces: Utils::Format stops at 255 characters
    LogOcr(Utils::Format("%s: %s, model %lu ms, box %lu ms (%u+%u found; memory check %lu, boxes %lu, pictures %lu), ",
                         name.c_str(), kModeNames[mode], (unsigned long)(t1 - t0), (unsigned long)(t2 - t1),
                         (unsigned)boxes[0].size(), (unsigned)boxes[1].size(), (unsigned long)(tMem - t1),
                         (unsigned long)(tBoxes - tMem), (unsigned long)(t2 - tBoxes)) +
           Utils::Format("read %lu ms (%u threads, %d MHz, %u fixed), heap free %lu KB (largest %lu KB, before the "
                         "read %lu KB), %u block%s, ",
                         (unsigned long)(t3 - t2), g_localOcr.lastWorkers(), CpuMHz(), g_fixedChars,
                         (unsigned long)(HeapFree() / 1024), (unsigned long)LargestFreeKB(), (unsigned long)largestBefore,
                         (unsigned)blocks.size(), blocks.size() == 1 ? "" : "s") +
           first);
    for (int s = 0; s < 2; s++)
        if (greyOwned[s]) free(grey[s]);
    return any;
}

static void OpenLookup(const std::vector<std::string> &blocks, bool textOnTop) {
    g_lastBlocks = blocks;
    g_lastTextOnTop = textOnTop;
    kt::LookupView &v = View();
    v.setTextOnTop(textOnTop);
    LoadKnown();
    v.setKnown(&g_known);
    v.setShowKnown(g_showKnown);
    // the dictionary's place and the pitch / frequency files before the text: the first word's entry is then laid
    // out once (given after it, as RunLookupView does again, each laid it out once more)
    v.setDictionaryPlace(DictPlace(), DictCount());
    v.setMeta(&g_meta);
    v.setText(blocks);
    RunLookupView(v);
    DropView();
}

// Before the game goes on: wait until every button (and the touchscreen) is let go, and stays so for a few
// frames. Otherwise the B (or A) that closed the plugin still reaches the game as a press
// and skips the line you were reading.
static void WaitForRelease() {
    const u64 until = osGetTime() + 3000;  // a button held on purpose doesn't keep the game paused
    kt::ReleaseWait wait;
    while (osGetTime() < until && !SleepRequested()) {
        Controller::Update();
        if (wait.update(Controller::GetKeysDown(true) || Touch::IsDown(), osGetTime())) return;
        Sleep(Milliseconds(10));
    }
}

// The game goes on; if the lid was closed meanwhile, the system's sleep goes ahead now.
static void ResumeGame() {
    const bool lid = SleepRequested();
    Process::Play();
    int extra = 0;
    while (Process::IsPaused() && extra < 8) {  // paused twice somewhere: the game must go on all the same
        Process::Play();
        extra++;
    }
    if (lid)  // (written below)
        LogOcr(Utils::Format("power %llu: lid closed with the plugin open: the game goes on (paused %s, %d extra), "
                             "sleep flag %d", (unsigned long long)osGetTime(), Process::IsPaused() ? "STILL" : "no",
                             extra, SystemImpl::WantsToSleep() ? 1 : 0));
    // what was put off until nobody waits for it: the game runs again, and the console isn't asleep yet
    if (g_settingsChanged) SaveSettings();
    FlushLog();
    if (SystemImpl::WantsToSleep()) SystemImpl::ReadyToSleep();
}

// A hotkey: pause the game, read its screen(s), look a word up.
static void ReadAndLookUp(int mode) {
    Process::Pause();
    g_logHold = true;  // until the lookup is open and has done its idle work (RunLookupView), or below
    BoostCpu();
    FinishScreenshot();  // the last lookup's pictures are still being written out
    LoadKnown();  // kept for the session: before the pictures, which come and go
    g_readTop = mode != kReadBottom;
    g_readBottom = mode != kReadTop;
    g_lookupShot = "";
    g_shotKept = false;
    std::vector<std::string> blocks;
    std::string error;
    bool restored = false;
    if (!OpenDict()) {
        FlushLog();
        Notice("Kotoba3DS", g_dictError);
    } else if (!ReadScreens(mode, blocks, error)) {
        FlushLog();
        Notice("Couldn't read the screen", error + "\n\n(The screen is saved as shots/failed_*.qoi on the SD card.)");
        std::string ts = Timestamp(), name = "failed_";
        for (char c : ts) name += (c == ' ') ? '_' : (c == ':' ? '-' : c);
        g_lookupShot = name + ".qoi";  // written like a lookup's screenshot, below
    } else {
        g_viewOpenedAt = osGetTime();
        OpenLookup(blocks, g_readBottom && g_textOnTop);
        restored = true;  // at the lookup's close
    }
    if (!restored) RestoreScreens();
    WriteScreenshotLater();  // the game goes on while it is written
    g_lookupShot = "";
    g_shotKept = false;
    RestoreCpu();
    WaitForRelease();
    ResumeGame();
}

// ---------------------------------------------------------------------------
// Anki cards: saved words to tools/ocr_server.py on the PC, all at once from the menu
// ---------------------------------------------------------------------------
// kt::netStart, with what the heap looked like in the log: "not enough memory for networking"
// after a long session came from a heap with room left but none of it in one piece.
static bool PluginMemoryIsPrivate();
static bool NetStart(std::string &error) {
    if (!PluginMemoryIsPrivate() && *(vu32 *)0x1FF80040 > 0x4000000) {  // the swap version (core/swap_version.hpp)
        error = "this game uses extra memory, and networking doesn't work in such games on this console.\n"
                "Do this in another game: your saved words are kept.";
        LogOcr("net: not started: the swap version");
        return false;
    }
    u32 freeKB = HeapFree() / 1024, largestKB = LargestFreeKB();
    bool ok = kt::netStart(error);
    if (ok)
        LogOcr(Utils::Format("net: started with a %lu KB block%s (heap free %lu KB, largest %lu KB)",
                             (unsigned long)(kt::netBufferSize() / 1024),
                             kt::netInLentMemory() ? " in the recognizer's memory" : "",
                             (unsigned long)freeKB,
                             (unsigned long)largestKB));
    else
        LogOcr(Utils::Format("net: not started (heap free %lu KB, largest %lu KB): %s", (unsigned long)freeKB,
                             (unsigned long)largestKB, error.c_str()));
    return ok;
}

// Saved address first, then automatic search. Call between netStart()/netStop().
static bool ResolveServer(std::string &host, int &port, std::string &error) {
    std::string pingErr;
    port = kPcPort;
    if (!g_server.empty() && kt::parseHostPort(g_server, host, port) && kt::netPing(host, port, 1500, pingErr))
        return true;
    std::string found;
    int foundPort = kPcPort;
    if (kt::netDiscover(kPcPort, 1500, found, foundPort, error)) {
        host = found;
        port = foundPort;
        g_server = host + Utils::Format(":%d", port);  // remember it for next time
        SaveSettings();
        return true;
    }
    if (!pingErr.empty()) error = pingErr;
    return false;
}

// One saved word (a mined.tsv line) to the PC, which makes the card in the background.
// 1: sent, 2: it was a card already, 0: failed (error says why).
static int SendWordToPc(const std::string &host, int port, const std::string &line, std::string &error) {
    std::vector<std::string> cols;
    SplitTabs(line, cols);
    cols.resize(10);
    const std::string title = cols[1], shot = cols[5];
    std::vector<std::string> headers = {"X-Title-Id: " + title, "X-Shot-Name: " + shot};
    std::string reply;
    kt::MemReader body(line + "\n");
    if (!kt::netPost(host, port, "/mine", headers, body, 1500, 6000, reply, error)) return 0;
    if (reply.compare(0, 9, "NEED_SHOT") == 0 && !shot.empty()) {
        // the PC hasn't seen this screenshot: upload it, then ask again
        SdReader file;
        std::string compact, r2;
        if (!file.open(std::string(kShotDir) + "/" + shot)) {
            // gone (the game closed before it was written, or its write failed): the card without a picture,
            // rather than a word that fails every time
            cols[5].clear();
            std::string bare;
            for (size_t i = 0; i < cols.size(); i++) bare += (i ? "\t" : "") + cols[i];
            while (!bare.empty() && bare.back() == '\t') bare.pop_back();
            std::vector<std::string> noShot = {"X-Title-Id: " + title, "X-Shot-Name: "};
            kt::MemReader body2(bare + "\n");
            if (!kt::netPost(host, port, "/mine", noShot, body2, 1500, 6000, reply, error)) return 0;
        } else {
            if (shot.size() > 4 && shot.compare(shot.size() - 4, 4, ".qoi") == 0) {  // small already: as it is
                if (!kt::netPost(host, port, "/shot", headers, file, 1500, 10000, r2, error)) return 0;
            } else {  // an older BMP: sent as RGB565, a third of its size
                if (!kt::screenshotRGB565(file, compact, error)) return 0;
                kt::MemReader body2(compact);
                if (!kt::netPost(host, port, "/shot", headers, body2, 1500, 10000, r2, error)) return 0;
            }
            kt::MemReader again(line + "\n");
            if (!kt::netPost(host, port, "/mine", headers, again, 1500, 6000, reply, error)) return 0;
        }
    }
    if (reply.compare(0, 2, "OK") != 0) {
        size_t nl = reply.find('\n');
        error = nl == std::string::npos ? reply : reply.substr(nl + 1);
        while (!error.empty() && (error.back() == '\n' || error.back() == '\r')) error.pop_back();
        if (error.empty()) error = "the PC said no";
        return 0;
    }
    return reply.find("already") != std::string::npos ? 2 : 1;
}

static const char *kCardsHelp =
    "Sends your saved words to your PC as Anki cards. Run tools/ocr_server.py on the PC, on the same Wi-Fi, "
    "with Anki open.";

static void MakeCards() {
    // mined.tsv is read a line at a time, never held whole (it can be bigger than the free memory)
    unsigned words = 0;
    ForEachLine(kLogPath, [&](const std::string &l) { words += l[0] != '#'; return true; });
    if (!words) {
        Notice("Make Anki cards", "No saved words yet.\n\nIn a lookup, A saves the selected word.", kCardsHelp);
        return;
    }
    kt::MenuView m(Text());
    m.setTitle("Make Anki cards");
    m.setHelp(kCardsHelp);
    m.setMessage("Looking for your PC...");
    DrawMenu(m);
    std::string err, host;
    int port = kPcPort;
    if (!NetStart(err)) {  // nothing to do with the PC: say so, not "start ocr_server.py"
        Notice("Make Anki cards", "Couldn't start networking: " + err, kCardsHelp);
        return;
    }
    if (!ResolveServer(host, port, err)) {
        kt::netStop();
        Notice("Make Anki cards",
               "Couldn't reach your PC:\n" + err +
                   "\n\nStart ocr_server.py on the PC (same Wi-Fi), or set its address under \"PC\".",
               kCardsHelp);
        return;
    }
    int sent = 0, already = 0, failed = 0;
    unsigned k = 0;
    size_t index = 0;
    std::string firstError, cards;
    std::vector<size_t> done;  // mined.tsv's lines that are cards now, in file order
    std::vector<std::string> cols;
    ForEachLine(kLogPath, [&](const std::string &l) {
        const size_t i = index++;
        if (l[0] == '#') return true;
        if (SleepRequested()) return false;
        m.setMessage(Utils::Format("Sending word %u of %u to %s...", ++k, words, g_server.c_str()));
        DrawMenu(m);
        std::string e;
        const int r = SendWordToPc(host, port, l, e);
        if (r == 1) sent++;
        else if (r == 2) already++;
        else {
            failed++;
            if (firstError.empty()) firstError = e;
            if (failed >= 3 && sent + already == 0) return false;  // the PC isn't taking them: stop trying
        }
        if (r) {
            done.push_back(i);
            SplitTabs(l, cols);  // a card now: it stays green as a word with an Anki card
            if (cols.size() > 2 && !cols[2].empty()) cards += cols[2] + "\n";
        }
        return true;
    });
    kt::netStop();
    std::string result = Utils::Format("%d new card%s", sent, sent == 1 ? "" : "s");
    if (already) result += Utils::Format(", %d already in Anki", already);
    if (failed) result += Utils::Format(", %d failed:\n%s", failed, firstError.c_str());
    if (done.empty()) {
        Notice("Make Anki cards", result, kCardsHelp);
        return;
    }
    int c = Ask("Make Anki cards",
                result + "\n\nRemove the " + Utils::Format("%u", (unsigned)done.size()) +
                    " word(s) that are cards now from Saved words? (Their screenshots stay on the SD card.)",
                {"Remove them", "Keep them"});
    if (c != 0) return;
    if (!RewriteMined([&](size_t i, const std::string &) { return !std::binary_search(done.begin(), done.end(), i); })) {
        Notice("Make Anki cards", std::string("Could not write ") + kLogPath + ": the words are still in Saved words.",
               kCardsHelp);
        return;
    }
    if (!cards.empty()) {
        CloseKnown();  // it's searched where it is: closed while it grows
        if (!AppendLines(kKnownPath, cards))
            Notice("Make Anki cards",
                   std::string("The words are cards now, but ") + kKnownPath +
                       " couldn't be written (is the SD card full?): they aren't green in lookups until you get the list "
                       "from your PC again (Known words).",
                   kCardsHelp);
    }
    g_knownLoaded = false;
}

// ---------------------------------------------------------------------------
// Known words: the list of words with Anki cards, from tools/ocr_server.py on the PC
// ---------------------------------------------------------------------------
static const char *kKnownHelp =
    "Gets the words of your Anki cards from your PC, to show them in green. Run tools/ocr_server.py on the PC, "
    "on the same Wi-Fi, with Anki open.";

static void KnownWordsMenu() {
    LoadKnown();
    while (true) {
        std::string now = g_knownFromAnki ? Utils::Format("%u words with Anki cards.", (unsigned)g_knownFromAnki)
                                          : std::string("No list of your Anki cards' words yet.");
        now += Utils::Format("\n%u spellings marked known with Y.", (unsigned)g_marked.size());
        int c = Ask("Known words", now, {"Get them from my PC", "Forget the list", "Forget the Y marks"});
        if (c < 0) return;
        if (c == 2) {
            if (Ask("Known words", "Forget every word you marked known with Y?", {"Forget them", "Keep them"}) == 0) {
                File::Remove(kMarkedPath);
                g_knownLoaded = false;
                LoadKnown();
            }
            continue;
        }
        if (c == 1) {
            if (Ask("Known words", "Forget the words of your Anki cards? (Saved words stay green.)",
                    {"Forget them", "Keep them"}) == 0) {
                CloseKnown();
                File::Remove(kKnownPath);
                LoadKnown();
            }
            continue;
        }
        kt::MenuView m(Text());
        m.setTitle("Known words");
        m.setHelp(kKnownHelp);
        m.setMessage("Looking for your PC...");
        DrawMenu(m);
        CloseKnown();  // known.txt is replaced below
        std::string err, host;
        int port = kPcPort;
        bool ok = NetStart(err) && ResolveServer(host, port, err);
        uint64_t got = 0;
        if (ok) {
            m.setMessage("Getting the words of your Anki cards from " + g_server + "...\n\n(A big collection takes a moment.)");
            DrawMenu(m);
            kt::MemReader none("");
            KnownFileSink *sink = new (std::nothrow) KnownFileSink();  // 16 KB: not on the stack
            if (!sink) {
                ok = false;
                err = "not enough memory";
            } else {
                ok = kt::netPostToSink(host, port, "/known", {}, none, 1500, 60000, *sink, err, 64ull << 20);
                // finished only when the whole answer came (an empty list is an empty file); else just closed
                const bool written = ok ? sink->finish() : sink->abandon();
                if (sink->oldServer) err = "the PC's ocr_server.py is too old: update it (it comes with this release)";
                else if (sink->failed || (ok && !written)) err = "could not write " + std::string(kKnownTmpPath);
                if (sink->oldServer || sink->failed || !written) ok = false;
                if (ok && sink->headLen < 7) {
                    ok = false;
                    err = "the PC's ocr_server.py is too old: update it (it comes with this release)";
                }
                got = sink->written;
                delete sink;
            }
        }
        kt::netStop();
        if (ok) {  // the whole list is in known.tmp: it takes known.txt's place (the old one kept until it has)
            if (!ReplaceFile(kKnownTmpPath, kKnownPath)) {
                ok = false;
                err = "could not write " + std::string(kKnownPath);
            }
        } else if (File::Exists(kKnownTmpPath) == 1) {
            File::Remove(kKnownTmpPath);  // a part of a list is no use: the old known.txt stays
        }
        LogOcr(Utils::Format("known: from the PC %s, %lu KB written to the card", ok ? "done" : "failed",
                             (unsigned long)(got / 1024)) + (ok ? std::string() : ": " + err));
        LoadKnown();
        if (!ok) {
            Notice("Known words", "Couldn't get the list:\n" + err, kKnownHelp);
            return;
        }
        Notice("Known words",
               Utils::Format("%u words with Anki cards. They show in green in lookups.", (unsigned)g_knownFromAnki) +
                   (g_known.spillDropped() ? "\n\n(Part of the list wasn't in order and is left out: get it from your PC again.)" : ""),
               kKnownHelp);
        return;
    }
}

// ---------------------------------------------------------------------------
// Saved words: the list, each word's entry above it, Y deletes
// ---------------------------------------------------------------------------
// The newest saved words, up to this much text: the menu holds them (definition and sentence) in memory.
static const size_t kSavedMenuBytes = 64 * 1024;

static void SavedWords() {
    kt::MenuView m(Text());
    m.setTitle("Saved words");
    m.setButtons({"\uE003 Delete", "\uE001 Back"});
    int armed = -1;  // the item a first Y asked about
    std::deque<size_t> at;  // each item's line in mined.tsv
    bool none = true;
    auto load = [&]() {  // the list, at the start and after a word is deleted
        m.setItems({});  // the last list's memory back before the next is made
        at.clear();
        std::deque<kt::MenuItem> items;
        size_t bytes = 0, index = 0, older = 0;
        std::vector<std::string> cols;
        ForEachLine(kLogPath, [&](const std::string &l) {
            const size_t i = index++;
            if (l[0] == '#') return true;
            SplitTabs(l, cols);
            cols.resize(10);
            kt::MenuItem it;
            it.label = cols[2] + (cols[3].empty() || cols[3] == cols[2] ? "" : "【" + cols[3] + "】");
            it.value = cols[0].size() >= 10 ? cols[0].substr(5, 5) : cols[0];  // "10-24"
            std::string def = cols[4];
            for (size_t p; (p = def.find("<br>")) != std::string::npos;) def.replace(p, 4, "\n");
            for (size_t p; (p = def.find("<b>")) != std::string::npos;) def.erase(p, 3);
            for (size_t p; (p = def.find("</b>")) != std::string::npos;) def.erase(p, 4);
            it.help = it.label + "\n" + def + (cols[9].empty() ? "" : "\n\n「" + cols[9] + "」");
            bytes += it.label.size() + it.value.size() + it.help.size();
            items.push_front(std::move(it));  // newest first
            at.push_front(i);
            while (bytes > kSavedMenuBytes && items.size() > 1) {
                bytes -= items.back().label.size() + items.back().value.size() + items.back().help.size();
                items.pop_back();
                at.pop_back();
                older++;
            }
            return true;
        });
        none = items.empty();
        m.setItems(std::vector<kt::MenuItem>(std::make_move_iterator(items.begin()), std::make_move_iterator(items.end())));
        items.clear();
        if (none) {
            m.setMessage("No saved words yet.\n\nIn a lookup, A saves the selected word.");
            m.setButtons({"\uE001 Back"});
        } else if (older) {
            m.setHelp(Utils::Format("%u older word(s) not listed here: they are still saved (Make Anki cards sends "
                                    "them all).", (unsigned)older));
        }
    };
    load();
    while (true) {
        MenuEvent ev = MenuInput(m);
        const bool back = (ev.key & Key::B) || (ev.type == MenuEvent::kButton && (none || ev.index == 1));
        if (back) return;
        const bool del = (ev.key & Key::Y) || (ev.type == MenuEvent::kButton && ev.index == 0);
        if (!del || none) {
            armed = -1;
            m.setStatus("", kInk);
            continue;
        }
        const int sel = m.selected();
        const size_t line = at[sel];
        if (armed != (int)line) {  // the first press asks
            armed = (int)line;
            m.setStatus("Press \uE003 again to delete " + m.items()[sel].label, kWarn);
            continue;
        }
        if (!RewriteMined([&](size_t i, const std::string &) { return i != line; })) {
            m.setStatus(std::string("Could not write ") + kLogPath, kWarn);
            armed = -1;
            continue;
        }
        g_knownLoaded = false;  // it may not be green any more
        armed = -1;
        load();
        m.setStatus("Deleted.", kGreyInk);
    }
}

// ---------------------------------------------------------------------------
// Hotkeys: hold the buttons, let go
// ---------------------------------------------------------------------------
static void RecordHotkey(int which) {  // a ReadMode, or kMenuKey
    const bool menu = which == kMenuKey;
    kt::MenuView m(Text());
    m.setTitle(kHotkeyNames[which]);
    m.setHelp(std::string("Hold the button or buttons you want (one works too), then let go.\n\n"
              "Pick buttons your game doesn't need at that moment: the game sees them as well.\n\n") +
              (menu ? "Tap \"Use Select\" to go back to Select, \"Cancel\" to keep it as it is."
                    : "Tap \"Turn off\" for no hotkey, \"Cancel\" to keep it as it is."));
    m.setButtons({menu ? "Use Select" : "Turn off", "Cancel"});
    const std::string now = "Now: " + kt::keyComboName(g_combo[which]);
    auto keep = [&](u32 combo) {
        g_combo[which] = combo;
        for (int o = 0; combo && o < kModes; o++)  // two can't share one hotkey
            if (o != which && g_combo[o] == combo) g_combo[o] = 0;
        g_settingsChanged = true;
    };
    m.setMessage("Hold the buttons...\n\n" + now);
    DrawMenu(m);
    u32 held = 0;
    bool released = false;  // wait for the A that chose this to be let go
    bool touchWas = true;
    while (true) {
        if (SleepRequested()) return;
        Controller::Update();
        const u32 down = Controller::GetKeysDown() & kt::keys::Usable;
        bool touch = Touch::IsDown();
        if (touch && !touchWas) {
            UIntVector p = Touch::GetPosition();
            int button = -1;
            m.tap((int)p.x, (int)p.y, button);
            if (button == 1) return;
            if (button == 0) {
                keep(menu ? (u32)Key::Select : 0);
                return;
            }
        }
        touchWas = touch;
        if (!released) {
            released = down == 0;
        } else if (down) {
            if ((held | down) != held) {
                held |= down;
                m.setMessage(kt::keyComboName(held) + "\n\n(let go to keep it)");
                DrawMenu(m);
            }
        } else if (held) {  // all let go: that's the hotkey
            if (!menu && held == g_combo[kMenuKey]) {  // the menu's stays: it is what everything is set with
                m.setMessage(kt::keyComboName(held) + " opens this menu. Pick other buttons, or change \"" +
                             kHotkeyNames[kMenuKey] + "\" first.\n\n" + now);
                m.setStatus("", kInk);
                DrawMenu(m);
                held = 0;
                continue;
            }
            keep(held);
            return;
        }
        Sleep(Milliseconds(16));
    }
}

// ---------------------------------------------------------------------------
// The PC's address
// ---------------------------------------------------------------------------
static void ChoosePc() {
    std::string help = "Your PC runs tools/ocr_server.py (same Wi-Fi). Its address is found automatically "
                       "the first time; set it here if that doesn't work (ocr_server.py shows it).";
    while (true) {
        int c = Ask("PC", help + "\n\nNow: " + (g_server.empty() ? std::string("found automatically") : g_server),
                    {"Find my PC now", "Type its address", "Forget the address"});
        if (c < 0) return;
        std::string err;
        if (c == 0) {
            kt::MenuView m(Text());
            m.setTitle("PC");
            m.setMessage("Looking for your PC...");
            DrawMenu(m);
            std::string host;
            int port = kPcPort;
            bool ok = NetStart(err) && kt::netDiscover(kPcPort, 2000, host, port, err);
            kt::netStop();
            if (ok) {
                g_server = host + Utils::Format(":%d", port);
                SaveSettings();
                Notice("PC", "Found your PC at " + g_server);
            } else {
                Notice("PC", "Couldn't find it:\n" + err + "\n\nCheck ocr_server.py is running, or type its address.");
            }
        } else if (c == 1) {
            Keyboard in("The address ocr_server.py shows, e.g. 192.168.1.20:7331");
            std::string addr = g_server;
            if (in.Open(addr, addr) >= 0) {
                std::string host;
                int port;
                if (!kt::parseHostPort(addr, host, port)) {
                    Notice("PC", "That doesn't look like an address (example: 192.168.1.20:7331).");
                } else {
                    g_server = host + Utils::Format(":%d", port);
                    SaveSettings();
                    bool ok = NetStart(err) && kt::netPing(host, port, 2000, err);
                    kt::netStop();
                    Notice("PC", ok ? "Connected to " + g_server : "Saved " + g_server + ", but it didn't answer:\n" + err);
                }
            }
        } else {
            g_server = "";
            SaveSettings();
        }
    }
}

// ---------------------------------------------------------------------------
// How to use
// ---------------------------------------------------------------------------
static void HowToUse() {
    struct Page { const char *title, *text; };
    static const Page kPages[] = {
        {"Reading a screen",
         "Press a hotkey to pause the game and read the screen. No PC or internet needed.\n\n"
         "Set the hotkeys in this menu. The top screen's starts as ZL + ZR."},
        {"Looking words up",
         "Tap a word, or move with the Circle Pad. Its entry shows on the other screen.\n\n"
         "Up / down: scroll the entry.\n"
         "Left / right (or L / R): other meanings.\n"
         "Select: next dictionary.\n"
         "X: see the game (set under Hide (X)).\n"
         "B: back to the game."},
        {"Saving words, Anki cards",
         "A: save the word, with its sentence and a screenshot. A again: undo.\n\n"
         "Make Anki cards in this menu sends your saved words to your PC."},
        {"Words you know",
         "Words you saved or have Anki cards for show in green.\n\n"
         "Y: mark a word known without saving it. Y again: undo."},
    };
    kt::MenuView m(Text());
    m.setTitle("How to use");
    std::vector<kt::MenuItem> items;
    for (const Page &p : kPages) {
        kt::MenuItem it;
        it.label = p.title;
        it.help = std::string(p.text);
        items.push_back(it);
    }
    m.setItems(items);
    m.setButtons({" Back"});
    while (true) {
        MenuEvent ev = MenuInput(m);
        if ((ev.key & Key::B) || ev.type == MenuEvent::kButton) return;
    }
}

// ---------------------------------------------------------------------------
// The menu (Select, unless another hotkey was set)
// ---------------------------------------------------------------------------
static const char *const kHideNames[] = {"See-through", "Hidden", "See-through, then hidden"};

static void Settings() {
    kt::MenuView m(Text());
    m.setTitle("Kotoba3DS");
    m.setButtons({" Choose", " Close"});
    enum Row { kKeyTop, kKeyBottom, kKeyBoth, kKeyMenu, kTextWhere, kHide, kGreen, kSpelling, kArea, kLast, kSaved, kCards,
               kKnown, kPc, kHelp, kRows };
    FinishScreenshot();  // "Make Anki cards" may send it
    LoadAreas();
    // the paused game, as it is, for the reading-area editor (before anything is drawn on it)
    ReservePictures();
    TakePicture(0, 2);
    TakePicture(1, 2);
    struct DropAtEnd { ~DropAtEnd() { DropPictures(); } } dropAtEnd;
    while (true) {
        LoadKnown();
        const int saved = g_savedCount;
        std::vector<kt::MenuItem> items(kRows);
        static const char *const kKeyHelp[kHotkeys] = {
            "The button(s) that pause the game and read the top screen.",
            "The button(s) that pause the game and read the touchscreen.",
            "The button(s) that pause the game and read both screens: the top screen's text first.",
            "The button(s) that open this menu while you play.",
        };
        for (int k = 0; k < kHotkeys; k++) {  // the first rows, in the same order
            items[k].label = kHotkeyNames[k];
            items[k].value = kt::keyComboName(g_combo[k]);
            items[k].help = kKeyHelp[k];
        }
        items[kTextWhere].label = "Touchscreen text shows on";
        items[kTextWhere].value = g_textOnTop ? "the top screen" : "the touchscreen";
        items[kTextWhere].help = "Where text read from the touchscreen appears.";
        items[kHide].label = "Hide (X)";
        items[kHide].value = kHideNames[g_hideMode];
        items[kHide].help = "What X does in a lookup.";
        items[kGreen].label = "Known words in green";
        items[kGreen].value = g_showKnown ? "on" : "off";
        items[kGreen].help = "Shows words you already know in green.";
        items[kSpelling].label = "Saved words are written";
        items[kSpelling].value = g_kanjiForm ? "in kanji" : "as in the game";
        items[kSpelling].help =
            "How words are written when exported as Anki cards. When in kanji is turned on, words that appear in "
            "Hiragana/Katakana will have their flashcards display their kanji form, even if that Kanji form is rare.";
        items[kArea].label = "Reading area";
        items[kArea].value = AreaSummary();
        items[kArea].help = "Reads only one part of the screen. Set for each game.";
        items[kLast].label = "Last lookup";
        items[kLast].dim = g_lastBlocks.empty();
        items[kLast].help = "Opens the text of your last lookup again.";
        items[kSaved].label = "Saved words";
        items[kSaved].value = Utils::Format("%d", saved);
        items[kSaved].help = "Your saved words, newest first. Y deletes one.";
        items[kCards].label = "Make Anki cards";
        items[kCards].dim = saved == 0;
        items[kCards].help = kCardsHelp;
        items[kKnown].label = "Known words";
        items[kKnown].value = Utils::Format("%u", (unsigned)g_knownFromAnki);
        items[kKnown].help = kKnownHelp;
        items[kPc].label = "PC";
        items[kPc].value = g_server.empty() ? "find automatically" : g_server;
        items[kPc].help = "Your PC's address, for Anki cards and known words. Found automatically unless you set one.";
        items[kHelp].label = "How to use";
        items[kHelp].help = "How the plugin works.";
        m.setItems(items);
        MenuEvent ev = MenuInput(m);
        if ((ev.key & Key::B) || (ev.type == MenuEvent::kButton && ev.index == 1)) return;
        int row = ev.type == MenuEvent::kChoose ? ev.index : (ev.type == MenuEvent::kButton ? m.selected() : -1);
        const int dir = (ev.key & (Key::DPadLeft | Key::CPadLeft)) ? -1 : (ev.key & (Key::DPadRight | Key::CPadRight)) ? 1 : 0;
        if (dir) row = m.selected();
        if (row < 0) continue;
        if (row <= kKeyMenu) {
            if (!dir) RecordHotkey(row);
        } else if (row == kTextWhere) {
            g_textOnTop = !g_textOnTop;
            g_settingsChanged = true;
        } else if (row == kHide) {
            g_hideMode = (g_hideMode + (dir < 0 ? 2 : 1)) % 3;
            g_settingsChanged = true;
        } else if (row == kGreen) {
            g_showKnown = !g_showKnown;
            g_settingsChanged = true;
        } else if (row == kSpelling) {
            g_kanjiForm = !g_kanjiForm;
            g_settingsChanged = true;
        } else if (dir) {
            continue;
        } else if (row == kArea) {
            EditReadArea();
        } else if (row == kLast) {
            if (g_lastBlocks.empty()) continue;
            if (!OpenDict()) {
                Notice("Kotoba3DS", g_dictError);
                continue;
            }
            g_readTop = g_readBottom = false;  // nothing of the game to show under it
            std::vector<std::string> blocks = g_lastBlocks;
            OpenLookup(blocks, g_lastTextOnTop);
            FlushLog();
        } else if (row == kSaved) {
            SavedWords();
        } else if (row == kCards) {
            MakeCards();
        } else if (row == kKnown) {
            KnownWordsMenu();
        } else if (row == kPc) {
            ChoosePc();
        } else if (row == kHelp) {
            HowToUse();
        }
    }
}

// ---------------------------------------------------------------------------
// Every frame while the game plays: the hotkeys (a read, or the menu)
// ---------------------------------------------------------------------------
static u32 g_heldBefore = ~0u;  // the buttons held at the last look; at the start none count as just pressed
static kt::HotkeyDispatcher *g_hotkeysPtr = nullptr;
#define g_hotkeys Leaky(g_hotkeysPtr)

static bool OnMenuOpening() { return false; }  // CTRPF's own menu never opens: the plugin's has its own hotkey

// ---------------------------------------------------------------------------
// Extended-memory games on an Old 3DS: the plugin's swap version (core/swap_version.hpp says why)
//
// The normal version copies itself, with two flags changed, into the game's folder, and the console restarts: Luma
// takes the copy from then on. The copy keeps itself up to date with default.3gx (an update is used from the next
// start). A game with another plugin in its folder never gets here: Luma loads that one instead of ours.
// Installed for that one game only (the README's other way: the file in the game's folder), that file itself is changed
// instead: Luma loads one .3gx from the folder, whichever comes first, whatever its name. So Luma is asked which.
// ---------------------------------------------------------------------------
static const char *kNormalPlugin = "/luma/plugins/default.3gx";

static bool PluginMemoryIsPrivate() {
    MemInfo mem;
    PageInfo page;
    return R_FAILED(svcQueryMemory(&mem, &page, 0x07000000)) || mem.state == MEMSTATE_PRIVATE;  // where Luma maps it
}

extern "C" int g_loaderTries;                         // framework_fixes.cpp
extern "C" Result PLGLDR__GetPluginPath(char *path);  // in CTRPF; asks Luma, which writes at most 255 bytes

static std::string LoadedPlugin() {  // the plugin file Luma loaded; empty when it doesn't say
    char path[256] = {0};
    if (g_loaderTries <= 0 || R_FAILED(PLGLDR__GetPluginPath(path))) return "";
    path[sizeof(path) - 1] = '\0';
    return path;
}

// Calls fn(chunk, bytes) over what the swap version of the plugin file `normal` holds, in order. False when that
// isn't Kotoba3DS's normal version or can't be read, or when fn returned false.
template <typename Fn>
static bool ForEachSwapChunk(const std::string &normal, Fn fn) {
    constexpr u32 kChunk = 32 * 1024;
    File f;
    if (File::Open(f, normal, File::READ) != File::SUCCESS) return false;
    u8 *buf = (u8 *)malloc(kChunk);
    const u64 size = f.GetSize();
    bool ok = buf && size > 0 && size <= 5 * 1024 * 1024;  // no bigger than the plugin's own memory
    for (u64 at = 0; ok && at < size;) {
        const u32 n = (u32)std::min<u64>(kChunk, size - at);
        ok = f.Read(buf, n) == File::SUCCESS && (at > 0 || kt::swapver::makeSwapVersion(buf, n)) && fn(buf, n);
        at += n;
    }
    free(buf);
    f.Close();
    return ok;
}

static bool IsSwapVersion(const std::string &path, const std::string &normal) {  // whole, and of the same build
    File copy;
    if (File::Open(copy, path, File::READ) != File::SUCCESS) return false;
    u8 *buf = (u8 *)malloc(32 * 1024);
    u64 total = 0;
    const bool same = buf && ForEachSwapChunk(normal, [&](const u8 *chunk, u32 n) {
        total += n;
        return total <= copy.GetSize() && copy.Read(buf, n) == File::SUCCESS && memcmp(buf, chunk, n) == 0;
    }) && total == copy.GetSize();
    free(buf);
    copy.Close();
    return same;
}

static bool WriteSwapVersion(const std::string &path, const std::string &normal) {
    const std::string part = path + ".part";  // not .3gx: Luma never loads it
    File f;
    bool made = false;  // at the first chunk: nothing is written when `normal` isn't there or isn't ours
    const bool written = ForEachSwapChunk(normal, [&](const u8 *chunk, u32 n) {
        if (!made)
            made = File::Open(f, part, File::WRITE | File::CREATE | File::TRUNCATE | File::SYNC) == File::SUCCESS;
        return made && f.Write(chunk, n) == File::SUCCESS;
    });
    if (!made) return false;
    f.Close();
    if (!written || !IsSwapVersion(part, normal)) {  // read back: Luma runs whatever is in it
        File::Remove(part);
        return false;
    }
    return ReplaceFile(part, path);
}

// Turns a normal plugin file into the swap version where it is: only the four bytes of its flags are written. For a
// one-game install, whose file may be the only plugin on the card: putting a copy in its place (ReplaceFile) has a
// moment with no .3gx there, and after a power cut in it nothing of ours would run any more to put it back.
static bool FlagSwapVersion(const std::string &path) {
    constexpr u32 kChunk = 32 * 1024, at = kt::swapver::kFlagsAt;
    File f;
    if (File::Open(f, path, File::READ | File::WRITE | File::SYNC) != File::SUCCESS) return false;
    u8 *buf = (u8 *)malloc(kChunk);
    const u32 n = (u32)std::min<u64>(kChunk, f.GetSize());
    u8 back[4] = {0};
    const bool ok = buf && n && f.Read(buf, n) == File::SUCCESS && kt::swapver::makeSwapVersion(buf, n) &&
                    f.Seek(at, File::SET) == File::SUCCESS && f.Write(buf + at, 4) == File::SUCCESS &&
                    f.Seek(at, File::SET) == File::SUCCESS && f.Read(back, 4) == File::SUCCESS &&
                    memcmp(back, buf + at, 4) == 0;
    free(buf);
    f.Close();
    return ok;
}

enum class SwapNews { kNone, kSetUp, kFailed };
static SwapNews g_swapNews = SwapNews::kNone;  // to tell the player once the game is on screen

static void SetUpSwapVersion() {
    using kt::swapver::Action;
    const Action action = kt::swapver::whatToDo(System::IsNew3DS(), *(vu32 *)0x1FF80040, PluginMemoryIsPrivate());
    if (action == Action::kNothing) return;
    const std::string dir = "/luma/plugins/" + TitleIdHex(), normal = kNormalPlugin;
    std::string path = LoadedPlugin();
    if (path.empty() && File::Exists(dir + "/Kotoba3DS.3gx") == 1) path = dir + "/Kotoba3DS.3gx";  // the README's name
    const bool own = path.compare(0, dir.size() + 1, dir + "/") == 0;  // this game's: the copy, or a one-game install
    if (!own) path = dir + "/Kotoba3DS-swap.3gx";
    const u64 t0 = osGetTime();
    auto log = [&](const char *did) {
        LogOcr(Utils::Format("swap version: %s (%lu ms): ", did, (unsigned long)(osGetTime() - t0)) + path);
    };
    if (own && action == Action::kSetUp) {  // turned into the swap version where it is
        const bool ok = FlagSwapVersion(path);
        g_swapNews = ok ? SwapNews::kSetUp : SwapNews::kFailed;
        log(ok ? "this game's own plugin file changed, the console has to restart"
               : "this game's own plugin file couldn't be changed");
        return;
    }
    const bool there = File::Exists(path) == 1, good = there && IsSwapVersion(path, normal);
    const char *did = "up to date";
    if (action == Action::kRefresh) {
        if (!there) return;  // loaded some other way: nothing of ours to keep up
        // no default.3gx (a one-game install) or not ours: the file stays as it is
        if (!good)
            did = WriteSwapVersion(path, normal) ? "updated, used from the next start"
                                                 : "not updated (no default.3gx of ours to copy, or the copy failed)";
    } else if (good) {  // the copy is there and Luma took default.3gx all the same: a restart wouldn't help
        did = "there, but Luma didn't load it";
        g_swapNews = SwapNews::kFailed;
    } else {
        Directory::Create(dir);
        const bool ok = WriteSwapVersion(path, normal);
        did = ok ? "made, the console has to restart" : "couldn't be made";
        g_swapNews = ok ? SwapNews::kSetUp : SwapNews::kFailed;
    }
    log(did);
}

static void TellSwapNews() {
    Process::Pause();
    kt::MenuView m(Text());
    m.setTitle("Kotoba3DS");
    const bool restart = g_swapNews == SwapNews::kSetUp;
    if (restart) {
        m.setMessage("Kotoba3DS has set itself up for this game, so that the HOME Menu can open while you play.\n\n"
                     "The console has to restart now. This happens only once for this game.");
        m.setButtons({" Restart"});
    } else {
        m.setMessage("This game uses extra memory, and Kotoba3DS couldn't set itself up for it (is the SD card full?).\n\n"
                     "Don't press HOME in this game: the console would stop with an error. Save, then hold the POWER "
                     "button to turn it off.");
        m.setButtons({" Close"});
    }
    MenuEvent ev;
    do ev = MenuInput(m, Key::A);
    while (ev.type != MenuEvent::kButton && !(ev.key & (Key::A | Key::B)));
    const bool lid = SleepRequested();  // the lid closed it, not the player: shown again when it opens
    if (!lid) g_swapNews = SwapNews::kNone;
    if (restart && !lid) {
        LogOcr("swap version: restarting the console");
        Sleep(Milliseconds(300));  // the log line reaches the card
        svcKernelSetState(7);      // restart, as Luma itself does it
        Sleep(Seconds(3));
        LogOcr("swap version: still running after the restart");
        Notice("Kotoba3DS", "The console didn't restart. Hold the POWER button to turn it off, then turn it on again.\n\n"
                            "Don't press HOME before that: the console would stop with an error.");
    }
    WaitForRelease();
    ResumeGame();
}

#ifdef KT_ALPHA_DIAG
static void DiagModules();
#endif

static void Watcher(void) {
    // Not Controller::GetKeysPressed(): on the frame Select is pressed, CTRPF looks for its own menu key once more,
    // and nothing counts as just pressed any more.
    const u32 held = Controller::GetKeysDown(true), pressed = held & ~g_heldBefore;
    g_heldBefore = held;
    if (SleepRequested()) return;  // the console is going to sleep: not now
#ifdef KT_ALPHA_DIAG
    DiagModules();
#endif
    StartScreenshotThread(true);  // one put off by a lid close
    if (g_swapNews != SwapNews::kNone) {
        TellSwapNews();
        g_heldBefore = Controller::GetKeysDown(true);
        return;
    }
    const u32 rosalina = SystemImpl::RosalinaHotkey;
    if (rosalina && (held & rosalina) == rosalina) {  // L + Down + Select is Luma's, not our Select
        g_hotkeys.reset();
        return;
    }
    static_assert(kHotkeys <= kt::HotkeyDispatcher::kMax, "a hotkey too many");
    for (int k = 0; k < kHotkeys; k++) g_hotkeys.set(k, g_combo[k]);
    const int which = g_hotkeys.update(held, pressed, osGetTime());
    if (which < 0) return;
    if (which == kMenuKey) {
        Process::Pause();
        Settings();
        WaitForRelease();
        ResumeGame();
    } else {
        ReadAndLookUp(which);
    }
    g_hotkeys.reset();
    g_heldBefore = Controller::GetKeysDown(true);  // what is still held now wasn't pressed for us
}

// ---------------------------------------------------------------------------
// Start of the game
// ---------------------------------------------------------------------------
// Runs before the game's first instruction: records the game's memory budget as the game will
// see it (Nintendo's SDK sizes the game's heap from these), for games that crash at start.
static void LogBootMemory() {
    s64 appRegion = 0, appUsed = 0, sysUsed = 0, baseUsed = 0;
    svcGetSystemInfo(&appRegion, 0x10000, 0x80);  // Luma: the APPLICATION region's size
    svcGetSystemInfo(&appUsed, 0, 1);
    svcGetSystemInfo(&sysUsed, 0, 2);
    svcGetSystemInfo(&baseUsed, 0, 3);
    u32 appMemAlloc = *(vu32 *)0x1FF80040;  // what the game is told it may use
    s64 commitMax = -1, commitNow = -1;
    Handle rl = 0;
    if (R_SUCCEEDED(svcGetResourceLimit(&rl, CUR_PROCESS_HANDLE))) {
        ResourceLimitType t = RESLIMIT_COMMIT;
        svcGetResourceLimitLimitValues(&commitMax, rl, &t, 1);
        svcGetResourceLimitCurrentValues(&commitNow, rl, &t, 1);
        svcCloseHandle(rl);
    }
    LogOcr(Utils::Format("boot: game %s, APPMEMALLOC %lu KB, commit limit %ld KB, committed %ld KB, app region %ld KB "
                         "(used %ld KB), system used %ld KB, base used %ld KB, plugin heap %lu KB",
                         TitleIdHex().c_str(), (unsigned long)(appMemAlloc / 1024), (long)(commitMax / 1024),
                         (long)(commitNow / 1024), (long)(appRegion / 1024), (long)(appUsed / 1024),
                         (long)(sysUsed / 1024), (long)(baseUsed / 1024), (unsigned long)(__ctru_heap_size / 1024)));
    if (!PluginMemoryIsPrivate()) LogOcr("boot: the plugin's memory is shared: Luma can swap it, no networking");
}

// ---------------------------------------------------------------------------
// Giving the game back the memory the plugin takes
//
// Luma maps the plugin's memory (5 MiB) into the game and it counts against the game's 64 MB budget
// (its "commit" limit): on a New 3DS, where the block is from the game's region, and on an Old 3DS
// too, where it is from the system's (log of 2026-12-16: 8436 KB committed, 3316 KB used in the region). A game that asks for fixed amounts (逆転裁判123: a
// 512 KB heap and 56.5 MB of device memory) goes over that limit; one that sizes its heap from
// what's left (大逆転裁判2: min(APPMEMALLOC, 64 MB) - memory in use - device memory) comes out
// 5 MiB short. Either way the game fails an allocation at start. The console has the memory (a New
// 3DS's app region is 124 MB; an Old 3DS's is whole, the block isn't in it), so before the game's first instruction:
//   1. the game's commit limit is raised by the plugin's share (fixed amounts now fit), and
//   2. every system call the game could use to ask how much memory it uses, or what its limit is,
//      is patched to leave the plugin's share out of the answer (mem_hooks.s, core/mem_share.cpp).
// The game then sees a normal 64 MB console whichever way its start-up code was written. Step 2
// only follows step 1, and either all the calls found are patched or none: the game must never be
// told it has memory it can't get. Only answers measured at boot to include the share are changed.
// ---------------------------------------------------------------------------
static s64 g_commitLimitBefore = -1;  // to put back when the game exits

static kt::memshare::Plan g_memPlan;
static kt::memshare::Counts g_memCounts;

// The patched calls, kept to take the patches out while the plugin's memory is away: on an Old 3DS
// Luma writes it to the SD card and unmaps it while the HOME Menu is open, and the stand-ins are in it.
constexpr int kMaxMemSites = 16;
struct MemSite { u32 at, original[2], patch[2]; };
static MemSite g_memSites[kMaxMemSites];
static int g_memSiteCount = 0;  // 0: nothing patched

// Puts the patches (or the game's own code) at every site, all or none: -1, or the site that failed.
static int WriteMemSites(bool patched) {
    int failed = -1;
    for (int s = 0; s < g_memSiteCount && failed < 0; s++) {
        MemSite &m = g_memSites[s];
        if (Process::Patch(m.at, patched ? m.patch : m.original, 8)) continue;
        failed = s;
        for (int k = 0; k < s; k++) Process::Patch(g_memSites[k].at, patched ? g_memSites[k].original : g_memSites[k].patch, 8);
    }
    svcInvalidateEntireInstructionCache();
    return failed;
}

extern "C" {
void KotobaHookGetSystemInfo(void);
void KotobaHookGetProcessInfo(void);
void KotobaHookLimitValues(void);
void KotobaHookCurrentValues(void);

// called by the stand-ins in mem_hooks.s, on the game's threads, right after the real call
void KotobaMemHookAdjust(u32 svc, u32 *regs) {
    if (svc == kt::memshare::kLimitValues || svc == kt::memshare::kCurrentValues)
        kt::memshare::adjustLimits(g_memPlan, g_memCounts, svc, (s32)regs[0], (s64 *)(uintptr_t)regs[4],
                                   (const u32 *)(uintptr_t)regs[6], (s32)regs[7]);
    else
        kt::memshare::adjustRegisters(g_memPlan, g_memCounts, svc, regs);
}
}

// svcGetProcessInfo's type is a u32 in some libctru versions and an enum in others
template <typename T>
static Result AskProcessInfo(Result (*fn)(s64 *, Handle, T), s64 *out, u32 type) {
    return fn(out, CUR_PROCESS_HANDLE, (T)type);
}

// Step 2: patch the memory questions. Returns what happened, for the log.
static std::string HookMemoryQuestions(u32 plugin, s64 committed) {
    using namespace kt::memshare;
    // which answers include the plugin's share, asked now with the plugin's own (unpatched) calls
    Plan plan;
    plan.plugin = plugin;
    plan.limits = true;  // committed includes it (checked by the caller) and the limit was raised by it
    for (int type = 0; type < kProcessInfoTypes; type++) {
        s64 v = -1;
        if (R_SUCCEEDED(AskProcessInfo(svcGetProcessInfo, &v, (u32)type)))
            plan.processInfo[type] = countsPlugin(v, committed, plugin);
    }
    s64 appUsed = -1;
    if (R_SUCCEEDED(svcGetSystemInfo(&appUsed, 0, 1))) plan.appUsed = countsPlugin(appUsed, committed, plugin);

    // find the calls in the game's code
    struct Kind { u32 svc; void (*standIn)(void); const char *name; };
    static const Kind kinds[] = {
        {kGetSystemInfo, KotobaHookGetSystemInfo, "system info"},
        {kGetProcessInfo, KotobaHookGetProcessInfo, "process info"},
        {kLimitValues, KotobaHookLimitValues, "limit"},
        {kCurrentValues, KotobaHookCurrentValues, "in use"},
    };
    u32 siteAt[kMaxMemSites];
    void (*siteFn[kMaxMemSites])(void);
    int sites = 0, perKind[4] = {0, 0, 0, 0};
    const u32 *text = (const u32 *)0x00100000;
    const u32 words = Process::GetTextSize() / 4;
    for (u32 i = 0; i < words; i++) {  // one pass for all four (svc #n: 0xEF0000nn)
        const u32 word = text[i];
        if ((word & 0xFFFFFFC0) != 0xEF000000) continue;  // svc 0x00..0x3F
        int k = 0;
        while (k < 4 && kinds[k].svc != (word & 0xFF)) k++;
        if (k == 4) continue;
        // a call left as it is would give the game a second, different answer
        if (!isPatchableCall(text, words, i, kinds[k].svc))
            return Utils::Format("not patched: a %s call can't be patched", kinds[k].name);
        if (sites == kMaxMemSites) return "not patched: more calls than expected";
        siteAt[sites] = 0x00100000 + i * 4;
        siteFn[sites] = kinds[k].standIn;
        sites++;
        perKind[k]++;
    }
    std::string found;
    for (int k = 0; k < 4; k++) found += Utils::Format("%s%s %d", k ? ", " : "", kinds[k].name, perKind[k]);
    if (sites == 0) return "the game asks none of these";
    // The patch replaces the svc and the instruction after it. If any direct branch in the code lands on that second
    // instruction, it would land in the middle of the patch: then nothing is patched (all calls or none, as above).
    for (u32 i = 0; i < words; i++) {
        const u32 word = text[i];
        if ((word & 0x0E000000) != 0x0A000000 || (word >> 28) == 0xF) continue;  // b / bl (blx imm goes to Thumb)
        const s32 off = (s32)(word << 8) >> 6;                                   // imm24, sign-extended, x4
        const u32 target = 0x00100000 + i * 4 + 8 + (u32)off;
        for (int s = 0; s < sites; s++)
            if (target == siteAt[s] + 4)
                return Utils::Format("not patched: a branch at %08lX lands inside the call at %08lX",
                                     (unsigned long)(0x00100000 + i * 4), (unsigned long)siteAt[s]);
    }

    // the trampolines, in plugin memory the game can run (never freed: the game uses them until it exits)
    const u32 bytes = (sites * kTrampolineWords * 4 + 0xFFF) & ~0xFFFu;
    u32 *tramp = (u32 *)memalign(0x1000, bytes);
    if (!tramp) return "not patched: no memory for the trampolines";
    if (!Process::ProtectMemory((u32)tramp, bytes)) return "not patched: trampolines can't be made runnable";
    for (int s = 0; s < sites; s++) {
        u32 *t = tramp + s * kTrampolineWords;
        buildTrampoline(t, (u32)t, (u32)siteFn[s], *(const u32 *)(siteAt[s] + 4), siteAt[s] + 8);
    }
    svcFlushProcessDataCache(Process::GetHandle(), (u32)tramp, bytes);

    // all or nothing: patch every site; if one fails, put back the ones done
    g_memPlan = plan;
    for (int s = 0; s < sites; s++) {
        MemSite &m = g_memSites[s];
        m.at = siteAt[s];
        m.original[0] = *(const u32 *)siteAt[s];
        m.original[1] = *(const u32 *)(siteAt[s] + 4);
        buildSitePatch(m.patch, (u32)(tramp + s * kTrampolineWords));
    }
    g_memSiteCount = sites;
    const int failed = WriteMemSites(true);
    if (failed >= 0) {
        g_memSiteCount = 0;
        g_memPlan = Plan();
        return Utils::Format("not patched: could not write the call at %08lX", (unsigned long)siteAt[failed]);
    }
    return "patched " + found;
}

static void GiveGameItsMemory() {
    PluginHeader *h = FwkSettings::Header;
    if (!h) return;
    const u32 plugin = h->heapSize + h->exeSize;  // the block Luma mapped into the game
    const u32 appMemAlloc = *(vu32 *)0x1FF80040;
    s64 appRegion = 0, appUsed = -1;
    svcGetSystemInfo(&appRegion, 0x10000, 0x80);
    if (R_FAILED(svcGetSystemInfo(&appUsed, 0, 1))) appUsed = -1;
    Handle rl = 0;
    if (R_FAILED(svcGetResourceLimit(&rl, CUR_PROCESS_HANDLE))) return;
    ResourceLimitType t = RESLIMIT_COMMIT;
    s64 limit = -1, committed = -1;
    svcGetResourceLimitLimitValues(&limit, rl, &t, 1);
    svcGetResourceLimitCurrentValues(&committed, rl, &t, 1);
    const u32 codeSize = Process::GetTextSize() + Process::GetRoDataSize() + Process::GetRwDataSize();
    kt::memshare::Budget budget;
    budget.plugin = plugin;
    budget.appMemAlloc = appMemAlloc;
    budget.codeSize = codeSize;
    budget.limit = limit;
    budget.committed = committed;
    budget.appRegion = appRegion;
    budget.appUsed = appUsed;
    int64_t want = 0;
    const char *no = kt::memshare::whyNotRaise(budget, want);
    std::string why = no ? no : "";
    const bool outside = kt::memshare::blockOutsideAppRegion(budget);
    // Already raised by exactly this much: the last game ended on an Old 3DS without the plugin being told (and Luma resets the limit between games on a New 3DS only). Put back when this one exits.
    if (!no && outside && limit == want) g_commitLimitBefore = appMemAlloc;
    // 1. The commit limit: at least APPMEMALLOC + the plugin's share. Taking the share off both
    //    the limit and the memory in use (step 2) leaves the game's free memory exactly as it is.
    std::string raised;
    if (why.empty() && limit < want) {
        // the high word is what the kernel writes to APPMEMALLOC: keep it as it is
        s64 value = want | ((s64)appMemAlloc << 32);
        Result r = svcSetResourceLimitValues(rl, &t, &value, 1);
        if (R_FAILED(r)) why = Utils::Format("could not raise the limit (%08lX)", (unsigned long)r);
        else {
            g_commitLimitBefore = limit;
            raised = Utils::Format("commit limit %ld -> %ld KB", (long)(limit / 1024), (long)(want / 1024));
        }
    }
    svcCloseHandle(rl);
    if (!why.empty()) {
        LogOcr("boot: memory left as it is: " + why);
        return;
    }
    LogOcr(Utils::Format("boot: gave the game back %lu KB, taken from the %s's memory (%s)",
                         (unsigned long)(plugin / 1024), outside ? "system" : "game",
                         raised.empty() ? "commit limit already high enough" : raised.c_str()));
    // 2. The questions about memory: only once the limit really is at least APPMEMALLOC + the share
    LogOcr("boot: memory answers: " + HookMemoryQuestions(plugin, committed));
}

#ifdef KT_ALPHA_DIAG
// ---------------------------------------------------------------------------
// Built on the alpha branch only (build.yml), never on test or main. For the crash of Bowser's Inside Story DX at its first giant
// battle (ErrDisp 0xD8E007F7, invalid handle, at 0x0050409C). That code is in a module that is loaded and fails between two frames, so
// it can't be caught there: the game's code is copied to the SD card once (/3ds/kotoba3ds/code/), to be read on a PC.
// ---------------------------------------------------------------------------
static void CopyGameCode() {
    if (TitleIdHex() != "00040000001CA900") return;
    const std::string dir = std::string(kRootDir) + "/code", mark = dir + "/done.txt";
    if (File::Exists(mark) == 1) return;
    Directory::Create(dir);
    OSD::Notify("Kotoba3DS: copying the game's code, please wait...");
    constexpr u32 kChunk = 64 * 1024, kTable = 32 * 1024;
    u8 *buf = (u8 *)malloc(kChunk), *table = (u8 *)malloc(kTable);
    if (!buf || !table) {
        free(buf);
        free(table);
        LogOcr("diag: no memory to copy the game's code");
        return;
    }
    const u64 t0 = osGetTime();
    u64 bytes = 0;
    int copied = 0, failed = 0;
    auto copy = [&](const std::string &name, u64 size, auto get) {  // get(offset, bytes): the next piece, into buf
        File f;
        bool ok = File::Open(f, dir + "/" + name, File::WRITE | File::CREATE | File::TRUNCATE) == File::SUCCESS;
        if (ok) {
            for (u64 at = 0; ok && at < size;) {
                const u32 n = (u32)std::min<u64>(kChunk, size - at);
                ok = get(at, n) && f.Write(buf, n) == File::SUCCESS;
                at += n;
            }
            f.Close();
        }
        if (ok) copied++, bytes += size;
        else failed++;
    };
    // the program itself, from memory: code, constants, variables
    const u32 text = Process::GetTextSize(), ro = Process::GetRoDataSize(), rw = Process::GetRwDataSize();
    copy(Utils::Format("exe_%08lX_%lX_%lX_%lX.bin", 0x00100000ul, (unsigned long)text, (unsigned long)ro, (unsigned long)rw),
         (u64)text + ro + rw, [&](u64 at, u32 n) {
             for (u32 i = 0; i < n; i += 0x1000) {
                 MemInfo mem;
                 PageInfo page;
                 const u32 va = 0x00100000 + (u32)at + i, some = std::min<u32>(0x1000, n - i);
                 if (R_SUCCEEDED(svcQueryMemory(&mem, &page, va)) && (mem.perm & MEMPERM_READ)) memcpy(buf + i, (const void *)va, some);
                 else memset(buf + i, 0, some);
             }
             return true;
         });
    // the modules, from the game's files
    Handle rom = 0;
    static const u8 kWhole[12] = {0};
    const FS_Path none = {PATH_EMPTY, 1, ""}, whole = {PATH_BINARY, sizeof(kWhole), kWhole};
    const Result r = FSUSER_OpenFileDirectly(&rom, ARCHIVE_ROMFS, none, whole, FS_OPEN_READ, 0);
    int files = -1;
    if (R_SUCCEEDED(r)) {
        auto read = [&](u64 at, void *to, u32 n) {
            u32 got = 0;
            return R_SUCCEEDED(FSFILE_Read(rom, &got, at, to, n)) && got == n;
        };
        File list;  // every file's name and size: in case the modules have other names, or are packed in something
        const bool listing = File::Open(list, dir + "/files.txt", File::WRITE | File::CREATE | File::TRUNCATE) == File::SUCCESS;
        std::string lines;
        int number = 0;
        files = kt::gamecode::forEachRomfsFile(read, table, kTable, [&](const std::string &name, u64 at, u64 size) {
            lines += Utils::Format("%lu\t", (unsigned long)size) + name + "\n";
            if (listing && lines.size() > 16 * 1024) {
                list.Write(lines.data(), lines.size());
                lines.clear();
            }
            number++;
            if (kt::gamecode::holdsCode(name) && size < 16 * 1024 * 1024 && bytes < 64 * 1024 * 1024)
                copy(Utils::Format("%05d_", number) + name, size, [&](u64 from, u32 n) { return read(at + from, buf, n); });
            return true;
        });
        if (listing) {
            if (!lines.empty()) list.Write(lines.data(), lines.size());
            list.Close();
        }
        FSFILE_Close(rom);
    }
    free(buf);
    free(table);
    LogOcr(Utils::Format("diag: game code: %d files copied (%lu KB), %d failed, in %lu ms; RomFS %08lX, %d files", copied,
                         (unsigned long)(bytes / 1024), failed, (unsigned long)(osGetTime() - t0), (unsigned long)r, files));
    const bool ok = files > 0 && !failed;
    if (ok) WriteWholeFile(mark, "ok\n");
    OSD::Notify(ok ? "Kotoba3DS: done. You can close the game." : "Kotoba3DS: the copy failed (see ocr_log.txt).");
}

// Where the modules are: the executable memory after the program, a line each time it changes.
static void DiagModules() {
    static const bool ours = TitleIdHex() == "00040000001CA900";
    static u32 before = 0, lines = 0;
    if (!ours || lines >= 60) return;
    u32 sum = 0, regions = 0;
    std::string line;
    for (u32 at = 0x00100000; at < 0x04000000 && regions < 200; regions++) {
        MemInfo mem;
        PageInfo page;
        if (R_FAILED(svcQueryMemory(&mem, &page, at)) || !mem.size) break;
        if (mem.perm & MEMPERM_EXECUTE) {
            sum = sum * 31 + mem.base_addr + mem.size;
            if (line.size() < 900) line += Utils::Format(" %08lX+%lX", (unsigned long)mem.base_addr, (unsigned long)mem.size);
        }
        at = mem.base_addr + mem.size;
    }
    if (sum == before) return;
    before = sum;
    lines++;
    LogOcr("diag: code at" + line);
}
#endif

// A screenshot still to write or being written (its thread runs below the game, which may have starved it): let it
// finish at the game's priority rather than lose the picture mined.tsv names. Nothing freed here: when the game
// exits, the plugin's memory may already be going away. Luma waits 10 s for the plugin's answer.
static void WaitForScreenshotWriter() {
    StartScreenshotThread(true, false);  // put off by a lid close and not started yet (this is CTRPF's event thread)
    Handle writer = 0;  // a handle of our own: the plugin's thread may free its one meanwhile (FinishScreenshot)
    bool putOff;
    {
        ShotLock lock;
        putOff = g_shotDeferred;
        if (g_shotThread) {
            svcSetThreadPriority(threadGetHandle(g_shotThread), 0x18);
            if (R_FAILED(svcDuplicateHandle(&writer, threadGetHandle(g_shotThread)))) writer = 0;
        }
    }
    if (putOff) {
        static const char kLine[] = "screenshot not written yet: no memory for its thread\n";
        WriteLog(kLine, sizeof(kLine) - 1);
    }
    if (!writer) return;
    svcWaitSynchronization(writer, 8000000000LL);  // the first write of a session has taken up to 3.5 s
    svcCloseHandle(writer);
}

// "exit:" in the log: that the game's end reached the plugin, when, and how long the plugin held it up. No such line
// before a crash at the next game's start: Luma was never told, and the closed game is still in memory. (Nothing
// allocated here: see OnGameExit.)
static void LogExit(u64 since) {
    const u64 now = osGetTime();
    const u32 s = (u32)(now / 1000 % 86400);
    char line[96];
    const int n = snprintf(line, sizeof(line), "exit: the game closed at %02lu:%02lu:%02lu, held up %lu ms\n",
                           (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60),
                           (unsigned long)(now - since));
    if (n > 0 && n < (int)sizeof(line)) WriteLog(line, (size_t)n);
}

// "swap:" in the log, for the swap version (core/swap_version.hpp, extended-memory games on an Old 3DS): when Luma asked
// for the plugin's memory and when it was back. A HOME Menu crash with no "swap: out" line before it: Luma asked too
// late. (Like LogExit: nothing allocated, small enough for CTRPF's 4 KB stack.)
static u64 g_swapOutAt = 0;
static void LogSwap(bool out) {
    const u64 now = osGetTime();
    const u32 s = (u32)(now / 1000 % 86400);
    char line[96];
    int n = snprintf(line, sizeof(line), "swap: %s at %02lu:%02lu:%02lu", out ? "out" : "back",
                     (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    if (out) g_swapOutAt = now;
    else n += snprintf(line + n, sizeof(line) - n, ", away %lu ms", (unsigned long)(now - g_swapOutAt));
    if (n > 0 && n + 1 < (int)sizeof(line)) {
        line[n++] = '\n';
        WriteLog(line, (size_t)n);
    }
}

static void OnGameExit() {
    const u64 t0 = osGetTime();
    WaitForScreenshotWriter();
    LogExit(t0);
    if (g_commitLimitBefore < 0) return;  // put the game's limit back for whatever runs next
    Handle rl = 0;
    if (R_SUCCEEDED(svcGetResourceLimit(&rl, CUR_PROCESS_HANDLE))) {
        ResourceLimitType t = RESLIMIT_COMMIT;
        s64 value = g_commitLimitBefore | ((s64)*(vu32 *)0x1FF80040 << 32);
        svcSetResourceLimitValues(rl, &t, &value, 1);
        svcCloseHandle(rl);
    }
}

// What CTRPF's background thread reports (Process::Event; its numbers, read from the pinned build's code: 0 the
// game exits, 1-4 sleep / HOME Menu in and out, 5 before the plugin's memory is swapped out, 6 once it is back).
// 5 and 6 only come on an Old 3DS, with the swap version (core/swap_version.hpp) or a Luma that swaps the plugin out all
// the same: Kotoba3DS.plgInfo asks it not to (SwapNotNeeded). This replaces OnProcessExit(), which this CTRPF never calls.
static void OnProcessEvent(Process::Event event) {
    switch ((int)event) {
        case 0: OnGameExit(); break;
        case 5:
            // the game may be closed from the HOME Menu, and the plugin isn't told then: the picture first
            LogSwap(true);
            WaitForScreenshotWriter();
            WriteMemSites(false);
            break;
        case 6:
            WriteMemSites(true);
            LogSwap(false);
            break;
        default: break;
    }
}

void PatchProcess(FwkSettings &settings) {
    LightLock_Init(&g_shotLock);  // before the first event can come
    Process::SetProcessEventCallback(OnProcessEvent);
    RotateLog();  // before this session's first line
    LogBootMemory();
    if (g_loaderTries < 0) LogOcr("boot: no link to Luma's plugin loader: the plugin won't hear of HOME or the game's exit");
    else if (g_loaderTries > 1) LogOcr(Utils::Format("boot: linked to Luma's plugin loader at try %d", g_loaderTries));
    GiveGameItsMemory();
    settings.AllowActionReplay = false;
    settings.AllowSearchEngine = false;
}


int main(void) {
    PluginMenu *menu = new PluginMenu("Kotoba3DS", 1, 3, 1,  // the version: as in Kotoba3DS.plgInfo
                                      "In-game Japanese dictionary that reads the screen and saves words for Anki.");
    menu->SynchronizeWithFrame(true);
    menu->OnOpening = OnMenuOpening;

    Directory::Create(kRootDir);
    Directory::Create(kShotDir);
    // a file being replaced when the console lost power: its whole old copy back in place
    for (const char *path : {kLogPath, kKnownPath, kMarkedPath, kSettingsPath, kAreasPath}) RecoverFile(path);
    LoadSettings();
    LogOcr(Utils::Format("start: game %s, plugin heap %lu KB, heap free %lu KB", TitleIdHex().c_str(),
                         (unsigned long)(__ctru_heap_size / 1024), (unsigned long)(HeapFree() / 1024)));
    SetUpSwapVersion();
    {   // CTRPF's own screenshot hotkey stays off: the plugin makes its screenshots itself
        bool *enabled = nullptr;
        u32 *hotkey = nullptr;
        PluginMenu::ScreenshotSettings(&enabled, &hotkey);
        if (enabled) *enabled = false;
    }
#ifdef KT_ALPHA_DIAG
    CopyGameCode();
#endif
    *menu += Watcher;  // runs every frame while the game plays
    menu->Run();
    // Don't `delete menu` (or free anything else) here: the game is exiting and the
    // plugin heap may already be unusable. See the note at Leaky().
    return 0;
}

}  // namespace CTRPluginFramework
