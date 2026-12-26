#include "TextEngine.h"

#define NOMINMAX
#include <windows.h>
#include <array>
#include <cstring>
#include <unordered_set>
#include <unordered_map>
#include <algorithm>
#include <regex>
#include <cwctype>
#include <string_view>

namespace tp {

namespace {

inline bool isHighSurrogate(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
inline bool isLowSurrogate(wchar_t c)  { return c >= 0xDC00 && c <= 0xDFFF; }

void appendCodepointUtf16(uint32_t cp, std::wstring &out) {
    if (cp <= 0xFFFF) {
        out.push_back((wchar_t)cp);
    } else if (cp <= 0x10FFFF) {
        cp -= 0x10000;
        out.push_back((wchar_t)(0xD800 | (cp >> 10)));
        out.push_back((wchar_t)(0xDC00 | (cp & 0x3FF)));
    }
}

struct CompactTrie {
    struct BuildNode {
        int firstEdge = -1;
        uint32_t repOff = 0;
        uint16_t repLen = 0;
    };
    struct BuildEdge {
        wchar_t ch = 0;
        int child = -1;
        int nextEdge = -1;
    };
    struct FlatNode {
        uint32_t edgeStart = 0;
        uint16_t edgeCount = 0;
        uint16_t repLen = 0;
        uint32_t repOff = 0;
    };
    struct FlatEdge {
        wchar_t ch = 0;
        int child = -1;
    };

    std::vector<int> rootNext;
    std::vector<BuildNode> buildNodes;
    std::vector<BuildEdge> buildEdges;
    std::vector<FlatNode> flatNodes;
    std::vector<FlatEdge> flatEdges;
    std::wstring repPool;
    bool finalized = false;

    void reset(size_t reserveNodes = 0) {
        rootNext.assign(65536, -1);
        buildNodes.clear();
        buildEdges.clear();
        flatNodes.clear();
        flatEdges.clear();
        repPool.clear();
        finalized = false;
        if (reserveNodes > 0) {
            buildNodes.reserve(reserveNodes);
            buildEdges.reserve(reserveNodes);
            repPool.reserve(reserveNodes * 3);
        }
    }

    bool empty() const {
        return finalized ? flatNodes.empty() : buildNodes.empty();
    }

    void insert(const std::wstring &key, const std::wstring &val) {
        if (key.empty() || val.empty() || val.size() > 65535) return;
        if (rootNext.empty()) rootNext.assign(65536, -1);
        int cur = -1;
        for (wchar_t ch : key) {
            if (cur < 0) {
                int nxt = rootNext[(unsigned short)ch];
                if (nxt < 0) {
                    nxt = (int)buildNodes.size();
                    buildNodes.emplace_back();
                    rootNext[(unsigned short)ch] = nxt;
                }
                cur = nxt;
            } else {
                int e = buildNodes[cur].firstEdge;
                int nxt = -1;
                while (e >= 0) {
                    if (buildEdges[e].ch == ch) {
                        nxt = buildEdges[e].child;
                        break;
                    }
                    e = buildEdges[e].nextEdge;
                }
                if (nxt < 0) {
                    nxt = (int)buildNodes.size();
                    int newEdge = (int)buildEdges.size();
                    buildEdges.push_back({ ch, nxt, buildNodes[cur].firstEdge });
                    buildNodes[cur].firstEdge = newEdge;
                    buildNodes.emplace_back();
                }
                cur = nxt;
            }
        }
        uint32_t off = (uint32_t)repPool.size();
        repPool.append(val);
        buildNodes[cur].repOff = off;
        buildNodes[cur].repLen = (uint16_t)val.size();
    }

    void finalize() {
        const size_t nNodes = buildNodes.size();
        flatNodes.resize(nNodes);
        flatEdges.clear();
        flatEdges.reserve(buildEdges.size());

        std::vector<FlatEdge> tmp;
        for (size_t i = 0; i < nNodes; ++i) {
            const BuildNode &bn = buildNodes[i];
            tmp.clear();
            for (int e = bn.firstEdge; e >= 0; e = buildEdges[e].nextEdge) {
                tmp.push_back({ buildEdges[e].ch, buildEdges[e].child });
            }
            if (tmp.size() > 1) {
                std::sort(tmp.begin(), tmp.end(), [](const FlatEdge &a, const FlatEdge &b) {
                    return a.ch < b.ch;
                });
            }
            FlatNode &fn = flatNodes[i];
            fn.edgeStart = (uint32_t)flatEdges.size();
            fn.edgeCount = (uint16_t)tmp.size();
            fn.repOff = bn.repOff;
            fn.repLen = bn.repLen;
            flatEdges.insert(flatEdges.end(), tmp.begin(), tmp.end());
        }
        buildNodes.clear();
        buildNodes.shrink_to_fit();
        buildEdges.clear();
        buildEdges.shrink_to_fit();
        finalized = true;
    }

    int findChildFlat(const FlatNode &fn, wchar_t ch) const {
        if (fn.edgeCount == 0) return -1;
        const FlatEdge *base = flatEdges.data() + fn.edgeStart;
        if (fn.edgeCount <= 8) {
            for (uint16_t i = 0; i < fn.edgeCount; ++i) {
                if (base[i].ch == ch) return base[i].child;
            }
            return -1;
        }
        uint16_t lo = 0, hi = fn.edgeCount;
        while (lo < hi) {
            uint16_t mid = (uint16_t)(lo + ((hi - lo) >> 1));
            if (base[mid].ch < ch) lo = (uint16_t)(mid + 1);
            else hi = mid;
        }
        if (lo < fn.edgeCount && base[lo].ch == ch) return base[lo].child;
        return -1;
    }

    inline bool longestMatch(const wchar_t *data, size_t n, size_t pos,
                             size_t &outMatchLen, uint32_t &outRepOff, uint16_t &outRepLen) const {
        if (flatNodes.empty()) return false;
        int nodeIdx = rootNext[(unsigned short)data[pos]];
        if (nodeIdx < 0) return false;
        size_t bestLen = 0;
        uint32_t bestOff = 0;
        uint16_t bestRepLen = 0;
        size_t curPos = pos;
        while (nodeIdx >= 0) {
            const FlatNode &nd = flatNodes[nodeIdx];
            if (nd.repLen > 0) {
                bestLen = curPos - pos + 1;
                bestOff = nd.repOff;
                bestRepLen = nd.repLen;
            }
            curPos++;
            if (curPos >= n || nd.edgeCount == 0) break;
            nodeIdx = findChildFlat(nd, data[curPos]);
        }
        if (bestLen > 0) {
            outMatchLen = bestLen;
            outRepOff = bestOff;
            outRepLen = bestRepLen;
            return true;
        }
        return false;
    }
};

struct BuiltinDictEngine {
    bool loaded = false;
    BuiltinDictStats stats{};
    std::array<wchar_t, 65536> t2sBmp{};
    std::array<wchar_t, 65536> s2tBmp{};
    CompactTrie t2sTrie;
    CompactTrie s2tTrie;

    // Cached custom .csr overlays
    uint64_t cachedT2sCustomRev = 0;
    CompactTrie cachedT2sCustomTrie;
    uint64_t cachedS2tCustomRev = 0;
    CompactTrie cachedS2tCustomTrie;

    bool loadFromBuffer(const uint8_t *buf, size_t size) {
        if (!buf || size < 24) return false;
        if (buf[0] != 'T' || buf[1] != 'P' || buf[2] != 'C' || buf[3] != 'C') return false;

        auto readU32 = [&](size_t &off, uint32_t &out) -> bool {
            if (off + 4 > size) return false;
            std::memcpy(&out, buf + off, 4);
            off += 4;
            return true;
        };
        auto readU16 = [&](size_t &off, uint16_t &out) -> bool {
            if (off + 2 > size) return false;
            std::memcpy(&out, buf + off, 2);
            off += 2;
            return true;
        };
        auto readU8 = [&](size_t &off, uint8_t &out) -> bool {
            if (off + 1 > size) return false;
            out = buf[off++];
            return true;
        };

        size_t off = 4;
        uint32_t version = 0, tc = 0, sc = 0, tp = 0, sp = 0;
        if (!readU32(off, version) || version != 1) return false;
        if (!readU32(off, tc) || !readU32(off, sc) || !readU32(off, tp) || !readU32(off, sp)) return false;

        t2sBmp.fill(0);
        s2tBmp.fill(0);
        t2sTrie.reset((size_t)tp * 2 + 1024);
        s2tTrie.reset((size_t)sp * 2 + 2048);

        auto loadCharSection = [&](uint32_t count, std::array<wchar_t, 65536> &bmp, CompactTrie &trie) -> bool {
            std::wstring key, val;
            for (uint32_t i = 0; i < count; ++i) {
                uint32_t srcCp = 0, dstCp = 0;
                if (!readU32(off, srcCp) || !readU32(off, dstCp)) return false;
                if (srcCp <= 0xFFFF && dstCp <= 0xFFFF) {
                    bmp[srcCp] = (wchar_t)dstCp;
                } else {
                    key.clear();
                    val.clear();
                    appendCodepointUtf16(srcCp, key);
                    appendCodepointUtf16(dstCp, val);
                    trie.insert(key, val);
                }
            }
            return true;
        };

        auto loadPhraseSection = [&](uint32_t count, const std::array<wchar_t, 65536> &bmp, CompactTrie &trie) -> bool {
            std::wstring prevKey, key, val;
            for (uint32_t i = 0; i < count; ++i) {
                uint8_t prefixLen = 0, suffixLen = 0;
                if (!readU8(off, prefixLen) || !readU8(off, suffixLen)) return false;
                if (prefixLen > prevKey.size()) return false;
                key.assign(prevKey.data(), prefixLen);
                key.resize((size_t)prefixLen + suffixLen);
                for (uint8_t j = 0; j < suffixLen; ++j) {
                    uint16_t u = 0;
                    if (!readU16(off, u)) return false;
                    key[(size_t)prefixLen + j] = (wchar_t)u;
                }
                uint8_t diffCount = 0;
                if (!readU8(off, diffCount)) return false;
                if (diffCount == 255) {
                    uint8_t valLen = 0;
                    if (!readU8(off, valLen)) return false;
                    val.resize(valLen);
                    for (uint8_t j = 0; j < valLen; ++j) {
                        uint16_t u = 0;
                        if (!readU16(off, u)) return false;
                        val[j] = (wchar_t)u;
                    }
                } else {
                    val.resize(key.size());
                    for (size_t j = 0; j < key.size(); ++j) {
                        wchar_t c = key[j];
                        wchar_t mapped = bmp[(unsigned short)c];
                        val[j] = mapped ? mapped : c;
                    }
                    for (uint8_t d = 0; d < diffCount; ++d) {
                        uint8_t pos = 0;
                        uint16_t vu = 0;
                        if (!readU8(off, pos) || !readU16(off, vu)) return false;
                        if (pos >= val.size()) return false;
                        val[pos] = (wchar_t)vu;
                    }
                }
                trie.insert(key, val);
                prevKey = key;
            }
            return true;
        };

        if (!loadCharSection(tc, t2sBmp, t2sTrie)) return false;
        if (!loadCharSection(sc, s2tBmp, s2tTrie)) return false;
        if (!loadPhraseSection(tp, t2sBmp, t2sTrie)) return false;
        if (!loadPhraseSection(sp, s2tBmp, s2tTrie)) return false;

        t2sTrie.finalize();
        s2tTrie.finalize();

        stats.t2sChars = (int)tc;
        stats.s2tChars = (int)sc;
        stats.t2sPhrases = (int)tp;
        stats.s2tPhrases = (int)sp;
        loaded = true;
        return true;
    }

    bool ensureLoaded() {
        if (loaded) return true;
        HMODULE hMod = GetModuleHandleW(nullptr);
        HRSRC hRes = FindResourceW(hMod, L"IDR_CHINESE_DICT", RT_RCDATA);
        if (!hRes) return false;
        HGLOBAL hMem = LoadResource(hMod, hRes);
        if (!hMem) return false;
        const void *ptr = LockResource(hMem);
        DWORD sz = SizeofResource(hMod, hRes);
        if (!ptr || sz == 0) return false;
        return loadFromBuffer(reinterpret_cast<const uint8_t *>(ptr), (size_t)sz);
    }

    const CompactTrie *getCustomTrie(const CsrDictionary &customDict, bool isT2s) {
        const auto &rules = isT2s ? customDict.t2sRules : customDict.s2tRules;
        if (rules.empty() || customDict.revision == 0) return nullptr;
        uint64_t &cachedRev = isT2s ? cachedT2sCustomRev : cachedS2tCustomRev;
        CompactTrie &cachedTrie = isT2s ? cachedT2sCustomTrie : cachedS2tCustomTrie;
        if (cachedRev != customDict.revision) {
            cachedTrie.reset(rules.size() * 2 + 16);
            for (const auto &r : rules) {
                cachedTrie.insert(r.first, r.second);
            }
            cachedTrie.finalize();
            cachedRev = customDict.revision;
        }
        return &cachedTrie;
    }

    std::wstring convert(const std::wstring &input, bool isT2s, const CsrDictionary &customDict) {
        if (input.empty()) return input;
        ensureLoaded();

        const CompactTrie &baseTrie = isT2s ? t2sTrie : s2tTrie;
        const std::array<wchar_t, 65536> &bmp = isT2s ? t2sBmp : s2tBmp;
        const CompactTrie *customTrie = getCustomTrie(customDict, isT2s);

        std::wstring out;
        out.reserve(input.size() + 32);
        const wchar_t *data = input.data();
        const size_t n = input.size();
        size_t pos = 0;

        while (pos < n) {
            size_t customLen = 0, baseLen = 0;
            uint32_t customOff = 0, baseOff = 0;
            uint16_t customRepLen = 0, baseRepLen = 0;

            bool hasCustom = customTrie && customTrie->longestMatch(data, n, pos, customLen, customOff, customRepLen);
            bool hasBase = baseTrie.longestMatch(data, n, pos, baseLen, baseOff, baseRepLen);

            if (hasCustom && (!hasBase || customLen >= baseLen)) {
                out.append(customTrie->repPool.data() + customOff, customRepLen);
                pos += customLen;
            } else if (hasBase) {
                out.append(baseTrie.repPool.data() + baseOff, baseRepLen);
                pos += baseLen;
            } else {
                wchar_t c = data[pos];
                if (isHighSurrogate(c) && pos + 1 < n && isLowSurrogate(data[pos + 1])) {
                    out.push_back(c);
                    out.push_back(data[pos + 1]);
                    pos += 2;
                } else {
                    wchar_t mapped = bmp[(unsigned short)c];
                    out.push_back(mapped ? mapped : c);
                    pos += 1;
                }
            }
        }
        return out;
    }
};

BuiltinDictEngine &builtinEngine() {
    static BuiltinDictEngine engine;
    return engine;
}

uint64_t nextCustomDictRevision() {
    static uint64_t rev = 0;
    return ++rev;
}

bool isStrictValidUtf8(const unsigned char *p, size_t len) {
    size_t i = 0;
    bool hasMultibyte = false;
    while (i < len) {
        unsigned char b = p[i];
        if (b == 0) return false;
        if (b < 0x80) { i++; continue; }
        int extra = 0;
        if ((b & 0xE0) == 0xC0) { if (b < 0xC2) return false; extra = 1; }
        else if ((b & 0xF0) == 0xE0) { extra = 2; }
        else if ((b & 0xF8) == 0xF0) { if (b > 0xF4) return false; extra = 3; }
        else return false;
        if (i + extra >= len) break;
        for (int k = 1; k <= extra; ++k) {
            if ((p[i + k] & 0xC0) != 0x80) return false;
        }
        if (extra == 2) {
            if (b == 0xE0 && p[i + 1] < 0xA0) return false;
            if (b == 0xED && p[i + 1] >= 0xA0) return false;
        } else if (extra == 3) {
            if (b == 0xF0 && p[i + 1] < 0x90) return false;
            if (b == 0xF4 && p[i + 1] >= 0x90) return false;
        }
        hasMultibyte = true;
        i += (size_t)extra + 1;
    }
    return hasMultibyte;
}

std::wstring decodeWithCodePage(const char *data, int len, UINT cp) {
    if (len <= 0) return {};
    int wlen = MultiByteToWideChar(cp, 0, data, len, nullptr, 0);
    if (wlen <= 0) return {};
    std::wstring ws((size_t)wlen, L'\0');
    MultiByteToWideChar(cp, 0, data, len, &ws[0], wlen);
    return ws;
}

std::string encodeWithCodePage(const std::wstring &text, UINT cp) {
    if (text.empty()) return {};
    int need = WideCharToMultiByte(cp, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    if (need <= 0) return {};
    std::string out((size_t)need, '\0');
    WideCharToMultiByte(cp, 0, text.c_str(), (int)text.size(), &out[0], need, nullptr, nullptr);
    return out;
}

std::vector<std::wstring_view> splitLineViews(const std::wstring &text, std::wstring &lineEnding) {
    lineEnding = (text.find(L"\r\n") != std::wstring::npos) ? L"\r\n" : L"\n";
    std::vector<std::wstring_view> lines;
    lines.reserve(text.size() / 24 + 16);
    const wchar_t *base = text.data();
    size_t start = 0;
    const size_t n = text.size();
    for (size_t i = 0; i < n; ++i) {
        if (base[i] == L'\n') {
            size_t end = (i > start && base[i - 1] == L'\r') ? (i - 1) : i;
            lines.emplace_back(base + start, end - start);
            start = i + 1;
        } else if (base[i] == L'\r' && (i + 1 >= n || base[i + 1] != L'\n')) {
            lines.emplace_back(base + start, i - start);
            start = i + 1;
        }
    }
    lines.emplace_back(base + start, n - start);
    return lines;
}

std::wstring joinLineViews(const std::vector<std::wstring_view> &lines, const std::wstring &sep) {
    if (lines.empty()) return {};
    size_t total = 0;
    for (const auto &l : lines) total += l.size() + sep.size();
    std::wstring out;
    out.reserve(total);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out.append(sep);
        out.append(lines[i].data(), lines[i].size());
    }
    return out;
}

std::vector<std::wstring> splitLines(const std::wstring &text, std::wstring &lineEnding) {
    lineEnding = (text.find(L"\r\n") != std::wstring::npos) ? L"\r\n" : L"\n";
    std::vector<std::wstring> lines;
    size_t start = 0;
    const size_t n = text.size();
    for (size_t i = 0; i < n; ++i) {
        if (text[i] == L'\n') {
            size_t end = (i > start && text[i - 1] == L'\r') ? (i - 1) : i;
            lines.emplace_back(text.substr(start, end - start));
            start = i + 1;
        } else if (text[i] == L'\r' && (i + 1 >= n || text[i + 1] != L'\n')) {
            lines.emplace_back(text.substr(start, i - start));
            start = i + 1;
        }
    }
    lines.emplace_back(text.substr(start));
    return lines;
}

std::wstring joinLines(const std::vector<std::wstring> &lines, const std::wstring &sep) {
    if (lines.empty()) return {};
    size_t total = 0;
    for (const auto &l : lines) total += l.size() + sep.size();
    std::wstring out;
    out.reserve(total);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out.append(sep);
        out.append(lines[i]);
    }
    return out;
}

inline bool isBlankChar(wchar_t c) {
    return c == L' ' || c == L'\t' || c == 0x3000;
}

inline bool isIllegalControlChar(wchar_t c) {
    unsigned short u = (unsigned short)c;
    return (u <= 0x08) || u == 0x0B || u == 0x0C || (u >= 0x0E && u <= 0x1F) || u == 0x7F;
}

bool isBlankLine(const std::wstring &s) {
    for (wchar_t c : s) {
        if (!isBlankChar(c)) return false;
    }
    return true;
}

std::wstring trimSpaces(const std::wstring &s, bool left, bool right) {
    size_t l = 0, r = s.size();
    if (left) {
        while (l < r && isBlankChar(s[l])) l++;
    }
    if (right) {
        while (r > l && isBlankChar(s[r - 1])) r--;
    }
    return s.substr(l, r - l);
}

std::wstring toLowerCopy(const std::wstring &s) {
    std::wstring r = s;
    for (wchar_t &c : r) {
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    }
    return r;
}

std::wstring getFileNameOnly(const std::wstring &path) {
    size_t p = path.find_last_of(L"\\/");
    return (p == std::wstring::npos) ? path : path.substr(p + 1);
}

std::wstring sanitizeFilePart(const std::wstring &s) {
    std::wstring out;
    out.reserve(std::min((size_t)40, s.size()));
    for (wchar_t c : s) {
        if (out.size() >= 40) break;
        if (c < 0x20 || c == L'\\' || c == L'/' || c == L':' || c == L'*' ||
            c == L'?' || c == L'"' || c == L'<' || c == L'>' || c == L'|') {
            out.push_back(L'_');
        } else {
            out.push_back(c);
        }
    }
    while (!out.empty() && (out.back() == L' ' || out.back() == L'.')) out.pop_back();
    return out.empty() ? L"part" : out;
}

void replaceAllInPlace(std::wstring &s, const std::wstring &from, const std::wstring &to) {
    if (from.empty()) return;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::wstring::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
}

} // namespace

std::wstring encodingName(Encoding enc) {
    switch (enc) {
    case Encoding::Auto:    return L"自动检测";
    case Encoding::Utf8:    return L"UTF-8";
    case Encoding::Utf8Bom: return L"UTF-8 BOM";
    case Encoding::Gbk:     return L"ANSI (GBK)";
    case Encoding::Gb18030: return L"GB18030";
    case Encoding::Big5:    return L"Big5";
    case Encoding::Utf16Le: return L"UTF-16 LE";
    case Encoding::Utf16Be: return L"UTF-16 BE";
    }
    return L"UTF-8";
}

bool readFileBytes(const std::wstring &path, std::string &outBytes) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 512LL * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }
    outBytes.resize((size_t)sz.QuadPart);
    size_t totalRead = 0;
    while (totalRead < outBytes.size()) {
        DWORD chunk = (DWORD)std::min((size_t)(16 * 1024 * 1024), outBytes.size() - totalRead);
        DWORD got = 0;
        if (!ReadFile(h, &outBytes[totalRead], chunk, &got, nullptr) || got == 0) break;
        totalRead += got;
    }
    outBytes.resize(totalRead);
    CloseHandle(h);
    return true;
}

