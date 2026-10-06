// ============================================================================
//  DAZ Studio Chinese Localizer - Translation Engine (Hook DLL)
// ============================================================================
//  Architecture mirrors the Substance 3D Painter/Designer localizer, adapted
//  using a dedicated launcher and display hooks for the installed Qt 6 runtime:
//
//  Dictionaries  sp-translation-v1 JSON in <plug-in>/translations/*_zh.json,
//                loaded sorted & merged (later files win).
//  Lookup        Exact, reviewed parameter templates, equivalent names,
//                then bounded fuzzy matching; ambiguous matches are rejected.
//  DisplayLayer  QProxyStyle (drawItemText / itemTextRect) for every style-drawn
//                control (buttons, checkboxes, menus, group-box titles, tab
//                bars, combo buttons, headers). Uses only Qt's public virtual
//                API -- no mangled symbols, no hand-written x64 sret ABI -- so
//                it follows the Qt 6 public style API.
//  ItemViewLayer QStyledItemDelegate::displayText for list/tree/table.
//  PaintLayer    QPainter::drawText IAT hook for QLabel + custom-painted text.
//                All 8 overloads return void, so the hook is ABI-safe; it never
//                double-translates because it skips strings already containing CJK.
//  MeasureLayer  QFontMetrics/QFontMetricsF IAT hooks (incl. QFontMetrics::size
//                patched by import-name and QFontMetrics::boundingRect(int,...)
//                which QLabel uses): layout measures the translated width, so
//                sizeHint / eliding follow the language and UI width matches.
//                This is the whole sizing story -- no setMinimumWidth needed.
//  RichLayer    Plugin-owned documents cover read-only information panes.
//                Host documents, labels, icons and QML bindings stay intact.
//  QuickLayer   Plain QQuickText layout strings translate only in Qt6Quick's
//                QTextLayout import; the QML text property/binding is untouched.
//  WindowTitle  Top-level QWidget titles are UI-only properties. Their English
//                source is cached and restored on language switch; scene data
//                and project metadata are never changed.
//  Data model    Never rewritten. Visual translation uses painting,
//                measurement, display delegates and plugin-owned overlays.
//  Controls      F12 enable/disable by default; Shift+` captures untranslated text.
//
//  Delivery      launcher.cpp waits for the host GUI, then loads this DLL.
//                Original program/resource files stay intact.
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>

#include "hook_lifecycle.h"
#include "version.h"
#include "qt_compatibility.h"
#include "translation_matching.h"
#include "translation_templates.h"
#include "hotkey_settings.h"
#include <shlobj.h>
#include <tlhelp32.h>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <utility>
#include <functional>
#include <atomic>
#include <typeinfo>

#include <QtCore/QCoreApplication>
#include <QtCore/QCache>
#include <QtCore/QHash>
#include <QtCore/QMetaObject>
#include <QtCore/QString>
#include <QtCore/QVariant>
#include <QtCore/QLocale>
#include <QtCore/QTimer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonParseError>
#include <QtCore/QPointer>
#include <QtCore/QSharedPointer>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QSignalBlocker>
#include <QtCore/QRegularExpression>
#include <QtCore/QModelIndex>
#include <QtCore/QAbstractItemModel>
#include <QtGui/QAction>
#include <QtGui/QPainter>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtGui/QIcon>
#include <QtGui/QTextDocument>
#include <QtGui/QTextBlock>
#include <QtGui/QTextCursor>
#include <QtGui/QFontMetrics>
#include <QtGui/QTextOption>
#include <QtGui/QTextLayout>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QProxyStyle>
#include <QtWidgets/QStyleFactory>
#include <QtWidgets/QStyleOption>
#include <QtWidgets/QLabel>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QTabBar>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QComboBox>
#include <QtCore/QIdentityProxyModel>
#include <QtWidgets/QItemDelegate>
#include <QtWidgets/QToolBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QTextBrowser>
#include <QtWidgets/QScrollBar>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>
#include <QtCore/QUrl>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QQuickItem>
#include <QtQuickWidgets/QQuickWidget>

// ---------------------------------------------------------------------------
// Version / identity
// ---------------------------------------------------------------------------
extern "C" __declspec(dllexport) int __cdecl daz_localizer_api_version() { return 1; }
extern "C" __declspec(dllexport) const char* __cdecl daz_localizer_version() {
    return DAZSTUDIO6_CHINESE_VERSION;
}

static const wchar_t* kGuiModule = L"Qt6Gui.dll";
static const wchar_t* kCoreModule = L"Qt6Core.dll";
static const wchar_t* kHookDllPrefix = L"DazStudio6ChineseHook";

// ---------------------------------------------------------------------------
// Global state
// ---------------------------------------------------------------------------
static std::atomic<bool> g_enabled{true};
static int       g_toggleKey        = Qt::Key_F12;    // 中/英 toggle hotkey (default F12)
static bool      g_hotkeyDlgOpen    = false;         // while the rebind dialog is up
static QString   g_plugInDir;
static HMODULE   g_selfModule       = nullptr;
static bool      g_hooksInstalled   = false;
// Checking QThread::currentThread() can adopt an otherwise native host worker.
// Reject non-GUI hook calls before touching Qt thread state or widget objects.
static std::atomic<DWORD> g_guiThreadId{0};
static bool onGuiThread() {
    return GetCurrentThreadId() == g_guiThreadId.load(std::memory_order_relaxed);
}

static std::unordered_map<std::string, std::string> g_translations;       // global
static DazStudio6Matching::Catalog g_matching;
static DazStudio6Templates::Catalog g_templates;
// Lower-cased dictionary keys sorted for O(log N) elided-text lookups.
static std::vector<std::pair<std::string, std::string>> g_sortedKeys;     // lowercased -> original
// Cache complete results, including misses, in Qt's native string format.
// Cost includes UTF-16 payload plus an allowance for entry metadata. QCache
// evicts least recently used entries; dynamic scene text cannot grow it forever.
static constexpr int kLookupCacheCost = 1024 * 1024;
static constexpr int kElidedCacheCost = 256 * 1024;
static constexpr int kCacheEntryOverhead = 128;
static constexpr int kMaxCachedTextLength = 1024;
static std::atomic<unsigned> g_dictionaryGeneration{0};
// Hidden controls keep their host-owned layout caches until the next Show.
// Refresh those controls lazily after a language switch, on the GUI thread.
static QHash<QWidget*, QPointer<QWidget>> g_hiddenLayoutRefresh;
struct TranslationCache {
    unsigned generation = 0;
    QCache<QString, QString> lookup{kLookupCacheCost};
    QCache<QString, QString> elided{kElidedCacheCost};
};
static TranslationCache& translationCache() {
    static thread_local TranslationCache cache;
    const unsigned generation = g_dictionaryGeneration.load(std::memory_order_acquire);
    if (cache.generation != generation) {
        cache.lookup.clear();
        cache.elided.clear();
        cache.generation = generation;
    }
    return cache;
}
static void cacheResult(QCache<QString, QString>& cache,
                        const QString& source, const QString& result) {
    if (source.size() > kMaxCachedTextLength || result.size() > kMaxCachedTextLength) return;
    // Own compact strings: a small QString may share a much larger allocation
    // after chopping/slicing, or may reference caller-owned fromRawData memory.
    QString key(source.constData(), source.size());
    auto* value = new QString(result.constData(), result.size());
    cache.insert(key, value, (source.size() + result.size()) * 2 + kCacheEntryOverhead);
}

static bool containsCjk(const QString& text);
static void installAuthorLink();
using WidgetSnapshot = std::vector<QPointer<QWidget>>;
static void repaintAll(WidgetSnapshot widgets);
static void refreshLayouts(const WidgetSnapshot& widgets);
static void patchDrawTextModules();
static void patchFontModules();
static void patchLoadedModuleImports(bool draw, bool font);
static bool isExecutableCodeAddr(const void* p);
static void installQuickTextHooks();
static void refreshQuickTextLayouts();

static void queueModuleHookRefresh() {
    static bool queued = false;
    if (queued || QCoreApplication::closingDown()) return;
    queued = true;
    // Plugin DLLs may load after startup. A short, event-triggered batch avoids
    // scanning the process once for every control in a newly opened panel.
    QTimer::singleShot(100, QApplication::instance(), [] {
        queued = false;
        patchLoadedModuleImports(true, true);
    });
}

// Host callbacks may close other controls while we send language/layout events.
// Hold weak references before the first callback instead of keeping raw lists.
template <typename T>
static std::vector<QPointer<T>> guardedObjects(const QList<T*>& objects) {
    std::vector<QPointer<T>> result;
    result.reserve(static_cast<size_t>(objects.size()));
    for (T* object : objects) result.emplace_back(object);
    return result;
}
static void captureUntranslated();

// ---------------------------------------------------------------------------
// Paths / logging
// ---------------------------------------------------------------------------
static std::wstring SelfDirW() {
    std::vector<wchar_t> buf(1024);
    while (buf.size() <= 32768) {
        DWORD n = GetModuleFileNameW(g_selfModule, buf.data(),
                                     static_cast<DWORD>(buf.size()));
        if (!n) return L"";
        if (n < buf.size() - 1) {
            std::wstring path(buf.data(), n);
            size_t slash = path.find_last_of(L"\\/");
            return slash == std::wstring::npos ? L"" : path.substr(0, slash);
        }
        buf.resize(buf.size() * 2);
    }
    return L"";
}

static void loadDictionaries() {
    g_translations.clear();
    g_matching.clear();
    g_templates.clear();
    g_sortedKeys.clear();
    // Loading is a startup/idle operation, never concurrent with lookups.
    // Invalidate every thread's cache lazily, including when the folder is gone.
    g_dictionaryGeneration.fetch_add(1, std::memory_order_release);
    QDir dir(g_plugInDir + "/translations");
    if (!dir.exists()) return;
    QStringList files = dir.entryList({"*_zh.json"}, QDir::Files, QDir::Name);
    for (const QString& name : files) {
        QFile file(dir.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) continue;
        QJsonParseError error{};
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) continue;
        const QJsonObject map = document.object()
                                    .value(QLatin1String("translations"))
                                    .toObject();
        for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
            if (!it.value().isString()) continue;
            const QString value = it.value().toString();
            if (it.key().trimmed().isEmpty() || value.trimmed().isEmpty()) continue;
            const std::string key = it.key().toUtf8().toStdString();
            g_translations[key] = value.toUtf8().toStdString();
        }
    }
    // Equivalent names and typo candidates use Houdini's guarded catalog.
    // Build once after merging all dictionaries so overrides remain exact.
    for (const auto& kv : g_translations) {
        g_matching.add(QString::fromUtf8(kv.first.c_str()),
                       QString::fromUtf8(kv.second.c_str()));
        g_templates.add(QString::fromUtf8(kv.first.c_str()),
                        QString::fromUtf8(kv.second.c_str()));
    }
    g_matching.finalize();
    // Build the sorted, lower-cased key table for O(log N) elided-text lookups.
    g_sortedKeys.reserve(g_translations.size());
    for (const auto& kv : g_translations) {
        std::string low = kv.first;
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        g_sortedKeys.emplace_back(std::move(low), kv.first);
    }
    std::sort(g_sortedKeys.begin(), g_sortedKeys.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
}

// ---------------------------------------------------------------------------
// Display lookup: exact dictionary entries, known dynamic messages, then the
// equivalent-name and bounded typo matcher shared with the Houdini localizer.
// ---------------------------------------------------------------------------
static bool containsCjk(const QString& text) {
    for (QChar ch : text) {
        const ushort u = ch.unicode();
        if ((u >= 0x3400 && u <= 0x9FFF) || (u >= 0xF900 && u <= 0xFAFF))
            return true;
    }
    return false;
}

// JSON-string escape for a UTF-8 key/value (quotes, backslash, control chars).
static std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    const char* hex = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(hex[(c >> 4) & 0xF]);
                    out.push_back(hex[c & 0xF]);
                } else {
                    out.push_back((char)c);
                }
        }
    }
    return out;
}

// Plain display-layer lookup: exact first, then fuzzy.
static QString dictionaryExact(const QString& key) {
    const auto found = g_translations.find(key.toUtf8().toStdString());
    return found == g_translations.end() ? QString() : QString::fromUtf8(found->second.c_str());
}

static QString translatedUncached(const QString& raw) {
    QString key = raw.trimmed();
    if (key.isEmpty()) return {};

    const QString exact = dictionaryExact(key);
    if (!exact.isEmpty()) return exact;
    const QString expanded = g_templates.translate(key);
    if (!expanded.isEmpty()) return expanded;
    // Content-type pickers show taxonomy paths such as
    // Follower/Accessory/Arm/Left. Translate only complete, reviewed path
    // segments under known taxonomy roots, never arbitrary file paths.
    if (key.contains(QLatin1Char('/')) && !key.contains(QLatin1Char('\\'))) {
        const QStringList parts = key.split(QLatin1Char('/'));
        static const QSet<QString> taxonomyRoots = {
            QStringLiteral("Follower"), QStringLiteral("Preset"),
            QStringLiteral("Prop"), QStringLiteral("Modifier"),
            QStringLiteral("Script"), QStringLiteral("Actor")};
        if (parts.size() >= 2 && parts.size() <= 8 && taxonomyRoots.contains(parts.first())) {
            QStringList localized;
            bool complete = true;
            bool changed = false;
            for (const QString& part : parts) {
                const QString target = dictionaryExact(part);
                if (target.isEmpty()) { complete = false; break; }
                localized.push_back(target);
                changed |= target != part;
            }
            if (complete && changed) return localized.join(QLatin1Char('/'));
        }
    }
    // DAZ prefixes material properties with a live selection count. Keep the
    // count and only translate a complete, reviewed property name.
    static const QRegularExpression countedProperty(
        QStringLiteral("^\\(([0-9]{1,3})\\):\\s*(.{2,256})$"));
    const auto counted = countedProperty.match(key);
    if (counted.hasMatch()) {
        const QString property = dictionaryExact(counted.captured(2).trimmed());
        if (!property.isEmpty())
            return QStringLiteral("(%1): %2").arg(counted.captured(1), property);
    }
    // Scene context-menu actions interpolate the selected node name without
    // using Qt placeholders. Match whole commands so arbitrary names, paths,
    // and the underlying scene data remain untouched.
    static const QRegularExpression namedAction(
        QStringLiteral("^(Select|Delete|Fit|Change) \\\"([^\\\"\\r\\n]{1,256})\\\"( To| Parent)?(\\.\\.\\.)?$"));
    const auto action = namedAction.match(key);
    if (action.hasMatch()) {
        const QString verb = action.captured(1);
        const QString suffix = action.captured(3);
        const QString dots = action.captured(4);
        const QString name = action.captured(2);
        if (verb == QLatin1String("Select") && suffix.isEmpty() && dots.isEmpty())
            return QStringLiteral("选择“%1”").arg(name);
        if (verb == QLatin1String("Delete") && suffix.isEmpty() && dots.isEmpty())
            return QStringLiteral("删除“%1”").arg(name);
        if (verb == QLatin1String("Fit") && suffix == QLatin1String(" To") && !dots.isEmpty())
            return QStringLiteral("将“%1”适配到…").arg(name);
        if (verb == QLatin1String("Change") && suffix == QLatin1String(" Parent") && !dots.isEmpty())
            return QStringLiteral("更改“%1”的父级…").arg(name);
    }
    static const QRegularExpression namedPairAction(
        QStringLiteral("^(Select|Point|Persistently Point) \"([^\"\\r\\n]{1,256})\"( : | At )\"([^\"\\r\\n]{1,256})\"$"));
    const auto pairAction = namedPairAction.match(key);
    if (pairAction.hasMatch()) {
        const QString verb = pairAction.captured(1);
        const QString join = pairAction.captured(3);
        const QString first = pairAction.captured(2);
        const QString second = pairAction.captured(4);
        if (verb == QLatin1String("Select") && join == QLatin1String(" : "))
            return QStringLiteral("选择“%1”中的“%2”").arg(first, second);
        if (verb == QLatin1String("Point") && join == QLatin1String(" At "))
            return QStringLiteral("使“%1”指向“%2”").arg(first, second);
        if (verb == QLatin1String("Persistently Point") && join == QLatin1String(" At "))
            return QStringLiteral("持续使“%1”指向“%2”").arg(first, second);
    }
    if (key.startsWith(QLatin1String("Undo Load: ")) && key.size() <= 267) {
        const QString name = key.mid(11);
        if (!name.isEmpty() && !name.contains(QLatin1Char('\n')))
            return QStringLiteral("撤销加载：%1").arg(name);
    }
    if (containsCjk(key)) return {};

    // Fully anchored DAZ content counters; never replace fragments of names.
    if (key.contains(QLatin1String(" of "))) {
        static const QRegularExpression page(QStringLiteral("^([0-9]+(?:-[0-9]+)?) of ([0-9]+)$"));
        const auto match = page.match(key);
        if (match.hasMatch()) return match.captured(1) + QStringLiteral(" / ") + match.captured(2);
    }
    if (key.endsWith(QLatin1String("\"Face Transfer\" trial saves remain."))) {
        static const QRegularExpression trial(QStringLiteral("^([0-9]+) \"Face Transfer\" trial saves remain\\.$"));
        const auto match = trial.match(key);
        if (match.hasMatch()) return QStringLiteral("“面部迁移”还可试用保存 %1 次。").arg(match.captured(1));
    }

    // mnemonic / state suffix handling
    QString stateSuffix;
    const bool hasSuffix = key.endsWith(QLatin1Char('*'));
    const bool hasMnemonic = key.contains(QLatin1Char('&'));
    if (hasSuffix) { key.chop(1); key = key.trimmed(); stateSuffix = "*"; }
    if (hasMnemonic) key.remove(QLatin1Char('&'));
    if (hasSuffix || hasMnemonic) {
        const QString found = dictionaryExact(key);
        if (!found.isEmpty()) return found + stateSuffix;
    }

    // Keep the existing plain-label ellipsis fallback. Operators and paths
    // are never normalized by deleting their punctuation.
    while (key.endsWith(QChar(0x2026))) key.chop(1);
    while (key.endsWith(QLatin1String("..."))) key.chop(3);
    const auto equivalent = g_matching.equivalent(key);
    if (equivalent.decided)
        return equivalent.translation.isEmpty() ? QString() : equivalent.translation + stateSuffix;
    const QString fuzzy = g_matching.fuzzy(key);
    return fuzzy.isEmpty() ? QString() : fuzzy + stateSuffix;
}

