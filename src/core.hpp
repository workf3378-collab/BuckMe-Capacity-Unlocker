// Leonida BuckMe Limit: the logic, free of Windows and VISE so it can be tested anywhere.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace bml {

// ---- memory access (never faults: a bad address is a failed read) -----------------------
struct Mem {
    virtual ~Mem() = default;
    virtual bool read(uint64_t at, void* out, size_t n) const = 0;
    virtual bool write(uint64_t at, const void* in, size_t n) = 0;
    template <class T> bool get(uint64_t at, T& out) const { return read(at, &out, sizeof(T)); }
};
inline bool plausible(uint64_t p) { return p >= 0x10000 && p < (1ull << 47); }

// ---- the game's cash limits, 1.0.2.1 ------------------------------------------------------
constexpr uint32_t kCash = 0x7C407083;
constexpr uint32_t kSlotPocket = 0xF8248DC6;
constexpr uint32_t kSlotBox1 = 0x006854CF, kSlotBox2 = 0x81CC2559, kSlotBox3 = 0x9E5F7B71, kSlotBox4 = 0x33AFF5CF;
constexpr int64_t kPocketVanilla = 20000, kBox1Vanilla = 15000;
constexpr int64_t kHardMax = 2000000000;       // the game's displays are signed 32-bit
constexpr int64_t kBuckMeMax = 990000000;      // VISE's own money calls stop at 999,999,999

constexpr int64_t kPocketMax = 990000000;

struct Row {
    int64_t max;
    uint32_t slot;
    uint32_t pad;
};
static_assert(sizeof(Row) == 16);
constexpr size_t kRows = 24;
constexpr std::array<Row, kRows> kVanilla{{
    {-1, 0xCE548CF5, 0},      {5000, 0x5A709045, 0},    {15000, 0x006854CF, 0},   {85000, 0x81CC2559, 0},
    {400000, 0x9E5F7B71, 0},  {1500000, 0x33AFF5CF, 0}, {100000, 0x3F3827B5, 0},  {-1, 0x8CB0EE3F, 0},
    {-1, 0x89B0CC4E, 0},      {10000, 0x5EB6DF7C, 0},   {20000, 0xF8248DC6, 0},   {30000, 0x294D4374, 0},
    {50000, 0x9DB6EA77, 0},   {450000, 0xBF05C3C8, 0},  {5000, 0x937A1270, 0},    {100000, 0xDB7E8E1C, 0},
    {5000000, 0x3CFF7C31, 0}, {1000000, 0x3AFC3978, 0}, {4000000, 0x153116CE, 0}, {45000, 0x45E7F673, 0},
    {500000, 0x8D339A67, 0},  {1500000, 0x5CCC9F66, 0}, {95000, 0x788D0627, 0},   {400000, 0xA4373F43, 0},
}};
// The rows this mod may change: BuckMe's four boxes, then the pocket. BuckMe's limit is raised
// in box 1 only (it is there from the day the account opens, and is filled and spent first).
// The others are raised only as far as a save already holds more in them: VISE's _ADD_CASH,
// which other mods use, puts money in the LAST box, whatever that box's limit is.
constexpr size_t kOurs = 5, kBox1 = 0, kPocket = 4;
constexpr std::array<size_t, kOurs> kOurRow{2, 3, 4, 5, 10};
constexpr std::array<uint32_t, kOurs> kOurSlot{kSlotBox1, kSlotBox2, kSlotBox3, kSlotBox4, kSlotPocket};
constexpr const char* kOurName[kOurs] = {"BuckMe box 1", "BuckMe box 2", "BuckMe box 3", "BuckMe box 4", "pocket"};
inline int our_index(uint32_t slot)
{
    for (size_t i = 0; i < kOurs; ++i)
        if (kOurSlot[i] == slot)
            return int(i);
    return -1;
}

// Finds an item's record in the game's item table.
constexpr uint32_t kTable = 0x58, kTableCount = 0x60, kEntrySize = 0x68, kRecord = 8;
constexpr uint32_t kList = 0x40, kListCount = 0x48; // in the record