bool writeFileBytes(const std::wstring &path, const std::string &bytes) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    size_t written = 0;
    bool ok = true;
    while (written < bytes.size()) {
        DWORD chunk = (DWORD)std::min((size_t)(16 * 1024 * 1024), bytes.size() - written);
        DWORD put = 0;
        if (!WriteFile(h, bytes.data() + written, chunk, &put, nullptr)) { ok = false; break; }
        written += put;
    }
    CloseHandle(h);
    return ok;
}

Encoding detectEncoding(const std::string &data) {
    const size_t n = data.size();
    const auto *p = reinterpret_cast<const unsigned char *>(data.data());
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) return Encoding::Utf8Bom;
    if (n >= 2 && p[0] == 0xFF && p[1] == 0xFE) return Encoding::Utf16Le;
    if (n >= 2 && p[0] == 0xFE && p[1] == 0xFF) return Encoding::Utf16Be;

    size_t sample = std::min(n, (size_t)32768);
    bool allAscii = true;
    for (size_t i = 0; i < sample; ++i) {
        if (p[i] >= 0x80 || p[i] == 0) { allAscii = false; break; }
    }
    if (allAscii) return Encoding::Utf8;
    if (isStrictValidUtf8(p, sample)) return Encoding::Utf8;

    auto scoreCp = [&](UINT cp) {
        int wlen = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, data.data(), (int)sample, nullptr, 0);
        if (wlen <= 0) return -1;
        std::wstring ws((size_t)wlen, L'\0');
        MultiByteToWideChar(cp, 0, data.data(), (int)sample, &ws[0], wlen);
        int score = 0;
        for (wchar_t c : ws) {
            if (c >= 0x4E00 && c <= 0x9FFF) score += 2;
            else if (c >= 0x20 && c <= 0x7E) score += 1;
        }
        return score;
    };
    int gbkScore = scoreCp(54936);
    int big5Score = scoreCp(950);
    if (big5Score > gbkScore && big5Score > 0) return Encoding::Big5;
    return Encoding::Gbk;
}

