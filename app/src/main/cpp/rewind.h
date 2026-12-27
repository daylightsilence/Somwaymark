// The last moments of a game: the newest state in full, and what changed between the ones before it.
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

class Rewind {
public:
    explicit Rewind(size_t most = 48u << 20) : most_(most) {}
    void clear() { now_.clear(); past_.clear(); bytes_ = 0; }
    size_t steps() const { return past_.size(); }
    size_t bytes() const { return bytes_; }

    void add(const std::vector<uint8_t>& s) {
        if (s.empty()) return;
        if (now_.size() != s.size()) { clear(); now_ = s; return; }
        std::vector<uint8_t> d;
        size_t i = 0, last = 0;
        const size_t n = s.size();
        while (i < n) {
            if (i + 8 <= n && !std::memcmp(&now_[i], &s[i], 8)) { i += 8; continue; }
            if (now_[i] == s[i]) { i++; continue; }
            size_t end = i + 1, same = 0;                    // a run ends after eight equal bytes
            while (end < n && same < 8) { same = now_[end] == s[end] ? same + 1 : 0; end++; }
            end -= same;
            number(d, i - last); number(d, end - i);
            for (size_t k = i; k < end; k++) d.push_back(uint8_t(now_[k] ^ s[k]));
            i = last = end;
        }
        d.shrink_to_fit();
        bytes_ += d.size() + sizeof d;
        past_.push_back(std::move(d));
        now_ = s;
        while (bytes_ > most_ && !past_.empty()) { bytes_ -= past_.front().size() + sizeof d; past_.pop_front(); }
    }

    // One step back; null at the beginning.
    const std::vector<uint8_t>* back() {
        if (past_.empty()) return nullptr;
        const auto& d = past_.back();
        size_t p = 0, at = 0;
        while (p < d.size()) {
            at += number(d, p);
            for (size_t n = number(d, p); n; n--) now_[at++] ^= d[p++];
        }
        bytes_ -= d.size() + sizeof d;
        past_.pop_back();
        return &now_;
    }

private:
    static void number(std::vector<uint8_t>& d, size_t v) { while (v > 127) { d.push_back(uint8_t(v | 128)); v >>= 7; } d.push_back(uint8_t(v)); }
    static size_t number(const std::vector<uint8_t>& d, size_t& p) { size_t v = 0; int s = 0; while (d[p] & 128) { v |= size_t(d[p++] & 127) << s; s += 7; } return v | size_t(d[p++]) << s; }
    size_t most_, bytes_ = 0;
    std::vector<uint8_t> now_;
    std::deque<std::vector<uint8_t>> past_;
};