struct ItemTable {
    uint64_t manager = 0, table = 0;
    uint16_t count = 0;
    bool operator==(const ItemTable&) const = default;
};
inline bool read_table(const Mem& m, uint64_t manager_ptr, ItemTable& t)
{
    t = {};
    return m.get(manager_ptr, t.manager) && plausible(t.manager) && m.get(t.manager + kTable, t.table) &&
           plausible(t.table) && m.get(t.manager + kTableCount, t.count) && t.count != 0;
}
// Record addresses of `items` (0 where an item isn't there). One pass over the table.
inline std::vector<uint64_t> find_records(const Mem& m, const ItemTable& t, const std::vector<uint32_t>& items)
{
    std::vector<uint64_t> out(items.size(), 0);
    constexpr size_t chunk = 512;
    std::vector<uint8_t> buf(chunk * kEntrySize);
    size_t left = items.size();
    for (size_t i = 0; i < t.count && left; i += chunk) {
        const size_t n = std::min<size_t>(chunk, t.count - i);
        if (!m.read(t.table + i * kEntrySize, buf.data(), n * kEntrySize))
            return out;
        for (size_t k = 0; k < n; ++k) {
            uint32_t h, own;
            std::memcpy(&h, &buf[k * kEntrySize], 4);
            std::memcpy(&own, &buf[k * kEntrySize + kRecord + 8], 4);
            if (!h || own != h) // the record names its item again
                continue;
            for (size_t j = 0; j < items.size(); ++j)
                if (items[j] == h && !out[j]) {
                    out[j] = t.table + (i + k) * kEntrySize + kRecord;
                    --left;
                }
        }
    }
    return out;
}
inline bool read_rows(const Mem& m, uint64_t record, uint32_t item, uint64_t& list, std::vector<Row>& rows, size_t most = 256)
{
    uint32_t own = 0;
    uint16_t n = 0;
    rows.clear();
    if (!m.get(record + 8, own) || own != item || !m.get(record + kList, list) || !plausible(list) || list % 8 ||
        !m.get(record + kListCount, n) || !n || n > most)
        return false;
    rows.resize(n);
    return m.read(list, rows.data(), n * sizeof(Row));
}

// ---- cash limits --------------------------------------------------------------------------
struct Caps {
    std::array<int64_t, kOurs> v{15000, 85000, 400000, 1500000, 20000};
    int64_t box1() const { return v[kBox1]; }
    int64_t pocket() const { return v[kPocket]; }
    bool operator==(const Caps&) const = default;
};
constexpr Caps kGameCaps{};
enum class ListState { Unknown, Known };
struct ListCheck {
    ListState state = ListState::Unknown;
    std::array<bool, kOurs> foreign{}; // another mod has changed this one
    Caps now;
    bool any_foreign() const { return std::find(foreign.begin(), foreign.end(), true) != foreign.end(); }
};
// Known only when all 24 rows are the game's own, the five we may change aside. Those may
// hold the game's number or one of ours; any other number is another mod's and stays.
inline ListCheck check_list(const std::vector<Row>& rows, const std::vector<Caps>& ours)
{
    ListCheck c;
    if (rows.size() != kRows)
        return c;
    for (size_t i = 0; i < kRows; ++i) {
        const int mine = our_index(kVanilla[i].slot);
        if (rows[i].slot != kVanilla[i].slot || rows[i].pad != 0 || (mine < 0 && rows[i].max != kVanilla[i].max))
            return c;
        if (mine >= 0) {
            c.now.v[size_t(mine)] = rows[i].max;
            c.foreign[size_t(mine)] =
                rows[i].max != kVanilla[i].max &&
                std::none_of(ours.begin(), ours.end(), [&](const Caps& o) { return o.v[size_t(mine)] == rows[i].max; });
        }
    }
    c.state = ListState::Known;
    return c;
}