static QString translated(const QString& raw) {
    if (!g_enabled || raw.isEmpty()) return {};
    auto& cache = translationCache().lookup;
    if (const QString* result = cache.object(raw)) return *result;
    const QString result = translatedUncached(raw);
    cacheResult(cache, raw, result);
    return result;
}

// ---------------------------------------------------------------------------
// Item-view delegate: display-layer translation for list/tree/table.
// ---------------------------------------------------------------------------
// Rich QLabel documents do not pass through QPainter::drawText. Render a
// plugin-owned copy during Paint. Linked labels use a separate browser only
// when a reviewed translation preserves every link target. Window captions
// are handled separately as UI-only QWidget titles.
static QString localizedInfoHtml(const QString& source);

static QString localizedRichLabelHtml(const QString& source) {
    if (!g_enabled || !source.contains(QLatin1Char('<'))) return {};
    QString target = dictionaryExact(source.trimmed());
    // Tip pages are assembled by DAZ at run time from a numbered heading and
    // a resource-file body. Match the body as a whole so links and emphasis
    // remain intact, regardless of the tip number or color wrapper.
    if (target.isEmpty()) {
        static const QRegularExpression tipPattern(
            QStringLiteral(R"(^(<font\b[^>]*>)(<b>Tip\s+(\d+)\s*-</b>)([\s\S]*)(</font>)$)"));
        const auto tip = tipPattern.match(source.trimmed());
        if (tip.hasMatch()) {
            const QString body = dictionaryExact(tip.captured(4).trimmed());
            if (!body.isEmpty())
                target = tip.captured(1) + QStringLiteral("<b>提示 ") + tip.captured(3) +
                         QStringLiteral(" -</b> ") + body + tip.captured(5);
        }
    }
    // DAZ wraps reviewed help fragments in a color-only <font> tag at run time.
    // Preserve that wrapper and translate the complete inner fragment; never
    // rewrite individual HTML nodes or the label's source text.
    if (target.isEmpty() && source.startsWith(QLatin1String("<font ")) &&
        source.endsWith(QLatin1String("</font>"))) {
        const qsizetype openEnd = source.indexOf(QLatin1Char('>'));
        if (openEnd >= 0) {
            const QString inner = source.mid(openEnd + 1, source.size() - openEnd - 8);
            const QString translatedInner = dictionaryExact(inner.trimmed());
            if (!translatedInner.isEmpty())
                target = source.left(openEnd + 1) + translatedInner + QStringLiteral("</font>");
        }
    }
    if (target.isEmpty() && source.contains(QLatin1Char('<')) &&
        (source.contains(QLatin1String("Scene ID")) ||
         source.contains(QLatin1String("Scene Items")) ||
         source.contains(QLatin1String("Author")) ||
         source.contains(QLatin1String("Primary Selection"))))
        target = localizedInfoHtml(source);
    return target;
}

struct RichLabelDisplay {
    QString source;
    unsigned generation = 0;
    QSharedPointer<QTextDocument> document;
};
static QHash<QLabel*, RichLabelDisplay> g_richLabelDisplays;

static bool paintRichLabel(QLabel* label) {
    if (!label || !g_enabled || label->frameShape() != QFrame::NoFrame) return false;
    const QString source = label->text();
    if (!source.contains(QLatin1Char('<')) ||
        source.contains(QLatin1String("href="), Qt::CaseInsensitive)) return false;
    auto it = g_richLabelDisplays.find(label);
    const unsigned generation = g_dictionaryGeneration.load(std::memory_order_relaxed);
    if (it == g_richLabelDisplays.end() || it->source != source || it->generation != generation) {
        const QString localized = localizedRichLabelHtml(source);
        RichLabelDisplay display;
        display.source = source;
        display.generation = generation;
        // Remember misses too: dynamic rich labels may repaint frequently,
        // while the dictionary changes only at a new generation.
        if (!localized.isEmpty()) {
            display.document.reset(new QTextDocument);
            display.document->setDefaultFont(label->font());
            display.document->setDocumentMargin(0);
            display.document->setHtml(localized);
        }
        const bool first = it == g_richLabelDisplays.end();
        g_richLabelDisplays.insert(label, display);
        if (first) QObject::connect(label, &QObject::destroyed, QApplication::instance(),
                                    [label] { g_richLabelDisplays.remove(label); });
        it = g_richLabelDisplays.find(label);
    }
    QTextDocument* document = it->document.data();
    if (!document) return false;
    document->setDefaultFont(label->font());
    const int margin = label->margin();
    const QRect rect = label->contentsRect().adjusted(margin, margin, -margin, -margin);
    if (rect.isEmpty()) return false;
    document->setTextWidth(rect.width());
    const qreal y = (label->alignment() & Qt::AlignVCenter)
        ? rect.top() + std::max<qreal>(0, (rect.height() - document->size().height()) / 2)
        : rect.top();
    QPainter painter(label);
    QStyleOption option;
    option.initFrom(label);
    label->style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, label);
    painter.translate(rect.left(), y);
    document->drawContents(&painter, QRectF(0, 0, rect.width(), rect.height()));
    return true;
}

struct LinkedLabelDisplay {
    QString source;
    unsigned generation = 0;
    QPointer<QTextBrowser> overlay;
    bool hasTranslation = false;
};
static QHash<QLabel*, LinkedLabelDisplay> g_linkedLabelDisplays;

static QStringList htmlLinkTargets(const QString& html) {
    static const QRegularExpression links(
        QStringLiteral(R"(<a\b[^>]*\bhref\s*=\s*['"]([^'"]+)['"])"),
        QRegularExpression::CaseInsensitiveOption);
    QStringList targets;
    auto matches = links.globalMatch(html);
    while (matches.hasNext()) targets.push_back(matches.next().captured(1));
    return targets;
}

static void syncLinkedRichLabel(QLabel* label) {
    if (!label) return;
    auto it = g_linkedLabelDisplays.find(label);
    const QString source = label->text();
    if (!source.contains(QLatin1String("href="), Qt::CaseInsensitive)) {
        if (it != g_linkedLabelDisplays.end() && it->overlay) it->overlay->hide();
        return;
    }
    const QStringList links = htmlLinkTargets(source);
    if (!g_enabled || links.isEmpty() || label->frameShape() != QFrame::NoFrame) {
        if (it != g_linkedLabelDisplays.end() && it->overlay) it->overlay->hide();
        return;
    }
    const unsigned generation = g_dictionaryGeneration.load(std::memory_order_relaxed);
    if (it == g_linkedLabelDisplays.end() || it->source != source ||
        it->generation != generation) {
        const QString localized = localizedRichLabelHtml(source);
        // Only a reviewed complete translation with identical link targets may
        // replace the visual document; otherwise keep Qt's native link geometry.
        if (localized.isEmpty() || htmlLinkTargets(localized) != links) {
            if (it == g_linkedLabelDisplays.end()) {
                g_linkedLabelDisplays.insert(label, {});
                QObject::connect(label, &QObject::destroyed, QApplication::instance(),
                                 [label] { g_linkedLabelDisplays.remove(label); });
                it = g_linkedLabelDisplays.find(label);
            }
            it->source = source;
            it->generation = generation;
            it->hasTranslation = false;
            if (it->overlay) it->overlay->hide();
            return;
        }
        if (it == g_linkedLabelDisplays.end()) {
            g_linkedLabelDisplays.insert(label, {});
            QObject::connect(label, &QObject::destroyed, QApplication::instance(),
                             [label] { g_linkedLabelDisplays.remove(label); });
            it = g_linkedLabelDisplays.find(label);
        }
        if (!it->overlay) {
            auto* display = new QTextBrowser(label);
            display->setObjectName(QStringLiteral("dazstudio6_linked_label_display"));
            display->setFrameShape(QFrame::NoFrame);
            display->setReadOnly(true);
            display->setOpenLinks(false);
            display->setOpenExternalLinks(false);
            display->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            display->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            display->setStyleSheet(QStringLiteral("QTextBrowser { background: transparent; border: 0; }"));
            display->viewport()->setAutoFillBackground(false);
            display->document()->setDocumentMargin(0);
            QPointer<QLabel> guardedLabel(label);
            QPointer<QTextBrowser> guardedDisplay(display);
            QObject::connect(display, &QTextBrowser::anchorClicked, display,
                [guardedLabel, guardedDisplay](const QUrl& url) {
                    if (!guardedLabel || !guardedDisplay) return;
                    if (url.isRelative() && url.hasFragment()) {
                        guardedDisplay->scrollToAnchor(url.fragment());
                    } else if (guardedLabel->openExternalLinks() &&
                        (url.scheme() == QLatin1String("http") ||
                         url.scheme() == QLatin1String("https"))) {
                        QDesktopServices::openUrl(url);
                    } else {
                        QMetaObject::invokeMethod(guardedLabel, "linkActivated",
                                                  Q_ARG(QString, url.toString()));
                    }
                });
            QObject::connect(display, &QTextBrowser::highlighted, display,
                [guardedLabel](const QUrl& url) {
                    if (guardedLabel)
                        QMetaObject::invokeMethod(guardedLabel, "linkHovered",
                                                  Q_ARG(QString, url.toString()));
                });
            it->overlay = display;
        }
        it->source = source;
        it->generation = generation;
        it->hasTranslation = true;
        it->overlay->setHtml(localized); // plugin-owned document only
    }
    if (!it->hasTranslation || !it->overlay) return;
    it->overlay->setPalette(label->palette());
    it->overlay->setFont(label->font());
    it->overlay->setTextInteractionFlags(label->textInteractionFlags());
    it->overlay->setFocusPolicy(label->focusPolicy());
    const int margin = label->margin();
    it->overlay->setGeometry(label->contentsRect().adjusted(margin, margin, -margin, -margin));
    it->overlay->show();
    it->overlay->raise();
}

static QString homeButtonCaption(const QString& name) {
    if (name == QLatin1String("wInteractiveLesson_scriptBtn")) return QStringLiteral("交互教程");
    if (name == QLatin1String("wAIChat_scriptBtn")) return QStringLiteral("AI 聊天");
    if (name == QLatin1String("wUserGuide_urlBtn")) return QStringLiteral("用户指南");
    if (name == QLatin1String("wTrainingVideos_urlBtn")) return QStringLiteral("教学视频");
    if (name == QLatin1String("wMarketplace_urlBtn")) return QStringLiteral("DAZ 商城");
    if (name == QLatin1String("wDocumentationCenter_urlBtn")) return QStringLiteral("DAZ 百科");
    return {};
}

static QPixmap localizedHomePixmap(const QPixmap& source, const QString& caption) {
    if (source.isNull()) return {};
    QImage image = source.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int width = image.width(), height = image.height();
    const int top = height * 68 / 100;
    QPainter painter(&image);
    const QColor corner = image.pixelColor(0, height - 1);
    if (corner.alpha() < 16) {
        painter.setCompositionMode(QPainter::CompositionMode_Clear);
        painter.fillRect(0, top, width, height - top, Qt::transparent);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    } else {
        painter.fillRect(0, top, width, height - top, corner);
    }
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(std::max(12, width * 11 / 100));
    painter.setFont(font);
    painter.setPen(QColor(190, 192, 209));
    painter.drawText(QRect(5, top, width - 10, height - top - 3),
                     Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextWordWrap, caption);
    QPixmap result = QPixmap::fromImage(image);
    result.setDevicePixelRatio(source.devicePixelRatio());
    return result;
}

struct HomeIconDisplay {
    qint64 sourceKey = 0;
    QSize size;
    QIcon localized;
};
static QHash<QPushButton*, HomeIconDisplay> g_homeIconDisplays;

static const QIcon* localizedHomeIcon(QPushButton* button) {
    if (!button || !g_enabled || button->icon().isNull()) return nullptr;
    const QString caption = homeButtonCaption(button->objectName());
    if (caption.isEmpty()) return nullptr;
    const QIcon source = button->icon();
    const QSize size = button->iconSize();
    auto it = g_homeIconDisplays.find(button);
    if (it != g_homeIconDisplays.end() && it->sourceKey == source.cacheKey() &&
        it->size == size) return &it->localized;
    QIcon localized;
    for (QIcon::Mode mode : {QIcon::Normal, QIcon::Active, QIcon::Disabled, QIcon::Selected}) {
        const QPixmap converted = localizedHomePixmap(source.pixmap(size, mode), caption);
        if (!converted.isNull()) localized.addPixmap(converted, mode);
    }
    if (localized.isNull()) return nullptr;
    const bool first = it == g_homeIconDisplays.end();
    g_homeIconDisplays.insert(button, {source.cacheKey(), size, localized});
    if (first) QObject::connect(button, &QObject::destroyed, QApplication::instance(),
                                [button] { g_homeIconDisplays.remove(button); });
    return &g_homeIconDisplays.find(button)->localized;
}

static bool paintHomeButton(QPushButton* button) {
    const QIcon* icon = localizedHomeIcon(button);
    if (!icon) return false;
    QStyleOptionButton option;
    option.initFrom(button);
    option.rect = button->rect();
    option.text = button->text();
    option.icon = *icon;
    option.iconSize = button->iconSize();
    if (button->isFlat()) option.features |= QStyleOptionButton::Flat;
    if (button->isDefault()) option.features |= QStyleOptionButton::DefaultButton;
    if (button->autoDefault()) option.features |= QStyleOptionButton::AutoDefaultButton;
    if (button->isDown()) option.state |= QStyle::State_Sunken;
    if (button->isChecked()) option.state |= QStyle::State_On;
    QPainter painter(button);
    button->style()->drawControl(QStyle::CE_PushButton, &option, &painter, button);
    return true;
}

// Scene, node, and content information panes build read-only rich documents
// around live values. Translate only their reviewed labels in a display copy;
// identifiers, counts, class names, asset names, and paths remain verbatim.
static bool isInfoDocumentText(const QString& plain) {
    return (plain.contains(QLatin1String("Primary")) &&
            plain.contains(QLatin1String("Scene ID")) &&
            plain.contains(QLatin1String("Class"))) ||
           (plain.contains(QLatin1String("Scene Items")) &&
            plain.contains(QLatin1String("Scene Geometry"))) ||
           (plain.contains(QLatin1String("Author")) &&
            plain.contains(QLatin1String("Website")) &&
            plain.contains(QLatin1String("File"))) ||
           (plain.contains(QLatin1String("Primary Selection")) &&
            (plain.contains(QLatin1String("Total Vertices")) ||
             plain.contains(QLatin1String("Total Faces"))));
}

static QString localizedInfoHtml(const QString& source) {
    QTextDocument document;
    document.setHtml(source);
    const QString plain = document.toPlainText();
    if (!isInfoDocumentText(plain)) return {};
    struct Replacement { int start; int length; QString target; };
    std::vector<Replacement> replacements;
    static const QSet<QString> headings = {
        QStringLiteral("Primary"), QStringLiteral("Primary Selection"),
        QStringLiteral("Metadata"), QStringLiteral("Object"),
        QStringLiteral("Shape"), QStringLiteral("Geometry")};
    static const QRegularExpression fieldPattern(
        QStringLiteral(R"(^\s*(World-Space Modifiers|Install Available|Compatibility Base|Primary Selection|Scene Geometry|Scene Items|Total Vertices|Total Triangles|Total Quads|Total Faces|Total Lines|Content Type|Product ID|Global ID|Store ID|Daz Connect|Scene ID|Vertices|Triangles|Cameras|Modified|Installed|Metadata|Website|Created|Hidden|Author|Product|Dates|Lights|Nodes|Quads|Faces|Lines|Class|Label|Name|File|Path|Type|Version|Size)\s*:)"));
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QString line = block.text();
        for (qsizetype start = 0; start < line.size();) {
            qsizetype end = line.indexOf(QChar(0x2028), start);
            if (end < 0) end = line.size();
            const QString segment = line.mid(start, end - start);
            const QString trimmed = segment.trimmed();
            if (headings.contains(trimmed)) {
                const QString target = dictionaryExact(trimmed);
                if (!target.isEmpty())
                    replacements.push_back({block.position() + static_cast<int>(start + segment.indexOf(trimmed)),
                                            static_cast<int>(trimmed.size()), target});
            } else {
                const auto match = fieldPattern.match(segment);
                if (match.hasMatch()) {
                    const QString field = match.captured(1);
                    const QString key = field + QStringLiteral(" :");
                    const QString target = field == QLatin1String("Lines")
                        ? QStringLiteral("线数：") : dictionaryExact(key);
                    if (!target.isEmpty())
                        replacements.push_back({block.position() + static_cast<int>(start + match.capturedStart(1)),
                                                static_cast<int>(match.capturedEnd(0) - match.capturedStart(1)), target});
                    const QString value = segment.mid(match.capturedEnd(0)).trimmed();
                    const bool booleanField = field == QLatin1String("Hidden") ||
                        field == QLatin1String("Installed") || field == QLatin1String("Install Available");
                    const bool typeField = field == QLatin1String("Type") ||
                        field == QLatin1String("Content Type");
                    const bool sceneGeometry = field == QLatin1String("Scene Geometry");
                    if ((booleanField && (value == QLatin1String("Yes") || value == QLatin1String("No"))) ||
                        (typeField && (value == QLatin1String("Actor") || value == QLatin1String("Character"))) ||
                        (sceneGeometry && value == QLatin1String("Active / Base"))) {
                        const QString localizedValue = sceneGeometry ? QStringLiteral("当前 / 基础")
                            : dictionaryExact(value);
                        if (!localizedValue.isEmpty())
                            replacements.push_back({block.position() + static_cast<int>(start + segment.lastIndexOf(value)),
                                                    static_cast<int>(value.size()), localizedValue});
                    }
                }
            }
            start = end + 1;
        }
    }
    if (replacements.empty()) return {};
    for (auto it = replacements.rbegin(); it != replacements.rend(); ++it) {
        QTextCursor cursor(&document);
        cursor.setPosition(it->start);
        const QTextCharFormat format = cursor.charFormat();
        cursor.setPosition(it->start + it->length, QTextCursor::KeepAnchor);
        cursor.insertText(it->target, format);
    }
    return document.toHtml();
}

