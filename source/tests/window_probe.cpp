#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#pragma comment(lib, "user32.lib")
#include <QtWidgets/QApplication>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QLayout>
#include <QtGui/QAction>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QFile>
static DWORD WINAPI Worker(void*) {
    auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (!app) return 1;
    QMetaObject::invokeMethod(app, [] {
        QJsonArray widgets;
        for (QWidget* w : QApplication::allWidgets()) {
            QString cls = QString::fromLatin1(w->metaObject()->className());
            if (!(cls.contains("Menu") || cls == "DzMainWindow" ||
                  (w->isVisible() && w->mapTo(w->window(), QPoint()).y() < 90))) continue;
            QJsonArray ancestors, actions, children, nativeMenus, layoutItems;
            if (w->objectName() == QLatin1String("MainWindowMenuWgt")) {
                for (QObject* child : w->children()) {
                    auto* childWidget = qobject_cast<QWidget*>(child);
                    children.append(QJsonObject{{"class", child->metaObject()->className()},
                        {"name", child->objectName()}, {"visible", childWidget && childWidget->isVisible()},
                        {"x", childWidget ? childWidget->x() : -1}, {"width", childWidget ? childWidget->width() : -1}});
                }
                if (auto* layout = w->layout()) for (int i = 0; i < layout->count(); ++i) {
                    const auto* item = layout->itemAt(i);
                    const QRect r = item->geometry();
                    layoutItems.append(QJsonObject{{"x", r.x()}, {"y", r.y()}, {"w", r.width()}, {"h", r.height()}});
                }
            }
            if (cls == QLatin1String("DzMainWindow")) {
                HWND hwnd = reinterpret_cast<HWND>(w->winId());
                HMENU menu = GetMenu(hwnd);
                for (int i = 0; i < GetMenuItemCount(menu); ++i) {
                    wchar_t text[256]{}; RECT r{};
                    GetMenuStringW(menu, i, text, 256, MF_BYPOSITION);
                    GetMenuItemRect(hwnd, menu, i, &r);
                    nativeMenus.append(QJsonObject{{"text", QString::fromWCharArray(text)},
                        {"x", int(r.left)}, {"y", int(r.top)}, {"w", int(r.right-r.left)}, {"h", int(r.bottom-r.top)}});
                }
            }
            for (QWidget* p = w->parentWidget(); p; p = p->parentWidget())
                ancestors.append(QString::fromLatin1(p->metaObject()->className()) + ":" + p->objectName());
            for (QAction* a : w->actions()) actions.append(a->text());
            if (w->inherits("DzActionMgr")) {
                auto* bar = qobject_cast<QMenuBar*>(w);
                for (QAction* a : w->actions()) {
                    const QRect r = bar ? bar->actionGeometry(a) : QRect();
                    layoutItems.append(QJsonObject{{"text", a->text()}, {"x", r.x()}, {"y", r.y()},
                        {"w", r.width()}, {"h", r.height()}, {"qmenubar", bar != nullptr}});
                }
            }
            auto* button = qobject_cast<QAbstractButton*>(w);
            widgets.append(QJsonObject{{"class", cls}, {"object", w->objectName()},
                {"ancestors", ancestors}, {"actions", actions}, {"visible", w->isVisible()},
                {"button", button ? button->text() : QString()}, {"children", children},
                {"native_menus", nativeMenus}, {"layout", layoutItems},
                {"x", w->x()}, {"y", w->y()}, {"w", w->width()}, {"h", w->height()}});
        }
        QFile f(QStringLiteral("C:/Users/win10/Desktop/Chinese/DazStudio6/build/extraction/windows.json"));
        if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(widgets).toJson());
    }, Qt::QueuedConnection);
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        HANDLE thread = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
    }
    return TRUE;
}