struct Config {
    bool buckme = true;
    bool buckme_auto = true; // raised only once BuckMe is in use in this story
    int64_t buckme_limit = 40000000;
    bool pocket = true;
    int64_t pocket_limit = 1000000;
    bool put_back = true;
    bool backup = true;
    int backup_keep = 5;
    bool notices = true;
    std::string saves_folder;
    std::vector<std::string> problems;
};
// `keep`: the most that is known to be held already. A limit never goes below it, so
// switching a limit off or lowering it can't make the game cut money.
// `open`: BuckMe is in use in this story; only asked with buckme = auto.
inline Caps wanted_caps(const Config& c, const Caps& keep, bool open = true)
{
    Caps w;
    if (c.buckme && (open || !c.buckme_auto))
        w.v[kBox1] = std::clamp(c.buckme_limit, kBox1Vanilla, kBuckMeMax);
    if (c.pocket)
        w.v[kPocket] = std::clamp(c.pocket_limit, kPocketVanilla, kPocketMax);
    for (size_t i = 0; i < kOurs; ++i)
        w.v[i] = std::max(w.v[i], keep.v[i]);
    return w;
}

// With buckme = auto: the story opens BuckMe in its "BuckMe" mission, and an account that was never
// used holds nothing. So it counts as open once it has held money for 5 seconds outside a mission.
struct BuckMeGate {
    bool open = false;
    int held = 0, empty = 0;
    // Once a second while playing. Returns true when it opens.
    bool look(int64_t buckme, bool mission)
    {
        empty = buckme == 0 ? empty + 1 : 0;
        if (empty >= 10)
            open = false; // a new story, or all spent; there is nothing a limit could cut
        held = buckme > 0 && !mission ? held + 1 : 0;
        if (open || held < 5)
            return false;
        return open = true;
    }
    void loading() { *this = {}; } // another story may be coming
};

// ---- money held by a save that is being loaded ----------------------------------------------
struct CashEntry {
    uint64_t item_at, slot_at, qty_at;
    uint32_t slot;
    int64_t qty;
};
inline std::vector<CashEntry> scan_save_v2(const Mem& m, uint64_t inv)
{
    struct Group {
        uint32_t count, items, slots, amounts;
    };
    static constexpr Group groups[] = {{0x020, 0x038, 0x048, 0x058},
                                       {0x088, 0x0A0, 0x0B0, 0x0C0},
                                       {0x1C0, 0x1D8, 0x1E8, 0x1F8},
                                       {0x2A8, 0x2C0, 0x2D0, 0x2E0},
                                       {0x320, 0x338, 0x348, 0x358}};
    std::vector<CashEntry> out;
    if (!plausible(inv))
        return out;
    for (const Group& g : groups) {
        uint16_t n = 0, ni = 0, ns = 0, nq = 0;
        uint64_t items = 0, slots = 0, amounts = 0;
        if (!m.get(inv + g.count, n) || !m.get(inv + g.items + 8, ni) || !m.get(inv + g.slots + 8, ns) ||
            !m.get(inv + g.amounts + 8, nq) || !m.get(inv + g.items, items) || !m.get(inv + g.slots, slots) ||
            !m.get(inv + g.amounts, amounts))
            continue;
        n = std::min({n, ni, ns, nq});
        if (!n || n > 16384 || !plausible(items) || !plausible(slots) || !plausible(amounts))
            continue;
        std::vector<uint32_t> ids(n);
        if (!m.read(items, ids.data(), size_t(n) * 4))
            continue;
        for (size_t i = 0; i < n; ++i) {
            if (ids[i] != kCash)
                continue;
            CashEntry e{items + i * 4, slots + i * 4, amounts + i * 8, 0, 0};
            if (m.get(e.slot_at, e.slot) && m.get(e.qty_at, e.qty))
                out.push_back(e);
        }
    }
    return out;
}
inline std::vector<CashEntry> scan_save_v1(const Mem& m, uint64_t inv)
{
    std::vector<CashEntry> out;
    uint64_t list = 0;
    uint16_t n = 0;
    if (!plausible(inv) || !m.get(inv + 0x10, list) || !m.get(inv + 0x18, n) || !plausible(list) || !n || n > 16384)
        return out;
    std::vector<uint64_t> items(n);
    if (!m.read(list, items.data(), size_t(n) * 8))
        return out;
    for (uint64_t p : items) {
        uint32_t id = 0;
        if (!plausible(p) || !m.get(p + 0x18, id) || id != kCash)
            continue;
        CashEntry e{p + 0x18, p + 0x1C, p + 0x20, 0, 0};
        if (m.get(e.slot_at, e.slot) && m.get(e.qty_at, e.qty))
            out.push_back(e);
    }
    return out;
}
inline bool sane(int64_t q) { return q > 0 && q <= kHardMax; }