struct InfoDisplay {
    QPointer<QTextDocument> sourceDocument;
    QPointer<QTextBrowser> overlay;
    int revision = -1;
    bool queued = false;
    bool hasTranslation = false;
};
static QHash<QTextEdit*, InfoDisplay> g_infoDisplays;
static QSet<QTextEdit*> g_infoOverlayEdits;
static QPointer<QTimer> g_infoStateTimer;
static void ensureInfoStateTimer();

static int mappedScroll(int value, int fromMaximum, int toMaximum) {
    return fromMaximum > 0 ? qRound(double(value) * toMaximum / fromMaximum) : 0;
}

static void syncInfoDocument(QTextEdit* edit) {
    if (!edit || edit->objectName() == QLatin1String("dazstudio6_info_display")) return;
    if (!edit->isReadOnly()) {
        const auto existing = g_infoDisplays.constFind(edit);
        if (existing != g_infoDisplays.cend() && existing->overlay) {
            existing->overlay->hide();
            if (g_enabled && edit->isVisible()) ensureInfoStateTimer();
        }
        return;
    }
    const bool first = !g_infoDisplays.contains(edit);
    InfoDisplay& state = g_infoDisplays[edit];
    if (first) QObject::connect(edit, &QObject::destroyed, QApplication::instance(),
                                [edit] {
                                    g_infoDisplays.remove(edit);
                                    g_infoOverlayEdits.remove(edit);
                                });
    QTextDocument* document = edit->document();
    if (state.sourceDocument != document) {
        state.sourceDocument = document;
        state.revision = -1;
        state.hasTranslation = false;
        QPointer<QTextEdit> guarded(edit);
        QPointer<QTextDocument> watched(document);
        QObject::connect(document, &QTextDocument::contentsChanged, edit, [guarded, watched] {
            if (!guarded || guarded->document() != watched ||
                !g_infoDisplays.contains(guarded) || g_infoDisplays[guarded].queued) return;
            g_infoDisplays[guarded].queued = true;
            QTimer::singleShot(0, guarded, [guarded] {
                if (!guarded || !g_infoDisplays.contains(guarded)) return;
                g_infoDisplays[guarded].queued = false;
                syncInfoDocument(guarded);
            });
        });
    }
    if (!g_enabled) {
        if (state.overlay) state.overlay->hide();
        return;
    }
    if (state.revision == document->revision() && !state.hasTranslation) return;
    if (state.revision == document->revision() && state.overlay && state.hasTranslation) {
        state.overlay->setPalette(edit->palette());
        state.overlay->setFont(edit->font());
        state.overlay->setGeometry(edit->viewport()->rect());
        if (!state.overlay->isVisible() && edit->isVisible()) state.overlay->show();
        if (g_enabled && edit->isVisible()) ensureInfoStateTimer();
        return;
    }
    if (!isInfoDocumentText(edit->toPlainText())) {
        if (state.overlay) state.overlay->hide();
        state.revision = document->revision();
        state.hasTranslation = false;
        return;
    }
    const QString localized = localizedInfoHtml(edit->toHtml());
    if (localized.isEmpty()) {
        if (state.overlay) state.overlay->hide();
        state.revision = document->revision();
        state.hasTranslation = false;
        return;
    }
    if (!state.overlay) {
        auto* display = new QTextBrowser(edit->viewport());
        display->setObjectName(QStringLiteral("dazstudio6_info_display"));
        display->setFrameShape(QFrame::NoFrame);
        display->setReadOnly(true);
        display->setOpenLinks(false);
        display->setOpenExternalLinks(false);
        display->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        display->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        QPointer<QTextBrowser> guardedDisplay(display);
        QObject::connect(display, &QTextBrowser::anchorClicked, display,
            [guardedDisplay](const QUrl& url) {
                if (url.isRelative() && url.hasFragment() && guardedDisplay)
                    guardedDisplay->scrollToAnchor(url.fragment());
                else if (url.scheme() == QLatin1String("http") ||
                         url.scheme() == QLatin1String("https"))
                    QDesktopServices::openUrl(url);
            });
        QPointer<QTextEdit> guardedEdit(edit);
        QObject::connect(edit->verticalScrollBar(), &QScrollBar::valueChanged, display,
            [guardedDisplay, guardedEdit](int value) {
                if (!guardedDisplay || !guardedEdit) return;
                QScrollBar* source = guardedEdit->verticalScrollBar();
                QScrollBar* target = guardedDisplay->verticalScrollBar();
                QSignalBlocker block(target);
                target->setValue(mappedScroll(value, source->maximum(), target->maximum()));
            });
        QObject::connect(display->verticalScrollBar(), &QScrollBar::valueChanged, edit,
            [guardedDisplay, guardedEdit](int value) {
                if (!guardedDisplay || !guardedEdit) return;
                QScrollBar* source = guardedDisplay->verticalScrollBar();
                QScrollBar* target = guardedEdit->verticalScrollBar();
                QSignalBlocker block(target);
                target->setValue(mappedScroll(value, source->maximum(), target->maximum()));
            });
        state.overlay = display;
        g_infoOverlayEdits.insert(edit);
    }
    QTextBrowser* display = state.overlay;
    display->setPalette(edit->palette());
    display->setFont(edit->font());
    display->document()->setDocumentMargin(document->documentMargin());
    display->setGeometry(edit->viewport()->rect());
    const int scroll = edit->verticalScrollBar()->value();
    display->setHtml(localized); // plugin-owned document only
    display->verticalScrollBar()->setValue(mappedScroll(scroll,
        edit->verticalScrollBar()->maximum(), display->verticalScrollBar()->maximum()));
    state.revision = document->revision();
    state.hasTranslation = true;
    display->show();
    display->raise();
    ensureInfoStateTimer();
}

// QTextEdit::setReadOnly has no change notification. A host can switch a
// previously translated information pane into an editor without repainting
// its viewport (the display copy covers it). Monitor only panes that actually
// have a plugin-owned display, and stop when those panes are destroyed.
static void ensureInfoStateTimer() {
    if (!g_infoStateTimer) {
        auto* timer = new QTimer(QApplication::instance());
        timer->setInterval(100);
        QObject::connect(timer, &QTimer::timeout, timer, [] {
            if (!g_enabled) {
                g_infoStateTimer->stop();
                return;
            }
            std::vector<QPointer<QTextEdit>> watched;
            watched.reserve(static_cast<size_t>(g_infoOverlayEdits.size()));
            for (QTextEdit* edit : std::as_const(g_infoOverlayEdits))
                watched.emplace_back(edit);
            bool visiblePane = false;
            if (watched.empty()) {
                g_infoStateTimer->stop();
                return;
            }
            for (const auto& edit : watched) {
                if (!edit || !edit->isVisible()) continue;
                visiblePane = true;
                const auto state = g_infoDisplays.constFind(edit.data());
                if (state == g_infoDisplays.cend() || !state->overlay) continue;
                if (!edit->isReadOnly()) {
                    if (!state->overlay->isHidden()) state->overlay->hide();
                } else if (g_enabled && edit->isVisible() && state->hasTranslation &&
                           state->overlay->isHidden()) {
                    syncInfoDocument(edit);
                }
            }
            if (!visiblePane) g_infoStateTimer->stop();
        });
        g_infoStateTimer = timer;
    }
    if (!g_infoStateTimer->isActive()) g_infoStateTimer->start();
}

class TranslateDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QString displayText(const QVariant& value, const QLocale& locale) const override {
        QString original = QStyledItemDelegate::displayText(value, locale);
        if (original.isEmpty() || containsCjk(original)) return original;
        QString t = translated(original);
        return t.isEmpty() ? original : t;
    }
};

// DAZ's content and category sidebars use a private paint delegate. The
// generic Qt delegate is never called there, while replacing the model would
// disturb selection and tree expansion. Translate only the painted style
// option for this known navigation view; preserve DAZ's delegate for all
// event handling and sizing.
class NavigationTranslateDelegate final : public QStyledItemDelegate {
public:
    NavigationTranslateDelegate(QAbstractItemView* view, QAbstractItemDelegate* original)
        : QStyledItemDelegate(view), original_(original) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        const QString replacement = translated(index.data(Qt::DisplayRole).toString());
        if (replacement.isEmpty()) {
            if (original_) original_->paint(painter, option, index);
            return;
        }
        QStyleOptionViewItem copy(option);
        initStyleOption(&copy, index);
        copy.text = replacement;
        const QWidget* widget = option.widget;
        QStyle* style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &copy, painter, widget);
    }

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override {
        return original_ ? original_->sizeHint(option, index)
                         : QStyledItemDelegate::sizeHint(option, index);
    }

    bool editorEvent(QEvent* event, QAbstractItemModel* model,
                     const QStyleOptionViewItem& option,
                     const QModelIndex& index) override {
        return original_ && original_->editorEvent(event, model, option, index);
    }

    bool helpEvent(QHelpEvent* event, QAbstractItemView* view,
                   const QStyleOptionViewItem& option,
                   const QModelIndex& index) override {
        return original_ && original_->helpEvent(event, view, option, index);
    }

private:
    QPointer<QAbstractItemDelegate> original_;
};

// Several DAZ panes use private item delegates that render text without a
// QPainter::drawText call. Supply the host delegate with a translated
// DisplayRole only while it paints. The view's model, selection, editing, and
// all non-display roles continue to use their original indexes.
class HostViewDisplayProxyModel final : public QIdentityProxyModel {
public:
    using QIdentityProxyModel::QIdentityProxyModel;

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override {
        const QVariant source = QIdentityProxyModel::data(index, role);
        if (role != Qt::DisplayRole || !g_enabled) return source;
        const QString target = translated(source.toString());
        return target.isEmpty() ? source : QVariant(target);
    }

    // This proxy is passed only to the host delegate's paint path. A private
    // delegate must never be able to write through its temporary display index.
    bool setData(const QModelIndex&, const QVariant&, int = Qt::EditRole) override {
        return false;
    }
    bool setItemData(const QModelIndex&, const QMap<int, QVariant>&) override {
        return false;
    }
};

class HostViewPaintDelegate final : public QAbstractItemDelegate {
public:
    HostViewPaintDelegate(QAbstractItemView* view, QAbstractItemDelegate* original)
        : QAbstractItemDelegate(view), original_(original), proxy_(this) {
        connect(original, &QAbstractItemDelegate::commitData,
                this, &QAbstractItemDelegate::commitData);
        connect(original, &QAbstractItemDelegate::closeEditor,
                this, &QAbstractItemDelegate::closeEditor);
        connect(original, &QAbstractItemDelegate::sizeHintChanged,
                this, &QAbstractItemDelegate::sizeHintChanged);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        if (!original_ || !index.isValid()) return;
        if (!g_enabled || translated(index.data(Qt::DisplayRole).toString()).isEmpty()) {
            original_->paint(painter, option, index);
            return;
        }
        if (proxy_.sourceModel() != index.model())
            proxy_.setSourceModel(const_cast<QAbstractItemModel*>(index.model()));
        original_->paint(painter, option, proxy_.mapFromSource(index));
    }

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override {
        return original_ ? original_->sizeHint(option, index) : QSize();
    }

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option,
                          const QModelIndex& index) const override {
        return original_ ? original_->createEditor(parent, option, index) : nullptr;
    }
    void destroyEditor(QWidget* editor, const QModelIndex& index) const override {
        if (original_) original_->destroyEditor(editor, index);
    }
    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        if (original_) original_->setEditorData(editor, index);
    }
    void setModelData(QWidget* editor, QAbstractItemModel* model,
                      const QModelIndex& index) const override {
        if (original_) original_->setModelData(editor, model, index);
    }
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                              const QModelIndex& index) const override {
        if (original_) original_->updateEditorGeometry(editor, option, index);
    }

    bool editorEvent(QEvent* event, QAbstractItemModel* model,
                     const QStyleOptionViewItem& option,
                     const QModelIndex& index) override {
        return original_ && original_->editorEvent(event, model, option, index);
    }

    bool helpEvent(QHelpEvent* event, QAbstractItemView* view,
                   const QStyleOptionViewItem& option,
                   const QModelIndex& index) override {
        return original_ && original_->helpEvent(event, view, option, index);
    }

private:
    QPointer<QAbstractItemDelegate> original_;
    mutable HostViewDisplayProxyModel proxy_;
};

// ---------------------------------------------------------------------------
// DisplayLayer: QProxyStyle-based painting + sizing translation.
//
// This covers every control whose text is drawn through QStyle (buttons,
// checkboxes, menu items, group-box titles, tab bars, combo buttons, header
// sections, tool buttons). It uses only Qt's public virtual API: no hard-coded
// mangled symbol names and no hand-written x64 sret ABI model, so it is safe
// within the supported Qt 6 family. The widget text is never mutated; translation happens at
// the style boundary. The PaintLayer (drawText IAT) below never double-
// translates because it short-circuits on any string that already contains CJK.
// ---------------------------------------------------------------------------
class ChineseProxyStyle : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;

    void drawControl(ControlElement element, const QStyleOption* option,
                     QPainter* painter, const QWidget* widget = nullptr) const override {
        if (option && element == CE_ItemViewItem) {
            if (const auto* item = qstyleoption_cast<const QStyleOptionViewItem*>(option)) {
                const QString tr = translated(item->text);
                if (!tr.isEmpty()) {
                    QStyleOptionViewItem copy(*item);
                    copy.text = tr;
                    QProxyStyle::drawControl(element, &copy, painter, widget);
                    return;
                }
            }
        } else if (option && element == CE_MenuItem) {
            // QComboBox popups use Qt's menu-style delegate instead of the
            // ordinary item-view delegate. Translate its paint option only;
            // the combo model, currentText, index and user data stay original.
            if (const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option)) {
                const QString tr = translated(item->text);
                if (!tr.isEmpty()) {
                    QStyleOptionMenuItem copy(*item);
                    copy.text = tr;
                    QProxyStyle::drawControl(element, &copy, painter, widget);
                    return;
                }
            }
        }
        QProxyStyle::drawControl(element, option, painter, widget);
    }

    void drawItemText(QPainter* painter, const QRect& rect, int flags,
                      const QPalette& pal, bool enabled, const QString& text,
                      QPalette::ColorRole textRole = QPalette::NoRole) const override {
        const QString tr = translated(text);
        const QString draw = tr.isEmpty() ? text : tr;
        // Plugin menu actions share the attribution blue.
        if (text == QStringLiteral("中/英") ||
            text == QStringLiteral("Bilibili 神说要凑数汉化")) {
            // The base drawItemText() re-selects the pen from the palette, so a
            // setPen() here would be overridden.  Pass a palette whose ButtonText
            // (the role CE_MenuBarItem uses) is blue instead.
            QPalette p = pal;
            const QColor blue(0x66, 0xAA, 0xFF);   // same #66aaff as the old links
            p.setColor(QPalette::WindowText, blue);
            p.setColor(QPalette::ButtonText, blue);
            QProxyStyle::drawItemText(painter, rect, flags, p, enabled, draw, textRole);
            return;
        }
        QProxyStyle::drawItemText(painter, rect, flags, pal, enabled,
                                  draw, textRole);
    }

    QRect itemTextRect(const QFontMetrics& fm, const QRect& r, int flags,
                       bool enabled, const QString& text) const override {
        QString tr = translated(text);
        return QProxyStyle::itemTextRect(fm, r, flags, enabled,
                                         tr.isEmpty() ? text : tr);
    }

};

