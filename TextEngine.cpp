#include "TextEngine.h"

#define NOMINMAX
#include <windows.h>
#include <unordered_set>
#include <unordered_map>
#include <algorithm>
#include <regex>
#include <cwctype>
#include <string_view>

namespace tp {

namespace {

struct TrieNode {
    std::vector<std::pair<wchar_t, int>> children;
    int valIdx = -1;

    int findChild(wchar_t ch) const {
        for (const auto &kv : children) {
            if (kv.first == ch) return kv.second;
        }
        return -1;
    }
};

struct FastTrie {
    std::vector<int> rootNext;
    std::vector<TrieNode> nodes;
    std::vector<std::wstring> reps;

    FastTrie() : rootNext(65536, -1) {}

    void insert(const std::wstring &key, const std::wstring &val) {
        if (key.empty()) return;
        int cur = -1;
        for (wchar_t ch : key) {
            if (cur < 0) {
                int nxt = rootNext[(unsigned short)ch];
                if (nxt < 0) {
                    nxt = (int)nodes.size();
                    nodes.emplace_back();
                    rootNext[(unsigned short)ch] = nxt;
                }
                cur = nxt;
            } else {
                int nxt = nodes[cur].findChild(ch);
                if (nxt < 0) {
                    nxt = (int)nodes.size();
                    nodes[cur].children.emplace_back(ch, nxt);
                    nodes.emplace_back();
                }
                cur = nxt;
            }
        }
        int idx = (int)reps.size();
        reps.push_back(val);
        nodes[cur].valIdx = idx;
    }