std::wstring decodeBytes(const std::string &data, Encoding enc, Encoding *actualEnc) {
    Encoding used = (enc == Encoding::Auto) ? detectEncoding(data) : enc;
    if (actualEnc) *actualEnc = used;

    const size_t n = data.size();
    const auto *p = reinterpret_cast<const unsigned char *>(data.data());
    switch (used) {
    case Encoding::Utf8Bom: {
        size_t skip = (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) ? 3 : 0;
        return decodeWithCodePage(data.data() + skip, (int)(n - skip), CP_UTF8);
    }
    case Encoding::Utf8:
        return decodeWithCodePage(data.data(), (int)n, CP_UTF8);
    case Encoding::Utf16Le: {
        size_t skip = (n >= 2 && p[0] == 0xFF && p[1] == 0xFE) ? 2 : 0;
        size_t wlen = (n - skip) / 2;
        return std::wstring(reinterpret_cast<const wchar_t *>(data.data() + skip), wlen);
    }
    case Encoding::Utf16Be: {
        size_t skip = (n >= 2 && p[0] == 0xFE && p[1] == 0xFF) ? 2 : 0;
        size_t wlen = (n - skip) / 2;
        std::wstring out(wlen, L'\0');
        for (size_t i = 0; i < wlen; ++i) {
            out[i] = (wchar_t)((p[skip + i * 2] << 8) | p[skip + i * 2 + 1]);
        }
        return out;
    }
    case Encoding::Gb18030:
        return decodeWithCodePage(data.data(), (int)n, 54936);
    case Encoding::Big5:
        return decodeWithCodePage(data.data(), (int)n, 950);
    case Encoding::Gbk:
    default:
        return decodeWithCodePage(data.data(), (int)n, 936);
    }
}