static bool g_proxyStyleInstalled = false;

static void installProxyStyle() {
    if (g_proxyStyleInstalled || !QApplication::instance()) return;
    // IMPORTANT: never hand QApplication::style() (Qt's globally-owned style) to
    // QProxyStyle -- the proxy would delete it on destruction, and Qt would too,
    // causing a double free. Wrap a *fresh* instance of the same style instead
    // (QProxyStyle takes ownership of the base it is given).
    QStyle* current = QApplication::style();
    const QString key = current ? current->objectName() : QString();
    QStyle* base = QStyleFactory::create(key.isEmpty() ? QStringLiteral("fusion")
                                                       : key);
    // A host-specific style cannot be cloned through QStyleFactory. Keep it
    // intact; painter and measurement hooks still cover its Qt text calls.
    if (!base) return;
    // A private style can advertise a factory key while overriding its paint
    // behavior. Replacing it with the factory's stock implementation would
    // silently drop those host controls and their appearance.
    if (current && typeid(*base) != typeid(*current)) {
        delete base;
        return;
    }
    QApplication::setStyle(new ChineseProxyStyle(base));
    g_proxyStyleInstalled = true;
}

// ---------------------------------------------------------------------------
// Item-view delegation: list/tree/table items are translated via the delegate.
// Everything else is translated only at QPainter::drawText call time.
// ---------------------------------------------------------------------------
static void applyWidget(QWidget* w);

struct WindowTitleState {
    QString source;
    QString display;
    bool writing = false;
};
static QHash<QWidget*, QSharedPointer<WindowTitleState>> g_windowTitles;

// The OS paints native captions outside QPainter. A window title is a UI-only
// QWidget property, so it can be translated without touching scene/model data.
// Remember the host's latest title and restore it when the language is disabled.
// A host WindowTitleChange while Chinese is active replaces the saved source;
// our own change event is ignored to avoid translating a translation.
static void syncDialogTitle(QWidget* widget) {
    if (!widget || !widget->isWindow() || qobject_cast<QMenu*>(widget) ||
        (widget->windowFlags() & Qt::FramelessWindowHint)) return;
    const QString current = widget->windowTitle();
    auto state = g_windowTitles.value(widget);
    if (state && state->writing) return;
    if (!state) {
        if (!g_enabled || current.isEmpty() || translated(current).isEmpty()) return;
        state.reset(new WindowTitleState{current, current, false});
        g_windowTitles.insert(widget, state);
        QObject::connect(widget, &QObject::destroyed, QApplication::instance(),
                         [widget] { g_windowTitles.remove(widget); });
    } else if (current != state->display) {
        state->source = current;
    }
    const QString localized = translated(state->source);
    const QString target = localized.isEmpty() ? state->source : localized;
    state->display = target;
    if (current == target) return;
    QScopedValueRollback<bool> writeGuard(state->writing, true);
    widget->setWindowTitle(target);
}

static void applyTranslations(const WidgetSnapshot& widgets) {
    if (!g_enabled) return;
    for (const auto& w : widgets)
        applyWidget(w);
}

// ---------------------------------------------------------------------------
// CElidingLabel (Qt Advanced Docking) read-only full-text access.
// Its tooltip retains the full source while QLabel::text() may be elided.
// ---------------------------------------------------------------------------
static bool isElidingLabel(QWidget* w) {
    return w && QString::fromLatin1(w->metaObject()->className()) ==
                    QLatin1String("ads::CElidingLabel");
}

// Full source text for a label, masking Qt Advanced Docking eliding labels.
static QString labelSource(QLabel* lbl) {
    if (!lbl) return {};
    QString t = lbl->text();
    // ads::CElidingLabel keeps the FULL source in the toolTip (set by its own
    // setText) while QLabel::text() holds only the elided fragment drawn
    // (e.g. "Mater…" for "Material").  Reading the toolTip therefore recovers
    // the complete string for dictionary lookup without a by-value call.
    if (isElidingLabel(lbl)) {
        QString tip = lbl->toolTip();
        if (!tip.isEmpty()) return tip;
        return t;
    }
    // 原生控件（普通 QLabel）的 text() 就是完整原文（省略只发生在绘制阶段，
    // 不修改存值），直接返回即可。不再回退到 toolTip。
    return t;
}

// Flip the 中/英 state. Scene/model source and QML bindings stay intact while
// their display layers refresh; UI-only window titles restore their source.
// One weak widget snapshot
// covers callbacks that may destroy controls. Newly created controls receive
// the current language through their Show/Polish events and initial layout.
static void toggleTranslation() {
    static bool switching = false;
    if (switching) return;
    QScopedValueRollback<bool> toggleGuard(switching, true);
    g_enabled = !g_enabled;
    const auto widgets = guardedObjects(QApplication::allWidgets());
    for (const auto& widget : widgets) applyWidget(widget);
    refreshQuickTextLayouts();
    // Custom-painted / docked controls cache the text widths and item positions
    // they measured at startup and keep using them after a language switch.
    // Broadcasting a font change makes each re-measure its content for the new
    // language (Qt widgets recompute cached metrics in changeEvent(FontChange)),
    // which is what clicking a node also does -- a plain repaint() only redraws
    // the stale cache and is not enough.
    g_hiddenLayoutRefresh.clear();
    for (const auto& w : widgets) {
        // Hidden panes receive their current-language layout when shown.
        // FontChange on every cached pane makes a toggle scale with the
        // entire workspace rather than its visible interface.
        if (!w) continue;
        if (!w->isVisible()) {
            g_hiddenLayoutRefresh.insert(w.data(), w);
            continue;
        }
        QEvent ev(QEvent::FontChange);
        QApplication::sendEvent(w, &ev);
    }
    refreshLayouts(widgets);
    const auto tops = guardedObjects(QApplication::topLevelWidgets());
    for (const auto& w : tops) {
        if (!w || !w->isVisible()) continue;
        // Force a synchronous re-layout so width follows the language width
        // immediately, instead of waiting for a deferred LayoutRequest.
        // QLayout::activate() re-runs doResize() so the dock/central content
        // sizes follow the measured Chinese / English width right now.  (The
        // menu bar's own action rects are refreshed by FontChange above.)
        if (QLayout* lay = w->layout()) {
            lay->invalidate();   // clear the "already activated" flag
            lay->activate();     // size children (and the menu bar) right now
        }
        // Keep the user's window geometry. Layout invalidation is sufficient.
    }
    repaintAll(std::move(widgets));
}

class ComboPaintProxyModel final : public QIdentityProxyModel {
public:
    ComboPaintProxyModel(QComboBox *combo, QObject *parent)
        : QIdentityProxyModel(parent), combo_(combo) {}

    bool setData(const QModelIndex &, const QVariant &, int) override { return false; }
    bool setItemData(const QModelIndex &, const QMap<int, QVariant> &) override { return false; }

    QVariant data(const QModelIndex &index,
                  int role = Qt::DisplayRole) const override {
        const QVariant sourceValue = QIdentityProxyModel::data(index, role);
        if (role != Qt::DisplayRole || !g_enabled || !combo_)
            return sourceValue;
        const QString source = sourceValue.toString();
        const QString result = translated(source);
        return result.isEmpty() ? sourceValue : QVariant(result);
    }

private:
    QPointer<QComboBox> combo_;
};

// The wrapper delegates painting to Qt's original combo delegate, supplying
// an identity-proxy index whose DisplayRole alone is translated. All other
// roles, the source model, and selection behavior remain unchanged.
class ComboPaintDelegate final : public QAbstractItemDelegate {
public:
    ComboPaintDelegate(QAbstractItemView *view, QComboBox *combo,
                       QAbstractItemDelegate *original)
        : QAbstractItemDelegate(view), original_(original),
          proxy_(combo, this), fallback_(this) {
        connect(original, &QAbstractItemDelegate::commitData,
                this, &QAbstractItemDelegate::commitData);
        connect(original, &QAbstractItemDelegate::closeEditor,
                this, &QAbstractItemDelegate::closeEditor);
        connect(original, &QAbstractItemDelegate::sizeHintChanged,
                this, &QAbstractItemDelegate::sizeHintChanged);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override {
        if (!index.isValid())
            return;
        ensureSourceModel(index.model());
        const QModelIndex displayIndex = proxy_.mapFromSource(index);
        activeDelegate()->paint(painter, option, displayIndex);
    }

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override {
        if (!index.isValid())
            return {};
        ensureSourceModel(index.model());
        return activeDelegate()->sizeHint(option, proxy_.mapFromSource(index));
    }

    // Only painting and measurement see the display proxy. All interactions
    // retain the host's real index/model and the original delegate's behavior.
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override {
        return activeDelegate()->createEditor(parent, option, index);
    }
    void destroyEditor(QWidget *editor, const QModelIndex &index) const override {
        activeDelegate()->destroyEditor(editor, index);
    }
    void setEditorData(QWidget *editor, const QModelIndex &index) const override {
        activeDelegate()->setEditorData(editor, index);
    }
    void setModelData(QWidget *editor, QAbstractItemModel *model,
                      const QModelIndex &index) const override {
        activeDelegate()->setModelData(editor, model, index);
    }
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const override {
        activeDelegate()->updateEditorGeometry(editor, option, index);
    }
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option,
                     const QModelIndex &index) override {
        return activeDelegate()->editorEvent(event, model, option, index);
    }
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
                   const QStyleOptionViewItem &option,
                   const QModelIndex &index) override {
        return activeDelegate()->helpEvent(event, view, option, index);
    }

private:
    QAbstractItemDelegate *activeDelegate() const {
        return original_ ? original_.data() : &fallback_;
    }

    void ensureSourceModel(const QAbstractItemModel *model) const {
        if (proxy_.sourceModel() != model)
            proxy_.setSourceModel(const_cast<QAbstractItemModel *>(model));
    }

    QPointer<QAbstractItemDelegate> original_;
    mutable ComboPaintProxyModel proxy_;
    mutable QStyledItemDelegate fallback_;
};

static void installComboDelegate(QComboBox* combo) {
    auto* view = combo ? combo->view() : nullptr;
    if (!view || dynamic_cast<ComboPaintDelegate*>(view->itemDelegate())) return;
    auto* original = view->itemDelegate();
    if (!original) return;
    // Known Qt delegates can consume an identity proxy without private-model casts.
    const char* type = typeid(*original).name();
    if (typeid(*original) != typeid(QItemDelegate) &&
        typeid(*original) != typeid(QStyledItemDelegate) &&
        std::strcmp(type, "class QComboBoxDelegate") != 0 &&
        std::strcmp(type, "class QComboMenuDelegate") != 0) return;
    view->setItemDelegate(new ComboPaintDelegate(view, combo, original));
    view->viewport()->update();
}

// Only wrap the view's *genuinely default* delegate. A custom delegate (which
// DazStudio6 uses for its node / property editors) owns its own paint/editor
// logic; replacing it would silently drop that behavior. Text from custom
// delegates is still translated at render time by the QStyle + QPainter hooks,
// so we only need displayText translation for the stock QStyledItemDelegate.
static bool isDefaultItemDelegate(QAbstractItemView* view) {
    QAbstractItemDelegate* d = view->itemDelegate();
    // A subclass without Q_OBJECT inherits the base metaobject name. RTTI
    // distinguishes it without discarding its paint/editor behavior.
    return d && typeid(*d) == typeid(QStyledItemDelegate);
}

// Install only the display-layer delegate. Standard controls are handled by
// drawText hooks, leaving their text properties and sizeHint inputs untouched.
// Called on Show / Polish as controls appear, and when translation is enabled.
static void applyWidget(QWidget* w) {
    if (!w) return;
    if (w->objectName() == QLatin1String("dazstudio6_info_display") ||
        w->objectName() == QLatin1String("dazstudio6_linked_label_display")) return;
    if (w->isWindow()) syncDialogTitle(w);
    if (auto* edit = qobject_cast<QTextEdit*>(w)) syncInfoDocument(edit);
    if (auto* label = qobject_cast<QLabel*>(w)) {
        syncLinkedRichLabel(label);
        return;
    }
    if (!g_enabled) return;
    if (auto* view = qobject_cast<QAbstractItemView*>(w)) {
        const char* delegateClass = view->itemDelegate()
            ? view->itemDelegate()->metaObject()->className() : "";
        const bool privateAssetOrPropertyDelegate =
            ((w->inherits("DzAssetContainerTreeView") || w->inherits("DzAssetView") ||
              w->inherits("DzAssetContainerView")) &&
             std::strcmp(delegateClass, "DzStyledAssetItemDelegate") == 0) ||
            ((w->inherits("DzAssetContainerColumnView") || w->inherits("DzSmartSizeListView")) &&
             std::strcmp(delegateClass, "DzStyledColumnItemDelegate") == 0) ||
            ((w->inherits("DzSideNavPropertyListView") ||
              w->inherits("DzDraggableSideNavPropertyListView")) &&
             std::strcmp(delegateClass, "DzPropertyListItemDelegate") == 0) ||
            (w->inherits("DzSceneView") &&
             std::strcmp(delegateClass, "DzStyledSceneItemDelegate") == 0);
        if (privateAssetOrPropertyDelegate &&
            !dynamic_cast<HostViewPaintDelegate*>(view->itemDelegate())) {
            view->setItemDelegate(new HostViewPaintDelegate(view, view->itemDelegate()));
            view->viewport()->update();
            return;
        }
        const bool privateNavigationDelegate =
            (w->inherits("DzContentSideNavigationView") &&
             std::strcmp(delegateClass, "DzContentSideNavigationItemDelegate") == 0) ||
            (w->inherits("DzPropertyGroupTreeView") &&
             std::strcmp(delegateClass, "DzPropertyGroupTreeAssetItemDelegate") == 0);
        if (privateNavigationDelegate &&
            !dynamic_cast<NavigationTranslateDelegate*>(view->itemDelegate())) {
            view->setItemDelegate(new NavigationTranslateDelegate(view, view->itemDelegate()));
            view->viewport()->update();
            return;
        }
        // Install when the popup view is created or shown. Calling combo->view()
        // on every combobox at startup would eagerly create hidden popups.
        for (QWidget* owner = view->parentWidget(); owner; owner = owner->parentWidget()) {
            if (auto* combo = qobject_cast<QComboBox*>(owner)) {
                installComboDelegate(combo);
                break;
            }
        }
        if (isDefaultItemDelegate(view)) {
            auto* d = new TranslateDelegate(view);
            view->setItemDelegate(d);
        }
    }
}

// ---------------------------------------------------------------------------
// translatable-string test (used by manual text capture)
// ---------------------------------------------------------------------------
static bool isTranslatableString(const QString& s) {
    QString t = s.trimmed();
    if (t.isEmpty() || containsCjk(t)) return false;
    if (t.size() < 2) return false;
    if (t[0] == '<') return false;                 // HTML
    if (t.startsWith(QLatin1String("http://")) ||
        t.startsWith(QLatin1String("https://"))) return false;
    // numeric detection
    bool numeric = true;
    for (QChar c : t) {
        if (!(c.isDigit() || c == '.' || c == ',' || c == '%' || c == '-' ||
              c == '+' || c == 'e' || c == 'E' || c == ' ')) { numeric = false; break; }
    }
    return !numeric;
}

// ---------------------------------------------------------------------------
// Manual untranslated-text sniffer (Shift + `): walk the live UI read-only and
// append every English string not yet in the dictionary to the user's Desktop
// as <Desktop>\DazStudio6_untranslated_zh.json (sp-translation-v1, empty values). Each
// press only ADDS entries that aren't already there, never overwrites existing
// ones (so manually filled values survive).  Unlike the old ST_TOUR/ST_TRPROBE
// probes it never mutates the UI and only runs on hotkey.
// ---------------------------------------------------------------------------
static void collectMenuActions(QMenu* menu, const std::function<void(const QString&)>& add,
                               QSet<QMenu*>& visited) {
    if (!menu || visited.contains(menu) || visited.size() >= 1024) return;
    visited.insert(menu);
    for (QAction* a : menu->actions()) {
        if (!a->text().isEmpty()) add(a->text());
        if (a->menu()) collectMenuActions(a->menu(), add, visited);
    }
}

// Walk each item's model recursively so collapsed branches are searched too.
// This reads DisplayRole only; it does not expand nodes or mutate the control.
// Depth and cell budgets keep pathological or cyclic custom models bounded.
static void collectModelDeep(QAbstractItemModel* model,
                             const QModelIndex& parent,
                             const std::function<void(const QString&)>& add,
                             int depth, int& budget, int maxDepth = 64) {
    if (!model || depth > maxDepth || budget <= 0) return;

    const int rows = model->rowCount(parent);
    const int columns = model->columnCount(parent);
    if (rows <= 0 || columns <= 0) return;

    for (int row = 0; row < rows && budget > 0; ++row) {
        const QModelIndex childParent = model->index(row, 0, parent);
        for (int column = 0; column < columns && budget > 0; ++column) {
            const QModelIndex child = model->index(row, column, parent);
            const QVariant value = child.data(Qt::DisplayRole);
            if (value.isValid()) add(value.toString());
            --budget;
        }
        collectModelDeep(model, childParent, add, depth + 1, budget, maxDepth);
    }
}

