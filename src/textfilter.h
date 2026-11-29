// Pure text helpers for filtering whisper hallucinations (no Windows/whisper deps; unit-testable).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace textfilter {

// Lowercases ASCII plus common Latin-1 / Latin Extended-A / Cyrillic capitals (UTF-8 in, UTF-8 out).
inline std::string Lower(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 'A' && c <= 'Z') { o += char(c + 32); continue; }
        if (c >= 0xC3 && c <= 0xD1 && i + 1 < s.size()) {
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            unsigned char c2 = c, d2 = d;
            if (c == 0xC3 && d >= 0x80 && d <= 0x9E && d != 0x97) d2 = d + 0x20;       // À-Þ -> à-þ (Ü Ö Ä É ...)
            else if (c == 0xC4 && (d == 0x84 || d == 0x86 || d == 0x98)) d2 = d + 1;   // Ą Ć Ę
            else if (c == 0xC5 && (d == 0x81 || d == 0x83 || d == 0x9A || d == 0xB9 || d == 0xBB)) d2 = d + 1;  // Ł Ń Ś Ź Ż
            else if (c == 0xD0 && d >= 0x90 && d <= 0x9F) d2 = d + 0x20;               // А-П -> а-п
            else if (c == 0xD0 && d >= 0xA0 && d <= 0xAF) { c2 = 0xD1; d2 = d - 0x20; } // Р-Я -> р-я
            else if (c == 0xD0 && d >= 0x80 && d <= 0x8F) { c2 = 0xD1; d2 = d + 0x10; } // Ѐ-Џ -> ѐ-џ
            if (c2 != c || d2 != d) { o += char(c2); o += char(d2); ++i; continue; }
        }
        o += char(c);
    }
    return o;
}

// True if a UTF-8 "character" starting at s[i] is strippable edge punctuation/space; sets len.
inline bool IsEdgePunct(const std::string& s, size_t i, size_t& len) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    len = 1;
    if (c < 0x80) {
        switch (c) {
            case ' ': case '\t': case '\r': case '\n': case '.': case ',': case '!': case '?': case '"':
            case '\'': case '-': case ':': case ';': case '(': case ')': case '[': case ']': case '*':
                return true;
            default: return false;
        }
    }
    auto is = [&](const char* lit, size_t n) { return i + n <= s.size() && s.compare(i, n, lit, n) == 0; };
    if (is("\xE2\x80\xA6", 3) || is("\xE2\x99\xAA", 3) || is("\xE2\x80\x9C", 3) || is("\xE2\x80\x9D", 3) ||
        is("\xE2\x80\x98", 3) || is("\xE2\x80\x99", 3) || is("\xE2\x80\x93", 3) || is("\xE2\x80\x94", 3) ||
        is("\xE3\x80\x82", 3) || is("\xE3\x80\x81", 3) || is("\xEF\xBC\x81", 3) || is("\xEF\xBC\x9F", 3)) {
        len = 3; return true;
    }
    if (is("\xC2\xAB", 2) || is("\xC2\xBB", 2) || is("\xC2\xA0", 2)) { len = 2; return true; }  // « » nbsp
    return false;
}