std::string encodeText(const std::wstring &text, Encoding enc) {
    switch (enc) {
    case Encoding::Utf8Bom: {
        std::string out("\xEF\xBB\xBF", 3);
        out.append(encodeWithCodePage(text, CP_UTF8));
        return out;
    }
    case Encoding::Utf8:
    case Encoding::Auto:
        return encodeWithCodePage(text, CP_UTF8);
    case Encoding::Utf16Le: {
        std::string out("\xFF\xFE", 2);
        out.append(reinterpret_cast<const char *>(text.data()), text.size() * 2);
        return out;
    }
    case Encoding::Utf16Be: {
        std::string out("\xFE\xFF", 2);
        out.reserve(2 + text.size() * 2);
        for (wchar_t c : text) {
            out.push_back((char)((c >> 8) & 0xFF));
            out.push_back((char)(c & 0xFF));
        }
        return out;
    }
    case Encoding::Gb18030:
        return encodeWithCodePage(text, 54936);
    case Encoding::Big5:
        return encodeWithCodePage(text, 950);
    case Encoding::Gbk:
    default:
        return encodeWithCodePage(text, 936);
    }
}

BuiltinDictStats getBuiltinDictStats() {
    auto &eng = builtinEngine();
    eng.ensureLoaded();
    return eng.stats;
}

bool initBuiltinDictFromBuffer(const void *data, size_t size) {
    return builtinEngine().loadFromBuffer(reinterpret_cast<const uint8_t *>(data), size);
}

CsrDictionary createEmptyCustomDictionary() {
    CsrDictionary d;
    d.revision = 0;
    return d;
}

bool loadCsrFile(const std::wstring &filePath, CsrDictionary &outDict, std::wstring &errMsg) {
    std::string raw;
    if (!readFileBytes(filePath, raw)) {
        errMsg = L"无法打开词库文件";
        return false;
    }
    std::wstring content = decodeBytes(raw, Encoding::Auto);
    std::wstring le;
    auto lines = splitLines(content, le);

    CsrDictionary dict;
    dict.name = getFileNameOnly(filePath);
    for (const auto &rawLine : lines) {
        std::wstring line = trimSpaces(rawLine, true, true);
        if (line.empty() || line[0] == L'#' || line[0] == L';' || line.rfind(L"//", 0) == 0) continue;
        std::wstring src, dst;
        size_t tab = line.find(L'\t');
        size_t arrow = line.find(L"->");
        size_t eq = line.find(L'=');
        if (tab != std::wstring::npos && tab > 0) {
            src = line.substr(0, tab);
            dst = line.substr(tab + 1);
        } else if (arrow != std::wstring::npos && arrow > 0) {
            src = trimSpaces(line.substr(0, arrow), true, true);
            dst = trimSpaces(line.substr(arrow + 2), true, true);
        } else if (eq != std::wstring::npos && eq > 0) {
            src = line.substr(0, eq);
            dst = line.substr(eq + 1);
        } else continue;
        if (src.empty() || dst.empty()) continue;
        dict.t2sRules.emplace_back(src, dst);
        dict.s2tRules.emplace_back(dst, src);
        if (src.size() > 1) dict.phraseCount++;
        else dict.charCount++;
    }
    if (dict.t2sRules.empty()) {
        errMsg = L"未解析到有效规则（支持 TSV、A=B 或 A->B）";
        return false;
    }
    dict.revision = nextCustomDictRevision();
    outDict = std::move(dict);
    return true;
}

std::wstring convertTradToSimp(const std::wstring &text, bool convertQuotes, const CsrDictionary &customDict) {
    std::wstring ws = builtinEngine().convert(text, true, customDict);
    if (convertQuotes) {
        for (wchar_t &c : ws) {
            if (c == 0x300C) c = 0x201C;
            else if (c == 0x300D) c = 0x201D;
            else if (c == 0x300E) c = 0x2018;
            else if (c == 0x300F) c = 0x2019;
        }
    }
    return ws;
}

std::wstring convertSimpToTrad(const std::wstring &text, bool convertQuotes, const CsrDictionary &customDict) {
    std::wstring ws = builtinEngine().convert(text, false, customDict);
    if (convertQuotes) {
        for (wchar_t &c : ws) {
            if (c == 0x201C) c = 0x300C;
            else if (c == 0x201D) c = 0x300D;
            else if (c == 0x2018) c = 0x300E;
            else if (c == 0x2019) c = 0x300F;
        }
    }
    return ws;
}

std::wstring smartParagraphReflow(const std::wstring &text) {
    std::wstring cleaned = stripControlChars(text);
    std::wstring le;
    auto lines = splitLines(cleaned, le);

    auto visualWidth = [](const std::wstring &s) -> int {
        int w = 0;
        for (wchar_t c : s) w += (c < 0x80) ? 1 : 2;
        return w;
    };

    auto hasIndent = [](const std::wstring &raw) -> bool {
        if (raw.empty()) return false;
        if (raw[0] == 0x3000 || raw[0] == L'\t') return true;
        if (raw.size() >= 2 && raw[0] == L' ' && raw[1] == L' ') return true;
        return false;
    };

    auto isParaEnd = [](wchar_t c) -> bool {
        return c == 0x3002 || c == 0xFF01 || c == 0xFF1F || c == 0x201D ||
               c == 0x300D || c == 0x2026 || c == L'.' || c == L'!' || c == L'?';
    };

    // Pre-trim lines and gather visual widths to estimate full-line width
    struct LineInfo {
        std::wstring trimmed;
        int width = 0;
        bool indented = false;
        bool blank = true;
    };

    std::vector<LineInfo> infos;
    infos.reserve(lines.size());
    std::vector<int> widths;
    widths.reserve(lines.size());

    for (const auto &raw : lines) {
        LineInfo li;
        li.indented = hasIndent(raw);
        li.trimmed = trimSpaces(raw, true, true);
        li.blank = li.trimmed.empty();
        li.width = visualWidth(li.trimmed);
        if (!li.blank) widths.push_back(li.width);
        infos.push_back(std::move(li));
    }

    int typicalW = 0;
    if (!widths.empty()) {
        std::sort(widths.begin(), widths.end());
        typicalW = widths[(widths.size() - 1) * 3 / 4]; // 75th percentile line width
    }
    int shortLineThreshold = (typicalW >= 20) ? (typicalW * 85 / 100) : 0;

    std::vector<std::wstring> paras;
    std::wstring cur;
    int prevLineWidth = 0;

    for (size_t i = 0; i < infos.size(); ++i) {
        const auto &li = infos[i];
        if (li.blank) {
            if (!cur.empty()) {
                paras.push_back(L"\u3000\u3000" + cur);
                cur.clear();
            }
            prevLineWidth = 0;
            continue;
        }

        bool startNewPara = false;
        if (!cur.empty()) {
            if (li.indented) {
                // Next line explicitly starts with indentation -> new paragraph
                startNewPara = true;
            } else if (shortLineThreshold > 0 && prevLineWidth < shortLineThreshold &&
                       (isParaEnd(cur.back()) || prevLineWidth < typicalW * 55 / 100)) {
                // Previous line was noticeably shorter than a full line and ended a sentence/heading
                startNewPara = true;
            }
        }

        if (startNewPara) {
            paras.push_back(L"\u3000\u3000" + cur);
            cur = li.trimmed;
        } else {
            cur.append(li.trimmed);
        }
        prevLineWidth = li.width;
    }

    if (!cur.empty()) {
        paras.push_back(L"\u3000\u3000" + cur);
    }
    return joinLines(paras, le + le);
}

std::wstring removeEmptyLines(const std::wstring &text) {
    std::wstring le;
    auto lines = splitLines(text, le);
    std::vector<std::wstring> out;
    out.reserve(lines.size());
    for (const auto &l : lines) {
        if (!isBlankLine(l)) out.push_back(l);
    }
    return joinLines(out, le);
}

std::wstring mergeEmptyLines(const std::wstring &text) {
    std::wstring le;
    auto lines = splitLines(text, le);
    std::vector<std::wstring> out;
    out.reserve(lines.size());
    bool prevBlank = false;
    for (const auto &l : lines) {
        bool blank = isBlankLine(l);
        if (blank && prevBlank) continue;
        prevBlank = blank;
        out.push_back(blank ? std::wstring() : l);
    }
    return joinLines(out, le);
}