inline void raise_keep(Caps& keep, const std::vector<CashEntry>& entries)
{
    for (const CashEntry& e : entries) {
        if (!sane(e.qty))
            continue;
        if (const int i = our_index(e.slot); i >= 0)
            keep.v[size_t(i)] = std::max(keep.v[size_t(i)], e.qty);
    }
}

// What a save held in the pocket and BuckMe, and what the game's own limits leave of it.
struct Held {
    int64_t pocket = 0, buckme = 0, pocket_cut = 0, buckme_cut = 0;
    bool operator==(const Held&) const = default;
    int64_t over() const { return pocket - pocket_cut + buckme - buckme_cut; }
};
inline Held sum_held(const std::vector<CashEntry>& entries)
{
    Held h;
    for (const CashEntry& e : entries) {
        if (!sane(e.qty))
            continue;
        const int i = our_index(e.slot);
        if (i < 0)
            continue;
        const int64_t cut = std::min(e.qty, kGameCaps.v[size_t(i)]);
        (i == int(kPocket) ? h.pocket : h.buckme) += e.qty;
        (i == int(kPocket) ? h.pocket_cut : h.buckme_cut) += cut;
    }
    return h;
}
// Amounts the game cut in the save's own record while loading it: put back there, but only
// an entry that is still the same entry and now holds exactly a limit it was cut to.
inline int64_t undo_cut(Mem& m, const std::vector<CashEntry>& before, const Caps& caps)
{
    int64_t back = 0;
    for (const CashEntry& e : before) {
        const int i = our_index(e.slot);
        if (i < 0 || !sane(e.qty))
            continue;
        const int64_t vanilla = kGameCaps.v[size_t(i)], cap = caps.v[size_t(i)];
        uint32_t id = 0, slot = 0;
        int64_t now = 0;
        if (e.qty <= vanilla || e.qty > cap || !m.get(e.item_at, id) || id != kCash || !m.get(e.slot_at, slot) ||
            slot != e.slot || !m.get(e.qty_at, now) || now != vanilla)
            continue;
        if (m.write(e.qty_at, &e.qty, 8))
            back += e.qty - now;
    }
    return back;
}

enum class Verdict { Fine, PutBack, Ambiguous, Unclear };
struct Judgement {
    Verdict verdict = Verdict::Unclear;
    int64_t pocket = 0, buckme = 0; // to put back
};
// The money in hand after a load, against what the save held. A save holds both characters,
// so one of the records has to fit, to the dollar, and only one. BuckMe is often in a record
// of its own, apart from the pockets: each pocket is then looked at together with it.
inline Judgement judge(const std::vector<Held>& records, int64_t pocket, int64_t buckme)
{
    Judgement j;
    std::vector<Held> all = records, cut;
    for (const Held& p : records)
        for (const Held& b : records)
            if (p.pocket > 0 && !p.buckme && b.buckme > 0 && !b.pocket)
                all.push_back({p.pocket, b.buckme, p.pocket_cut, b.buckme_cut});
    for (const Held& h : all) {
        if (h.pocket == pocket && h.buckme == buckme) {
            j.verdict = Verdict::Fine;
            return j;
        }
        // Each side is either whole or cut, and at least one is cut.
        const bool p = h.pocket == pocket || h.pocket_cut == pocket;
        const bool b = h.buckme == buckme || h.buckme_cut == buckme;
        if (h.over() > 0 && p && b && std::find(cut.begin(), cut.end(), h) == cut.end())
            cut.push_back(h);
    }
    if (cut.size() == 1) {
        j.verdict = Verdict::PutBack;
        j.pocket = cut[0].pocket - pocket;
        j.buckme = cut[0].buckme - buckme;
    } else if (cut.size() > 1) {
        j.verdict = Verdict::Ambiguous;
    }
    return j;
}