static void captureUntranslated() {
    std::map<std::string, std::string> pending;
    auto add = [&](const QString& s) {
        if (!isTranslatableString(s)) return;
        std::string k = s.trimmed().toUtf8().constData();
        // The display lookup also accepts mnemonic, spacing and case variants.
        // Do not report a string as missing when the UI already translates it.
        if (k.empty() || !translatedUncached(s).isEmpty()) return;
        pending.emplace(k, "");
    };
    const auto widgets = guardedObjects(QApplication::allWidgets());
    // Shared across all controls so deeply nested or very large models cannot
    // stall the GUI thread for an unbounded amount of time.
    int cellBudget = 20000;
    QSet<QMenu*> menusSeen;
    QSet<QAbstractItemModel*> modelsSeen;
    for (const auto& w : widgets) {
        if (!w) continue;
        if (auto* lbl = qobject_cast<QLabel*>(w)) add(labelSource(lbl));
        if (auto* btn = qobject_cast<QAbstractButton*>(w)) add(btn->text());
        // Capture the UI hint, never user-entered names, paths, email or passwords.
        if (auto* le = qobject_cast<QLineEdit*>(w)) add(le->placeholderText());
        if (auto* cb = qobject_cast<QComboBox*>(w)) {
            add(cb->currentText());
            for (int i = 0; i < cb->count(); ++i) add(cb->itemText(i));
        }
        if (auto* tb = qobject_cast<QTabBar*>(w))
            for (int i = 0; i < tb->count(); ++i) add(tb->tabText(i));
        if (!w->toolTip().isEmpty()) add(w->toolTip());
        if (auto* menu = qobject_cast<QMenu*>(w))
            collectMenuActions(menu, add, menusSeen);
        if (auto* mb = qobject_cast<QMenuBar*>(w))
            for (QAction* a : mb->actions()) {
                add(a->text());
                if (a->menu()) collectMenuActions(a->menu(), add, menusSeen);
            }
        if (auto* tb2 = qobject_cast<QToolBar*>(w))
            for (QAction* a : tb2->actions()) add(a->text());
        if (auto* view = qobject_cast<QAbstractItemView*>(w)) {
            if (view->model() && cellBudget > 0 && !modelsSeen.contains(view->model())) {
                modelsSeen.insert(view->model());
                collectModelDeep(view->model(), QModelIndex(), add,
                                 0, cellBudget);
            }
        }
    }


    // Qt Quick panels do not expose their labels as QWidget children. Capture
    // visible display text only, never TextInput/TextEdit user-entered content.
    std::vector<QPointer<QQuickItem>> quickItems;
    QSet<QQuickWindow*> quickWindows;
    for (const auto& widget : widgets) {
        if (auto* quick = qobject_cast<QQuickWidget*>(widget)) {
            quickItems.push_back(quick->rootObject());
            quickWindows.insert(quick->quickWindow());
        }
    }
    for (const auto& window : guardedObjects(QGuiApplication::allWindows())) {
        if (auto* quick = qobject_cast<QQuickWindow*>(window))
            if (!quickWindows.contains(quick)) quickItems.push_back(quick->contentItem());
    }
    while (!quickItems.empty() && cellBudget > 0) {
        QPointer<QQuickItem> item = quickItems.back();
        quickItems.pop_back();
        if (!item || !item->isVisible()) continue;
        --cellBudget;
        if (item->inherits("QQuickText")) {
            add(item->property("text").toString());
        }
        for (QQuickItem* child : item->childItems()) quickItems.push_back(child);
    }

    // Save to the user's Desktop so it is easy to find.
    wchar_t desktop[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desktop)) ||
        !desktop[0])
        return;
    const std::wstring path =
        std::wstring(desktop) + L"\\DazStudio6_untranslated_zh.json";

    // Load whatever was captured on a previous press so we only ADD new keys
    // and never clobber existing ones (including any values already filled in).
    std::map<std::string, std::string> merged;
    QString saveError;
    bool fileExists = false;
    {
        QFile f(QString::fromStdWString(path));
        fileExists = f.exists();
        if (fileExists && !f.open(QIODevice::ReadOnly)) {
            saveError = f.errorString();
        } else if (f.isOpen()) {
            QJsonParseError err{};
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
            if (err.error == QJsonParseError::NoError && doc.isObject() &&
                doc.object().value(QLatin1String("translations")).isObject()) {
                const QJsonObject tr = doc.object()
                                           .value(QLatin1String("translations"))
                                           .toObject();
                for (auto it = tr.constBegin(); it != tr.constEnd(); ++it) {
                    if (!it.value().isString()) {
                        saveError = QStringLiteral("已有采集文件包含非文本译文，已保留原文件。");
                        break;
                    }
                    merged[it.key().toStdString()] = it.value().toString().toStdString();
                }
            } else saveError = QStringLiteral("已有采集文件格式无效，已保留原文件，请先备份并修复。");
        }
    }
    int added = 0;
    for (const auto& kv : pending) {
        if (merged.emplace(kv.first, "").second) ++added;
    }
    // Write only when there are new entries; an empty first capture does not
    // claim to have saved a file that does not exist.
    if (added > 0 && saveError.isEmpty()) {
        std::string json = "{\n  \"schema\": \"sp-translation-v1\",\n"
                           "  \"id\": \"dazstudio6-untranslated\",\n"
                           "  \"language\": \"zh-CN\",\n"
                           "  \"description\": \"Shift+` 增量采集的未翻译词条（待填写）\",\n"
                           "  \"translations\": {\n";
        bool first = true;
        for (const auto& kv : merged) {
            if (!first) json += ",\n";
            json += "    \"" + jsonEscape(kv.first) + "\": \"" + jsonEscape(kv.second) + "\"";
            first = false;
        }
        json += "\n  }\n}\n";
        QSaveFile output(QString::fromStdWString(path));
        if (!output.open(QIODevice::WriteOnly) ||
            output.write(json.data(), static_cast<qint64>(json.size())) != static_cast<qint64>(json.size()) ||
            !output.commit()) saveError = output.errorString();
    }
    // Defer the pop-up until after this shortcut event is fully processed, so
    // a modal dialog is never shown from inside the event filter.
    const int         addedCount = added;
    const int         totalCount = static_cast<int>(merged.size());
    const std::wstring savedPath = path;
    QTimer::singleShot(0, QApplication::instance(), [addedCount, totalCount, savedPath, saveError, fileExists]() {
        if (!saveError.isEmpty()) {
            QMessageBox::warning(nullptr, QStringLiteral("采集保存失败"), saveError);
            return;
        }
        const QString summary = QStringLiteral("已捕获 ") + QString::number(addedCount) +
            QStringLiteral(" 条（共 ") + QString::number(totalCount) + QStringLiteral(" 条）。");
        QMessageBox::information(nullptr, QStringLiteral("未翻译词条"),
            (addedCount > 0 || fileExists)
                ? summary + QStringLiteral("\n词典位置：\n") + QString::fromStdWString(savedPath)
                : summary + QStringLiteral("\n当前界面没有可采集的新词条，未生成文件。"));
    });
}

class TranslatorFilter : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* object, QEvent* event) override {
        // Lifecycle handling stays active in English mode. Late/recreated
        // panels and menu bars must retain their observer and toggle controls.
        if (event->type() == QEvent::WindowTitleChange) {
            if (auto* widget = qobject_cast<QWidget*>(object))
                syncDialogTitle(widget);
        }
        if (event->type() == QEvent::Resize || event->type() == QEvent::FontChange ||
            event->type() == QEvent::PaletteChange) {
            if (auto* widget = qobject_cast<QWidget*>(object)) {
                if (auto* label = qobject_cast<QLabel*>(widget)) {
                    if (g_linkedLabelDisplays.contains(label)) syncLinkedRichLabel(label);
                }
                auto* edit = qobject_cast<QTextEdit*>(widget);
                if (!edit) {
                    edit = qobject_cast<QTextEdit*>(widget->parentWidget());
                    if (edit && widget != edit->viewport()) edit = nullptr;
                }
                if (edit && g_infoDisplays.contains(edit)) syncInfoDocument(edit);
            }
        }
        // QTextEdit has no readOnlyChanged signal. If the host turns an info
        // pane into an editor, remove our display copy before its next paint
        // so the original editable viewport can receive input again.
        if (event->type() == QEvent::Paint) {
            if (auto* widget = qobject_cast<QWidget*>(object)) {
                auto* edit = qobject_cast<QTextEdit*>(widget);
                if (!edit) {
                    edit = qobject_cast<QTextEdit*>(widget->parentWidget());
                    if (edit && widget != edit->viewport()) edit = nullptr;
                }
                if (edit && !edit->isReadOnly() && g_infoDisplays.contains(edit))
                    syncInfoDocument(edit);
            }
        }
        if (event->type() == QEvent::Show) {
            if (auto* widget = qobject_cast<QWidget*>(object)) {
                queueModuleHookRefresh();
                auto pending = g_hiddenLayoutRefresh.find(widget);
                if (pending != g_hiddenLayoutRefresh.end() && pending.value() != widget) {
                    g_hiddenLayoutRefresh.erase(pending);
                    pending = g_hiddenLayoutRefresh.end();
                }
                if (pending != g_hiddenLayoutRefresh.end()) {
                    QPointer<QWidget> guard(widget);
                    // Show reaches the application filter before the widget's
                    // own showEvent. Re-measure only after host initialization.
                    QTimer::singleShot(0, widget, [guard] {
                        if (!guard || !guard->isVisible() ||
                            !g_hiddenLayoutRefresh.remove(guard.data())) return;
                        QEvent fontChange(QEvent::FontChange);
                        QApplication::sendEvent(guard, &fontChange);
                        if (!guard) return;
                        // Match refreshLayouts(): DAZ menu action geometry is
                        // recalculated by FontChange itself, and invalidating
                        // its QMenuBar layout can blank the top menu.
                        if (!qobject_cast<QMenuBar*>(guard) &&
                            !qobject_cast<QMenu*>(guard)) {
                            guard->updateGeometry();
                            if (guard->layout()) guard->layout()->invalidate();
                        }
                        guard->update();
                    });
                }
            }
            if (qobject_cast<QMenuBar*>(object)) installAuthorLink();
            if (object->inherits("DzMainWindow") || object->objectName() == QLatin1String("MainWindowMenuWgt"))
                QTimer::singleShot(0, QApplication::instance(), [] { installAuthorLink(); });
        }
        if ((event->type() == QEvent::ActionAdded || event->type() == QEvent::ActionRemoved) &&
            qobject_cast<QMenuBar*>(object)) {
            static bool queued = false;
            if (!queued) {
                queued = true;
                QTimer::singleShot(0, QApplication::instance(), [] {
                    queued = false;
                    installAuthorLink();
                });
            }
        }
        // Wrapped plain-text labels can use QTextLayout rather than exported
        // QPainter::drawText. Cover ordinary unframed instruction labels as
        // well as QMessageBox messages, retaining their source properties.
        if (g_enabled && event->type() == QEvent::Paint) {
            if (auto* homeButton = qobject_cast<QPushButton*>(object))
                if (paintHomeButton(homeButton)) return true;
            auto* label = qobject_cast<QLabel*>(object);
            if (label && (g_linkedLabelDisplays.contains(label) ||
                label->text().contains(QLatin1String("href="), Qt::CaseInsensitive))) {
                syncLinkedRichLabel(label);
                auto linked = g_linkedLabelDisplays.constFind(label);
                if (linked != g_linkedLabelDisplays.cend() && linked->hasTranslation &&
                    linked->overlay && !linked->overlay->isHidden()) {
                    QPainter painter(label);
                    QStyleOption option;
                    option.initFrom(label);
                    label->style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, label);
                    return true;
                }
            }
            if (label && paintRichLabel(label)) return true;
            const bool messageLabel = label && qobject_cast<QMessageBox*>(label->window()) &&
                (label->objectName() == QLatin1String("qt_msgbox_label") ||
                 label->objectName() == QLatin1String("qt_msgbox_informativelabel"));
            // Selectable/focusable plain labels use QWidgetTextControl even on
            // one line, bypassing QPainter::drawText. Preserve Qt's native
            // selection/caret paint while interaction is active; otherwise
            // translate only this Paint event and leave QLabel::text intact.
            const bool interactivePlainLabel = label &&
                (label->textInteractionFlags() &
                    (Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard) ||
                 label->focusPolicy() != Qt::NoFocus);
            const bool nativeInteractionPaint = interactivePlainLabel &&
                (label->hasSelectedText() || label->hasFocus());
            if (label && (messageLabel ||
                ((label->wordWrap() || interactivePlainLabel) &&
                 label->frameShape() == QFrame::NoFrame)) &&
                !nativeInteractionPaint &&
                !isElidingLabel(label) &&
                label->textFormat() != Qt::RichText &&
                !label->text().contains(QLatin1Char('<'))) {
                const QString text = translated(label->text());
                if (!text.isEmpty()) {
                    QPainter painter(label);
                    QStyleOption option;
                    option.initFrom(label);
                    label->style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, label);
                    const int margin = label->margin();
                    QRect rect = label->contentsRect().adjusted(margin, margin, -margin, -margin);
                    int flags = static_cast<int>(label->alignment());
                    const int indent = label->indent();
                    if (indent > 0) {
                        if (flags & Qt::AlignLeft) rect.adjust(indent, 0, 0, 0);
                        else if (flags & Qt::AlignRight) rect.adjust(0, 0, -indent, 0);
                        if (flags & Qt::AlignTop) rect.adjust(0, indent, 0, 0);
                        else if (flags & Qt::AlignBottom) rect.adjust(0, 0, 0, -indent);
                    }
                    if (label->wordWrap()) flags |= Qt::TextWordWrap;
                    label->style()->drawItemText(&painter, rect, flags,
                        label->palette(), label->isEnabled(), text, label->foregroundRole());
                    return true;
                }
            }
        }
        // Reserve the configured key before Qt dispatches a host QAction
        // shortcut. Applies to every configured key, including F1-F24.
        // KeyPress alone runs too late in that case.
        if (!g_hotkeyDlgOpen && event->type() == QEvent::ShortcutOverride) {
            auto* key = static_cast<QKeyEvent*>(event);
            const bool captureKey = (key->key() == Qt::Key_AsciiTilde ||
                key->key() == Qt::Key_QuoteLeft) && key->modifiers() == Qt::ShiftModifier;
            if (captureKey || (key->key() == g_toggleKey && key->modifiers() == Qt::NoModifier)) {
                key->accept();
                return true;
            }
        }
        if (event->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(event);
            // While the rebind dialog is open, it owns the keyboard to capture a
            // new hotkey. Never toggle / sniff in that window.
            if (g_hotkeyDlgOpen) return false;
            // Shift + ` (the key that also yields ~) dumps untranslated text.
            // The reported key is Key_AsciiTilde (~) on most layouts, or
            // Key_QuoteLeft (`) where the shift doesn't remap it: accept both.
            const bool isTildeKey = ke->key() == Qt::Key_AsciiTilde ||
                                    ke->key() == Qt::Key_QuoteLeft;
            if (isTildeKey && ke->modifiers() == Qt::ShiftModifier) {
                if (!ke->isAutoRepeat()) captureUntranslated();
                return true;
            }
            if (ke->key() == g_toggleKey && ke->modifiers() == Qt::NoModifier) {
                if (!ke->isAutoRepeat()) toggleTranslation();
                return true;
            }
            return false;
        }
        if (!g_enabled) return false;
        if (event->type() == QEvent::Show || event->type() == QEvent::Polish) {
            if (auto* w = qobject_cast<QWidget*>(object))
                applyWidget(w);
        }
        return false;
    }
};

// ---------------------------------------------------------------------------
// QPainter::drawText IAT hook (custom-painted text) -- mirrors Substance.
// ---------------------------------------------------------------------------
typedef void(__fastcall* DrawPoint)(QPainter*, const QPoint&, const QString&);
typedef void(__fastcall* DrawPointF)(QPainter*, const QPointF&, const QString&);
typedef void(__fastcall* DrawRect)(QPainter*, const QRect&, int, const QString&, QRect*);
typedef void(__fastcall* DrawRectFOption)(QPainter*, const QRectF&, const QString&, const QTextOption&);
typedef void(__fastcall* DrawRectFAlign)(QPainter*, const QRectF&, int, const QString&, QRectF*);
typedef void(__fastcall* DrawXY)(QPainter*, int, int, const QString&);
typedef void(__fastcall* DrawXYWH)(QPainter*, int, int, int, int, int, const QString&, QRect*);
typedef void(__fastcall* DrawPointF2)(QPainter*, const QPointF&, const QString&, int, int);

static DrawPoint     g_drawPoint     = nullptr;
static DrawPointF    g_drawPointF    = nullptr;
static DrawRect      g_drawRect      = nullptr;
static DrawRectFOption g_drawRectFOption = nullptr;
static DrawRectFAlign g_drawRectFAlign = nullptr;
static DrawXY        g_drawXY        = nullptr;
static DrawXYWH      g_drawXYWH      = nullptr;
static DrawPointF2   g_drawPointF2   = nullptr;

