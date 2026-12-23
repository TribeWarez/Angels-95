#pragma once
// ---------------------------------------------------------------------------
// The two co-op messages. A request is small and fixed; a reply is text (the
// result plus the whole ledger) cut into datagram-sized parts.
// ---------------------------------------------------------------------------
#include "RpgLogic.hpp"
#include "RpgWireTypes.hpp"
#include <cstdio>

namespace oz {
namespace rpg {

inline WireRequest Pack(const Request& r, uint32_t seq) {
    WireRequest w{};
    w.seq = seq;
    w.op = (uint8_t)r.op;
    w.index = (uint8_t)std::clamp(r.index, 0, 255);
    w.qty = (uint16_t)std::clamp(r.qty, 0, 65535);
    std::snprintf(w.npc, sizeof(w.npc), "%s", r.npc.c_str());
    std::snprintf(w.arg, sizeof(w.arg), "%s", r.arg.c_str());
    return w;
}
inline Request Unpack(const WireRequest& w) {
    auto str = [](const char* p, size_t n) { return std::string(p, strnlen(p, n)); };
    Request r;
    r.op = (Op)w.op;
    r.index = w.index;
    r.qty = w.qty;
    r.npc = str(w.npc, sizeof(w.npc));
    r.arg = str(w.arg, sizeof(w.arg));
    return r;
}

// Everything the client needs to draw after the authority has spoken.
struct Update {
    uint32_t seq = 0;
    bool ok = true;
    std::string node, shop, message, stock;    // stock: "row:left," for the open shop
    std::vector<std::string> log;
    Travel travel;
    std::vector<std::string> events;
    int xp = 0;
    std::string picked;                        // spot key now empty ...
    int regrow = 0;                            // ... for this many seconds
    Ledger ledger;

    std::string Serialize() const {
        std::string o = "seq " + std::to_string(seq) + "\nok " + std::to_string(ok ? 1 : 0) + "\n";
        if (!node.empty()) o += "node " + node + "\n";
        if (!shop.empty()) o += "shop " + shop + "\n";
        if (!stock.empty()) o += "stock " + stock + "\n";
        if (!message.empty()) o += "msg " + message + "\n";
        for (const auto& l : log) o += "log " + l + "\n";
        for (const auto& e : events) o += "event " + e + "\n";
        if (!travel.kind.empty())
            o += "travel " + travel.kind + " " + travel.world + " " + std::to_string(travel.pos.x) + " " +
                 std::to_string(travel.pos.y) + " " + std::to_string(travel.pos.z) + " " +
                 std::to_string(travel.speed) + " " + std::to_string(travel.altitude) + "\n";
        if (xp) o += "xp " + std::to_string(xp) + "\n";
        if (regrow > 0) o += "picked " + std::to_string(regrow) + " " + picked + "\n";
        return o + "ledger\n" + ledger.Serialize();
    }
    static Update Parse(const std::string& text) {
        Update u;
        const size_t cut = text.find("\nledger\n");
        if (cut != std::string::npos) u.ledger.Deserialize(text.substr(cut + 8));
        std::stringstream head(text.substr(0, cut == std::string::npos ? text.size() : cut));
        std::string line;
        while (std::getline(head, line)) {
            const size_t sp = line.find(' ');
            const std::string tag = line.substr(0, sp), rest = sp == std::string::npos ? "" : line.substr(sp + 1);
            if (tag == "seq") u.seq = (uint32_t)std::strtoul(rest.c_str(), nullptr, 10);
            else if (tag == "ok") u.ok = rest == "1";
            else if (tag == "node") u.node = rest;
            else if (tag == "shop") u.shop = rest;
            else if (tag == "stock") u.stock = rest;
            else if (tag == "msg") u.message = rest;
            else if (tag == "log") u.log.push_back(rest);
            else if (tag == "event") u.events.push_back(rest);
            else if (tag == "xp") u.xp = ToInt(rest);
            else if (tag == "picked") {
                const size_t cut2 = rest.find(' ');
                if (cut2 != std::string::npos) {
                    u.regrow = ToInt(rest.substr(0, cut2));
                    u.picked = rest.substr(cut2 + 1);
                }
            }
            else if (tag == "travel") {
                std::istringstream ss(rest);
                ss >> u.travel.kind >> u.travel.world >> u.travel.pos.x >> u.travel.pos.y >> u.travel.pos.z >>
                    u.travel.speed >> u.travel.altitude;
            }
        }
        return u;
    }
};

inline std::vector<WireReply> Cut(const std::string& text, uint32_t revision, uint32_t seq) {
    constexpr size_t kPart = sizeof(WireReply::data);
    std::vector<WireReply> out;
    const size_t parts = std::max<size_t>(1, (text.size() + kPart - 1) / kPart);
    for (size_t i = 0; i < parts && i < 64; i++) {
        WireReply w{};
        w.revision = revision;
        w.seq = seq;
        w.part = (uint16_t)i;
        w.parts = (uint16_t)parts;
        w.length = (uint16_t)std::min(kPart, text.size() - i * kPart);
        std::memcpy(w.data, text.data() + i * kPart, w.length);
        out.push_back(w);
    }
    return out;
}

// Reassembles the newest reply; older or repeated snapshots are dropped.
class Assembler {
public:
    bool Add(const WireReply& w, std::string& text) {
        if (w.parts == 0 || w.parts > 64 || w.part >= w.parts || w.length > sizeof(w.data)) return false;
        if (w.revision <= m_done) return false;
        if (w.revision != m_rev) {
            if (w.revision < m_rev) return false;
            m_rev = w.revision;
            m_parts.assign(w.parts, "");
            m_have.assign(w.parts, false);
        }
        if (w.parts != m_parts.size()) return false;
        m_parts[w.part].assign(w.data, w.length);
        m_have[w.part] = true;
        for (bool h : m_have)
            if (!h) return false;
        text.clear();
        for (const auto& p : m_parts) text += p;
        m_done = m_rev;
        return true;
    }
    void Reset() { *this = Assembler{}; }

private:
    uint32_t m_rev = 0, m_done = 0;
    std::vector<std::string> m_parts;
    std::vector<bool> m_have;
};

inline std::string StockLine(const Catalog& k, ShopState& shops, double now) {
    std::string out;
    for (int i = 0; i < (int)k.entries.size(); i++) out += std::to_string(shops.Left(k, i, now)) + ",";
    return out;
}

// --- The authority: one request in, one update out ---------------------------
inline Update Serve(const Request& req, uint32_t seq, Session& s, Ledger& l, ShopState& shops,
                    const Who& who, const Pos* npcAt = nullptr) {
    const Result r = Apply(req, s, l, shops, who, Data(), npcAt);
    Update u;
    u.seq = seq;
    u.ok = r.ok;
    u.message = r.message;
    u.travel = r.travel;
    u.events = r.events;
    u.xp = r.xp;
    u.node = s.node;
    u.shop = s.shop;
    if (const Catalog* k = Data().FindCatalog(s.shop)) u.stock = StockLine(*k, shops, who.now);
    u.ledger = l;
    return u;
}

} // namespace rpg
} // namespace oz