// ---- text -----------------------------------------------------------------------------------
inline std::string money(int64_t v)
{
    std::string s = std::to_string(v < 0 ? -v : v);
    for (int i = int(s.size()) - 3; i > 0; i -= 3)
        s.insert(size_t(i), ",");
    return (v < 0 ? "-$" : "$") + s;
}
inline std::string trim(std::string_view s)
{
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == s.npos ? std::string() : std::string(s.substr(a, b - a + 1));
}
inline std::string lower(std::string s)
{
    for (char& c : s)
        c = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return s;
}
inline bool parse_number(const std::string& v, int64_t& out)
{
    int64_t n = 0;
    int digits = 0;
    for (char c : v) {
        if (c == ',' || c == '.' || c == '_' || c == ' ' || c == '$')
            continue;
        if (c < '0' || c > '9' || ++digits > 12)
            return false;
        n = n * 10 + (c - '0');
    }
    out = n;
    return digits > 0;
}
// A line that can't be read leaves the default and is named in `problems`.
inline Config parse_config(std::string_view text)
{
    Config c;
    if (text.substr(0, 3) == "\xEF\xBB\xBF")
        text.remove_prefix(3);
    auto flag = [&](const std::string& k, const std::string& raw, bool& out) {
        const std::string v = lower(raw);
        if (v == "on" || v == "1" || v == "yes" || v == "true")
            out = true;
        else if (v == "off" || v == "0" || v == "no" || v == "false")
            out = false;
        else
            c.problems.push_back(k + " = " + raw + " (use on or off)");
    };
    auto number = [&](const std::string& k, const std::string& v, int64_t lo, int64_t hi, int64_t& out) {
        int64_t n = 0;
        if (!parse_number(v, n)) {
            c.problems.push_back(k + " = " + v + " (not a number)");
            return;
        }
        out = std::clamp(n, lo, hi);
        if (out != n)
            c.problems.push_back(k + " = " + v + " (allowed: " + std::to_string(lo) + " to " + std::to_string(hi) + ")");
    };
    while (!text.empty()) {
        const size_t nl = text.find('\n');
        std::string line = trim(text.substr(0, nl));
        text = nl == text.npos ? std::string_view() : text.substr(nl + 1);
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[')
            continue;
        const size_t eq = line.find('=');
        if (eq == line.npos) {
            c.problems.push_back(line);
            continue;
        }
        const std::string k = lower(trim(std::string_view(line).substr(0, eq)));
        std::string v = trim(std::string_view(line).substr(eq + 1));
        if (k != "saves_folder")
            if (const size_t semi = v.find(';'); semi != v.npos)
                v = trim(std::string_view(v).substr(0, semi));
        if (k == "buckme") {
            c.buckme_auto = lower(v) == "auto";
            if (c.buckme_auto) c.buckme = true;
            else flag(k, v, c.buckme);
        }
        else if (k == "pocket") flag(k, v, c.pocket);
        else if (k == "pocket_limit") number(k, v, kPocketVanilla, kPocketMax, c.pocket_limit);
        else if (k == "put_back") flag(k, v, c.put_back);
        else if (k == "backup") flag(k, v, c.backup);
        else if (k == "notices") flag(k, v, c.notices);
        else if (k == "buckme_limit") number(k, v, kBox1Vanilla, kBuckMeMax, c.buckme_limit);
        else if (k == "backup_keep") {
            int64_t n = c.backup_keep;
            number(k, v, 1, 50, n);
            c.backup_keep = int(n);
        }
        else if (k == "saves_folder") c.saves_folder = v;
        else c.problems.push_back(k + " (unknown setting)");
    }
    return c;
}
// ---- backups --------------------------------------------------------------------------------
// Names we give: saves-YYYYMMDD-HHMMSS. Anything else in the folder is never touched.
inline bool is_backup_name(std::string_view n)
{
    if (n.size() != 21 || n.substr(0, 6) != "saves-" || n[14] != '-')
        return false;
    for (size_t i = 6; i < 21; ++i)
        if (i != 14 && (n[i] < '0' || n[i] > '9'))
            return false;
    return true;
}
inline std::vector<std::string> backups_to_drop(std::vector<std::string> names, size_t keep)
{
    std::erase_if(names, [](const std::string& n) { return !is_backup_name(n); });
    std::sort(names.begin(), names.end());
    names.resize(names.size() > keep ? names.size() - keep : 0);
    return names;
}

} // namespace bml