static QString translateElidedUncached(const QString& text) {
    QString base = text;
    base.chop(text.endsWith(QChar(0x2026)) ? 1 : 3);
    base = base.trimmed();
    if (base.size() < 2) return {};
    const std::string low = base.toLower().toUtf8().toStdString();
    auto it = std::lower_bound(
        g_sortedKeys.begin(), g_sortedKeys.end(), low,
        [](const auto& entry, const std::string& value) { return entry.first < value; });
    QString result;
    for (; it != g_sortedKeys.end(); ++it) {
        if (it->first.compare(0, low.size(), low) != 0) break;
        const QString candidate = translated(QString::fromUtf8(it->second.c_str()));
        if (candidate.isEmpty()) continue;
        if (!result.isEmpty() && result != candidate) return {};
        result = candidate;
    }
    return result;
}

static bool isPaintTextCandidate(const QString& text) {
    if (text.size() <= 1) return false;
    bool allValue = true;
    for (QChar c : text) {
        const ushort u = c.unicode();
        if ((u >= 0x3400 && u <= 0x9FFF) || (u >= 0xF900 && u <= 0xFAFF))
            return false;
        if (c.isDigit() || c == QLatin1Char('.') || c == QLatin1Char(',') ||
            c == QLatin1Char('%') || c == QLatin1Char('-') ||
            c == QLatin1Char('+') || c == QLatin1Char('e') ||
            c == QLatin1Char('E') || c == QLatin1Char(' ')) continue;
        allValue = false;
    }
    return !allValue;
}

static QString translatePaint(QPainter* painter, const QString& text) {
    if (!onGuiThread()) return {};
    if (!g_enabled || !isPaintTextCandidate(text)) return {};
    // Cheap reject for values that can never be UI text (numbers, tiny tokens),
    // so the expensive QLabel recovery + fuzzy-normalization path is not hit on
    // every draw (the paint hook runs for every drawText in the whole app).
    // Recover the FULL source from the painted control (Substance approach):
    // an elided QLabel draws "Mater…" but keeps "Material" in its tooltip /
    // property, so translating the elided fragment misses. Read the complete
    // source from the widget being painted and translate that instead. This is
    // what the delegate does for item views (full DisplayRole) and what the
    // graph/elided-label paths do via the owning property / tooltip.
    if (QWidget* dev = (painter ? dynamic_cast<QWidget*>(painter->device()) : nullptr)) {
        if (auto* lbl = qobject_cast<QLabel*>(dev)) {
            const QString full = labelSource(lbl);
            if (!full.isEmpty() && full != text) {
                const QString fullTr = translated(full);
                if (!fullTr.isEmpty()) return fullTr;
            }
        }
    }
    const bool elided = text.endsWith(QChar(0x2026)) || text.endsWith(QLatin1String("..."));
    // A clipped label is not a misspelling. Exact ellipsis entries remain
    // valid, but partial fragments require agreement from every prefix match.
    // A complete named command ends in literal "..." too. It is not a
    // truncated label, so let the anchored dynamic-action parser handle it.
    static const QRegularExpression completeNamedCommand(
        QStringLiteral("^(?:Fit \\\"[^\\\"\\r\\n]{1,256}\\\" To|Change \\\"[^\\\"\\r\\n]{1,256}\\\" Parent)\\.\\.\\.$"));
    const QString tr = elided && !completeNamedCommand.match(text).hasMatch()
        ? dictionaryExact(text.trimmed()) : translated(text);
    if (!tr.isEmpty()) return tr;
    // Elided-text recovery: Qt elides by keeping the head and appending "…", so
    // a collapsed label passes "Mater…" to drawText, which never matches the
    // full key "Material". Find the dictionary key that begins with the elided
    // head only if all matches agree, so an ambiguous fragment never picks an
    // unrelated term. Uses the sorted key table for O(log N + matches) instead of a
    // full scan, so it stays cheap on every paint.
    if (elided) {
        // Do not cache the QLabel recovery above: identical fragments can
        // belong to different controls whose complete source text differs.
        auto& cache = translationCache().elided;
        if (const QString* result = cache.object(text)) return *result;
        const QString result = translateElidedUncached(text);
        cacheResult(cache, text, result);
        return result;
    }
    return {};
}

// Host style sheets may bypass drawItemText. Tint only our labels at the
// final painter boundary, restoring the original pen after every draw.
class PluginLabelPen final {
    QPainter* painter_ = nullptr;
    QPen previous_;
public:
    PluginLabelPen(QPainter* painter, const QString& text) {
        if (!onGuiThread() || !painter || (text != QStringLiteral("中/英") &&
            text != QStringLiteral("Bilibili 神说要凑数汉化"))) return;
        painter_ = painter;
        previous_ = painter->pen();
        QPen blue = previous_;
        blue.setColor(QColor(0x66, 0xAA, 0xFF));
        painter->setPen(blue);
    }
    ~PluginLabelPen() { if (painter_) painter_->setPen(previous_); }
};

static void hookedDrawPoint(QPainter* p, const QPoint& pt, const QString& t) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t);
    if (g_drawPoint) g_drawPoint(p, pt, tr.isEmpty() ? t : tr);
}
static void hookedDrawPointF(QPainter* p, const QPointF& pt, const QString& t) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t);
    if (g_drawPointF) g_drawPointF(p, pt, tr.isEmpty() ? t : tr);
}
static void hookedDrawRect(QPainter* p, const QRect& r, int f, const QString& t, QRect* br) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t);
    if (g_drawRect) g_drawRect(p, r, f, tr.isEmpty() ? t : tr, br);
}
static void hookedDrawRectFOption(QPainter* p, const QRectF& r, const QString& t, const QTextOption& o) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t);
    if (g_drawRectFOption) g_drawRectFOption(p, r, tr.isEmpty() ? t : tr, o);
}
static void hookedDrawRectFAlign(QPainter* p, const QRectF& r, int f, const QString& t, QRectF* br) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t);
    if (g_drawRectFAlign) g_drawRectFAlign(p, r, f, tr.isEmpty() ? t : tr, br);
}
static void hookedDrawXY(QPainter* p, int x, int y, const QString& t) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t);
    if (g_drawXY) g_drawXY(p, x, y, tr.isEmpty() ? t : tr);
}
static void hookedDrawXYWH(QPainter* p, int x, int y, int w, int h, int f, const QString& t, QRect* br) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t);
    if (g_drawXYWH) g_drawXYWH(p, x, y, w, h, f, tr.isEmpty() ? t : tr, br);
}
static void hookedDrawPointF2(QPainter* p, const QPointF& pt, const QString& t, int f, int d) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t);
    if (g_drawPointF2) g_drawPointF2(p, pt, tr.isEmpty() ? t : tr, f, d);
}

// Patch every import slot in `module` that points at `original`.
class LoadedModuleReference final {
public:
    explicit LoadedModuleReference(const void* address) {
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(address), &module_);
    }
    ~LoadedModuleReference() { if (module_) FreeLibrary(module_); }
    LoadedModuleReference(const LoadedModuleReference&) = delete;
    LoadedModuleReference& operator=(const LoadedModuleReference&) = delete;
    HMODULE get() const { return module_; }
private:
    HMODULE module_ = nullptr;
};

struct NamedImportReplacement {
    const char* name;
    void* replacement;
    void (*rememberOriginal)(void*);
};

// Inspect each IAT once, looking up all draw/measurement targets together.
// The original address comparison remains atomic, so another patcher cannot
// make us overwrite an import that changed during inspection.
static void patchModuleImports(HMODULE module,
                               const std::unordered_map<void*, void*>& replacements,
                               const std::vector<NamedImportReplacement>& named) {
    auto* base = reinterpret_cast<unsigned char*>(module);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;
    const DWORD importRva = nt->OptionalHeader
        .DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!importRva) return;
    auto* desc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + importRva);
    for (; desc->Name; ++desc) {
        // Every target in this layer belongs to QtGui. Skip unrelated import
        // tables before walking thousands of OS/plugin functions on each Show
        // batch. This also prevents the name fallback matching another DLL.
        if (_stricmp(reinterpret_cast<const char*>(base + desc->Name), "Qt6Gui.dll") != 0)
            continue;
        if (!desc->FirstThunk) continue;
        auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc->FirstThunk);
        auto* names = desc->OriginalFirstThunk && !named.empty()
            ? reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc->OriginalFirstThunk) : nullptr;
        for (size_t i = 0; thunk[i].u1.Function; ++i) {
            void** slot = reinterpret_cast<void**>(&thunk[i].u1.Function);
            void* original = *slot;
            void* replacement = nullptr;
            const auto found = replacements.find(original);
            if (found != replacements.end()) replacement = found->second;
            else if (names && names[i].u1.AddressOfData &&
                     !(names[i].u1.AddressOfData & IMAGE_ORDINAL_FLAG64)) {
                const char* name = reinterpret_cast<const char*>(
                    base + names[i].u1.AddressOfData + 2);
                for (const auto& target : named) {
                    if (original != target.replacement && std::strcmp(name, target.name) == 0) {
                        target.rememberOriginal(original);
                        replacement = target.replacement;
                        break;
                    }
                }
            }
            if (!replacement) continue;
            DWORD old = 0;
            if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) continue;
            InterlockedCompareExchangePointer(reinterpret_cast<PVOID volatile*>(slot), replacement, original);
            DWORD ignored = 0;
            VirtualProtect(slot, sizeof(void*), old, &ignored);
        }
    }
}

// Qt Quick shapes Text labels through QTextLayout rather than QPainter. Patch
// only Qt6Quick's import of QTextLayout::setText, and translate only calls from
// QQuickTextPrivate::updateLayout. StyledText parsing and RichText use separate
// paths: changing their layout string would invalidate style span offsets.
// QQuickTextInput/TextEdit also use separate layout functions; their text and
// caret offsets must remain exactly as the host set them. The QQuickText.text
// property and any QML binding remain untouched.
using QuickLayoutSetText = void (__fastcall*)(QTextLayout*, const QString&);
// The private Qt 6.8.3 and 6.10.3 headers both declare this IID with exactly
// one virtual method. The IID cast returns the correctly adjusted interface
// subobject; virtual dispatch selects Qt's own adjustor thunk for this build.
struct QuickTextInvalidationInterface {
    virtual void invalidate() = 0;
};
static QuickLayoutSetText g_quickLayoutSetText = nullptr;
static HMODULE g_quickModule = nullptr;
static quintptr g_quickTextUpdateLayout = 0;
static DWORD g_quickImageSize = 0;
static bool g_quickTextHookInstalled = false;

static int quickLayoutImportCount(HMODULE module, const void* target) {
    auto* base = reinterpret_cast<const unsigned char*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    const DWORD importRva = nt->OptionalHeader
        .DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!importRva) return 0;
    int count = 0;
    auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + importRva);
    for (; desc->Name; ++desc) {
        if (_stricmp(reinterpret_cast<const char*>(base + desc->Name), "Qt6Gui.dll") != 0 ||
            !desc->FirstThunk) continue;
        auto* thunk = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + desc->FirstThunk);
        for (size_t i = 0; thunk[i].u1.Function; ++i)
            if (reinterpret_cast<const void*>(thunk[i].u1.Function) == target) ++count;
    }
    return count;
}

static bool quickTextLayoutCaller(const void* returnAddress) {
    if (!returnAddress || !g_quickModule || !g_quickTextUpdateLayout || !g_quickImageSize)
        return false;
    DWORD64 imageBase = 0;
    // The return PC can equal an unwind region's end when the call is its
    // final instruction; the preceding byte is always inside the caller.
    PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(
        reinterpret_cast<DWORD64>(returnAddress) - 1, &imageBase, nullptr);
    const auto moduleBase = reinterpret_cast<quintptr>(g_quickModule);
    if (!function || imageBase != moduleBase) return false;

    // MSVC can split a long function into several unwind regions. Walk the
    // documented UNW_FLAG_CHAININFO records to find the original function,
    // comparing against the Qt6Quick export at runtime. No Qt-specific layout
    // offsets or build-dependent return addresses are embedded here.
    for (int depth = 0; depth < 16; ++depth) {
        if (function->BeginAddress >= g_quickImageSize ||
            function->EndAddress > g_quickImageSize ||
            function->BeginAddress >= function->EndAddress) return false;
        if (moduleBase + function->BeginAddress == g_quickTextUpdateLayout)
            return true;
        const DWORD unwindRva = function->UnwindData;
        if (unwindRva & RUNTIME_FUNCTION_INDIRECT ||
            unwindRva > g_quickImageSize || g_quickImageSize - unwindRva < 4)
            return false;
        const auto* unwind = reinterpret_cast<const unsigned char*>(moduleBase + unwindRva);
        const unsigned flags = unwind[0] >> 3;
        if (!(flags & UNW_FLAG_CHAININFO)) return false;
        const size_t chainOffset = 4u + ((size_t(unwind[2]) + 1u) & ~size_t(1)) * 2u;
        if (chainOffset > g_quickImageSize - unwindRva ||
            sizeof(RUNTIME_FUNCTION) > g_quickImageSize - unwindRva - chainOffset)
            return false;
        function = reinterpret_cast<PRUNTIME_FUNCTION>(
            moduleBase + unwindRva + chainOffset);
    }
    return false;
}

static void __fastcall hookedQuickLayoutSetText(QTextLayout* layout,
                                                 const QString& source) {
    if (!g_quickLayoutSetText) return;
    const void* caller = _ReturnAddress();
    const QString display = onGuiThread() && g_enabled &&
        quickTextLayoutCaller(caller) && isPaintTextCandidate(source)
        ? translated(source) : QString();
    g_quickLayoutSetText(layout, display.isEmpty() ? source : display);
}

static void installQuickTextHooks() {
    if (g_quickTextHookInstalled) return;
    HMODULE quick = GetModuleHandleW(L"Qt6Quick.dll");
    HMODULE gui = GetModuleHandleW(kGuiModule);
    if (!quick || !gui) return;
    auto* base = reinterpret_cast<const unsigned char*>(quick);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;
    const auto layout = reinterpret_cast<QuickLayoutSetText>(GetProcAddress(gui,
        "?setText@QTextLayout@@QEAAXAEBVQString@@@Z"));
    const auto update = GetProcAddress(quick,
        "?updateLayout@QQuickTextPrivate@@QEAAXXZ");
    const auto invalidate = GetProcAddress(quick,
        "?invalidate@QQuickText@@UEAAXXZ");
    if (!layout || !update || !isExecutableCodeAddr(reinterpret_cast<const void*>(update)) ||
        !isExecutableCodeAddr(reinterpret_cast<const void*>(invalidate)))
        return;
    // Both supported Qt6Quick binaries import this function once. Refuse
    // unexpected import layouts before installing a callback that could not
    // be refreshed reliably on a language switch.
    if (quickLayoutImportCount(quick, reinterpret_cast<void*>(layout)) != 1)
        return;
    g_quickImageSize = nt->OptionalHeader.SizeOfImage;
    g_quickModule = quick;
    g_quickTextUpdateLayout = reinterpret_cast<quintptr>(update);
    g_quickLayoutSetText = layout;
    const std::unordered_map<void*, void*> replacements{{
        reinterpret_cast<void*>(layout), reinterpret_cast<void*>(&hookedQuickLayoutSetText)}};
    patchModuleImports(quick, replacements, {});
    g_quickTextHookInstalled = quickLayoutImportCount(
        quick, reinterpret_cast<void*>(&hookedQuickLayoutSetText)) == 1;
}

static void refreshQuickTextLayouts() {
    if (!onGuiThread() || !g_quickTextHookInstalled) return;
    std::vector<QPointer<QQuickItem>> pending;
    QSet<QQuickWindow*> embedded;
    for (const auto& widget : guardedObjects(QApplication::allWidgets())) {
        if (auto* quick = qobject_cast<QQuickWidget*>(widget.data())) {
            if (quick->quickWindow()) embedded.insert(quick->quickWindow());
            pending.push_back(quick->rootObject());
        }
    }
    for (QWindow* window : QGuiApplication::allWindows()) {
        auto* quick = qobject_cast<QQuickWindow*>(window);
        if (quick && !embedded.contains(quick)) pending.push_back(quick->contentItem());
    }
    std::vector<QPointer<QQuickItem>> labels;
    int remaining = 20000;
    while (!pending.empty() && remaining-- > 0) {
        QPointer<QQuickItem> item = pending.back();
        pending.pop_back();
        if (!item) continue;
        if (item->inherits("QQuickText")) labels.push_back(item);
        for (QQuickItem* child : item->childItems()) pending.push_back(child);
    }
    for (const auto& label : labels) {
        if (!label) continue;
        // QQuickText::forceLayout() only remeasures cached text. invalidate()
        // marks textHasChanged and internally invokes q_updateLayout(), which
        // rereads the original QML source into the render-only QTextLayout.
        // invalidate() implements
        // QQuickTextInterface, whose `this` is an adjusted subobject pointer;
        // Qt's checked IID cast supplies it without private-field offsets.
        auto* textInterface = reinterpret_cast<QuickTextInvalidationInterface*>(
            label->qt_metacast("org.qt-project.Qt.QQuickTextInterface"));
        if (!textInterface) continue;
        textInterface->invalidate();
    }
}