// Lowercase, strip surrounding whitespace/punctuation, collapse inner whitespace runs to one space.
inline std::string Normalize(const std::string& in) {
    std::string s = Lower(in);
    size_t b = 0, len = 0;
    while (b < s.size() && IsEdgePunct(s, b, len)) b += len;
    size_t e = s.size();
    while (e > b) {  // strip from the end: find start of last UTF-8 char
        size_t k = e - 1;
        while (k > b && (static_cast<unsigned char>(s[k]) & 0xC0) == 0x80) --k;
        if (!IsEdgePunct(s, k, len) || k + len != e) break;
        e = k;
    }
    std::string o;
    bool sp = false;
    for (size_t i = b; i < e; ++i) {
        char c = s[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { sp = true; continue; }
        if (sp && !o.empty()) o += ' ';
        sp = false;
        o += c;
    }
    return o;
}

inline const std::vector<std::string>& HallucinationPhrases() {
    static const std::vector<std::string> v = [] {
        const char* raw[] = {
            "thank you", "thanks for watching", "thank you for watching", "thanks for watching!",
            "please subscribe", "subscribe to my channel", "like and subscribe", "bye", "you",
            "subtitles by the amara.org community", "subtitles by the amara org community",
            "transcription by castingwords",
            "napisy stworzone przez społeczność amara.org", "napisy wykonane przez społeczność amara.org",
            "dziękuję", "dzięki za obejrzenie",
            "untertitel im auftrag des zdf, 2017", "untertitel im auftrag des zdf",
            "untertitel der amara.org-community", "vielen dank",
            "sous-titres réalisés par la communauté d'amara.org", "merci",
            "продолжение следует", "субтитры сделал dimatorzok",
            "редактор субтитров а.семкин корректор а.егорова",
            "gracias", "subtítulos realizados por la comunidad de amara.org",
            "ご視聴ありがとうございました"};
        std::vector<std::string> out;
        for (const char* r : raw) out.push_back(Normalize(r));
        return out;
    }();
    return v;
}

// Exact (normalised) match against known stock hallucinations. Never use alone: callers must
// also require quiet audio / high no-speech probability.
inline bool IsHallucinationPhrase(const std::string& text) {
    std::string n = Normalize(text);
    if (n.empty()) return false;
    for (const auto& p : HallucinationPhrases())
        if (n == p) return true;
    return false;
}

inline std::vector<std::string> SplitWords(const std::string& s) {
    std::vector<std::string> w;
    std::string cur;
    for (char c : s) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { if (!cur.empty()) w.push_back(cur), cur.clear(); }
        else cur += c;
    }
    if (!cur.empty()) w.push_back(cur);
    return w;
}

// If the whole text is one phrase of 1..4 words repeated >= 4 times back to back (compared after
// normalisation), returns it once (original spelling of the first occurrence, leading space kept).
// Otherwise returns the text unchanged.
inline std::string CollapseRepetition(const std::string& text) {
    std::vector<std::string> w = SplitWords(text);
    if (w.size() < 4) return text;
    std::vector<std::string> nw(w.size());
    for (size_t i = 0; i < w.size(); ++i) {
        nw[i] = Normalize(w[i]);
        if (nw[i].empty()) nw[i] = w[i];  // pure punctuation token: compare literally
    }
    for (size_t n = 1; n <= 4; ++n) {
        if (w.size() % n != 0 || w.size() / n < 4) continue;
        bool ok = true;
        for (size_t i = n; i < w.size() && ok; ++i) ok = nw[i] == nw[i % n];
        if (!ok) continue;
        std::string out;
        if (!text.empty() && text[0] == ' ') out = " ";
        for (size_t i = 0; i < n; ++i) out += (i ? " " : "") + w[i];
        return out;
    }
    return text;
}

// Character-level loop guard: a unit of 2..8 bytes repeated >= 6 times (or one byte >= 12 times)
// ("1-1-1-1-1-…", "7.1.1.1.1…", "ha ha ha…" without spaces) is cut to one occurrence.
// Byte-based but UTF-8 safe: a unit must start on a character boundary and the cut keeps
// whole units, so multi-byte characters are never split.
inline std::string CollapseCharLoops(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        bool collapsed = false;
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            for (size_t u = 1; u <= 8 && i + u * 6 <= s.size(); ++u) {
                size_t reps = 1;
                while (i + (reps + 1) * u <= s.size() && s.compare(i + reps * u, u, s, i, u) == 0) ++reps;
                if (reps >= (u == 1 ? 12u : 6u)) {  // single chars need a longer run: "1000000" is a number
                    out.append(s, i, u);
                    i += reps * u;
                    collapsed = true;
                    break;
                }
            }
        }
        if (!collapsed) out += s[i++];
    }
    return out;
}

}  // namespace textfilter
