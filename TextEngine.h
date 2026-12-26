#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <utility>

namespace tp {

enum class Encoding {
    Auto,
    Utf8,
    Utf8Bom,
    Gbk,
    Gb18030,
    Big5,
    Utf16Le,
    Utf16Be
};

struct TextStats {
    size_t totalChars = 0;
    size_t nonWsChars = 0;
    size_t cnChars = 0;
    size_t enWords = 0;
    size_t digitChars = 0;
    size_t punctChars = 0;
    size_t totalLines = 0;
    size_t nonEmptyLines = 0;
    size_t utf8Bytes = 0;
    size_t gbkBytes = 0;
    std::vector<std::pair<wchar_t, size_t>> topHanzi;
};

struct BuiltinDictStats {
    int t2sChars = 0;
    int s2tChars = 0;
    int t2sPhrases = 0;
    int s2tPhrases = 0;
};

struct CsrDictionary {
    std::wstring name;
    std::vector<std::pair<std::wstring, std::wstring>> t2sRules;
    std::vector<std::pair<std::wstring, std::wstring>> s2tRules;
    int phraseCount = 0;
    int charCount = 0;
    uint64_t revision = 0;
};

std::wstring encodingName(Encoding enc);
Encoding detectEncoding(const std::string &data);
std::wstring decodeBytes(const std::string &data, Encoding enc, Encoding *actualEnc = nullptr);
std::string encodeText(const std::wstring &text, Encoding enc);
bool readFileBytes(const std::wstring &path, std::string &outBytes);
bool writeFileBytes(const std::wstring &path, const std::string &bytes);

// Traditional <-> Simplified (unified full-coverage OpenCC + Unicode + Variant engine)
BuiltinDictStats getBuiltinDictStats();
bool initBuiltinDictFromBuffer(const void *data, size_t size);
CsrDictionary createEmptyCustomDictionary();
bool loadCsrFile(const std::wstring &filePath, CsrDictionary &outDict, std::wstring &errMsg);
std::wstring convertTradToSimp(const std::wstring &text, bool convertQuotes, const CsrDictionary &customDict);
std::wstring convertSimpToTrad(const std::wstring &text, bool convertQuotes, const CsrDictionary &customDict);

// Smart reflow & cleanup
std::wstring smartParagraphReflow(const std::wstring &text);
std::wstring removeEmptyLines(const std::wstring &text);
std::wstring mergeEmptyLines(const std::wstring &text);
std::wstring trimLines(const std::wstring &text, bool trimStart, bool trimEnd);
std::wstring stripControlChars(const std::wstring &text, size_t *outRemoved = nullptr);
std::wstring stripHtmlTags(const std::wstring &text);
std::wstring convertLineEndings(const std::wstring &text, bool toCrlf);

// Width, punctuation & case
std::wstring fullWidthToHalfWidth(const std::wstring &text);
std::wstring halfWidthToFullWidth(const std::wstring &text);
std::wstring punctEnToCn(const std::wstring &text);
std::wstring punctCnToEn(const std::wstring &text);
std::wstring englishToUpper(const std::wstring &text);
std::wstring englishToLower(const std::wstring &text);

// Line operations
std::wstring deduplicateLines(const std::wstring &text);
std::wstring sortLinesAsc(const std::wstring &text);
std::wstring sortLinesDesc(const std::wstring &text);
std::wstring sortLinesByLength(const std::wstring &text);
struct CleanTableStats {
    size_t mergedBreaks = 0;
    size_t removedGarbage = 0;
    size_t totalFixed() const { return mergedBreaks + removedGarbage; }
};

std::wstring reverseLines(const std::wstring &text);
std::wstring cleanBrokenTableLines(const std::wstring &text, CleanTableStats *outStats = nullptr);
std::wstring filterLines(const std::wstring &text, const std::wstring &pattern,
                         bool isRegex, bool ignoreCase, bool keepMatching, std::wstring &errMsg);

// Find & replace
int countMatches(const std::wstring &text, const std::wstring &findStr,
                 bool isRegex, bool ignoreCase, std::wstring &errMsg);
bool findNextMatch(const std::wstring &text, const std::wstring &findStr, size_t startPos,
                   bool isRegex, bool ignoreCase, size_t &matchPos, size_t &matchLen, std::wstring &errMsg);
std::wstring replaceAllText(const std::wstring &text, const std::wstring &findStr, const std::wstring &repStr,
                            bool isRegex, bool ignoreCase, int &repCount, std::wstring &errMsg);

// Stats
TextStats computeStats(const std::wstring &text);

// Merge & Split
bool mergeFilesToUtf8(const std::vector<std::wstring> &files, const std::wstring &outPath, bool addHeader,
                      size_t &okCount, size_t &totalChars, std::wstring &errMsg);
bool splitFileToDir(const std::wstring &srcPath, const std::wstring &outDir, bool byChapter, int linesPerPart,
                    int &partCount, std::wstring &errMsg);

} // namespace tp