std::wstring trimLines(const std::wstring &text, bool trimStart, bool trimEnd) {
    std::wstring le;
    auto lines = splitLines(text, le);
    for (auto &l : lines) l = trimSpaces(l, trimStart, trimEnd);
    return joinLines(lines, le);
}

std::wstring stripControlChars(const std::wstring &text, size_t *outRemoved) {
    if (outRemoved) *outRemoved = 0;
    if (text.empty()) return text;

    const wchar_t *p = text.data();
    const size_t n = text.size();

    // Fast scan: if no illegal control chars exist, avoid allocating a copy
    size_t firstBad = n;
    for (size_t i = 0; i < n; ++i) {
        if (isIllegalControlChar(p[i])) {
            firstBad = i;
            break;
        }
    }
    if (firstBad == n) return text;

    std::wstring out;
    out.resize(n);
    wchar_t *dst = &out[0];
    if (firstBad > 0) {
        std::memcpy(dst, p, firstBad * sizeof(wchar_t));
    }
    size_t w = firstBad;
    size_t removed = 0;
    for (size_t i = firstBad; i < n; ++i) {
        wchar_t c = p[i];
        if (isIllegalControlChar(c)) {
            removed++;
        } else {
            dst[w++] = c;
        }
    }
    out.resize(w);
    if (outRemoved) *outRemoved = removed;
    return out;
}

std::wstring stripHtmlTags(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size());
    bool inTag = false;
    const size_t n = text.size();
    for (size_t i = 0; i < n; ++i) {
        wchar_t c = text[i];
        if (c == L'<') {
            std::wstring sub = toLowerCopy(text.substr(i, std::min((size_t)6, n - i)));
            if (sub.rfind(L"<br", 0) == 0 || sub.rfind(L"</p>", 0) == 0 || sub.rfind(L"</div>", 0) == 0) {
                out.append(L"\r\n");
            }
            inTag = true;
            continue;
        }
        if (inTag) {
            if (c == L'>') inTag = false;
            continue;
        }
        out.push_back(c);
    }
    replaceAllInPlace(out, L"&nbsp;", L" ");
    replaceAllInPlace(out, L"&lt;", L"<");
    replaceAllInPlace(out, L"&gt;", L">");
    replaceAllInPlace(out, L"&amp;", L"&");
    replaceAllInPlace(out, L"&quot;", L"\"");
    replaceAllInPlace(out, L"&#39;", L"'");
    return out;
}

std::wstring convertLineEndings(const std::wstring &text, bool toCrlf) {
    std::wstring le;
    auto lines = splitLines(text, le);
    return joinLines(lines, toCrlf ? L"\r\n" : L"\n");
}

std::wstring fullWidthToHalfWidth(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size());
    for (wchar_t c : text) {
        if (c == 0x3000) out.push_back(L' ');
        else if (c >= 0xFF01 && c <= 0xFF5E) out.push_back((wchar_t)(c - 0xFEE0));
        else out.push_back(c);
    }
    return out;
}

std::wstring halfWidthToFullWidth(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size());
    for (wchar_t c : text) {
        if (c == L' ') out.push_back(0x3000);
        else if (c >= 0x21 && c <= 0x7E) out.push_back((wchar_t)(c + 0xFEE0));
        else out.push_back(c);
    }
    return out;
}