// ---------------------------------------------------------------------------
// QFontMetrics measurement hooks.
//
// Qt layouts calculate sizeHint from the widget's ORIGINAL English text. The
// pure-paint path translates only at drawText time, so the layout can leave too
// little space for the wider Chinese rendering. Mirroring Toolbag's approach,
// translate the string at the font-measurement boundary instead: the widget
// keeps English internally while layout/eliding sees the Chinese glyph bounds.
// ---------------------------------------------------------------------------
typedef int (__fastcall* FmHAdv)(const QFontMetrics*, const QString&, int);
typedef int (__fastcall* FmHAdvOpt)(const QFontMetrics*, const QString&, const QTextOption&);
// MSVC x64 returns QRect/QSize/QString through a hidden sret pointer. The
// function pointer types below model the raw ABI explicitly: RCX = this,
// RDX = sret, then the ordinary Qt arguments in registers/stack.  This is the
// MSVC x64 member-function convention and matches DazStudio6's Qt build (which
// is also MSVC x64); a MinGW or 32-bit build would need different modelling,
// so we hard-fail the build on anything other than 64-bit.
static_assert(sizeof(void*) == 8, "DazStudio6Chinese hooks assume MSVC x64 (8-byte pointers)");
typedef void* (__fastcall* FmBRectRaw)(const QFontMetrics* self, QRect* result, const QString& text);
typedef void* (__fastcall* FmBRectOptRaw)(const QFontMetrics* self, QRect* result, const QString& text, const QTextOption& opt);
typedef void* (__fastcall* FmBRectRectRaw)(const QFontMetrics* self, QRect* result, const QRect& rect, int flags, const QString& text, int tabstops, int* tabarray);
typedef void* (__fastcall* FmBRectXYWHRaw)(const QFontMetrics* self, QRect* result, int x, int y, int w, int h, int flags, const QString& text, int tabstops, int* tabarray);
typedef void* (__fastcall* FmSizeRaw)(const QFontMetrics* self, QSize* result, int flags, const QString& text, int tabstops, int* tabarray);
typedef void* (__fastcall* FmTBRectRaw)(const QFontMetrics* self, QRect* result, const QString& text);
typedef void* (__fastcall* FmTBRectOptRaw)(const QFontMetrics* self, QRect* result, const QString& text, const QTextOption& opt);
typedef void* (__fastcall* FmElideRaw)(const QFontMetrics* self, QString* result, const QString& text, Qt::TextElideMode mode, int width, int flags);

typedef qreal (__fastcall* FmFHAdv)(const QFontMetricsF*, const QString&, int);
typedef qreal (__fastcall* FmFHAdvOpt)(const QFontMetricsF*, const QString&, const QTextOption&);
typedef void* (__fastcall* FmFBRectRaw)(const QFontMetricsF* self, QRectF* result, const QString& text);
typedef void* (__fastcall* FmFBRectOptRaw)(const QFontMetricsF* self, QRectF* result, const QString& text, const QTextOption& opt);
typedef void* (__fastcall* FmFBRectRectRaw)(const QFontMetricsF* self, QRectF* result, const QRectF& rect, int flags, const QString& text, int tabstops, int* tabarray);
typedef void* (__fastcall* FmFSizeRaw)(const QFontMetricsF* self, QSizeF* result, int flags, const QString& text, int tabstops, int* tabarray);
typedef void* (__fastcall* FmFTBRectRaw)(const QFontMetricsF* self, QRectF* result, const QString& text);
typedef void* (__fastcall* FmFTBRectOptRaw)(const QFontMetricsF* self, QRectF* result, const QString& text, const QTextOption& opt);
typedef void* (__fastcall* FmFElideRaw)(const QFontMetricsF* self, QString* result, const QString& text, Qt::TextElideMode mode, qreal width, int flags);

static FmHAdv     g_fmHAdv      = nullptr;
static FmHAdvOpt  g_fmHAdvOpt   = nullptr;
static FmBRectRaw g_fmBRect     = nullptr;
static FmBRectOptRaw g_fmBRectOpt = nullptr;
static FmBRectRectRaw g_fmBRectRect = nullptr;
static FmBRectXYWHRaw g_fmBRectXYWH = nullptr;
static FmSizeRaw  g_fmSize      = nullptr;
static FmTBRectRaw g_fmTBRect   = nullptr;
static FmTBRectOptRaw g_fmTBRectOpt = nullptr;
static FmElideRaw g_fmElide     = nullptr;
static FmFHAdv    g_fmfHAdv     = nullptr;
static FmFHAdvOpt g_fmfHAdvOpt  = nullptr;
static FmFBRectRaw g_fmfBRect   = nullptr;
static FmFBRectOptRaw g_fmfBRectOpt = nullptr;
static FmFBRectRectRaw g_fmfBRectRect = nullptr;
static FmFSizeRaw g_fmfSize     = nullptr;
static FmFTBRectRaw g_fmfTBRect = nullptr;
static FmFTBRectOptRaw g_fmfTBRectOpt = nullptr;
static FmFElideRaw g_fmfElide   = nullptr;
static bool       g_fontHooksInstalled = false;
// Set only after every resolved QFontMetrics symbol is verified to be a real,
// executable code address.  When false the whole measurement layer is skipped
// (never installs / never calls the raw-ABI pointers) rather than risking a
// crash on a mismatched calling convention.
static bool       g_fontMeasureReady = false;

static QString measureText(const QString& text) {
    if (!onGuiThread()) return {};
    if (!g_enabled || text.isEmpty() || containsCjk(text)) return {};
    // Font metrics are also used by DAZ Studio's background workers.
    // Only widget layout on the GUI thread needs translated measurements.
    return translated(text);
}

static int hookedFontHAdv(const QFontMetrics* fm, const QString& text, int len) {
    if (!g_fmHAdv) return 0;
    // A partial source span has no reliable character-by-character mapping
    // into Chinese. Translate only full-string measurements.
    const QString tr = (len < 0 || len >= text.size()) ? measureText(text) : QString();
    return tr.isEmpty() ? g_fmHAdv(fm, text, len) : g_fmHAdv(fm, tr, -1);
}
static int hookedFontHAdvOpt(const QFontMetrics* fm, const QString& text, const QTextOption& opt) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmHAdvOpt) return g_fmHAdvOpt(fm, display, opt);
    return 0;
}
static void* hookedFontBRect(const QFontMetrics* fm, QRect* result, const QString& text) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmBRect) g_fmBRect(fm, result, display);
    return result;
}
static void* hookedFontBRectOpt(const QFontMetrics* fm, QRect* result, const QString& text, const QTextOption& opt) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmBRectOpt) g_fmBRectOpt(fm, result, display, opt);
    return result;
}
static void* hookedFontBRectRect(const QFontMetrics* fm, QRect* result, const QRect& r, int flags, const QString& text, int tabstops, int* tabarray) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmBRectRect) g_fmBRectRect(fm, result, r, flags, display, tabstops, tabarray);
    return result;
}
static void* hookedFontBRectXYWH(const QFontMetrics* fm, QRect* result, int x, int y, int w, int h, int flags, const QString& text, int tabstops, int* tabarray) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmBRectXYWH) g_fmBRectXYWH(fm, result, x, y, w, h, flags, display, tabstops, tabarray);
    return result;
}
static void* hookedFontSize(const QFontMetrics* fm, QSize* result, int flags, const QString& text, int tabstops, int* tabarray) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmSize) g_fmSize(fm, result, flags, display, tabstops, tabarray);
    return result;
}
static void* hookedFontTBRect(const QFontMetrics* fm, QRect* result, const QString& text) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmTBRect) g_fmTBRect(fm, result, display);
    return result;
}
static void* hookedFontTBRectOpt(const QFontMetrics* fm, QRect* result, const QString& text, const QTextOption& opt) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmTBRectOpt) g_fmTBRectOpt(fm, result, display, opt);
    return result;
}
static void* hookedFontElide(const QFontMetrics* fm, QString* result, const QString& text, Qt::TextElideMode mode, int width, int flags) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmElide) g_fmElide(fm, result, display, mode, width, flags);
    else *result = display;
    return result;
}

static qreal hookedFontFHAdv(const QFontMetricsF* fm, const QString& text, int len) {
    if (!g_fmfHAdv) return 0;
    const QString tr = (len < 0 || len >= text.size()) ? measureText(text) : QString();
    return tr.isEmpty() ? g_fmfHAdv(fm, text, len) : g_fmfHAdv(fm, tr, -1);
}
static qreal hookedFontFHAdvOpt(const QFontMetricsF* fm, const QString& text, const QTextOption& opt) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmfHAdvOpt) return g_fmfHAdvOpt(fm, display, opt);
    return 0;
}
static void* hookedFontFBRect(const QFontMetricsF* fm, QRectF* result, const QString& text) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmfBRect) g_fmfBRect(fm, result, display);
    return result;
}
static void* hookedFontFBRectOpt(const QFontMetricsF* fm, QRectF* result, const QString& text, const QTextOption& opt) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmfBRectOpt) g_fmfBRectOpt(fm, result, display, opt);
    return result;
}
static void* hookedFontFBRectRect(const QFontMetricsF* fm, QRectF* result, const QRectF& r, int flags, const QString& text, int tabstops, int* tabarray) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmfBRectRect) g_fmfBRectRect(fm, result, r, flags, display, tabstops, tabarray);
    return result;
}
static void* hookedFontFSize(const QFontMetricsF* fm, QSizeF* result, int flags, const QString& text, int tabstops, int* tabarray) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmfSize) g_fmfSize(fm, result, flags, display, tabstops, tabarray);
    return result;
}
static void* hookedFontFTBRect(const QFontMetricsF* fm, QRectF* result, const QString& text) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmfTBRect) g_fmfTBRect(fm, result, display);
    return result;
}
static void* hookedFontFTBRectOpt(const QFontMetricsF* fm, QRectF* result, const QString& text, const QTextOption& opt) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmfTBRectOpt) g_fmfTBRectOpt(fm, result, display, opt);
    return result;
}
static void* hookedFontFElide(const QFontMetricsF* fm, QString* result, const QString& text, Qt::TextElideMode mode, qreal width, int flags) {
    const QString tr = measureText(text);
    const QString& display = tr.isEmpty() ? text : tr;
    if (g_fmfElide) g_fmfElide(fm, result, display, mode, width, flags);
    else *result = display;
    return result;
}

