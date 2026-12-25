# TextPro Studio v1.05

轻量级纯 C++17 + 原生 Win32 / GDI+ 中文文本批处理工作台（64 位单文件，零外部 DLL 依赖，约 525 KB）。

## 核心功能

- **简繁转换增强**：Trie 词组上下文校正 + Windows `LCMapStringEx` 全量 Unicode 映射，支持导入 Calibre `.csr` / TSV 词库及同步转换直角引号（`「」『』 ↔ “”‘’`）。
- **智能排版与清理**：一键智能段落重排（段首缩进两格，自动去空行与首尾空格）、删除/合并空行、去行首/行尾/首尾空格、去除 HTML 标签及常见实体还原、LF/CRLF 换行转换。
- **标点与字符处理**：基础繁简互转、全角↔半角、英标↔中标、英文全大写/全小写。
- **行排序与去重**：O(N) 哈希去重、升序/降序/按行长排序、行序倒置。
- **查找、替换与筛行**：支持正则表达式与忽略大小写、实时匹配计数、一键保留或删除匹配行。
- **实用工具**：内容统计分析（含高频汉字 Top 10）、多文件合并、大文件拆分（支持按小说/古籍章节正则或固定行数拆分）、编码自动检测（UTF-8 / UTF-8 BOM / GBK / GB18030 / Big5 / UTF-16 LE/BE）、拖拽打开。

## 编译（Windows / MSVC 2022）

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

输出单文件：`build/Release/TextProStudio.exe`（静态链接 `/MT`，无需任何第三方运行库）。
