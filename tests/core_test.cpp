// The logic against a make-believe game memory. Any OS: g++ -std=c++20 tests/core_test.cpp
#include "../src/core.hpp"
#include <cstdio>
#include <random>
using namespace bml;
static int passed = 0, failed = 0;
#define CHECK(x) ((x) ? void(++passed) : (++failed, void(std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x))))

struct Fake : Mem {
    std::map<uint64_t, std::vector<uint8_t>> parts;
    bool deny = false;
    int writes = 0;
    void put(uint64_t at, const void* p, size_t n) { auto b = static_cast<const uint8_t*>(p); parts[at].assign(b, b + n); }
    const uint8_t* find(uint64_t at, size_t n) const
    {
        auto it = parts.upper_bound(at);
        if (it == parts.begin()) return nullptr;
        --it;
        return at - it->first + n <= it->second.size() ? it->second.data() + (at - it->first) : nullptr;
    }
    bool read(uint64_t at, void* o, size_t n) const override { auto p = find(at, n); if (p) std::memcpy(o, p, n); return p; }
    bool write(uint64_t at, const void* i, size_t n) override
    {
        auto p = deny ? nullptr : const_cast<uint8_t*>(find(at, n));
        if (p) std::memcpy(p, i, n), ++writes;
        return p;
    }
    template <class T> void set(uint64_t at, T v) { auto p = const_cast<uint8_t*>(find(at, sizeof v)); if (p) std::memcpy(p, &v, sizeof v); else std::printf("bad set\n"), ++failed; }
};
constexpr uint64_t kPtr = 0x10000000, kMan = 0x20000000, kTab = 0x30000000, kLists = 0x50000000;
void world(Fake& m, std::vector<std::pair<uint32_t, std::vector<Row>>> items, int filler = 700)
{
    std::vector<uint8_t> tab((items.size() + filler) * kEntrySize), man(0x100), ptr(8);
    m.parts[kPtr] = ptr; m.parts[kMan] = man; m.parts[kTab] = tab;
    m.set<uint64_t>(kPtr, kMan); m.set<uint64_t>(kMan + kTable, kTab);
    m.set<uint16_t>(kMan + kTableCount, uint16_t(items.size() + filler));
    for (int i = 0; i < filler; ++i) { m.set<uint32_t>(kTab + i * kEntrySize, 100 + i); m.set<uint32_t>(kTab + i * kEntrySize + 16, 100 + i); }
    for (size_t i = 0; i < items.size(); ++i) {
        const uint64_t e = kTab + (filler + i) * kEntrySize, l = kLists + i * 0x10000;
        m.put(l, items[i].second.data(), items[i].second.size() * 16);
        m.set<uint32_t>(e, items[i].first); m.set<uint32_t>(e + 16, items[i].first);
        m.set<uint64_t>(e + 8 + kList, l); m.set<uint16_t>(e + 8 + kListCount, uint16_t(items[i].second.size()));
    }
}
CashEntry E(uint32_t slot, int64_t q) { return {0, 0, 0, slot, q}; }

