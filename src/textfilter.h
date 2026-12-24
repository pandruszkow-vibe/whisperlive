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


// ---- Repetition across and within segments (whisper emits each loop repeat as its own segment) ----

// Comparison key: lowercase, with all whitespace and punctuation removed.
inline std::string Key(const std::string& in) {
    std::string s = Lower(in), o;
    for (size_t i = 0; i < s.size();) {
        size_t len = 1;
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (IsEdgePunct(s, i, len) || (c < 0x80 && !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')))) { i += len; continue; }
        o += char(c);
        ++i;
    }
    return o;
}

inline size_t Utf8Len(const std::string& s) {
    size_t n = 0;
    for (char c : s) n += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    return n;
}

inline std::string JoinWords(const std::vector<std::string>& w, size_t from, size_t to, bool lead) {
    std::string o = lead ? " " : "";
    for (size_t i = from; i < to; ++i) o += (i > from ? " " : "") + w[i];
    return o;
}

// Consecutive repeats of a block of 1..16 words inside one text. Blocks of >= 4 words (a sentence
// loop), multi-word blocks and single words of >= 5 bytes ("czasami czasami") are reduced to one copy as
// soon as they repeat; a single short word (< 5 bytes: "no no") keeps two copies.
inline std::string CollapsePhraseRuns(const std::string& text) {
    std::vector<std::string> w = SplitWords(text);
    if (w.size() < 2) return text;
    std::vector<std::string> k(w.size());
    for (size_t i = 0; i < w.size(); ++i) k[i] = Key(w[i]);
    std::vector<std::string> out;
    size_t i = 0;
    bool changed = false;
    while (i < w.size()) {
        bool done = false;
        for (size_t n = 1; n <= 16 && i + 2 * n <= w.size() && !done; ++n) {
            size_t reps = 1;
            for (;;) {
                size_t b = i + reps * n;
                if (b + n > w.size()) break;
                bool eq = true;
                for (size_t j = 0; j < n && eq; ++j) eq = !k[i + j].empty() && k[b + j] == k[i + j];
                if (!eq) break;
                ++reps;
            }
            if (reps < 2) continue;
            // speech target (sermons, not songs): any consecutive repeat is dropped, but very short
            // blocks ("no no", "tak tak": < 5 bytes, 1 word) are left alone up to 2 copies
            size_t keep = 1;
            if (n == 1 && k[i].size() < 5) keep = 2;
            if (reps <= keep) continue;
            for (size_t c = 0; c < keep; ++c)
                for (size_t j = 0; j < n; ++j) out.push_back(w[i + j]);
            i += reps * n;
            if (n >= 4) {  // truncated final copy of a sentence loop ("... Boga. I do pobo")
                size_t t = 0;
                while (i + t < w.size() && t < n && (k[i + t] == k[i - reps * n + t] ||
                       (i + t + 1 == w.size() && k[i + t].size() >= 2 && k[i - reps * n + t].compare(0, k[i + t].size(), k[i + t]) == 0)))
                    ++t;
                if (i + t == w.size() && t > 0) i = w.size();
            }
            done = changed = true;
        }
        if (!done) out.push_back(w[i++]);
    }
    if (!changed) return text;
    return JoinWords(out, 0, out.size(), !text.empty() && text[0] == ' ');
}

struct DedupeState {
    std::string key;       // Key() of the last kept segment
    std::string lastWord;  // Key() of its last word
    int run = 1;           // how many times in a row that segment has been kept
};

// Drops segments (sets them to "") that repeat the previous kept segment, within a pass and across
// the commit boundary (`st` = state at the end of the committed text). Rules:
//  * exact repeat of the previous kept segment: dropped, including the first repeat (target is speech,
//    not songs: one repeat lost beats six shown);
//  * near duplicate (one key contains the other, shorter >= 80 % of longer, shorter >= 8 bytes):
//    dropped (an earlier, shorter copy from this pass is replaced by the longer one);
//  * the last segment is a strict prefix of the previous kept one (>= 8 bytes): a truncated final
//    repeat ("I do pobo"), dropped;
//  * a leading word of >= 5 bytes equal to the previous kept segment's last word is removed.
// after[i] (optional) receives the state after segment i, so a partial commit can resume from it.
inline DedupeState DedupeSegments(std::vector<std::string>& texts, DedupeState st,
                                  std::vector<DedupeState>* after = nullptr) {
    if (after) after->assign(texts.size(), st);
    long prevIdx = -1;  // index in this pass of the segment st.key belongs to (-1: committed earlier)
    for (size_t i = 0; i < texts.size(); ++i) {
        if (Key(texts[i]).empty()) { if (after) (*after)[i] = st; continue; }
        {
            std::vector<std::string> w = SplitWords(texts[i]);
            if (!st.lastWord.empty() && !w.empty() && Key(w[0]).size() >= 5 && Key(w[0]) == st.lastWord) {
                texts[i] = JoinWords(w, 1, w.size(), true);
                if (Key(texts[i]).empty()) { texts[i].clear(); if (after) (*after)[i] = st; continue; }
            }
        }
        const std::string k = Key(texts[i]);
        bool drop = false, replacePrev = false;
        if (!st.key.empty()) {
            const std::string& pk = st.key;
            if (k == pk) {
                drop = true;
            } else if (i + 1 == texts.size() && k.size() >= 5 && k.size() < pk.size() && pk.compare(0, k.size(), k) == 0) {
                drop = true;
            } else if (std::min(k.size(), pk.size()) >= 8) {
                const std::string& lo = k.size() <= pk.size() ? k : pk;
                const std::string& hi = k.size() <= pk.size() ? pk : k;
                if (hi.find(lo) != std::string::npos && lo.size() * 10 >= hi.size() * 8) {
                    if (k.size() > pk.size() && prevIdx >= 0) replacePrev = true;
                    else drop = true;
                }
            }
        }
        if (replacePrev) {
            texts[prevIdx] = texts[i];
            texts[i].clear();
            st.key = k;
            st.run = 1;
        } else if (drop) {
            texts[i].clear();
        } else {
            if (k != st.key) { st.key = k; st.run = 1; }
            prevIdx = long(i);
        }
        if (!texts[i].empty() || replacePrev) {
            std::vector<std::string> w = SplitWords(replacePrev ? texts[prevIdx] : texts[i]);
            if (!w.empty()) st.lastWord = Key(w.back());
        }
        if (after) (*after)[i] = st;
    }
    return st;
}

// ---- Joining chunks: each committed chunk is a separate whisper pass, which capitalises its first word
// and ends its last with a full stop even when the cut falls mid-sentence.

// True if `s` is empty or ends a sentence: . ! ? … or newline, ignoring trailing blanks and closing quotes/brackets.
inline bool EndsSentence(const std::string& s) {
    size_t e = s.size();
    auto ends = [&](const char* lit) {
        const size_t n = std::char_traits<char>::length(lit);
        return e >= n && s.compare(e - n, n, lit) == 0;
    };
    for (;;) {
        if (ends(" ") || ends("\t") || ends("\r") || ends("\"") || ends("'") || ends(")") || ends("]")) e -= 1;
        else if (ends("\xC2\xBB")) e -= 2;                                  // »
        else if (ends("\xE2\x80\x9D") || ends("\xE2\x80\x99")) e -= 3;      // ” ’
        else break;
    }
    return e == 0 || ends("\n") || ends(".") || ends("!") || ends("?") || ends("\xE2\x80\xA6");
}

// Byte position of the first non-punctuation character, or s.size().
inline size_t FirstLetterPos(const std::string& s) {
    size_t i = 0, len = 0;
    while (i < s.size() && (IsEdgePunct(s, i, len) || s.compare(i, 3, "\xE2\x80\x9E") == 0))  // „
        i += s.compare(i, 3, "\xE2\x80\x9E") == 0 ? 3 : len;
    return i;
}

inline size_t CharBytes(const std::string& s, size_t i) {
    size_t n = 1;
    while (i + n < s.size() && (static_cast<unsigned char>(s[i + n]) & 0xC0) == 0x80) ++n;
    return n;
}

inline bool IsUpperAt(const std::string& s, size_t i) {
    if (i >= s.size()) return false;
    const std::string ch = s.substr(i, CharBytes(s, i));
    return Lower(ch) != ch;
}

// True if the first letter of `s` is a lower-case letter (ASCII, or Polish / Latin-1).
inline bool StartsLower(const std::string& s) {
    const size_t i = FirstLetterPos(s);
    if (i >= s.size()) return false;
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) return c >= 'a' && c <= 'z';
    const unsigned char d = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;
    if (c == 0xC3) return d >= 0xA0 && d != 0xB7;
    if (c == 0xC4) return d == 0x85 || d == 0x87 || d == 0x99;                            // ą ć ę
    if (c == 0xC5) return d == 0x82 || d == 0x84 || d == 0x9B || d == 0xBA || d == 0xBC;  // ł ń ś ź ż
    return false;
}

// Common words that are safe to lower-case mid-sentence. Anything not listed (names, places, "Bóg", "Pan")
// keeps the capital whisper gave it. Matched on the lower-cased word.
inline bool IsCommonWord(const std::string& lower, bool english) {
    static const std::string pl =
        " i a ale lecz że iż żeby aby by bo gdyż ponieważ więc zatem dlatego jednak natomiast oraz czy albo lub ani"
        " jeśli jeżeli gdy kiedy jak jaka jaki jakie gdzie skąd dokąd choć chociaż zanim dopóki aż niż"
        " który która które którego której któremu którym którą których którymi"
        " w we z ze do na od po o u dla przez przy przed pod nad za bez między obok wobec według mimo ku wraz"
        " to ten ta te tego tej temu tym tę tych tymi tak taki taka takie tam tu tutaj stąd wtedy teraz potem"
        " ja ty on ona ono my wy oni one mnie mi cię ciebie ci go mu jego jej je ją nim nią nas nam was wam"
        " ich im nich nimi się sobie siebie co czego czemu czym kto kogo mój moja moje twój twoja twoje swój"
        " swoją swoje swojej nasz nasza nasze naszego naszej wasz wasza nic nikt wszystko wszyscy wszystkich"
        " każdy każda każde"
        " nie też także również właśnie ponadto czyli już jeszcze tylko nawet bardzo zawsze nigdy często"
        " przecież no więcej razem znowu znów zaś niech oto całkiem prawie dopiero"
        " jest są był była było byli były będzie będą będę będziemy jestem jesteś jesteśmy jesteście być"
        " ma mają mamy może możemy można trzeba musi musimy chce mówi powiedział zostać został została"
        " zostało zostali zostały abyście abyśmy żebyście żebyśmy ";
    static const std::string en =
        " and or but so because that which who whom whose when where while if then than as to of in on at"
        " by for from with without about into over under the a an this these those it its he she they we you"
        " his her their our your my is are was were be been will would can could should may might must has"
        " have had do does did not no also just even only very still already there here what how ";
    if (lower.empty()) return false;
    return (english ? en : pl).find(" " + lower + " ") != std::string::npos;
}

// `chunk` as it should follow `prev`: if `prev` stops mid-sentence and the first word is a common one
// (IsCommonWord), its first letter is lower-cased. Acronyms (second letter capital too) stay.
inline std::string ContinueCase(const std::string& prev, std::string chunk, bool english) {
    if (EndsSentence(prev)) return chunk;
    const size_t i = FirstLetterPos(chunk);
    if (!IsUpperAt(chunk, i)) return chunk;
    const size_t n = CharBytes(chunk, i);
    if (IsUpperAt(chunk, i + n)) return chunk;
    size_t e = i;  // end of the word: blank or punctuation
    while (e < chunk.size() && std::string(" \t\r\n.,!?;:\")").find(chunk[e]) == std::string::npos) ++e;
    if (!IsCommonWord(Lower(chunk.substr(i, e - i)), english)) return chunk;
    chunk.replace(i, n, Lower(chunk.substr(i, n)));
    return chunk;
}

// Removes one final "." (not "..." and not the dot of "itd.", "itp.", "m.in.", "e.g.").
inline std::string StripFinalStop(std::string s) {
    size_t e = s.find_last_not_of(" \t\r\n");
    if (e == std::string::npos || e == 0 || s[e] != '.' || s[e - 1] == '.') return s;
    const size_t sp = s.find_last_of(" \t\r\n", e);
    const std::string word = s.substr(sp == std::string::npos ? 0 : sp + 1, e - (sp == std::string::npos ? 0 : sp + 1));
    if (word.find('.') != std::string::npos || word == "itd" || word == "itp") return s;
    s.erase(e, 1);
    return s;
}

}  // namespace textfilter
