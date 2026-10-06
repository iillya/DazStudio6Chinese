// Included only by an explicitly requested diagnostic build, never release.
// Read widget properties on the GUI thread; no input events or model writes.
#include <QtCore/QJsonArray>
static QJsonArray probeQuickItems(const QQuickItem* root, int& budget) {
    QJsonArray found;
    if (!root || budget <= 0) return found;
    std::vector<const QQuickItem*> pending{root};
    while (!pending.empty() && budget > 0) {
        const QQuickItem* item = pending.back();
        pending.pop_back();
        if (!item) continue;
        --budget;
        const char* type = item->metaObject()->className();
        const bool displayText = item->inherits("QQuickText");
        if (displayText || item->inherits("QQuickTextInput") ||
            item->inherits("QQuickTextEdit")) {
            QJsonObject row{{"class", type}, {"object", item->objectName()},
                            {"x", item->x()}, {"y", item->y()},
                            {"width", item->width()}, {"height", item->height()},
                            {"visible", item->isVisible()}, {"opacity", item->opacity()}};
            // Never dump TextInput/TextEdit contents: those can be user data.
            if (displayText) row.insert("text", item->property("text").toString());
            if (item->parentItem()) row.insert("parentClass", item->parentItem()->metaObject()->className());
            found.append(row);
        }
        for (const QQuickItem* child : item->childItems()) pending.push_back(child);
    }
    return found;
}
static void scheduleStartupProbe(QApplication* app) {
    for (int delay : {5000, 20000, 60000}) {
        QTimer::singleShot(delay, app, [app] {
            QJsonObject words;
            QJsonArray windows;
            QJsonArray quick;
            int count = 0;
            for (const auto& guarded : guardedObjects(QApplication::allWidgets())) {
                QWidget* widget = guarded;
                if (!widget) continue;
                ++count;
                if (widget->isWindow() && widget->isVisible()) windows.append(QJsonObject{
                    {"class", widget->metaObject()->className()},
                    {"object", widget->objectName()}, {"title", widget->windowTitle()},
                    {"width", widget->width()}, {"height", widget->height()}});
                auto add = [&](QString text) {
                    text = text.trimmed();
                    if (text.isEmpty() || text.size() > 4000 || containsCjk(text)) return;
                    words.insert(text, QJsonObject{{"class", widget->metaObject()->className()},
                        {"translation", translated(text)}});
                };
                add(widget->windowTitle());
                if (auto* label = qobject_cast<QLabel*>(widget)) add(label->text());
                if (auto* button = qobject_cast<QAbstractButton*>(widget)) add(button->text());
                if (auto* combo = qobject_cast<QComboBox*>(widget)) {
                    for (int i = 0; i < combo->count() && i < 1000; ++i) add(combo->itemText(i));
                }
                if (auto* tabs = qobject_cast<QTabBar*>(widget)) {
                    for (int i = 0; i < tabs->count(); ++i) add(tabs->tabText(i));
                }
                for (QAction* action : widget->actions()) add(action->text());
            }
            int quickBudget = 20000;
            QSet<const QQuickWindow*> seenQuickWindows;
            for (const auto& guarded : guardedObjects(QApplication::allWidgets())) {
                if (auto* widget = qobject_cast<QQuickWidget*>(guarded.data())) {
                    const QQuickWindow* window = widget->quickWindow();
                    if (window) seenQuickWindows.insert(window);
                    QJsonObject row{{"host", "QQuickWidget"},
                                    {"widgetObject", widget->objectName()},
                                    {"visible", widget->isVisible()},
                                    {"items", probeQuickItems(widget->rootObject(), quickBudget)}};
                    quick.append(row);
                }
            }
            for (QWindow* window : QGuiApplication::allWindows()) {
                auto* qwindow = qobject_cast<QQuickWindow*>(window);
                if (!qwindow || seenQuickWindows.contains(qwindow)) continue;
                QJsonObject row{{"host", "QQuickWindow"},
                                {"windowObject", qwindow->objectName()},
                                {"visible", qwindow->isVisible()},
                                {"items", probeQuickItems(qwindow->contentItem(), quickBudget)}};
                quick.append(row);
            }
            QFile file(g_plugInDir + QStringLiteral("/../extraction/live_ui.json"));
            if (file.open(QIODevice::WriteOnly)) file.write(QJsonDocument(QJsonObject{
                {"qt", qVersion()}, {"widgets", count}, {"style", app->style()->metaObject()->className()},
                {"proxy", g_proxyStyleInstalled}, {"menu", !g_authorLinkBar.isNull()},
                {"windows", windows}, {"words", words}, {"quick", quick},
                {"quickBudgetRemaining", quickBudget}}).toJson());
        });
    }
}