int main()
{
    const std::vector<Row> vanilla(kVanilla.begin(), kVanilla.end());
    { // the list measured in the game (as raw words, from a public test vector) is ours, row by row
        static const uint32_t raw[96] = {
#include "vanilla_words.inc"
        };
        CHECK(std::memcmp(raw, kVanilla.data(), sizeof raw) == 0);
        for (size_t i = 0; i < kOurs; ++i) CHECK(kVanilla[kOurRow[i]].slot == kOurSlot[i] && kVanilla[kOurRow[i]].max == kGameCaps.v[i]);
    }
    { // the list is known only when every number is
        CHECK(check_list(vanilla, {}).state == ListState::Known && !check_list(vanilla, {}).any_foreign());
        for (size_t i = 0; i < kRows; ++i) {
            auto r = vanilla; r[i].slot ^= 1; CHECK(check_list(r, {}).state == ListState::Unknown);
            r = vanilla; r[i].pad = 1; CHECK(check_list(r, {}).state == ListState::Unknown);
            r = vanilla; r[i].max += 1;
            const int mine = our_index(r[i].slot);
            const auto c = check_list(r, {});
            if (mine < 0) CHECK(c.state == ListState::Unknown);
            else CHECK(c.state == ListState::Known && c.foreign[size_t(mine)] && c.now.v[size_t(mine)] == r[i].max);
        }
        auto r = vanilla; r.pop_back(); CHECK(check_list(r, {}).state == ListState::Unknown);
        r = vanilla; r.push_back(r[0]); CHECK(check_list(r, {}).state == ListState::Unknown);
        CHECK(check_list({}, {}).state == ListState::Unknown);
        Caps o; o.v[kBox1] = 40000000; r = vanilla; r[2].max = 40000000;
        CHECK(!check_list(r, {o}).any_foreign()); CHECK(check_list(r, {}).foreign[0]);
    }
    { // buckme = auto
        Config c = parse_config("buckme = Auto\n"); CHECK(c.buckme && c.buckme_auto && c.problems.empty());
        CHECK(wanted_caps(c, Caps{}, false).box1() == 15000 && wanted_caps(c, Caps{}, false).pocket() == 1000000 && wanted_caps(c, Caps{}, true).box1() == 40000000);
        Caps k; k.v[kBox1] = 9000000; CHECK(wanted_caps(c, k, false).box1() == 9000000); // never below what a save holds
        c = parse_config("buckme = on"); CHECK(c.buckme && !c.buckme_auto && wanted_caps(c, Caps{}, false).box1() == 40000000);
        c = parse_config("buckme = off"); CHECK(!c.buckme && !c.buckme_auto && wanted_caps(c, Caps{}, true).box1() == 15000);
        BuckMeGate g; for (int i = 0; i < 50; ++i) CHECK(!g.look(0, false)); CHECK(!g.open);
        for (int i = 0; i < 50; ++i) CHECK(!g.look(500, true)); CHECK(!g.open); // in the mission
        int n = 0; for (int i = 0; i < 20; ++i) { n += g.look(500, false); CHECK(g.open == (i >= 4)); } CHECK(n == 1);
        for (int i = 0; i < 9; ++i) g.look(0, false); CHECK(g.open); g.look(0, false); CHECK(!g.open);
        for (int i = 0; i < 5; ++i) g.look(7, false); CHECK(g.open); g.look(7, true); CHECK(g.open); g.loading(); CHECK(!g.open);
    }
    { // wanted limits
        Config c; Caps k; Caps w = wanted_caps(c, k);
        CHECK(w.box1() == 40000000 && w.pocket() == 1000000 && w.v[1] == 85000 && w.v[2] == 400000 && w.v[3] == 1500000);
        c.buckme = c.pocket = false; CHECK(wanted_caps(c, k) == kGameCaps);
        k.v = {30000000, 1000000, 400000, 1500000, 900000}; CHECK(wanted_caps(c, k) == k);
        c.buckme = true; c.buckme_limit = 1000000; CHECK(wanted_caps(c, k).box1() == 30000000);
        int64_t sum = 0; c.buckme_limit = c.pocket_limit = INT64_MAX; for (int64_t v : wanted_caps(c, Caps{}).v) sum += v;
        CHECK(sum < 2147483647);
    }
    { // finding the record
        Fake m; world(m, {{0x55, {{5, 1, 0}}}, {kCash, vanilla}, {0x77, {{9, 2, 0}}}});
        ItemTable t; CHECK(read_table(m, kPtr, t));
        auto at = find_records(m, t, {kCash, 0x77, 0xDEAD});
        CHECK(at[0] && at[1] && !at[2]);
        uint64_t l; std::vector<Row> rows; CHECK(read_rows(m, at[0], kCash, l, rows) && check_list(rows, {}).state == ListState::Known);
        CHECK(!read_rows(m, at[0], 0x77, l, rows));
        m.set<uint32_t>(at[0] + 8, 1); CHECK(find_records(m, t, {kCash})[0] == 0); // the record isn't cash's
        m.set<uint64_t>(kPtr, 0); CHECK(!read_table(m, kPtr, t));
        m.set<uint64_t>(kPtr, 0x7777777777777777); CHECK(!read_table(m, kPtr, t));
        m.set<uint64_t>(kPtr, kMan); m.set<uint16_t>(kMan + kTableCount, 0); CHECK(!read_table(m, kPtr, t));
        m.set<uint16_t>(kMan + kTableCount, 65535); CHECK(read_table(m, kPtr, t)); find_records(m, t, {kCash}); // past the end: no crash
    }
    { // a save's money, new layout
        Fake m; const uint64_t inv = 0x60000000, a = 0x61000000, b = 0x62000000, c = 0x63000000;
        m.parts[inv].resize(0x400); m.parts[a].resize(64); m.parts[b].resize(64); m.parts[c].resize(128);
        auto group = [&](uint32_t n, uint32_t i, uint32_t s, uint32_t q, uint16_t count) {
            m.set<uint16_t>(inv + n, count); m.set<uint64_t>(inv + i, a); m.set<uint16_t>(inv + i + 8, count);
            m.set<uint64_t>(inv + s, b); m.set<uint16_t>(inv + s + 8, count); m.set<uint64_t>(inv + q, c); m.set<uint16_t>(inv + q + 8, count); };
        group(0x1C0, 0x1D8, 0x1E8, 0x1F8, 4);
        const uint32_t ids[] = {kCash, 5, kCash, kCash}, slots[] = {kSlotPocket, 1, kSlotBox1, kSlotBox2};
        const int64_t q[] = {300000, 7, 9000000, 1000000};
        for (int i = 0; i < 4; ++i) m.set(a + i * 4, ids[i]), m.set(b + i * 4, slots[i]), m.set(c + i * 8, q[i]);
        auto e = scan_save_v2(m, inv); CHECK(e.size() == 3 && e[1].qty == 9000000 && e[1].slot == kSlotBox1);
        Held h = sum_held(e); CHECK(h.pocket == 300000 && h.buckme == 10000000 && h.pocket_cut == 20000 && h.buckme_cut == 100000 && h.over() == 10180000);
        Caps keep; raise_keep(keep, e); CHECK(keep.v[0] == 9000000 && keep.v[1] == 1000000 && keep.pocket() == 300000 && keep.v[2] == 400000);
        // the game cuts two of them, and another changes by itself
        const Caps caps = wanted_caps(Config{}, keep);
        CHECK(undo_cut(m, e, caps) == 0 && m.writes == 0);
        m.set<int64_t>(c, 20000); m.set<int64_t>(c + 16, 15000); m.set<int64_t>(c + 24, 84000);
        CHECK(undo_cut(m, e, caps) == 280000 + 8985000 && m.writes == 2); int64_t v; m.get(c + 16, v); CHECK(v == 9000000); m.get(c + 24, v); CHECK(v == 84000);
        m.set<int64_t>(c, 20000); m.set<uint32_t>(a, 5); CHECK(undo_cut(m, e, caps) == 0); // no longer cash
        m.set<uint32_t>(a, kCash); CHECK(undo_cut(m, e, kGameCaps) == 0); // no room for it: not written
        for (uint32_t n : {0x1D8 + 8, 0x1E8 + 8, 0x1F8 + 8}) { m.set<uint16_t>(inv + n, 1); CHECK(scan_save_v2(m, inv).size() == 1); m.set<uint16_t>(inv + n, 4); }
        m.set<uint64_t>(inv + 0x1D8, 3); CHECK(scan_save_v2(m, inv).empty()); CHECK(scan_save_v2(m, 0).empty() && scan_save_v2(m, 0x1234567).empty());
    }
    { // old layout
        Fake m; const uint64_t inv = 0x60000000, l = 0x61000000, i1 = 0x62000000, i2 = 0x63000000;
        for (uint64_t p : {inv, l, i1, i2}) m.parts[p].resize(0x40);
        m.set<uint64_t>(inv + 0x10, l); m.set<uint16_t>(inv + 0x18, 3); m.set(l, i1); m.set(l + 8, i2);
        m.set<uint32_t>(i1 + 0x18, kCash); m.set<uint32_t>(i1 + 0x1C, kSlotPocket); m.set<int64_t>(i1 + 0x20, 77777); m.set<uint32_t>(i2 + 0x18, 9);
        auto e = scan_save_v1(m, inv); CHECK(e.size() == 1 && e[0].qty == 77777);
        m.set<int64_t>(i1 + 0x20, 20000); CHECK(undo_cut(m, e, wanted_caps(Config{}, Caps{})) == 57777);
        m.set<uint16_t>(inv + 0x18, 40); CHECK(scan_save_v1(m, inv).empty());
    }
    { // odd amounts are ignored
        Caps k; raise_keep(k, {E(kSlotBox1, -5), E(kSlotBox1, INT64_MAX), E(kSlotPocket, kHardMax + 1), E(0x3CFF7C31, 9999999)}); CHECK(k == Caps{});
        CHECK(sum_held({E(kSlotBox1, INT64_MAX), E(0x3CFF7C31, 5)}) == Held{});
    }
    { // judging a load
        const Held jason = sum_held({E(kSlotPocket, 500000), E(kSlotBox1, 9000000), E(kSlotBox2, 85000)}), lucia = sum_held({E(kSlotPocket, 1200)});
        auto j = judge({jason, lucia, jason}, 500000, 9085000); CHECK(j.verdict == Verdict::Fine);
        j = judge({jason, lucia, jason}, 20000, 100000); CHECK(j.verdict == Verdict::PutBack && j.pocket == 480000 && j.buckme == 8985000);
        j = judge({jason, lucia}, 500000, 100000); CHECK(j.verdict == Verdict::PutBack && j.pocket == 0 && j.buckme == 8985000);
        j = judge({jason, lucia}, 20001, 100000); CHECK(j.verdict == Verdict::Unclear && j.pocket == 0 && j.buckme == 0);
        j = judge({jason, lucia}, 1200, 0); CHECK(j.verdict == Verdict::Fine);
        const Held twin = sum_held({E(kSlotPocket, 700000), E(kSlotBox1, 9000000), E(kSlotBox2, 85000)});
        j = judge({jason, twin}, 20000, 100000); CHECK(j.verdict == Verdict::Ambiguous && j.pocket == 0);
        CHECK(judge({}, 5, 5).verdict == Verdict::Unclear); CHECK(judge({lucia}, 1100, 0).verdict == Verdict::Unclear);
    }
    { // BuckMe in a record of its own, as in real saves
        const Held bank = sum_held({E(kSlotBox1, 26618)}), pocket = sum_held({E(kSlotPocket, 869)});
        CHECK(judge({bank, pocket}, 869, 26618).verdict == Verdict::Fine && judge({pocket, bank}, 869, 26618).verdict == Verdict::Fine);
        auto j = judge({bank, pocket}, 869, 15000); CHECK(j.verdict == Verdict::PutBack && j.pocket == 0 && j.buckme == 11618);
        j = judge({bank, pocket}, 868, 26618); CHECK(j.verdict == Verdict::Unclear);
        const Held rich = sum_held({E(kSlotPocket, 27486)}), lucia = sum_held({E(kSlotPocket, 500)}), other = sum_held({E(kSlotPocket, 90000)});
        j = judge({bank, rich, lucia, bank}, 20000, 15000); CHECK(j.verdict == Verdict::PutBack && j.pocket == 7486 && j.buckme == 11618);
        CHECK(judge({bank, rich, lucia}, 500, 26618).verdict == Verdict::Fine);
        j = judge({bank, rich, other}, 20000, 26618); CHECK(j.verdict == Verdict::Ambiguous && !j.pocket && !j.buckme);
        std::mt19937_64 rnd(2); int back = 0;
        for (int n = 0; n < 200000; ++n) {
            const Held b = sum_held({E(kSlotBox1, int64_t(rnd() % 40000)), E(kSlotBox2, int64_t(rnd() % 200000))});
            const Held c[2] = {sum_held({E(kSlotPocket, int64_t(rnd() % 60000))}), sum_held({E(kSlotPocket, int64_t(rnd() % 60000))})};
            const Held& h = c[rnd() % 2];
            const int64_t p = rnd() % 2 ? h.pocket_cut : h.pocket, q = rnd() % 2 ? b.buckme_cut : b.buckme;
            const auto r = judge({b, c[0], c[1]}, p, q);
            back += r.verdict == Verdict::PutBack;
            if (r.verdict == Verdict::PutBack && (p + r.pocket != h.pocket || q + r.buckme != b.buckme)) { CHECK(!"wrong amount"); break; }
        }
        CHECK(back > 50000);
    }
    { // many random saves: what is put back always restores the save's money exactly, never more
        std::mt19937_64 rnd(1);
        for (int n = 0; n < 200000; ++n) {
            std::vector<Held> r;
            for (int c = 0; c < 2; ++c) r.push_back(sum_held({E(kSlotPocket, int64_t(rnd() % 60000)), E(kSlotBox1, int64_t(rnd() % 40000)), E(kSlotBox2, int64_t(rnd() % 200000))}));
            const Held& h = r[rnd() % 2];
            const bool a = rnd() % 2, b = rnd() % 2;
            const int64_t p = a ? h.pocket_cut : h.pocket, q = b ? h.buckme_cut : h.buckme;
            const auto j = judge(r, p, q);
            if (j.verdict == Verdict::PutBack && (p + j.pocket != h.pocket || q + j.buckme != h.buckme)) { CHECK(!"wrong amount"); break; }
            if ((p != h.pocket || q != h.buckme) && j.verdict == Verdict::Fine && !(r[0].pocket == p && r[0].buckme == q) && !(r[1].pocket == p && r[1].buckme == q)) { CHECK(!"missed"); break; }
        }
        ++passed;
    }
    { // settings
        Config d; auto c = parse_config(""); CHECK(c.buckme && c.buckme_limit == d.buckme_limit && c.problems.empty());
        c = parse_config("\xEF\xBB\xBF[money]\r\nBuckMe = off\r\n buckme_limit=$10.000.000 ; note\r\nsaves_folder = C:\\a;b\\saves\nput_back=no");
        CHECK(!c.buckme && c.buckme_limit == 10000000 && c.saves_folder == "C:\\a;b\\saves" && !c.put_back && c.problems.empty());
        c = parse_config("pocket = off\npocket_limit=$2,000,000"); CHECK(!c.pocket && c.pocket_limit == 2000000 && wanted_caps(c, Caps{}).pocket() == 20000 && parse_config("pocket_limit = 5").pocket_limit == 20000);
        c = parse_config("buckme = maybe\nput_back = lots\nbuckme_limit = 99999999999\nnonsense\nfoo = 1\nbackup_keep = 0\nbuckme_limit=-5");
        CHECK(c.buckme && c.put_back && c.buckme_limit == kBuckMeMax && c.backup_keep == 1 && c.problems.size() == 7);
        CHECK(parse_config("buckme_limit = 99999999999999999999999").buckme_limit == 40000000);
        std::mt19937 rnd(2); for (int n = 0; n < 20000; ++n) { std::string s; for (int i = rnd() % 60; i-- > 0;) s += "=;[\n\r b1o\xff,.$"[rnd() % 14]; parse_config(s); }
    }
    { // text and backups
        CHECK(money(0) == "$0" && money(999) == "$999" && money(40000000) == "$40,000,000" && money(-1234) == "-$1,234");
        CHECK(is_backup_name("saves-20261225-001122") && !is_backup_name("before-buckme-limit") && !is_backup_name("saves-20261225-00112x") && !is_backup_name("my own saves folder!!"));
        CHECK(backups_to_drop({"saves-20261225-000003", "mine", "saves-20261225-000001", "saves-20261225-000002"}, 2) == std::vector<std::string>{"saves-20261225-000001"});
        CHECK(backups_to_drop({"saves-20261225-000003"}, 5).empty());
    }
    std::printf("core: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