// True if p is a committed, executable code address (a real function body, not
// a null / data / freed pointer).  GetProcAddress() normally returns such an
// address; this is a cheap defensive check so the font layer can abandon itself
// if any resolved symbol looks anomalous.
static bool isExecutableCodeAddr(const void* p) {
    if (!p) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(p, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const DWORD exec = PAGE_EXECUTE | PAGE_EXECUTE_READ |
                       PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return (mbi.Protect & exec) != 0;
}

// Validate every QFontMetrics/QFontMetricsF symbol that GetProcAddress resolved.
// A null symbol is acceptable (that overload is simply skipped), but a NON-null
// symbol that does not point into executable code means the resolution is bogus,
// so we abandon the whole measurement layer instead of calling into a bad ABI.
static bool fontSymbolsAreValid() {
    const void* ptrs[] = {
        (void*)g_fmHAdv,      (void*)g_fmHAdvOpt,   (void*)g_fmBRect,
        (void*)g_fmBRectOpt,  (void*)g_fmBRectRect, (void*)g_fmBRectXYWH,
        (void*)g_fmSize,      (void*)g_fmTBRect,    (void*)g_fmTBRectOpt,
        (void*)g_fmElide,
        (void*)g_fmfHAdv,     (void*)g_fmfHAdvOpt,  (void*)g_fmfBRect,
        (void*)g_fmfBRectOpt, (void*)g_fmfBRectRect,(void*)g_fmfSize,
        (void*)g_fmfTBRect,   (void*)g_fmfTBRectOpt,(void*)g_fmfElide,
    };
    for (const void* p : ptrs)
        if (p && !isExecutableCodeAddr(p)) return false;
    return true;
}

// One snapshot and one import-table pass per module for all active layers.
// Modules are retained only while inspected; normal plugin unloading is intact.
static void patchLoadedModuleImports(bool draw, bool font) {
    struct Symbol { void* original; void* replacement; };
    std::unordered_map<void*, void*> replacements;
    replacements.reserve(32);
    if (draw && g_hooksInstalled) {
        const Symbol symbols[] = {
            {(void*)g_drawPoint, (void*)&hookedDrawPoint},
            {(void*)g_drawPointF, (void*)&hookedDrawPointF},
            {(void*)g_drawRect, (void*)&hookedDrawRect},
            {(void*)g_drawRectFOption, (void*)&hookedDrawRectFOption},
            {(void*)g_drawRectFAlign, (void*)&hookedDrawRectFAlign},
            {(void*)g_drawXY, (void*)&hookedDrawXY},
            {(void*)g_drawXYWH, (void*)&hookedDrawXYWH},
            {(void*)g_drawPointF2, (void*)&hookedDrawPointF2},
        };
        for (const auto& symbol : symbols)
            if (symbol.original) replacements.emplace(symbol.original, symbol.replacement);
    }
    std::vector<NamedImportReplacement> named;
    if (font && g_fontMeasureReady) {
        const Symbol symbols[] = {
            {(void*)g_fmHAdv, (void*)&hookedFontHAdv},
            {(void*)g_fmHAdvOpt, (void*)&hookedFontHAdvOpt},
            {(void*)g_fmBRect, (void*)&hookedFontBRect},
            {(void*)g_fmBRectOpt, (void*)&hookedFontBRectOpt},
            {(void*)g_fmBRectRect, (void*)&hookedFontBRectRect},
            {(void*)g_fmBRectXYWH, (void*)&hookedFontBRectXYWH},
            {(void*)g_fmSize, (void*)&hookedFontSize},
            {(void*)g_fmTBRect, (void*)&hookedFontTBRect},
            {(void*)g_fmTBRectOpt, (void*)&hookedFontTBRectOpt},
            {(void*)g_fmElide, (void*)&hookedFontElide},
            {(void*)g_fmfHAdv, (void*)&hookedFontFHAdv},
            {(void*)g_fmfHAdvOpt, (void*)&hookedFontFHAdvOpt},
            {(void*)g_fmfBRect, (void*)&hookedFontFBRect},
            {(void*)g_fmfBRectOpt, (void*)&hookedFontFBRectOpt},
            {(void*)g_fmfBRectRect, (void*)&hookedFontFBRectRect},
            {(void*)g_fmfSize, (void*)&hookedFontFSize},
            {(void*)g_fmfTBRect, (void*)&hookedFontFTBRect},
            {(void*)g_fmfTBRectOpt, (void*)&hookedFontFTBRectOpt},
            {(void*)g_fmfElide, (void*)&hookedFontFElide},
        };
        for (const auto& symbol : symbols)
            if (symbol.original) replacements.emplace(symbol.original, symbol.replacement);
        // Retain import-name fallback only for exports absent in this Qt build.
        // Publish the original before redirecting its first caller.
        if (!g_fmSize) named.push_back({
            "?size@QFontMetrics@@QEBA?AVQSize@@HAEBVQString@@HPEAH@Z", (void*)&hookedFontSize,
            [](void* original) { if (!g_fmSize) g_fmSize = (FmSizeRaw)original; }});
        if (!g_fmfSize) named.push_back({
            "?size@QFontMetricsF@@QEBA?AVQSizeF@@HAEBVQString@@HPEAH@Z", (void*)&hookedFontFSize,
            [](void* original) { if (!g_fmfSize) g_fmfSize = (FmFSizeRaw)original; }});
    }
    if (replacements.empty() && named.empty()) return;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if (snapshot == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32W module{};
    module.dwSize = sizeof(module);
    if (Module32FirstW(snapshot, &module)) {
        do {
            // Include Qt6Widgets/Gui because their style and delegate drawing
            // use the same text entry points as the host's own controls.
            if (_wcsnicmp(module.szModule, kHookDllPrefix, wcslen(kHookDllPrefix)) == 0 ||
                _wcsicmp(module.szModule, kCoreModule) == 0) continue;
            LoadedModuleReference reference(module.modBaseAddr);
            if (auto handle = reference.get()) patchModuleImports(handle, replacements, named);
        } while (Module32NextW(snapshot, &module));
    }
    CloseHandle(snapshot);
}

static void patchFontModules() {
    patchLoadedModuleImports(false, true);
}

static void installFontMeasurementHooks() {
    if (g_fontHooksInstalled) return;
    HMODULE qtGui = GetModuleHandleW(kGuiModule);
    if (!qtGui) return;

    g_fmHAdv = (FmHAdv)GetProcAddress(qtGui,
        "?horizontalAdvance@QFontMetrics@@QEBAHAEBVQString@@H@Z");
    g_fmHAdvOpt = (FmHAdvOpt)GetProcAddress(qtGui,
        "?horizontalAdvance@QFontMetrics@@QEBAHAEBVQString@@AEBVQTextOption@@@Z");
    g_fmBRect = (FmBRectRaw)GetProcAddress(qtGui,
        "?boundingRect@QFontMetrics@@QEBA?AVQRect@@AEBVQString@@@Z");
    g_fmBRectOpt = (FmBRectOptRaw)GetProcAddress(qtGui,
        "?boundingRect@QFontMetrics@@QEBA?AVQRect@@AEBVQString@@AEBVQTextOption@@@Z");
    g_fmBRectRect = (FmBRectRectRaw)GetProcAddress(qtGui,
        "?boundingRect@QFontMetrics@@QEBA?AVQRect@@AEBV2@HAEBVQString@@HPEAH@Z");
    g_fmBRectXYWH = (FmBRectXYWHRaw)GetProcAddress(qtGui,
        "?boundingRect@QFontMetrics@@QEBA?AVQRect@@HHHHHAEBVQString@@HPEAH@Z");
    g_fmSize = (FmSizeRaw)GetProcAddress(qtGui,
        "?size@QFontMetrics@@QEBA?AVQSize@@HAEBVQString@@HPEAH@Z");
    g_fmTBRect = (FmTBRectRaw)GetProcAddress(qtGui,
        "?tightBoundingRect@QFontMetrics@@QEBA?AVQRect@@AEBVQString@@@Z");
    g_fmTBRectOpt = (FmTBRectOptRaw)GetProcAddress(qtGui,
        "?tightBoundingRect@QFontMetrics@@QEBA?AVQRect@@AEBVQString@@AEBVQTextOption@@@Z");
    g_fmElide = (FmElideRaw)GetProcAddress(qtGui,
        "?elidedText@QFontMetrics@@QEBA?AVQString@@AEBV2@W4TextElideMode@Qt@@HH@Z");

    g_fmfHAdv = (FmFHAdv)GetProcAddress(qtGui,
        "?horizontalAdvance@QFontMetricsF@@QEBANAEBVQString@@H@Z");
    g_fmfHAdvOpt = (FmFHAdvOpt)GetProcAddress(qtGui,
        "?horizontalAdvance@QFontMetricsF@@QEBANAEBVQString@@AEBVQTextOption@@@Z");
    g_fmfBRect = (FmFBRectRaw)GetProcAddress(qtGui,
        "?boundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBVQString@@@Z");
    g_fmfBRectOpt = (FmFBRectOptRaw)GetProcAddress(qtGui,
        "?boundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBVQString@@AEBVQTextOption@@@Z");
    g_fmfBRectRect = (FmFBRectRectRaw)GetProcAddress(qtGui,
        "?boundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBV2@HAEBVQString@@HPEAH@Z");
    g_fmfSize = (FmFSizeRaw)GetProcAddress(qtGui,
        "?size@QFontMetricsF@@QEBA?AVQSizeF@@HAEBVQString@@HPEAH@Z");
    g_fmfTBRect = (FmFTBRectRaw)GetProcAddress(qtGui,
        "?tightBoundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBVQString@@@Z");
    g_fmfTBRectOpt = (FmFTBRectOptRaw)GetProcAddress(qtGui,
        "?tightBoundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBVQString@@AEBVQTextOption@@@Z");
    g_fmfElide = (FmFElideRaw)GetProcAddress(qtGui,
        "?elidedText@QFontMetricsF@@QEBA?AVQString@@AEBV2@W4TextElideMode@Qt@@NH@Z");

    g_fontHooksInstalled = true;
    // Fail-safe: only turn the measurement layer on if every resolved symbol is
    // a genuine executable address.  On any anomaly, abandon the whole layer --
    // the app degrades to English-width layout instead of risking a raw-ABI
    // call that could corrupt the stack.
    g_fontMeasureReady = fontSymbolsAreValid();
    if (g_fontMeasureReady) patchFontModules();
}

static void patchDrawTextModules() {
    patchLoadedModuleImports(true, false);
}

static void installDrawTextHooks() {
    if (g_hooksInstalled) return;
    HMODULE qtGui = GetModuleHandleW(kGuiModule);
    if (!qtGui) return;
    g_drawPoint = (DrawPoint)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQPoint@@AEBVQString@@@Z");
    g_drawPointF = (DrawPointF)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQPointF@@AEBVQString@@@Z");
    g_drawRect = (DrawRect)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQRect@@HAEBVQString@@PEAV2@@Z");
    g_drawRectFOption = (DrawRectFOption)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQRectF@@AEBVQString@@AEBVQTextOption@@@Z");
    g_drawRectFAlign = (DrawRectFAlign)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQRectF@@HAEBVQString@@PEAV2@@Z");
    g_drawXY = (DrawXY)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXHHAEBVQString@@@Z");
    g_drawXYWH = (DrawXYWH)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXHHHHHAEBVQString@@PEAVQRect@@@Z");
    g_drawPointF2 = (DrawPointF2)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQPointF@@AEBVQString@@HH@Z");
    g_hooksInstalled = true;
    patchDrawTextModules();
}

// ---------------------------------------------------------------------------
// GUI-thread worker: waits for QApplication, then installs the engine.
// ---------------------------------------------------------------------------
static const QString kAuthorUrl = QStringLiteral("https://space.bilibili.com/281243426?spm_id_from=333.1007.0.0");


static void repaintAll(WidgetSnapshot widgets) {
    // The dock / central content can finish re-laying-out on a deferred
    // LayoutRequest *after* this toggle returns, which would leave the panels
    // showing the previous frame. Queue a single repaint at the settled
    // Chinese/English width instead of repainting every pane twice.
    QTimer::singleShot(0, QApplication::instance(), [widgets = std::move(widgets)] {
        for (const auto& w : widgets)
            if (w && w->isVisible()) w->update();
    });
}

static void refreshLayouts(const WidgetSnapshot& widgets) {
    for (const auto& w : widgets) {
        if (!w || !w->isVisible()) continue;
        // QMenuBar's internal layout uses cached action geometries and does not
        // tolerate a blanket invalidate during startup; invalidating it can make
        // actionGeometry() return garbage and blank the top menu bar. Leave menu
        // bars/menus alone here; toggleTranslation() nudges the menu bar with a
        // FontChange (which triggers its itemsDirty -> calcActionRects) when the
        // user actually switches language.
        if (qobject_cast<QMenuBar*>(w) || qobject_cast<QMenu*>(w))
            continue;
        w->updateGeometry();
        if (w->layout()) w->layout()->invalidate();
    }
}


static QPointer<QAction> g_langAction;
static QPointer<QAction> g_authorAction;
static QPointer<QMenuBar> g_authorLinkBar;   // kept for the hotkey-dialog parent

static void openHotkeyDialog() {
    static QPointer<ToggleHotkeyDialog> g_hotkeyDlg;
    if (g_hotkeyDlg) {
        // A hidden dialog may still have a deferred delete pending. Do not
        // create a second one whose shared state the old destructor can clear.
        if (g_hotkeyDlg->isVisible()) {
            g_hotkeyDlg->raise();
            g_hotkeyDlg->activateWindow();
        }
        return;
    }
    QWidget* parent = g_authorLinkBar ? g_authorLinkBar->window() : nullptr;
    auto* dlg = new ToggleHotkeyDialog(parent, g_toggleKey, g_hotkeyDlgOpen,
        ChineseHotkeyConfig::path(QStringLiteral("DazStudio6Chinese")));
    // Keep the shared dialog's compact layout and scoped styling.
    g_hotkeyDlg = dlg;
    g_hotkeyDlgOpen = true;
    QObject::connect(dlg, &QObject::destroyed, [] {
        g_hotkeyDlg = nullptr;
        g_hotkeyDlgOpen = false;
    });
    dlg->show(); dlg->raise();
}

class LangMouseFilter : public QObject {
    bool languagePressed_ = false;
    static QAction* actionAt(QMenuBar* bar, const QPoint& point) {
        for (QAction* action : bar->actions()) {
            if (action && action->isVisible() &&
                bar->actionGeometry(action).contains(point)) return action;
        }
        return nullptr;
    }
    static bool isLanguageAction(QAction* action) {
        return action && action->objectName() == QLatin1String("dazstudio6_lang");
    }
public:
    LangMouseFilter(QObject* p) : QObject(p) {}
    bool eventFilter(QObject* obj, QEvent* ev) override {
        auto* mb = qobject_cast<QMenuBar*>(obj);
        if (!mb) return false;
        if (ev->type() == QEvent::MouseMove) {
            auto* me = static_cast<QMouseEvent*>(ev);
            QAction* hovered = actionAt(mb, me->position().toPoint());
            const bool overLink = isLanguageAction(hovered) ||
                (hovered && hovered->objectName() == QLatin1String("dazstudio6_author"));
            if (overLink) mb->setCursor(Qt::PointingHandCursor);
            else mb->unsetCursor();
            return false;
        }
        if (ev->type() == QEvent::Leave || ev->type() == QEvent::Hide) {
            languagePressed_ = false;
            if (ev->type() == QEvent::Leave) mb->unsetCursor();
            return false;
        }
        if (ev->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(ev);
            const bool overLanguage = isLanguageAction(actionAt(mb, me->position().toPoint()));
            if (me->button() == Qt::RightButton && overLanguage) {
                openHotkeyDialog();
                return true;
            }
            // DzActionMgr paints ordinary QAction entries but does not always
            // dispatch their mouse activation. Own only this action's DAZ
            // press/release pair; leave all other menus and keyboard triggers
            // to Qt. Consuming both events prevents a second native trigger.
            if (me->button() == Qt::LeftButton) {
                languagePressed_ = mb->objectName() == QLatin1String("ActionMgr") &&
                    overLanguage;
                if (languagePressed_) return true;
            }
        }
        if (ev->type() == QEvent::MouseButtonRelease && languagePressed_) {
            auto* me = static_cast<QMouseEvent*>(ev);
            if (me->button() == Qt::LeftButton) {
                languagePressed_ = false;
                if (isLanguageAction(actionAt(mb, me->position().toPoint())))
                    QTimer::singleShot(0, QApplication::instance(), [] { toggleTranslation(); });
                return true;
            }
        }
        return false;
    }
};

static void installAuthorLink() {
    if (g_authorLinkBar && g_langAction && g_authorAction) {
        const auto actions = g_authorLinkBar->actions();
        if (actions.contains(g_langAction) && actions.contains(g_authorAction)) return;
    }
    QMenuBar* mb = nullptr;
    QAction* helpAction = nullptr;
    for (const auto& w : guardedObjects(QApplication::allWidgets())) {
        auto* menu = qobject_cast<QMenuBar*>(w);
        auto* host = menu ? qobject_cast<QMainWindow*>(menu->window()) : nullptr;
        if (!host) continue;
        // DzActionMgr is a QMenuBar inside MainWindowMenuWgt. Its parent is
        // not the main window; the former direct-parent check missed it and
        // incorrectly placed separate buttons at the window's right edge.
        const bool dazMainMenu = menu->objectName() == QLatin1String("ActionMgr") &&
            menu->parentWidget() &&
            menu->parentWidget()->objectName() == QLatin1String("MainWindowMenuWgt");
        if (!dazMainMenu && menu->parentWidget() != host) continue;
        for (QAction* action : menu->actions()) {
            QString label = action->text();
            label.remove(QLatin1Char('&'));
            const bool isHelpMenu = action->menu() &&
                action->menu()->objectName() == QLatin1String("qtHelpMenu");
            if (isHelpMenu || label == QStringLiteral("帮助") ||
                label.compare(QLatin1String("Help"), Qt::CaseInsensitive) == 0) {
                const bool isMain = dazMainMenu || (menu->objectName() == QLatin1String("menubar") &&
                    host->objectName() == QLatin1String("MainWindow"));
                if (!mb || isMain) {
                    mb = menu;
                    helpAction = action;
                }
                break;
            }
        }
        // Prefer a conventionally named main window when auxiliary windows
        // expose their own Help menu; otherwise keep the first host match.
        if (mb == menu && (dazMainMenu || (menu->objectName() == QLatin1String("menubar") &&
            host->objectName() == QLatin1String("MainWindow")))) break;
    }
    if (!mb || !helpAction) return;

    // "中/英" as a real menu-bar action -> inherits the exact Help item style.
    QAction* langAct = g_langAction && g_langAction->parent() == mb ? g_langAction.data() : nullptr;
    if (!langAct) {
        langAct = new QAction(QStringLiteral("中/英"), mb);
        langAct->setObjectName(QStringLiteral("dazstudio6_lang"));
        g_langAction = langAct;
        QObject::connect(langAct, &QAction::triggered, mb, [] { toggleTranslation(); });
    }
    static QPointer<LangMouseFilter> mouseFilter;
    if (!mouseFilter || mouseFilter->parent() != mb) {
        mouseFilter = new LangMouseFilter(mb);
        mb->installEventFilter(mouseFilter);
    }
    mb->setMouseTracking(true);
    // Layout/workspace changes may clear the same QMenuBar without destroying
    // it. Reinsert our surviving actions, keeping connections/filters unique.
    mb->removeAction(langAct);
    if (g_authorAction && g_authorAction->parent() == mb) mb->removeAction(g_authorAction);
    const auto acts = mb->actions();
    int idx = helpAction ? acts.indexOf(helpAction) : -1;
    QAction* after = (idx >= 0 && idx + 1 < acts.size()) ? acts[idx + 1] : nullptr;
    if (after) mb->insertAction(after, langAct); else mb->addAction(langAct);

    // Author link as a real menu-bar action (same style as 中/英), each
    // opening its link on click.  Their labels are tinted blue in
    // ChineseProxyStyle::drawItemText.
    QAction* afterLang = nullptr;
    {
        const auto as = mb->actions();
        int li = as.indexOf(langAct);
        afterLang = (li >= 0 && li + 1 < as.size()) ? as[li + 1] : nullptr;
    }
    auto addLink = [&](const QString& label, const QString& url,
                       const char* obj) -> QAction* {
        auto* act = g_authorAction && g_authorAction->parent() == mb ? g_authorAction.data() : nullptr;
        if (!act) {
            act = new QAction(label, mb);
            act->setObjectName(QLatin1String(obj));
            act->setData(url);
            QObject::connect(act, &QAction::triggered, act, [act] {
                const QString u = act->data().toString();
                if (!u.isEmpty()) QDesktopServices::openUrl(QUrl(u));
            });
        }
        if (afterLang) mb->insertAction(afterLang, act);
        else mb->addAction(act);
        return act;
    };
    g_authorAction = addLink(QStringLiteral("Bilibili 神说要凑数汉化"),
                             kAuthorUrl, "dazstudio6_author");


    g_authorLinkBar = mb;
}

#ifdef DAZ_LOCALIZER_PROBE_BUILD
#include "tests/startup_probe.h"
#endif

static void RunOnGuiThread(QApplication* app) {
    g_guiThreadId.store(GetCurrentThreadId(), std::memory_order_relaxed);
    QObject::connect(app, &QCoreApplication::aboutToQuit, app, [] {
        g_guiThreadId.store(0, std::memory_order_relaxed);
    });
    g_plugInDir = QString::fromStdWString(SelfDirW());
    QString hotkeyError;
    g_toggleKey = ChineseHotkeyConfig::load(
        ChineseHotkeyConfig::path(QStringLiteral("DazStudio6Chinese")), &hotkeyError);
    if (!hotkeyError.isEmpty()) OutputDebugStringW(
        reinterpret_cast<LPCWSTR>(hotkeyError.utf16()));
    // Phase 1: QApplication exists and execution is on its GUI thread.
    // Install every hook that can be resolved immediately.
    loadDictionaries();
    installProxyStyle();
    const auto widgets = guardedObjects(QApplication::allWidgets());
    applyTranslations(widgets);
    installDrawTextHooks();
    installFontMeasurementHooks();
    installQuickTextHooks();
    refreshQuickTextLayouts();
    refreshLayouts(widgets);
    app->installEventFilter(new TranslatorFilter(app));
    installAuthorLink();
#ifdef DAZ_LOCALIZER_PROBE_BUILD
    scheduleStartupProbe(app);
#endif
}

static DWORD WINAPI Worker(LPVOID) {
    constexpr unsigned requiredQtMajor = 6;
    if (!DazStudio6QtCompatibility::supportedRuntime(qVersion(),
                                                     requiredQtMajor)) {
        return 2;
    }
    QApplication* app = nullptr;
    // Wait up to ~300s for QApplication. DazStudio6 can block on licensing /
    // update checks before the GUI is created, so allow a generous window and
    // report a clear diagnostic if we ever give up.
    for (int i = 0;
         i < DazStudio6HookLifecycle::kApplicationWaitAttempts; ++i) {
        if (QCoreApplication::instance()) {
            app = qobject_cast<QApplication*>(QCoreApplication::instance());
            if (app) break;
        }
        Sleep(DazStudio6HookLifecycle::kApplicationWaitIntervalMs);
    }
    if (!app) {
        return 1;
    }
    QMetaObject::invokeMethod(app, [app](){
        try { RunOnGuiThread(app); }
        catch (...) { OutputDebugStringW(L"DazStudio6Chinese initialization failed"); }
    }, Qt::QueuedConnection);
    return 0;
}

// ---------------------------------------------------------------------------
BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        g_selfModule = hinst;

        HANDLE h = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    }
    return TRUE;
}