    std::wstring apply(const std::wstring &input) const {
        if (nodes.empty() || input.empty()) return input;
        std::wstring out;
        out.reserve(input.size() + 32);
        const size_t n = input.size();
        size_t pos = 0;
        while (pos < n) {
            int nodeIdx = rootNext[(unsigned short)input[pos]];
            size_t bestLen = 0;
            int bestVal = -1;
            size_t curPos = pos;
            while (nodeIdx >= 0) {
                const TrieNode &nd = nodes[nodeIdx];
                if (nd.valIdx >= 0) {
                    bestLen = curPos - pos + 1;
                    bestVal = nd.valIdx;
                }
                curPos++;
                if (curPos >= n || nd.children.empty()) break;
                nodeIdx = nd.findChild(input[curPos]);
            }
            if (bestLen > 0) {
                out.append(reps[bestVal]);
                pos += bestLen;
            } else {
                out.push_back(input[pos]);
                pos++;
            }
        }
        return out;
    }
};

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

std::wstring winLCMapChinese(const std::wstring &input, DWORD mapFlags) {
    if (input.empty()) return input;
    int need = LCMapStringEx(LOCALE_NAME_INVARIANT, mapFlags, input.c_str(), (int)input.size(), nullptr, 0, nullptr, nullptr, 0);
    if (need <= 0) return input;
    std::wstring out((size_t)need, L'\0');
    LCMapStringEx(LOCALE_NAME_INVARIANT, mapFlags, input.c_str(), (int)input.size(), &out[0], need, nullptr, nullptr, 0);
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

CsrDictionary createBuiltinDictionary() {
    CsrDictionary d;
    d.name = L"内置词库";
    d.t2sRules = {
        {L"後來", L"后来"}, {L"皇后", L"皇后"}, {L"太后", L"太后"}, {L"王后", L"王后"},
        {L"前後", L"前后"}, {L"以後", L"以后"}, {L"之後", L"之后"}, {L"然後", L"然后"},
        {L"著名", L"著名"}, {L"著作", L"著作"}, {L"顯著", L"显著"}, {L"原著", L"原著"},
        {L"甚麼", L"什么"}, {L"什麼", L"什么"}, {L"這麼", L"这么"}, {L"那麼", L"那么"},
        {L"頭髮", L"头发"}, {L"理髮", L"理发"}, {L"白髮", L"白发"}, {L"發現", L"发现"},
        {L"發展", L"发展"}, {L"發生", L"发生"}, {L"發芽", L"发芽"}, {L"出發", L"出发"},
        {L"麵條", L"面条"}, {L"麵包", L"面包"}, {L"麵粉", L"面粉"}, {L"泡麵", L"泡面"},
        {L"乾坤", L"乾坤"}, {L"乾隆", L"乾隆"}, {L"乾淨", L"干净"}, {L"乾燥", L"干燥"},
        {L"餅乾", L"饼干"}, {L"若干", L"若干"}, {L"干涉", L"干涉"},
        {L"複雜", L"复杂"}, {L"複製", L"复制"}, {L"重複", L"重复"}, {L"回復", L"回复"},
        {L"軟件", L"软件"}, {L"軟體", L"软件"}, {L"硬件", L"硬件"}, {L"硬體", L"硬件"},
        {L"網絡", L"网络"}, {L"網路", L"网络"}, {L"操作系統", L"操作系统"}, {L"作業系統", L"操作系统"},
        {L"數據庫", L"数据库"}, {L"資料庫", L"数据库"}, {L"默認", L"默认"}, {L"預設", L"默认"},
        {L"資訊", L"信息"}, {L"程式", L"程序"}, {L"服務器", L"服务器"}, {L"伺服器", L"服务器"},
        {L"高速緩存", L"高速缓存"}, {L"快取記憶體", L"高速缓存"},
        {L"筆記型電腦", L"笔记本电脑"}, {L"桌上型電腦", L"台式机"},
        {L"瞭望", L"瞭望"}, {L"明瞭", L"明了"}, {L"瞭解", L"了解"},
        {L"裏頭", L"里头"}, {L"裡面", L"里面"}, {L"家裡", L"家里"}, {L"這裡", L"这里"},
        {L"那裡", L"那里"}, {L"哪裡", L"哪里"}, {L"鐘錶", L"钟表"}, {L"手錶", L"手表"},
        {L"藉口", L"借口"}, {L"慰藉", L"慰藉"}, {L"狼藉", L"狼藉"},
        {L"餘額", L"余额"}, {L"多餘", L"多余"}, {L"其餘", L"其余"},
        {L"松樹", L"松树"}, {L"輕鬆", L"轻松"}, {L"放鬆", L"放松"},
        {L"穀物", L"谷物"}, {L"稻穀", L"稻谷"}, {L"山谷", L"山谷"},
        {L"徵兆", L"征兆"}, {L"特徵", L"特征"}, {L"長征", L"长征"},
        {L"鬥爭", L"斗争"}, {L"戰鬥", L"战斗"}, {L"北斗", L"北斗"}
    };
    d.s2tRules = {
        {L"后来", L"後來"}, {L"前后", L"前後"}, {L"以后", L"以後"}, {L"之后", L"之後"},
        {L"然后", L"然後"}, {L"皇后", L"皇后"}, {L"太后", L"太后"},
        {L"头发", L"頭髮"}, {L"理发", L"理髮"}, {L"白发", L"白髮"},
        {L"发现", L"發現"}, {L"发展", L"發展"}, {L"发生", L"發生"},
        {L"面条", L"麵條"}, {L"面包", L"麵包"}, {L"面粉", L"麵粉"},
        {L"干净", L"乾淨"}, {L"干燥", L"乾燥"}, {L"饼干", L"餅乾"},
        {L"乾坤", L"乾坤"}, {L"乾隆", L"乾隆"},
        {L"复杂", L"複雜"}, {L"复制", L"複製"}, {L"重复", L"重複"},
        {L"里面", L"裡面"}, {L"家里", L"家裡"}, {L"这里", L"這裡"}, {L"那里", L"那裡"},
        {L"手表", L"手錶"}, {L"钟表", L"鐘錶"},
        {L"轻松", L"輕鬆"}, {L"放松", L"放鬆"}, {L"松树", L"松樹"},
        {L"谷物", L"穀物"}, {L"特征", L"特徵"}, {L"战斗", L"戰鬥"}
    };
    d.phraseCount = (int)d.t2sRules.size();
    d.charCount = 0;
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
    outDict = std::move(dict);
    return true;
}

std::wstring convertTradToSimp(const std::wstring &text, bool enhanced, bool convertQuotes, const CsrDictionary &dict) {
    std::wstring ws = text;
    if (enhanced && !dict.t2sRules.empty()) {
        FastTrie trie;
        for (const auto &r : dict.t2sRules) trie.insert(r.first, r.second);
        ws = trie.apply(ws);
    }
    ws = winLCMapChinese(ws, LCMAP_SIMPLIFIED_CHINESE);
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

std::wstring convertSimpToTrad(const std::wstring &text, bool enhanced, bool convertQuotes, const CsrDictionary &dict) {
    std::wstring ws = text;
    if (enhanced && !dict.s2tRules.empty()) {
        FastTrie trie;
        for (const auto &r : dict.s2tRules) trie.insert(r.first, r.second);
        ws = trie.apply(ws);
    }
    ws = winLCMapChinese(ws, LCMAP_TRADITIONAL_CHINESE);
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
    std::wstring le;
    auto lines = splitLines(text, le);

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

std::wstring deduplicateLines(const std::wstring &text) {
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

std::wstring sortLinesAsc(const std::wstring &text) {
    std::wstring le;
    auto lines = splitLineViews(text, le);
    std::sort(lines.begin(), lines.end());
    return joinLineViews(lines, le);
}

std::wstring sortLinesDesc(const std::wstring &text) {
    std::wstring le;
    auto lines = splitLineViews(text, le);
    std::sort(lines.begin(), lines.end(), [](std::wstring_view a, std::wstring_view b) {
        return a > b;
    });
    return joinLineViews(lines, le);
}

std::wstring sortLinesByLength(const std::wstring &text) {
    std::wstring le;
    auto lines = splitLineViews(text, le);
    std::stable_sort(lines.begin(), lines.end(), [](std::wstring_view a, std::wstring_view b) {
        return a.size() < b.size();
    });
    return joinLineViews(lines, le);
}

std::wstring reverseLines(const std::wstring &text) {
    std::wstring le;
    auto lines = splitLineViews(text, le);
    std::reverse(lines.begin(), lines.end());
    return joinLineViews(lines, le);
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