std::wstring punctEnToCn(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size());
    bool openDq = true, openSq = true;
    for (wchar_t c : text) {
        switch (c) {
        case L',': out.push_back(0xFF0C); break;
        case L'.': out.push_back(0x3002); break;
        case L'!': out.push_back(0xFF01); break;
        case L'?': out.push_back(0xFF1F); break;
        case L':': out.push_back(0xFF1A); break;
        case L';': out.push_back(0xFF1B); break;
        case L'(': out.push_back(0xFF08); break;
        case L')': out.push_back(0xFF09); break;
        case L'[': out.push_back(0x3010); break;
        case L']': out.push_back(0x3011); break;
        case L'"': out.push_back(openDq ? 0x201C : 0x201D); openDq = !openDq; break;
        case L'\'': out.push_back(openSq ? 0x2018 : 0x2019); openSq = !openSq; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

std::wstring punctCnToEn(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size());
    for (wchar_t c : text) {
        switch (c) {
        case 0xFF0C: case 0x3001: out.push_back(L','); break;
        case 0x3002: out.push_back(L'.'); break;
        case 0xFF01: out.push_back(L'!'); break;
        case 0xFF1F: out.push_back(L'?'); break;
        case 0xFF1A: out.push_back(L':'); break;
        case 0xFF1B: out.push_back(L';'); break;
        case 0xFF08: out.push_back(L'('); break;
        case 0xFF09: out.push_back(L')'); break;
        case 0x3010: out.push_back(L'['); break;
        case 0x3011: out.push_back(L']'); break;
        case 0x201C: case 0x201D: case 0x300C: case 0x300D: out.push_back(L'"'); break;
        case 0x2018: case 0x2019: case 0x300E: case 0x300F: out.push_back(L'\''); break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

std::wstring englishToUpper(const std::wstring &text) {
    std::wstring out = text;
    for (wchar_t &c : out) {
        if (c >= L'a' && c <= L'z') c = (wchar_t)(c - L'a' + L'A');
    }
    return out;
}

std::wstring englishToLower(const std::wstring &text) {
    std::wstring out = text;
    for (wchar_t &c : out) {
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    }
    return out;
}

namespace {

struct LineSpan {
    uint64_t key;
    uint32_t off;
    uint32_t len;
};

struct RawSpan {
    uint32_t off;
    uint32_t len;
};

// Fast single-pass line splitter returning compact (off, len) spans
std::vector<RawSpan> splitRawSpans(const std::wstring &text, std::wstring &lineEnding, size_t *outAsciiHeadCount = nullptr) {
    lineEnding = (text.find(L"\r\n") != std::wstring::npos) ? L"\r\n" : L"\n";
    std::vector<RawSpan> spans;
    spans.reserve(text.size() / 24 + 16);
    const wchar_t *base = text.data();
    const size_t n = text.size();
    size_t start = 0;
    size_t asciiHead = 0;

    auto emit = [&](size_t s, size_t e) {
        uint32_t len = (uint32_t)(e - s);
        if (len > 0 && base[s] <= 0x7F) ++asciiHead;
        spans.push_back({ (uint32_t)s, len });
    };

    for (size_t i = 0; i < n; ++i) {
        wchar_t c = base[i];
        if (c == L'\n') {
            size_t end = (i > start && base[i - 1] == L'\r') ? (i - 1) : i;
            emit(start, end);
            start = i + 1;
        } else if (c == L'\r' && (i + 1 >= n || base[i + 1] != L'\n')) {
            emit(start, i);
            start = i + 1;
        }
    }
    emit(start, n);
    if (outAsciiHeadCount) *outAsciiHeadCount = asciiHead;
    return spans;
}

template <typename SpanT>
std::wstring joinSpans(const wchar_t *base, const std::vector<SpanT> &spans, const std::wstring &sep) {
    if (spans.empty()) return {};
    const size_t sepLen = sep.size();
    size_t total = (spans.size() - 1) * sepLen;
    for (const auto &sp : spans) total += sp.len;

    std::wstring out;
    out.resize(total);
    wchar_t *dst = &out[0];
    const wchar_t *sepData = sep.data();

    for (size_t i = 0; i < spans.size(); ++i) {
        if (i > 0) {
            if (sepLen == 2) {
                dst[0] = sepData[0];
                dst[1] = sepData[1];
                dst += 2;
            } else if (sepLen == 1) {
                dst[0] = sepData[0];
                dst += 1;
            } else if (sepLen > 0) {
                std::memcpy(dst, sepData, sepLen * sizeof(wchar_t));
                dst += sepLen;
            }
        }
        uint32_t len = spans[i].len;
        if (len > 0) {
            std::memcpy(dst, base + spans[i].off, (size_t)len * sizeof(wchar_t));
            dst += len;
        }
    }
    return out;
}

inline uint64_t packKeyAscii8(const wchar_t *p, uint32_t len) {
    uint64_t k = 0;
    uint32_t lim = (len < 8) ? len : 8;
    for (uint32_t i = 0; i < lim; ++i) {
        uint32_t c = (unsigned short)p[i];
        if (c >= 0xFE) {
            k |= (uint64_t)0xFFu << (56 - i * 8);
            break;
        }
        k |= (uint64_t)(c + 1u) << (56 - i * 8);
    }
    return k;
}

inline uint64_t packKeyUnicode4(const wchar_t *p, uint32_t len) {
    uint64_t k = 0;
    if (len >= 4) {
        k = ((uint64_t)(unsigned short)p[0] << 48) |
            ((uint64_t)(unsigned short)p[1] << 32) |
            ((uint64_t)(unsigned short)p[2] << 16) |
            ((uint64_t)(unsigned short)p[3]);
    } else {
        if (len > 0) k |= (uint64_t)(unsigned short)p[0] << 48;
        if (len > 1) k |= (uint64_t)(unsigned short)p[1] << 32;
        if (len > 2) k |= (uint64_t)(unsigned short)p[2] << 16;
    }
    return k;
}

inline void insertionSortByKey(LineSpan *arr, size_t n) {
    for (size_t i = 1; i < n; ++i) {
        LineSpan cur = arr[i];
        size_t j = i;
        while (j > 0 && cur.key < arr[j - 1].key) {
            arr[j] = arr[j - 1];
            --j;
        }
        arr[j] = cur;
    }
}

void msdRadixSortKeys(LineSpan *src, LineSpan *dst, size_t lo, size_t hi, int shift, bool dstIsMain) {
    size_t n = hi - lo;
    if (n <= 64) {
        insertionSortByKey(src + lo, n);
        if (dstIsMain) {
            std::memcpy(dst + lo, src + lo, n * sizeof(LineSpan));
        }
        return;
    }
    if (shift < 0) {
        if (dstIsMain) {
            std::memcpy(dst + lo, src + lo, n * sizeof(LineSpan));
        }
        return;
    }

    uint32_t counts[256] = {};
    const LineSpan *s = src + lo;
    for (size_t i = 0; i < n; ++i) {
        counts[(s[i].key >> shift) & 0xFFu]++;
    }

    // Check if all items fall into a single bucket -> skip scatter!
    int nonEmpty = 0;
    for (int b = 0; b < 256; ++b) {
        if (counts[b] > 0) {
            if (++nonEmpty > 1) break;
        }
    }
    if (nonEmpty <= 1) {
        msdRadixSortKeys(src, dst, lo, hi, shift - 8, dstIsMain);
        return;
    }

    uint32_t offsets[256];
    uint32_t sum = 0;
    for (int b = 0; b < 256; ++b) {
        offsets[b] = sum;
        sum += counts[b];
    }

    LineSpan *d = dst + lo;
    for (size_t i = 0; i < n; ++i) {
        uint32_t bucket = (uint32_t)((s[i].key >> shift) & 0xFFu);
        d[offsets[bucket]++] = s[i];
    }

    // Recurse on each non-empty bucket with src/dst swapped
    size_t cur = lo;
    for (int b = 0; b < 256; ++b) {
        uint32_t c = counts[b];
        if (c == 0) continue;
        if (c == 1) {
            if (!dstIsMain) {
                src[cur] = dst[cur];
            }
        } else {
            msdRadixSortKeys(dst, src, cur, cur + c, shift - 8, !dstIsMain);
        }
        cur += c;
    }
}

std::wstring sortLinesFast(const std::wstring &text, bool descending) {
    if (text.empty()) return text;
    if (text.size() > (size_t)UINT32_MAX) {
        // Fallback for hypothetical >8GB buffers
        std::wstring le;
        auto lines = splitLineViews(text, le);
        if (descending) {
            std::sort(lines.begin(), lines.end(), [](std::wstring_view a, std::wstring_view b) { return a > b; });
        } else {
            std::sort(lines.begin(), lines.end());
        }
        return joinLineViews(lines, le);
    }

    std::wstring le;
    size_t asciiHeadCount = 0;
    auto raw = splitRawSpans(text, le, &asciiHeadCount);
    const size_t n = raw.size();
    if (n <= 1) return text;

    const wchar_t *base = text.data();
    const bool useAscii8 = (asciiHeadCount * 2 >= n);

    std::vector<LineSpan> items(n);
    if (useAscii8) {
        if (descending) {
            for (size_t i = 0; i < n; ++i) {
                items[i] = { ~packKeyAscii8(base + raw[i].off, raw[i].len), raw[i].off, raw[i].len };
            }
        } else {
            for (size_t i = 0; i < n; ++i) {
                items[i] = { packKeyAscii8(base + raw[i].off, raw[i].len), raw[i].off, raw[i].len };
            }
        }
    } else {
        if (descending) {
            for (size_t i = 0; i < n; ++i) {
                items[i] = { ~packKeyUnicode4(base + raw[i].off, raw[i].len), raw[i].off, raw[i].len };
            }
        } else {
            for (size_t i = 0; i < n; ++i) {
                items[i] = { packKeyUnicode4(base + raw[i].off, raw[i].len), raw[i].off, raw[i].len };
            }
        }
    }

    // Release raw spans before allocating scratch buffer to minimize peak RAM
    raw.clear();
    raw.shrink_to_fit();

    if (n <= 64) {
        insertionSortByKey(items.data(), n);
    } else {
        std::vector<LineSpan> scratch(n);
        msdRadixSortKeys(items.data(), scratch.data(), 0, n, 56, false);
    }

    // Resolve any equal-key runs using exact full-line UTF-16 comparison
    auto cmpFullAsc = [base](const LineSpan &a, const LineSpan &b) {
        std::wstring_view va(base + a.off, a.len);
        std::wstring_view vb(base + b.off, b.len);
        return va < vb;
    };
    auto cmpFullDesc = [base](const LineSpan &a, const LineSpan &b) {
        std::wstring_view va(base + a.off, a.len);
        std::wstring_view vb(base + b.off, b.len);
        return va > vb;
    };

    size_t i = 0;
    while (i < n) {
        size_t j = i + 1;
        const uint64_t k = items[i].key;
        while (j < n && items[j].key == k) ++j;
        if (j - i > 1) {
            if (descending) {
                std::sort(items.begin() + i, items.begin() + j, cmpFullDesc);
            } else {
                std::sort(items.begin() + i, items.begin() + j, cmpFullAsc);
            }
        }
        i = j;
    }

    return joinSpans(base, items, le);
}

inline uint64_t fastHashWString(const wchar_t *p, uint32_t len) {
    uint64_t h = 0x9E3779B97F4A7C15ULL ^ ((uint64_t)len * 0xBF58476D1CE4E5B9ULL);
    const uint8_t *b = reinterpret_cast<const uint8_t *>(p);
    size_t bytes = (size_t)len * sizeof(wchar_t);
    size_t i = 0;
    while (i + 8 <= bytes) {
        uint64_t v;
        std::memcpy(&v, b + i, 8);
        h ^= v * 0x94D049BB133111EBULL;
        h = (h << 31) | (h >> 33);
        h *= 0xBF58476D1CE4E5B9ULL;
        i += 8;
    }
    if (i < bytes) {
        uint64_t tail = 0;
        std::memcpy(&tail, b + i, bytes - i);
        h ^= tail * 0x94D049BB133111EBULL;
    }
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBULL;
    h ^= h >> 31;
    return h ? h : 1ULL;
}

} // namespace

std::wstring deduplicateLines(const std::wstring &text) {
    if (text.empty()) return text;
    if (text.size() > (size_t)UINT32_MAX) {
        std::wstring le;
        auto lines = splitLineViews(text, le);
        std::unordered_set<std::wstring_view> seen;
        seen.reserve(lines.size());
        std::vector<std::wstring_view> out;
        out.reserve(lines.size());
        for (const auto &l : lines) {
            if (seen.insert(l).second) out.push_back(l);
        }
        return joinLineViews(out, le);
    }

    std::wstring le;
    auto spans = splitRawSpans(text, le);
    const size_t n = spans.size();
    if (n <= 1) return text;

    // Power-of-2 open-addressing table with load factor <= 0.5
    size_t cap = 16;
    while (cap < n * 2) cap <<= 1;
    const size_t mask = cap - 1;

    struct Slot {
        uint64_t hash = 0;
        uint32_t idxPlus1 = 0;
    };
    std::vector<Slot> table(cap);
    std::vector<RawSpan> out;
    out.reserve(n);

    const wchar_t *base = text.data();
    for (size_t i = 0; i < n; ++i) {
        const RawSpan sp = spans[i];
        const wchar_t *ptr = base + sp.off;
        uint64_t h = fastHashWString(ptr, sp.len);
        size_t pos = (size_t)h & mask;
        bool dup = false;
        while (true) {
            Slot &sl = table[pos];
            if (sl.idxPlus1 == 0) {
                sl.hash = h;
                sl.idxPlus1 = (uint32_t)(i + 1);
                break;
            }
            if (sl.hash == h) {
                const RawSpan &other = spans[sl.idxPlus1 - 1];
                if (other.len == sp.len &&
                    (sp.len == 0 || std::wmemcmp(base + other.off, ptr, sp.len) == 0)) {
                    dup = true;
                    break;
                }
            }
            pos = (pos + 1) & mask;
        }
        if (!dup) out.push_back(sp);
    }

    if (out.size() == n) return text;
    return joinSpans(base, out, le);
}

std::wstring sortLinesAsc(const std::wstring &text) {
    return sortLinesFast(text, false);
}

std::wstring sortLinesDesc(const std::wstring &text) {
    return sortLinesFast(text, true);
}

std::wstring sortLinesByLength(const std::wstring &text) {
    if (text.empty()) return text;
    if (text.size() > (size_t)UINT32_MAX) {
        std::wstring le;
        auto lines = splitLineViews(text, le);
        std::stable_sort(lines.begin(), lines.end(), [](std::wstring_view a, std::wstring_view b) {
            return a.size() < b.size();
        });
        return joinLineViews(lines, le);
    }

    std::wstring le;
    auto spans = splitRawSpans(text, le);
    const size_t n = spans.size();
    if (n <= 1) return text;

    constexpr uint32_t kFastMaxLen = 4096;
    std::vector<uint32_t> counts(kFastMaxLen + 1, 0);
    size_t longCount = 0;
    for (const auto &sp : spans) {
        if (sp.len < kFastMaxLen) counts[sp.len]++;
        else {
            counts[kFastMaxLen]++;
            longCount++;
        }
    }

    std::vector<uint32_t> offsets(kFastMaxLen + 1, 0);
    uint32_t sum = 0;
    for (uint32_t i = 0; i <= kFastMaxLen; ++i) {
        offsets[i] = sum;
        sum += counts[i];
    }

    std::vector<RawSpan> sorted(n);
    for (const auto &sp : spans) {
        uint32_t bucket = (sp.len < kFastMaxLen) ? sp.len : kFastMaxLen;
        sorted[offsets[bucket]++] = sp;
    }

    if (longCount > 1) {
        std::stable_sort(sorted.end() - longCount, sorted.end(), [](const RawSpan &a, const RawSpan &b) {
            return a.len < b.len;
        });
    }

    return joinSpans(text.data(), sorted, le);
}

std::wstring reverseLines(const std::wstring &text) {
    if (text.empty()) return text;
    if (text.size() > (size_t)UINT32_MAX) {
        std::wstring le;
        auto lines = splitLineViews(text, le);
        std::reverse(lines.begin(), lines.end());
        return joinLineViews(lines, le);
    }
    std::wstring le;
    auto spans = splitRawSpans(text, le);
    std::reverse(spans.begin(), spans.end());
    return joinSpans(text.data(), spans, le);
}

std::wstring cleanBrokenTableLines(const std::wstring &text, CleanTableStats *outStats) {
    if (outStats) *outStats = {};
    if (text.empty()) return text;

    const bool useCrlf = (text.find(L"\r\n") != std::wstring::npos);
    const wchar_t *p = text.data();
    const size_t n = text.size();

    auto isAsciiAlnum = [](wchar_t c) {
        return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
    };

    // Pass 1: O(N) RFC-4180 / Excel TSV quoted-cell unwrapping & multiline restoration.
    // Bounded lookahead (max 16 lines / 8192 chars) guarantees stray non-table quotes never swallow the file.
    std::wstring pass1;
    pass1.reserve(n);
    std::wstring cellBuf;
    cellBuf.reserve(256);
    size_t mergedBreaks = 0;

    bool atFieldStart = true;
    size_t i = 0;
    while (i < n) {
        wchar_t c = p[i];
        if (atFieldStart && c == L'"') {
            // Try parsing a properly terminated Excel/TSV quoted field
            size_t j = i + 1;
            size_t nlSeen = 0;
            bool closed = false;
            bool hadEmbeddedCtrl = false;
            cellBuf.clear();

            while (j < n && (j - i) <= 8192 && nlSeen <= 16) {
                wchar_t ch = p[j];
                if (ch == L'"') {
                    if (j + 1 < n && p[j + 1] == L'"') {
                        // Escaped quote "" -> "
                        cellBuf.push_back(L'"');
                        j += 2;
                        continue;
                    }
                    // Valid closing quote must be followed by tab, newline, or EOF
                    if (j + 1 >= n || p[j + 1] == L'\t' || p[j + 1] == L'\r' || p[j + 1] == L'\n') {
                        closed = true;
                        j += 1;
                        break;
                    }
                    // Unescaped internal quote -> abort quoted-cell parse
                    break;
                } else if (ch == L'\r' || ch == L'\n') {
                    if (ch == L'\r' && j + 1 < n && p[j + 1] == L'\n') j += 2;
                    else j += 1;
                    nlSeen++;
                    hadEmbeddedCtrl = true;
                    // Insert single space only if joining two ASCII alphanumeric words
                    if (!cellBuf.empty() && isAsciiAlnum(cellBuf.back()) && j < n && isAsciiAlnum(p[j])) {
                        cellBuf.push_back(L' ');
                    }
                } else if (ch == L'\t') {
                    hadEmbeddedCtrl = true;
                    j += 1;
                } else {
                    cellBuf.push_back(ch);
                    j += 1;
                }
            }

            if (closed) {
                mergedBreaks += nlSeen;
                if (hadEmbeddedCtrl) {
                    size_t l = 0, r = cellBuf.size();
                    while (l < r && isBlankChar(cellBuf[l])) l++;
                    while (r > l && isBlankChar(cellBuf[r - 1])) r--;
                    pass1.append(cellBuf.data() + l, r - l);
                } else {
                    pass1.append(cellBuf);
                }
                i = j;
                atFieldStart = false;
                continue;
            }
        }

        if (c == L'\t') {
            pass1.push_back(L'\t');
            atFieldStart = true;
            i++;
        } else if (c == L'\r') {
            if (i + 1 < n && p[i + 1] == L'\n') i += 2;
            else i += 1;
            if (useCrlf) pass1.append(L"\r\n");
            else pass1.push_back(L'\n');
            atFieldStart = true;
        } else if (c == L'\n') {
            i += 1;
            if (useCrlf) pass1.append(L"\r\n");
            else pass1.push_back(L'\n');
            atFieldStart = true;
        } else {
            pass1.push_back(c);
            atFieldStart = false;
            i++;
        }
    }

    // Pass 2: Drop pure-garbage orphan lines (empty/whitespace-only or only tabs/spaces + lone quote(s))
    std::wstring le;
    auto spans = splitRawSpans(pass1, le);
    const wchar_t *p1 = pass1.data();
    std::vector<RawSpan> cleanSpans;
    cleanSpans.reserve(spans.size());

    size_t removedGarbage = 0;
    for (const auto &sp : spans) {
        bool hasRealContent = false;
        for (uint32_t k = 0; k < sp.len; ++k) {
            wchar_t ch = p1[sp.off + k];
            if (!isBlankChar(ch) && ch != L'"') {
                hasRealContent = true;
                break;
            }
        }
        if (hasRealContent) {
            cleanSpans.push_back(sp);
        } else {
            removedGarbage++;
        }
    }

    if (outStats) {
        outStats->mergedBreaks = mergedBreaks;
        outStats->removedGarbage = removedGarbage;
    }

    return joinSpans(p1, cleanSpans, useCrlf ? L"\r\n" : L"\n");
}

std::wstring filterLines(const std::wstring &text, const std::wstring &pattern,
                         bool isRegex, bool ignoreCase, bool keepMatching, std::wstring &errMsg) {
    errMsg.clear();
    if (pattern.empty()) return text;
    std::wregex re;
    if (isRegex) {
        try {
            auto flags = std::regex_constants::ECMAScript;
            if (ignoreCase) flags |= std::regex_constants::icase;
            re.assign(pattern, flags);
        } catch (const std::regex_error &) {
            errMsg = L"正则表达式语法错误";
            return text;
        }
    }
    std::wstring le;
    auto lines = splitLines(text, le);
    std::vector<std::wstring> out;
    out.reserve(lines.size());
    std::wstring lowPat = ignoreCase ? toLowerCopy(pattern) : pattern;
    for (const auto &l : lines) {
        bool matched = false;
        if (isRegex) matched = std::regex_search(l, re);
        else matched = (ignoreCase ? toLowerCopy(l).find(lowPat) : l.find(pattern)) != std::wstring::npos;
        if (matched == keepMatching) out.push_back(l);
    }
    return joinLines(out, le);
}

int countMatches(const std::wstring &text, const std::wstring &findStr,
                 bool isRegex, bool ignoreCase, std::wstring &errMsg) {
    errMsg.clear();
    if (findStr.empty() || text.empty()) return 0;
    if (isRegex) {
        try {
            auto flags = std::regex_constants::ECMAScript;
            if (ignoreCase) flags |= std::regex_constants::icase;
            std::wregex re(findStr, flags);
            int cnt = 0;
            for (std::wsregex_iterator it(text.begin(), text.end(), re), end; it != end; ++it) cnt++;
            return cnt;
        } catch (const std::regex_error &) {
            errMsg = L"正则表达式语法错误";
            return -1;
        }
    }
    std::wstring hay = ignoreCase ? toLowerCopy(text) : text;
    std::wstring ndl = ignoreCase ? toLowerCopy(findStr) : findStr;
    int cnt = 0;
    size_t pos = 0;
    while ((pos = hay.find(ndl, pos)) != std::wstring::npos) {
        cnt++;
        pos += ndl.size();
    }
    return cnt;
}

bool findNextMatch(const std::wstring &text, const std::wstring &findStr, size_t startPos,
                   bool isRegex, bool ignoreCase, size_t &matchPos, size_t &matchLen, std::wstring &errMsg) {
    errMsg.clear();
    if (findStr.empty() || text.empty()) return false;
    if (startPos > text.size()) startPos = 0;

    if (isRegex) {
        try {
            auto flags = std::regex_constants::ECMAScript;
            if (ignoreCase) flags |= std::regex_constants::icase;
            std::wregex re(findStr, flags);
            std::wsmatch m;
            if (std::regex_search(text.cbegin() + startPos, text.cend(), m, re)) {
                matchPos = startPos + (size_t)m.position();
                matchLen = (size_t)m.length();
                return true;
            }
            if (startPos > 0 && std::regex_search(text.cbegin(), text.cend(), m, re)) {
                matchPos = (size_t)m.position();
                matchLen = (size_t)m.length();
                return true;
            }
            return false;
        } catch (const std::regex_error &) {
            errMsg = L"正则表达式语法错误";
            return false;
        }
    }

    std::wstring hay = ignoreCase ? toLowerCopy(text) : text;
    std::wstring ndl = ignoreCase ? toLowerCopy(findStr) : findStr;
    size_t p = hay.find(ndl, startPos);
    if (p == std::wstring::npos && startPos > 0) p = hay.find(ndl, 0);
    if (p != std::wstring::npos) {
        matchPos = p;
        matchLen = ndl.size();
        return true;
    }
    return false;
}

std::wstring replaceAllText(const std::wstring &text, const std::wstring &findStr, const std::wstring &repStr,
                            bool isRegex, bool ignoreCase, int &repCount, std::wstring &errMsg) {
    repCount = 0;
    errMsg.clear();
    if (findStr.empty() || text.empty()) return text;

    if (isRegex) {
        try {
            auto flags = std::regex_constants::ECMAScript;
            if (ignoreCase) flags |= std::regex_constants::icase;
            std::wregex re(findStr, flags);
            for (std::wsregex_iterator it(text.begin(), text.end(), re), end; it != end; ++it) repCount++;
            if (repCount == 0) return text;
            return std::regex_replace(text, re, repStr);
        } catch (const std::regex_error &) {
            errMsg = L"正则表达式语法错误";
            return text;
        }
    }

    std::wstring hay = ignoreCase ? toLowerCopy(text) : text;
    std::wstring ndl = ignoreCase ? toLowerCopy(findStr) : findStr;
    std::wstring out;
    out.reserve(text.size());
    size_t pos = 0, found = 0;
    while ((found = hay.find(ndl, pos)) != std::wstring::npos) {
        out.append(text, pos, found - pos);
        out.append(repStr);
        pos = found + ndl.size();
        repCount++;
    }
    if (repCount == 0) return text;
    out.append(text, pos, text.size() - pos);
    return out;
}

TextStats computeStats(const std::wstring &text) {
    TextStats st;
    if (text.empty()) return st;

    st.totalLines = 1;
    bool inWord = false;
    bool curLineNonEmpty = false;
    std::unordered_map<wchar_t, size_t> hzFreq;
    hzFreq.reserve(4096);

    for (wchar_t c : text) {
        if (c == L'\r') { inWord = false; continue; }
        if (c == L'\n') {
            if (curLineNonEmpty) st.nonEmptyLines++;
            curLineNonEmpty = false;
            st.totalLines++;
            inWord = false;
            continue;
        }
        st.totalChars++;
        if (!isBlankChar(c)) {
            st.nonWsChars++;
            curLineNonEmpty = true;
        }
        if (c >= 0x4E00 && c <= 0x9FFF) {
            st.cnChars++;
            hzFreq[c]++;
            inWord = false;
        } else if ((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z')) {
            if (!inWord) { st.enWords++; inWord = true; }
        } else {
            inWord = false;
            if (c >= L'0' && c <= L'9') st.digitChars++;
            else if (std::iswpunct(c) || (c >= 0x3000 && c <= 0x303F) || (c >= 0xFF00 && c <= 0xFFEF)) {
                st.punctChars++;
            }
        }
    }
    if (curLineNonEmpty) st.nonEmptyLines++;

    st.utf8Bytes = encodeWithCodePage(text, CP_UTF8).size();
    st.gbkBytes = encodeWithCodePage(text, 936).size();

    std::vector<std::pair<wchar_t, size_t>> freqVec(hzFreq.begin(), hzFreq.end());
    size_t k = std::min((size_t)10, freqVec.size());
    if (k > 0) {
        std::partial_sort(freqVec.begin(), freqVec.begin() + k, freqVec.end(),
            [](const auto &a, const auto &b) { return a.second > b.second; });
        st.topHanzi.assign(freqVec.begin(), freqVec.begin() + k);
    }
    return st;
}

bool mergeFilesToUtf8(const std::vector<std::wstring> &files, const std::wstring &outPath, bool addHeader,
                      size_t &okCount, size_t &totalChars, std::wstring &errMsg) {
    okCount = 0;
    totalChars = 0;
    std::wstring merged;
    for (const auto &path : files) {
        std::string raw;
        if (!readFileBytes(path, raw)) continue;
        std::wstring txt = decodeBytes(raw, Encoding::Auto);
        if (okCount > 0) merged.append(L"\r\n\r\n");
        if (addHeader) {
            merged.append(L"=== " + getFileNameOnly(path) + L" ===\r\n");
        }
        merged.append(txt);
        okCount++;
    }
    totalChars = merged.size();
    if (!writeFileBytes(outPath, encodeText(merged, Encoding::Utf8))) {
        errMsg = L"写入合并文件失败";
        return false;
    }
    return true;
}

bool splitFileToDir(const std::wstring &srcPath, const std::wstring &outDir, bool byChapter, int linesPerPart,
                    int &partCount, std::wstring &errMsg) {
    partCount = 0;
    std::string raw;
    if (!readFileBytes(srcPath, raw)) {
        errMsg = L"无法打开源文件";
        return false;
    }
    std::wstring content = decodeBytes(raw, Encoding::Auto);
    std::wstring le;
    auto lines = splitLines(content, le);

    std::wstring dir = outDir;
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir.push_back(L'\\');

    if (byChapter) {
        std::wregex chapRe(L"^\\s*第[0-9一二三四五六七八九十百千万零两]+[章节回卷集部篇].*");
        std::wstring curTitle = L"序言";
        std::vector<std::wstring> curBody;
        auto flush = [&]() {
            if (curBody.empty()) return;
            partCount++;
            wchar_t num[16];
            wsprintfW(num, L"%03d_", partCount);
            std::wstring fn = dir + num + sanitizeFilePart(curTitle) + L".txt";
            writeFileBytes(fn, encodeText(joinLines(curBody, L"\r\n"), Encoding::Utf8));
            curBody.clear();
        };
        for (const auto &l : lines) {
            if (std::regex_match(l, chapRe)) {
                flush();
                curTitle = trimSpaces(l, true, true);
            }
            curBody.push_back(l);
        }
        flush();
    } else {
        size_t step = (size_t)std::max(1, linesPerPart);
        for (size_t i = 0; i < lines.size(); i += step) {
            partCount++;
            size_t end = std::min(lines.size(), i + step);
            std::vector<std::wstring> chunk(lines.begin() + i, lines.begin() + end);
            wchar_t num[32];
            wsprintfW(num, L"part_%03d.txt", partCount);
            writeFileBytes(dir + num, encodeText(joinLines(chunk, L"\r\n"), Encoding::Utf8));
        }
    }
    return true;
}

} // namespace tp
