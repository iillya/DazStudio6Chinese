#include "../hook.cpp"
#include <QtCore/QElapsedTimer>
#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTranslator>
#include <QtGui/QImage>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTextBrowser>
#include <QtWidgets/QTreeView>
#include <QtGui/QStandardItemModel>
#include <iostream>
#include <memory>
#include <thread>

class HostDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
};

class ObservingDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    mutable QString displayed;
    mutable QVariant userData;
    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        displayed = index.data(Qt::DisplayRole).toString();
        userData = index.data(Qt::UserRole);
        QStyledItemDelegate::paint(painter, option, index);
    }
};

// Capture the text handed to the platform style. These assertions exercise
// actual Qt paint entry points without inspecting screenshots or OCR.
class RecordingStyle final : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;
    mutable QStringList drawnTexts;
    mutable QStringList menuOptionTexts;
    mutable QStringList itemViewOptionTexts;
    void drawControl(ControlElement element, const QStyleOption* option,
                     QPainter* painter, const QWidget* widget = nullptr) const override {
        if (element == CE_MenuItem) {
            if (const auto* menu = qstyleoption_cast<const QStyleOptionMenuItem*>(option))
                menuOptionTexts.append(menu->text);
        } else if (element == CE_ItemViewItem) {
            if (const auto* item = qstyleoption_cast<const QStyleOptionViewItem*>(option))
                itemViewOptionTexts.append(item->text);
        }
        QProxyStyle::drawControl(element, option, painter, widget);
    }
    void drawItemText(QPainter* painter, const QRect& rect, int flags,
                      const QPalette& palette, bool enabled, const QString& label,
                      QPalette::ColorRole role = QPalette::NoRole) const override {
        drawnTexts.append(label);
        QProxyStyle::drawItemText(painter, rect, flags, palette, enabled, label, role);
    }
};

class FontChangeWidget final : public QWidget {
public:
    int fontChanges = 0;
protected:
    void changeEvent(QEvent* event) override {
        if (event->type() == QEvent::FontChange) ++fontChanges;
        QWidget::changeEvent(event);
    }
};

int main(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    std::cout.setf(std::ios::unitbuf);
    QApplication app(argc, argv);
    if (argc < 2) return 2;
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failures;
    };
    g_guiThreadId.store(GetCurrentThreadId());
    g_plugInDir = QString::fromLocal8Bit(argv[1]);
    loadDictionaries();
    check(g_translations.size() > 5000, "dictionary load");
    check(translated(QStringLiteral("Smart Content")) == QStringLiteral("智能内容"), "DAZ panel lookup");
    check(translated(QStringLiteral("&File")) == QStringLiteral("文件"), "mnemonics");
    check(translated(QStringLiteral("C:/assets/MyScene.duf")).isEmpty(), "path preservation");
    DazStudio6Matching::Catalog names;
    names.add(QStringLiteral("Enable Opacity Map"), QStringLiteral("启用不透明度贴图"));
    names.add(QStringLiteral("Upper Eyelashes"), QStringLiteral("上睫毛"));
    names.add(QStringLiteral("Opacity Map"), QStringLiteral("不透明度贴图"));
    names.finalize();
    check(names.fuzzy(QStringLiteral("Enable Opacit Map")) == QStringLiteral("启用不透明度贴图"),
          "bounded typo matching");
    check(names.fuzzy(QStringLiteral("Disable Opacity Map")).isEmpty() &&
          names.fuzzy(QStringLiteral("Lower Eyelashes")).isEmpty() &&
          names.fuzzy(QStringLiteral("C:/Opacity Map.duf")).isEmpty(), "fuzzy polarity and path guards");
    names.add(QStringLiteral("Opacity_Map"), QStringLiteral("冲突译文"));
    names.finalize();
    check(names.equivalent(QStringLiteral("Opacity-Map")).decided &&
          names.equivalent(QStringLiteral("Opacity-Map")).translation.isEmpty(), "equivalent-name ambiguity rejected");
    check(translated(QStringLiteral("When loading a DSON Character :")) == QStringLiteral("加载 DSON 角色时："), "dynamic format label");
    check(translated(QStringLiteral("Show File Info Tool Tips in My Library")) == QStringLiteral("在 My Library 中显示文件信息提示"), "dynamic pane label");
    check(translated(QStringLiteral("Would you like to save changes to the current scene before closing it?")) ==
          QStringLiteral("关闭当前场景前是否保存更改？"), "save scene confirmation");
    check(translated(QStringLiteral("Animations")) == QStringLiteral("动画") &&
          translated(QStringLiteral("Shoulder")) == QStringLiteral("肩部"), "asset browser categories");
    check(translated(QStringLiteral("(2): Translucency Weight")) ==
          QStringLiteral("(2): 半透明权重") &&
          translated(QStringLiteral("(2): Glossy Roughness")) ==
          QStringLiteral("(2): 光泽粗糙度"), "counted surface properties");
    check(translated(QStringLiteral("Select \"Genesis 9\"")) == QStringLiteral("选择“Genesis 9”") &&
          translated(QStringLiteral("Delete \"Genesis 9\"")) == QStringLiteral("删除“Genesis 9”") &&
          translated(QStringLiteral("Fit \"Genesis 9\" To...")) == QStringLiteral("将“Genesis 9”适配到…") &&
          translated(QStringLiteral("Change \"Genesis 9\" Parent...")) ==
          QStringLiteral("更改“Genesis 9”的父级…"), "named scene actions");
    check(translated(QStringLiteral("Select \"C:/assets/Figure.duf\"")) ==
          QStringLiteral("选择“C:/assets/Figure.duf”") &&
          translated(QStringLiteral("Rename \"Genesis 9\"")).isEmpty(),
          "named action bounds");
    check(translatePaint(nullptr, QStringLiteral("Fit \"Genesis 9\" To...")) ==
              QStringLiteral("将“Genesis 9”适配到…") &&
          translatePaint(nullptr, QStringLiteral("Change \"Genesis 9\" Parent...")) ==
              QStringLiteral("更改“Genesis 9”的父级…"),
          "named scene actions through paint hook");
    check(translated(QStringLiteral("Select \"Genesis 9 Anime Feminine\" : \"Spine 4\"")) ==
          QStringLiteral("选择“Genesis 9 Anime Feminine”中的“Spine 4”") &&
          translated(QStringLiteral("Point \"Left Pectoral\" At \"Spine 4\"")) ==
          QStringLiteral("使“Left Pectoral”指向“Spine 4”") &&
          translated(QStringLiteral("Persistently Point \"Left Pectoral\" At \"Spine 4\"")) ==
          QStringLiteral("持续使“Left Pectoral”指向“Spine 4”"),
          "paired scene actions");
    check(translated(QStringLiteral("Daz Studio Formats")) == QStringLiteral("Daz Studio 格式") &&
          translated(QStringLiteral("Simulation-Settings")) == QStringLiteral("模拟设置") &&
          translated(QStringLiteral("Proportion Height")) == QStringLiteral("身高比例"),
          "asset and shaping catalog");
    check(translated(QStringLiteral("Content Sets")) == QStringLiteral("内容集") &&
          translated(QStringLiteral("Current Directories")) == QStringLiteral("当前目录") &&
          translated(QStringLiteral("Remove All")) == QStringLiteral("全部移除"),
          "content directory dialog");
    check(translated(QStringLiteral("Multi-Texturing: ")) == QStringLiteral("多重纹理："),
          "hardware multi-texturing label");
    check(translated(QStringLiteral("Platform : (OpenGL)")) == QStringLiteral("平台：（OpenGL）"),
          "hardware platform template");
    check(translated(QStringLiteral("Aspect Ratio (Global)")) == QStringLiteral("宽高比（全局）") &&
          translated(QStringLiteral("Draw Avatars")) == QStringLiteral("绘制替身对象") &&
          translated(QStringLiteral("Filtering/Post Denoiser")) == QStringLiteral("过滤/后期降噪器") &&
          translated(QStringLiteral("&Show Individual Settings >>")) == QStringLiteral("显示各项设置 >>"),
          "captured settings labels");
    check(translated(QStringLiteral("Environment/Dome/Sun-Sky/Intensity")) ==
              QStringLiteral("环境/穹顶/太阳与天空/强度") &&
          translated(QStringLiteral("Color Grading Contrast")) == QStringLiteral("调色对比度") &&
          translated(QStringLiteral("Top Coat/Anisotropy")) == QStringLiteral("清漆层/各向异性") &&
          translated(QStringLiteral("SSAO Radius")) == QStringLiteral("SSAO 半径"),
          "extracted settings property families");
    check(translated(QStringLiteral("G9 Anime All Face 01")) == QStringLiteral("G9 动漫全脸 01") &&
          translated(QStringLiteral("G9 Anime Blush 00")) == QStringLiteral("G9 动漫腮红 00") &&
          translated(QStringLiteral("G9 Anime Eye Shadow - Intensity 1")) ==
              QStringLiteral("G9 动漫眼影—强度 1") &&
          translated(QStringLiteral("G9 Anime Eyebrow Color Black")) ==
              QStringLiteral("G9 动漫眉毛（黑色）"), "installed content card names");
    check(translated(QStringLiteral("RENDER SETTINGS Dragon Slayer")) ==
              QStringLiteral("渲染设置：屠龙者") &&
          translated(QStringLiteral("RENDER SETTINGS HIGH - Barefoot Dancer")) ==
              QStringLiteral("渲染设置：高质量—赤足舞者") &&
          translated(QStringLiteral("Adjust Eye Rigging")) ==
              QStringLiteral("调整眼部绑定") &&
          translated(QStringLiteral("Export Base Resolution OBJ")) ==
              QStringLiteral("导出基础分辨率 OBJ"),
          "live content metadata card names");
    check(translated(QStringLiteral("Asymmetry Mouth Angle Left")) ==
              QStringLiteral("口部角度不对称（左）") &&
          translated(QStringLiteral("Mouth Cavity Fit Back")) ==
              QStringLiteral("口腔后部适配") &&
          translated(QStringLiteral("Toon Teeth Canines Lower")) ==
              QStringLiteral("卡通下犬齿"), "installed modifier labels");
    check(containsCjk(translated(QStringLiteral("Follower/Accessory/Arm/Left/Hand"))) &&
          translated(QStringLiteral("Follower/Accessory/Arm/Left/Hand")).count(QLatin1Char('/')) == 4 &&
          translated(QStringLiteral("Follower/UnknownKind")).isEmpty() &&
          translated(QStringLiteral("C:/assets/Accessory/Arm.duf")).isEmpty(),
          "guarded content taxonomy paths");
    check(translated(QStringLiteral("Left Pectoral")) == QStringLiteral("左胸肌") &&
          translated(QStringLiteral("Spine 4")) == QStringLiteral("脊柱 4") &&
          translated(QStringLiteral("Guided Tours")) == QStringLiteral("引导教程") &&
          translated(QStringLiteral("Undo Load: Genesis 9")) ==
          QStringLiteral("撤销加载：Genesis 9"), "scene node and guided tour terms");
    check(translated(QStringLiteral("A template set named \"测试角色\" could not be found.")) == QStringLiteral("找不到名为“测试角色”的模板集。"), "dynamic Chinese name preservation");
    DazStudio6Templates::Catalog templates;
    templates.add(QStringLiteral("Would you like to create an alias for \"%1\" on \"%2\"?"),
                  QStringLiteral("是否为“%2”上的“%1”创建别名？"));
    check(templates.translate(QStringLiteral("Would you like to create an alias for \"Size %2\" on \"Figure\"?")) ==
          QStringLiteral("是否为“Figure”上的“Size %2”创建别名？"), "template substitution is not recursive");
    templates.add(QStringLiteral("The matching name %1 must equal %1."), QStringLiteral("名称 %1 必须等于 %1。"));
    check(templates.translate(QStringLiteral("The matching name A must equal A.")) == QStringLiteral("名称 A 必须等于 A。") &&
          templates.translate(QStringLiteral("The matching name A must equal B.")).isEmpty(), "repeated template argument consistency");
    templates.add(QStringLiteral("The matching name %1 must equal %1."), QStringLiteral("另一译文 %1 %1"));
    check(templates.translate(QStringLiteral("The matching name A must equal A.")).isEmpty(), "ambiguous template rejected");
    check(g_templates.translate(QStringLiteral("C:/When loading a DSON Character :")).isEmpty() &&
          g_templates.translate(QStringLiteral("prefix When loading a DSON Character :")).isEmpty(), "templates anchored not path fragments");
    check(g_templates.translate(QStringLiteral("When loading a <b>X</b> Character :")).isEmpty() &&
          g_templates.translate(QString(3000, QLatin1Char('A'))).isEmpty(), "template input bounds and markup exclusion");
    DazStudio6Templates::Catalog crowded;
    for (int i = 0; i < 100; ++i)
        crowded.add(QStringLiteral("Would you like to open panel ") + QString::number(i) + QStringLiteral(" for %1?"),
                    QStringLiteral("打开 %1 的面板？"));
    check(crowded.translate(QStringLiteral("Would you like to open panel 73 for Figure?")) ==
          QStringLiteral("打开 Figure 的面板？"), "large template catalog keeps full-prefix matches");
    crowded.add(QStringLiteral("The captured filename %1 cannot be saved."), QStringLiteral("无法保存文件。"));
    crowded.add(QStringLiteral("The selected filename %1 cannot be saved."), QStringLiteral("无法保存 %1 %1。"));
    check(crowded.translate(QStringLiteral("The captured filename MyFile cannot be saved.")).isEmpty() &&
          crowded.translate(QStringLiteral("The selected filename MyFile cannot be saved.")).isEmpty(),
          "template argument loss and duplication rejected");
    crowded.add(QStringLiteral("The matching name %1 must equal A."), QStringLiteral("名称 %1 必须等于 A。"));
    crowded.add(QStringLiteral("The matching name A must equal %1."), QStringLiteral("另一个名称 %1。"));
    check(crowded.translate(QStringLiteral("The matching name A must equal A.")).isEmpty(),
          "ambiguity across different prefix lengths rejected");
    QDialog preferences;
    preferences.setWindowTitle(QStringLiteral("Preferences"));
    applyWidget(&preferences);
    check(preferences.windowTitle() == QStringLiteral("首选项"),
          "native dialog displays translated UI-only title");
    if (QGuiApplication::platformName() == QStringLiteral("windows")) {
        preferences.show();
        app.processEvents();
        wchar_t caption[256] = {};
        GetWindowTextW(reinterpret_cast<HWND>(preferences.winId()), caption, 256);
        check(QString::fromWCharArray(caption) == QStringLiteral("首选项"),
              "Win32 native caption displays Chinese title");
    }
    g_enabled = false; applyWidget(&preferences);
    check(preferences.windowTitle() == QStringLiteral("Preferences"),
          "native dialog title restores English on toggle");
    if (QGuiApplication::platformName() == QStringLiteral("windows")) {
        wchar_t caption[256] = {};
        GetWindowTextW(reinterpret_cast<HWND>(preferences.winId()), caption, 256);
        check(QString::fromWCharArray(caption) == QStringLiteral("Preferences"),
              "Win32 native caption restores English title");
        preferences.hide();
    }
    g_enabled = true;
    TranslatorFilter liveTitleFilter;
    preferences.installEventFilter(&liveTitleFilter);
    preferences.setWindowTitle(QStringLiteral("About"));
    check(preferences.windowTitle() == QStringLiteral("关于"),
          "native dialog follows later host-supplied title event");
    g_enabled = false; applyWidget(&preferences);
    check(preferences.windowTitle() == QStringLiteral("About"),
          "native dialog restores later host title on English toggle");
    preferences.setWindowTitle(QStringLiteral("User supplied title"));
    g_enabled = true;
    applyWidget(&preferences);
    check(preferences.windowTitle() == QStringLiteral("User supplied title"),
          "unmatched native title remains host-supplied text");
    preferences.removeEventFilter(&liveTitleFilter);
    auto* shortLivedDialog = new QDialog;
    shortLivedDialog->setWindowTitle(QStringLiteral("Preferences"));
    applyWidget(shortLivedDialog);
    check(g_windowTitles.contains(shortLivedDialog) &&
          shortLivedDialog->windowTitle() == QStringLiteral("首选项"),
          "native dialog title state tracks a live window");
    delete shortLivedDialog;
    check(!g_windowTitles.contains(shortLivedDialog),
          "native dialog title state clears on host destruction");
    for (const QString& text : {
        QStringLiteral("Startup"), QStringLiteral("Bridges"),
        QStringLiteral("Assign New Products to \"New\" Group"),
        QStringLiteral("Show File Info Tool Tips in Content Library"),
        QStringLiteral("When loading a DUF Character :"),
        QStringLiteral("Pose/Shaping Preset Loading :"),
        QStringLiteral("When importing a Pose/Shaping file that exceeds limits :"),
        QStringLiteral("When saving DUF assets :"),
        QStringLiteral("Use discrete thumbnail extension (*.duf.png)"),
        QStringLiteral("Create tip images @ 256 x 256")}) {
        check(containsCjk(translated(text)), "preferences screenshot display text");
    }
    const QString directoryHelp = QStringLiteral("<b>Content Directory Manager</b> is also available in the Pane Option Menu for the <b>Content Library</b> pane. Quick access to adding or removing base/runtime directories is provided via a context menu (right click) on the root items of the container view in that pane.");
    QLabel directoryLabel(directoryHelp);
    applyWidget(&directoryLabel);
    check(directoryLabel.text() == directoryHelp,
          "preferences rich directory help retains host HTML");
    check(containsCjk(localizedRichLabelHtml(directoryHelp)) &&
          directoryLabel.text() == directoryHelp,
          "rich help display copy translates without rewriting host QLabel");
    QLabel unmatchedRich(QStringLiteral("<b>Unmatched audit label 7H4K3F</b>"));
    unmatchedRich.setAttribute(Qt::WA_DontShowOnScreen);
    unmatchedRich.show();
    app.processEvents();
    const QString unmatchedSource = unmatchedRich.text();
    const std::string unmatchedKey = unmatchedSource.toUtf8().toStdString();
    check(!paintRichLabel(&unmatchedRich) && g_richLabelDisplays.contains(&unmatchedRich) &&
          !g_richLabelDisplays.value(&unmatchedRich).document &&
          unmatchedRich.text() == unmatchedSource,
          "untranslated rich label stores a display-only miss");
    g_translations[unmatchedKey] = QStringLiteral("<b>审查缓存文本</b>").toUtf8().toStdString();
    check(!paintRichLabel(&unmatchedRich) &&
          !g_richLabelDisplays.value(&unmatchedRich).document,
          "unchanged rich-label miss does not rescan the dictionary");
    g_dictionaryGeneration.fetch_add(1, std::memory_order_release);
    check(paintRichLabel(&unmatchedRich) &&
          g_richLabelDisplays.value(&unmatchedRich).document &&
          g_richLabelDisplays.value(&unmatchedRich).document->toPlainText().contains(
              QStringLiteral("审查缓存文本")) &&
          unmatchedRich.text() == unmatchedSource,
          "rich-label miss refreshes after dictionary generation changes");
    g_translations.erase(unmatchedKey);
    g_dictionaryGeneration.fetch_add(1, std::memory_order_release);
    g_enabled = false; applyWidget(&directoryLabel);
    check(directoryLabel.text() == directoryHelp,
          "preferences rich directory help stays original in English mode");
    g_enabled = true;
    const QString html = QStringLiteral("<a href='https://example.com'>Help</a>");
    const QString htmlZh = QStringLiteral("<a href='https://example.com'>帮助</a>");
    g_translations[html.toUtf8().toStdString()] = htmlZh.toUtf8().toStdString();
    auto documentHref = [](const QTextDocument* document) -> QString {
        for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
            for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                if (fragment.isValid() && fragment.charFormat().isAnchor())
                    return fragment.charFormat().anchorHref();
            }
        }
        return {};
    };
    QLabel rich(html);
    applyWidget(&rich);
    check(rich.text() == html && rich.text().contains(QStringLiteral("https://example.com")),
          "rich label host HTML and link remain original");
    auto* richOverlay = rich.findChild<QTextBrowser*>(QStringLiteral("dazstudio6_linked_label_display"));
    check(richOverlay && richOverlay->toPlainText().contains(QStringLiteral("帮助")) &&
          documentHref(richOverlay->document()) == QStringLiteral("https://example.com") &&
          htmlLinkTargets(localizedRichLabelHtml(rich.text())) == htmlLinkTargets(rich.text()),
          "linked label plugin display translates text with identical URL");
    QString activatedRichLink;
    QObject::connect(&rich, &QLabel::linkActivated, &rich,
        [&](const QString& target) { activatedRichLink = target; });
    const bool richLinkInvoked = richOverlay && QMetaObject::invokeMethod(richOverlay,
        "anchorClicked", Q_ARG(QUrl, QUrl(QStringLiteral("https://example.com"))));
    check(richLinkInvoked && activatedRichLink == QStringLiteral("https://example.com") &&
          rich.text() == html,
          "linked display relays activation through host QLabel without text mutation");
    g_enabled = false; applyWidget(&rich);
    check(rich.text() == html && richOverlay && richOverlay->isHidden(),
          "linked label source unchanged and overlay hidden in English mode");
    rich.setText(QStringLiteral("<b>New user value</b>"));
    g_enabled = true; applyWidget(&rich);
    check(rich.text() == QStringLiteral("<b>New user value</b>") &&
          richOverlay && richOverlay->isHidden(),
          "linked label host update drops stale display overlay");
    const QString tipBody = QStringLiteral("Many panes, including this one, provide an option menu containing several functions that are used less frequently, but are still very useful to many users. This menu, for the currently active pane, can be accessed by clicking the icon in the corner of the pane group or by right-clicking on the pane label.");
    const QString tipSource = QStringLiteral("<font color='#bec0d1'><b>Tip 1 -</b> ") + tipBody + QStringLiteral("</font>");
    QLabel tipLabel(tipSource);
    applyWidget(&tipLabel);
    check(tipLabel.text() == tipSource,
          "unseen DAZ tip body remains source data");
    check(localizedRichLabelHtml(tipSource).contains(QStringLiteral("提示 1")) &&
          localizedRichLabelHtml(tipSource).contains(QStringLiteral("右键点击面板标签")),
          "DAZ tip plugin display copy localizes reviewed text");
    g_enabled = false; applyWidget(&tipLabel);
    check(tipLabel.text() == tipSource, "DAZ tip source unchanged in English mode");
    g_enabled = true;
    const QString linkedTipBody = QStringLiteral("With dForce, each object in the scene that has its own geometry can participate in a simulation. The participation of each object can be controlled from the Parameters pane and the behavior of each surface can be controlled from the Surfaces pane.<br/><br/>Click <a href=\"ds-script:///**TipTitle**.dsa?base=Custom&custom=**TipDir**\">here</a> to be shown how.");
    QLabel linkedTip(QStringLiteral("<font color='#bec0d1'><b>Tip 2 -</b> ") + linkedTipBody + QStringLiteral("</font>"));
    const QString linkedTipSource = linkedTip.text();
    applyWidget(&linkedTip);
    check(linkedTip.text() == linkedTipSource &&
          linkedTip.text().contains(QStringLiteral("ds-script:///**TipTitle**.dsa?base=Custom&custom=**TipDir**")),
          "DAZ tip link and source HTML remain unchanged");
    auto* linkedTipOverlay = linkedTip.findChild<QTextBrowser*>(
        QStringLiteral("dazstudio6_linked_label_display"));
    check(linkedTipOverlay &&
          linkedTipOverlay->toPlainText().contains(QStringLiteral("提示 2")) &&
          documentHref(linkedTipOverlay->document()) ==
              QStringLiteral("ds-script:///**TipTitle**.dsa?base=Custom&custom=**TipDir**") &&
          htmlLinkTargets(localizedRichLabelHtml(linkedTipSource)) == htmlLinkTargets(linkedTipSource),
          "DAZ linked tip display copy translates text with the same script URL");
    QString activatedTipLink;
    QObject::connect(&linkedTip, &QLabel::linkActivated, &linkedTip,
        [&](const QString& target) { activatedTipLink = target; });
    const QUrl tipUrl(QStringLiteral("ds-script:///**TipTitle**.dsa?base=Custom&custom=**TipDir**"));
    const bool tipLinkInvoked = linkedTipOverlay && QMetaObject::invokeMethod(linkedTipOverlay,
        "anchorClicked", Q_ARG(QUrl, tipUrl));
    check(tipLinkInvoked && activatedTipLink == tipUrl.toString() &&
          linkedTip.text() == linkedTipSource,
          "DAZ linked tip activation reaches host QLabel with original URL");
    g_enabled = false; applyWidget(&linkedTip);
    check(linkedTipOverlay && linkedTipOverlay->isHidden() &&
          linkedTip.text() == linkedTipSource,
          "linked tip overlay hides in English mode without restoring host state");
    g_enabled = true; applyWidget(&linkedTip);
    check(linkedTipOverlay && !linkedTipOverlay->isHidden() &&
          linkedTip.text() == linkedTipSource,
          "linked tip overlay reappears without changing host HTML");
    QPointer<QTextBrowser> destroyedLinkedOverlay;
    {
        auto* temporaryLinked = new QLabel(html);
        applyWidget(temporaryLinked);
        destroyedLinkedOverlay = temporaryLinked->findChild<QTextBrowser*>(
            QStringLiteral("dazstudio6_linked_label_display"));
        delete temporaryLinked;
    }
    check(destroyedLinkedOverlay.isNull(),
          "plugin linked-label overlay destroyed with host label");
    check(containsCjk(translated(QStringLiteral("On \"New\" :"))) &&
          containsCjk(translated(QStringLiteral("On \"Fit To\" :"))) &&
          containsCjk(translated(QStringLiteral("On \"Load\" :"))) &&
          containsCjk(translated(QStringLiteral("On \"Save\" :"))),
          "preferences section labels with punctuation");
    QPixmap originalHome(180, 180);
    originalHome.fill(Qt::transparent);
    {
        QPainter painter(&originalHome);
        painter.fillRect(65, 20, 50, 80, QColor(190, 192, 209));
        painter.setPen(QColor(190, 192, 209));
        painter.drawText(QRect(0, 125, 180, 45), Qt::AlignCenter, QStringLiteral("USER GUIDE"));
    }
    QPushButton homeButton;
    homeButton.setObjectName(QStringLiteral("wUserGuide_urlBtn"));
    homeButton.setIconSize(QSize(180, 180));
    const QIcon originalHomeIcon(originalHome);
    homeButton.setIcon(originalHomeIcon);
    applyWidget(&homeButton);
    check(homeButton.icon().cacheKey() == originalHomeIcon.cacheKey() &&
          homeButton.icon().pixmap(QSize(180, 180)).toImage() == originalHome.toImage(),
          "welcome icon remains host-owned in Chinese mode");
    const QIcon* localizedHomeDisplay = localizedHomeIcon(&homeButton);
    check(localizedHomeDisplay &&
          localizedHomeDisplay->cacheKey() != originalHomeIcon.cacheKey() &&
          localizedHomeDisplay->pixmap(QSize(180, 180)).toImage() != originalHome.toImage() &&
          localizedHomeDisplay->pixmap(QSize(180, 180)).toImage().pixelColor(75, 40) ==
              originalHome.toImage().pixelColor(75, 40) &&
          homeButton.icon().cacheKey() == originalHomeIcon.cacheKey(),
          "welcome display icon localizes caption without changing host icon");
    const qint64 originalDisplayKey = localizedHomeDisplay ? localizedHomeDisplay->cacheKey() : 0;
    QPixmap replacementHome = originalHome;
    {
        QPainter painter(&replacementHome);
        painter.fillRect(20, 25, 25, 25, QColor(190, 192, 209));
    }
    const QIcon replacementHomeIcon(replacementHome);
    homeButton.setIcon(replacementHomeIcon);
    applyWidget(&homeButton);
    g_enabled = false; applyWidget(&homeButton);
    check(homeButton.icon().cacheKey() == replacementHomeIcon.cacheKey(),
          "welcome icon host update and English mode preserve source");
    g_enabled = true;
    const QIcon* replacementDisplay = localizedHomeIcon(&homeButton);
    check(replacementDisplay && replacementDisplay->cacheKey() !=
          originalDisplayKey &&
          homeButton.icon().cacheKey() == replacementHomeIcon.cacheKey(),
          "welcome display icon refreshes after host icon update");
    QTextEdit info;
    info.setReadOnly(true);
    info.setHtml(QStringLiteral("<p><b>Primary Selection</b></p><p>Total Vertices : 402,600 / 25,182</p><p>Name : Genesis9</p><p>Class : DzFigure</p>"));
    QTextDocument* originalInfoDocument = info.document();
    const QString originalInfoHtml = info.toHtml();
    const int infoRevision = info.document()->revision();
    QTextCursor hostSelection = info.textCursor();
    hostSelection.setPosition(1);
    hostSelection.setPosition(8, QTextCursor::KeepAnchor);
    info.setTextCursor(hostSelection);
    applyWidget(&info);
    check(info.document() == originalInfoDocument && info.toHtml() == originalInfoHtml &&
          info.document()->revision() == infoRevision &&
          info.textCursor().position() == hostSelection.position() &&
          info.textCursor().anchor() == hostSelection.anchor() &&
          info.toPlainText().contains(QStringLiteral("Primary Selection")) &&
          info.toPlainText().contains(QStringLiteral("Genesis9")),
          "scene information leaves host document, revision, and selection unchanged");
    auto* infoOverlay = info.findChild<QTextBrowser*>(QStringLiteral("dazstudio6_info_display"));
    check(infoOverlay && infoOverlay->document() != info.document() &&
          infoOverlay->toPlainText().contains(QStringLiteral("主选对象")) &&
          infoOverlay->toPlainText().contains(QStringLiteral("顶点总数")) &&
          infoOverlay->toPlainText().contains(QStringLiteral("Genesis9")),
          "plugin-owned scene information overlay shows translated labels");
    check(localizedInfoHtml(originalInfoHtml).contains(QStringLiteral("主选对象")) &&
          localizedInfoHtml(originalInfoHtml).contains(QStringLiteral("顶点总数")),
          "scene information display copy localizes reviewed labels");
    info.setHtml(QStringLiteral("<p><b>Primary Selection</b></p><p>Total Faces : 44</p><p>Name : NewFigure</p>"));
    const QString updatedInfoHtml = info.toHtml();
    const int updatedInfoRevision = info.document()->revision();
    applyWidget(&info);
    check(info.toHtml() == updatedInfoHtml &&
          info.document()->revision() == updatedInfoRevision &&
          info.toPlainText().contains(QStringLiteral("Total Faces")) &&
          info.toPlainText().contains(QStringLiteral("NewFigure")) &&
          !info.toPlainText().contains(QStringLiteral("Genesis9")),
          "scene information follows host document update without writeback");
    check(infoOverlay && infoOverlay->toPlainText().contains(QStringLiteral("面总数")) &&
          infoOverlay->toPlainText().contains(QStringLiteral("NewFigure")) &&
          !infoOverlay->toPlainText().contains(QStringLiteral("Genesis9")),
          "scene display overlay follows host document update");
    auto* replacementInfo = new QTextDocument(&info);
    replacementInfo->setHtml(QStringLiteral("<p><b>Primary Selection</b></p><p>Total Vertices : 12</p><p>Name : Replacement</p>"));
    info.setDocument(replacementInfo);
    const QString replacementInfoHtml = info.toHtml();
    const int replacementInfoRevision = info.document()->revision();
    QTextCursor replacementSelection = info.textCursor();
    replacementSelection.setPosition(1);
    replacementSelection.setPosition(9, QTextCursor::KeepAnchor);
    info.setTextCursor(replacementSelection);
    applyWidget(&info);
    check(info.document() == replacementInfo && info.toHtml() == replacementInfoHtml &&
          info.document()->revision() == replacementInfoRevision &&
          info.textCursor().position() == replacementSelection.position() &&
          info.textCursor().anchor() == replacementSelection.anchor() &&
          info.toPlainText().contains(QStringLiteral("Primary Selection")) &&
          info.toPlainText().contains(QStringLiteral("Total Vertices")) &&
          info.toPlainText().contains(QStringLiteral("Replacement")) &&
          !info.toPlainText().contains(QStringLiteral("NewFigure")),
          "scene information follows host document replacement without writeback");
    check(infoOverlay && infoOverlay->toPlainText().contains(QStringLiteral("Replacement")) &&
          !infoOverlay->toPlainText().contains(QStringLiteral("NewFigure")),
          "scene display overlay follows host document replacement");
    g_enabled = false; applyWidget(&info);
    check(info.toHtml() == replacementInfoHtml &&
          info.document()->revision() == replacementInfoRevision &&
          infoOverlay && infoOverlay->isHidden(),
          "scene information source unchanged and overlay hidden in English mode");
    g_enabled = true;
    QElapsedTimer infoTimer;
    infoTimer.start();
    for (int i = 0; i < 1000; ++i) applyWidget(&info);
    check(info.toHtml() == replacementInfoHtml &&
          info.document()->revision() == replacementInfoRevision,
          "repeated scene info refresh leaves source document untouched");
    std::cout << "info_refresh_1000_ms=" << infoTimer.elapsed() << '\n';
    QTextEdit nodeInfo;
    nodeInfo.setReadOnly(true);
    nodeInfo.setHtml(QStringLiteral("<p><b>Primary</b></p><p>Name : Genesis9<br>Label : Base Anime Feminine<br>Class : DzFigure</p>"
        "<p><b>Metadata</b></p><p>Scene ID : /data/Genesis9.dsf#Genesis9<br>Content Type : Actor<br>Compatibility Base : /Genesis 9/Base</p>"
        "<p><b>Object</b></p><p>Name : Genesis9<br>Class : DzObject</p><p><b>Shape</b></p>"
        "<p><b>Geometry</b></p><p>Vertices : 25,182 / 402,442<br>Faces : 25,156 / 401,984<br>Lines : 0<br>Class : DzFacetMesh</p>"));
    const QString nodeInfoHtml = nodeInfo.toHtml();
    const int nodeInfoRevision = nodeInfo.document()->revision();
    applyWidget(&nodeInfo);
    check(nodeInfo.toHtml() == nodeInfoHtml &&
          nodeInfo.document()->revision() == nodeInfoRevision &&
          nodeInfo.toPlainText().contains(QStringLiteral("Metadata")) &&
          nodeInfo.toPlainText().contains(QStringLiteral("Scene ID :")) &&
          nodeInfo.toPlainText().contains(QStringLiteral("Vertices :")) &&
          nodeInfo.toPlainText().contains(QStringLiteral("Lines :")) &&
          nodeInfo.toPlainText().contains(QStringLiteral("/Genesis 9/Base")) &&
          nodeInfo.toPlainText().contains(QStringLiteral("DzFacetMesh")),
          "node information pane leaves host labels and identifiers original");
    const QString translatedNodeInfo = localizedInfoHtml(nodeInfoHtml);
    check(translatedNodeInfo.contains(QStringLiteral("元数据")) &&
          translatedNodeInfo.contains(QStringLiteral("场景 ID：")) &&
          translatedNodeInfo.contains(QStringLiteral("/Genesis 9/Base")) &&
          translatedNodeInfo.contains(QStringLiteral("DzFacetMesh")),
          "node information display copy translates labels, preserves identifiers");
    QTextEdit assetInfo;
    assetInfo.setReadOnly(true);
    // Qt defers resize/viewport layout for an unshown widget. Exercise real
    // scroll ranges without putting the test pane on the user's screen.
    assetInfo.setAttribute(Qt::WA_DontShowOnScreen);
    assetInfo.resize(240, 90);
    assetInfo.show();
    app.processEvents();
    assetInfo.setHtml(QStringLiteral("<p><b>Amala for Genesis 9</b></p>"
        "<p>Author : Daz 3D<br>Website : <a href=\"https://www.daz3d.com\">www.daz3d.com</a></p>"
        "<p><b>File :</b><br>Name : Amala for Genesis 9.duf<br>Path : C:/My DAZ 3D Library/Amala.duf<br>Hidden : No<br>Type : Character<br>Version : 0.6<br>Size : 142 Kb</p>"
        "<p><b>Dates :</b><br>Created : Wednesday, September 6 2023<br>Modified : Wednesday, September 6 2023</p>"
        "<p><b>Product :</b><br>Name : Genesis 9 Starter Essentials<br>Store ID : DAZ 3D<br>Product ID : 86958<br>Global ID : 1234</p>"
        "<p><b>Daz Connect :</b><br>Installed : No<br>Install Available : Yes</p>"));
    const QString assetInfoHtml = assetInfo.toHtml();
    const int assetInfoRevision = assetInfo.document()->revision();
    applyWidget(&assetInfo);
    check(assetInfo.toHtml() == assetInfoHtml &&
          assetInfo.document()->revision() == assetInfoRevision &&
          assetInfo.toPlainText().contains(QStringLiteral("Author :")) &&
          assetInfo.toPlainText().contains(QStringLiteral("Product ID :")) &&
          assetInfo.toPlainText().contains(QStringLiteral("Install Available : Yes")) &&
          assetInfo.toPlainText().contains(QStringLiteral("Amala for Genesis 9.duf")) &&
          assetInfo.toPlainText().contains(QStringLiteral("C:/My DAZ 3D Library/Amala.duf")) &&
          assetInfo.toHtml().contains(QStringLiteral("https://www.daz3d.com")),
          "asset information pane leaves host metadata and link original");
    const QString translatedAssetInfo = localizedInfoHtml(assetInfoHtml);
    check(translatedAssetInfo.contains(QStringLiteral("作者：")) &&
          translatedAssetInfo.contains(QStringLiteral("产品 ID：")) &&
          translatedAssetInfo.contains(QStringLiteral("可供安装： 是")) &&
          translatedAssetInfo.contains(QStringLiteral("C:/My DAZ 3D Library/Amala.duf")) &&
          translatedAssetInfo.contains(QStringLiteral("https://www.daz3d.com")),
          "asset information display copy translates metadata without changing links or paths");
    auto* assetOverlay = assetInfo.findChild<QTextBrowser*>(QStringLiteral("dazstudio6_info_display"));
    check(assetOverlay && assetOverlay->toHtml().contains(QStringLiteral("https://www.daz3d.com")) &&
          assetOverlay->toPlainText().contains(QStringLiteral("作者：")) &&
          assetOverlay->document() != assetInfo.document(),
          "asset display overlay preserves the link in a separate document");
    if (assetOverlay) {
        const int hostMaximum = assetInfo.verticalScrollBar()->maximum();
        const int displayMaximum = assetOverlay->verticalScrollBar()->maximum();
        std::cout << "asset_scroll_host_max=" << hostMaximum
                  << " overlay_max=" << displayMaximum << '\n';
        assetInfo.verticalScrollBar()->setValue(hostMaximum / 2);
        check(hostMaximum > 0 && displayMaximum > 0 &&
              assetOverlay->verticalScrollBar()->value() ==
                  mappedScroll(assetInfo.verticalScrollBar()->value(), hostMaximum, displayMaximum) &&
              assetInfo.toHtml() == assetInfoHtml &&
              assetInfo.document()->revision() == assetInfoRevision,
              "asset overlay scroll follows host scroll without editing source");
        assetOverlay->verticalScrollBar()->setValue(displayMaximum / 3);
        check(assetInfo.verticalScrollBar()->value() ==
                  mappedScroll(assetOverlay->verticalScrollBar()->value(), displayMaximum, hostMaximum) &&
              assetInfo.toHtml() == assetInfoHtml,
              "host scroll follows plugin display scroll without editing source");
    }
    assetInfo.hide();
    QTextEdit sceneInfo;
    sceneInfo.setReadOnly(true);
    sceneInfo.setHtml(QStringLiteral("<p><b>Scene Items :</b></p><p>Nodes : 281<br>Lights : 0<br>Cameras : 0<br>World-Space Modifiers : 0</p>"
        "<p><b>Scene Geometry : Active / Base</b></p><p>Total Vertices : 820,495 / 28,661<br>Total Triangles : 0 / 194<br>Total Quads : 818,876 / 28,164</p>"));
    const QString sceneInfoHtml = sceneInfo.toHtml();
    const int sceneInfoRevision = sceneInfo.document()->revision();
    applyWidget(&sceneInfo);
    check(sceneInfo.toHtml() == sceneInfoHtml &&
          sceneInfo.document()->revision() == sceneInfoRevision &&
          sceneInfo.toPlainText().contains(QStringLiteral("Scene Items :")) &&
          sceneInfo.toPlainText().contains(QStringLiteral("Nodes :")) &&
          sceneInfo.toPlainText().contains(QStringLiteral("World-Space Modifiers :")) &&
          sceneInfo.toPlainText().contains(QStringLiteral("Scene Geometry : Active / Base")) &&
          sceneInfo.toPlainText().contains(QStringLiteral("820,495 / 28,661")),
          "scene statistics host document remains original");
    const QString translatedSceneInfo = localizedInfoHtml(sceneInfoHtml);
    check(translatedSceneInfo.contains(QStringLiteral("场景项目：")) &&
          translatedSceneInfo.contains(QStringLiteral("节点：")) &&
          translatedSceneInfo.contains(QStringLiteral("世界空间修改器：")) &&
          translatedSceneInfo.contains(QStringLiteral("场景几何： 当前 / 基础")) &&
          translatedSceneInfo.contains(QStringLiteral("820,495 / 28,661")),
          "scene statistics display copy translates fields and preserves counts");
    QTextBrowser browserInfo;
    browserInfo.setHtml(QStringLiteral("<p><b>Scene Items :</b></p><p>Nodes : 3</p>"
        "<p><b>Scene Geometry : Active / Base</b></p>"));
    const QString browserInfoHtml = browserInfo.toHtml();
    const int browserInfoRevision = browserInfo.document()->revision();
    applyWidget(&browserInfo);
    check(browserInfo.toHtml() == browserInfoHtml &&
          browserInfo.document()->revision() == browserInfoRevision &&
          browserInfo.toPlainText().contains(QStringLiteral("Scene Items :")) &&
          browserInfo.toPlainText().contains(QStringLiteral("Nodes :")),
          "QTextBrowser host document remains original");
    auto* browserOverlay = browserInfo.findChild<QTextBrowser*>(QStringLiteral("dazstudio6_info_display"));
    check(browserOverlay && browserOverlay->toPlainText().contains(QStringLiteral("场景项目：")) &&
          browserOverlay->toPlainText().contains(QStringLiteral("节点：")) &&
          browserOverlay->document() != browserInfo.document(),
          "QTextBrowser displays translated plugin document only");
    QTextEdit editableInfo;
    editableInfo.setReadOnly(false);
    editableInfo.setHtml(QStringLiteral("<p><b>Scene Items :</b></p><p>Nodes : 3</p>"
        "<p><b>Scene Geometry : Active / Base</b></p>"));
    const QString editableHtml = editableInfo.toHtml();
    applyWidget(&editableInfo);
    check(editableInfo.toHtml() == editableHtml &&
          !editableInfo.findChild<QTextBrowser*>(QStringLiteral("dazstudio6_info_display")),
          "editable host document is never overlaid or rewritten");
    QTextEdit changingInfo;
    changingInfo.setAttribute(Qt::WA_DontShowOnScreen);
    changingInfo.resize(320, 120);
    changingInfo.setReadOnly(true);
    changingInfo.setHtml(QStringLiteral("<p><b>Scene Items :</b></p><p>Nodes : 3</p>"
        "<p><b>Scene Geometry : Active / Base</b></p>"));
    const QString changingSource = changingInfo.toHtml();
    TranslatorFilter changingFilter;
    app.installEventFilter(&changingFilter);
    changingInfo.show();
    app.processEvents();
    auto* changingOverlay = changingInfo.findChild<QTextBrowser*>(
        QStringLiteral("dazstudio6_info_display"));
    check(changingOverlay && changingOverlay->isVisible(),
          "read-only info display starts with a visible Chinese copy");
    changingInfo.setReadOnly(false);
    QElapsedTimer readOnlyTimer;
    readOnlyTimer.start();
    while (changingOverlay && !changingOverlay->isHidden() && readOnlyTimer.elapsed() < 500) {
        Sleep(20);
        app.processEvents();
    }
    check(changingOverlay && changingOverlay->isHidden() &&
          !changingInfo.isReadOnly() && changingInfo.toHtml() == changingSource,
          "host switch to editing automatically removes display overlay");
    changingInfo.setReadOnly(true);
    readOnlyTimer.restart();
    while (changingOverlay && changingOverlay->isHidden() && readOnlyTimer.elapsed() < 500) {
        Sleep(20);
        app.processEvents();
    }
    check(changingOverlay && changingOverlay->isVisible() &&
          changingInfo.isReadOnly() && changingInfo.toHtml() == changingSource,
          "host switch back to read-only restores display overlay without data edits");
    changingInfo.hide();
    readOnlyTimer.restart();
    while (g_infoStateTimer && g_infoStateTimer->isActive() && readOnlyTimer.elapsed() < 500) {
        Sleep(20);
        app.processEvents();
    }
    check(g_infoStateTimer && !g_infoStateTimer->isActive(),
          "shared info-state monitor stops when all tracked panes are hidden");
    app.removeEventFilter(&changingFilter);
    QLabel infoLabel;
    const QString infoLabelSource = QStringLiteral("<html><body><p><b>Scene Items :</b></p>"
        "<p>Nodes : 2<br>Lights : 1</p><p><b>Scene Geometry : Active / Base</b></p></body></html>");
    infoLabel.setText(infoLabelSource);
    applyWidget(&infoLabel);
    check(infoLabel.text() == infoLabelSource,
          "rich QLabel information pane retains host HTML");
    g_enabled = false;
    applyWidget(&nodeInfo);
    applyWidget(&assetInfo);
    applyWidget(&sceneInfo);
    applyWidget(&browserInfo);
    applyWidget(&infoLabel);
    check(nodeInfo.toHtml() == nodeInfoHtml &&
          nodeInfo.document()->revision() == nodeInfoRevision &&
          assetInfo.toHtml() == assetInfoHtml &&
          assetInfo.document()->revision() == assetInfoRevision &&
          sceneInfo.toHtml() == sceneInfoHtml &&
          sceneInfo.document()->revision() == sceneInfoRevision &&
          browserInfo.toHtml() == browserInfoHtml &&
          browserInfo.document()->revision() == browserInfoRevision &&
          infoLabel.text() == infoLabelSource,
          "all information panes retain host source across language change");
    g_enabled = true;
    QPointer<QTextBrowser> destroyedOverlay;
    {
        auto* temporaryInfo = new QTextEdit;
        temporaryInfo->setReadOnly(true);
        temporaryInfo->setHtml(QStringLiteral("<p><b>Scene Items :</b></p><p>Nodes : 1</p>"
            "<p><b>Scene Geometry : Active / Base</b></p>"));
        applyWidget(temporaryInfo);
        destroyedOverlay = temporaryInfo->findChild<QTextBrowser*>(QStringLiteral("dazstudio6_info_display"));
        delete temporaryInfo;
    }
    check(destroyedOverlay.isNull(), "plugin display overlay destroyed with host pane");
    installDrawTextHooks();
    installFontMeasurementHooks();
    installQuickTextHooks();
    check(g_drawPoint && g_drawPointF && g_drawRect && g_drawRectFOption &&
          g_drawRectFAlign && g_drawXY && g_drawXYWH && g_drawPointF2, "8 draw exports");
    check(g_fmHAdv && g_fmHAdvOpt && g_fmBRect && g_fmBRectOpt && g_fmBRectRect &&
          g_fmBRectXYWH && g_fmSize && g_fmTBRect && g_fmTBRectOpt && g_fmElide &&
          g_fmfHAdv && g_fmfHAdvOpt && g_fmfBRect && g_fmfBRectOpt && g_fmfBRectRect &&
          g_fmfSize && g_fmfTBRect && g_fmfTBRectOpt && g_fmfElide, "19 metric exports");
    check(g_quickTextHookInstalled, "QtQuick text layout hook installed");
    const QString en = QStringLiteral("Smart Content"), zh = QStringLiteral("智能内容");
    QFontMetrics fm(app.font());
    QFontMetricsF ff(app.font());
    check(fm.horizontalAdvance(en) == fm.horizontalAdvance(zh), "IAT integer width");
    check(ff.horizontalAdvance(en) == ff.horizontalAdvance(zh), "IAT floating width");
    check(fm.boundingRect(en) == fm.boundingRect(zh), "QRect return ABI");
    check(ff.boundingRect(en) == ff.boundingRect(zh), "QRectF return ABI");
    check(fm.size(0, en) == fm.size(0, zh), "QSize return ABI");
    check(ff.size(0, en) == ff.size(0, zh), "QSizeF return ABI");
    check(fm.elidedText(en, Qt::ElideRight, 300) == zh, "QString return ABI");
    QTextOption option;
    check(fm.horizontalAdvance(en, option) == fm.horizontalAdvance(zh, option) &&
          fm.boundingRect(en, option) == fm.boundingRect(zh, option) &&
          fm.tightBoundingRect(en, option) == fm.tightBoundingRect(zh, option), "Qt6 text-option metrics");
    auto draw = [&](const QString& text) {
        QImage image(260, 60, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setPen(Qt::black);
        painter.drawText(image.rect(), Qt::AlignCenter, text);
        painter.end();
        return image;
    };
    check(draw(en) == draw(zh), "paint pixels");
    auto* recordedBase = new RecordingStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    ChineseProxyStyle recordedStyle(recordedBase);
    auto renderControl = [&](QWidget& control) {
        recordedBase->drawnTexts.clear();
        control.setStyle(&recordedStyle);
        control.resize(320, 52);
        QImage discard(control.size(), QImage::Format_ARGB32_Premultiplied);
        discard.fill(Qt::transparent);
        control.render(&discard);
        return recordedBase->drawnTexts.contains(zh);
    };
    QPushButton styledButton(en);
    check(renderControl(styledButton) && styledButton.text() == en,
          "push button passes Chinese only to Qt style paint");
    QCheckBox styledCheck(en);
    check(renderControl(styledCheck) && styledCheck.text() == en,
          "checkbox passes Chinese only to Qt style paint");
    QGroupBox styledGroup(en);
    check(renderControl(styledGroup) && styledGroup.title() == en,
          "group title passes Chinese only to Qt style paint");
    QTabBar styledTabs;
    styledTabs.addTab(en);
    check(renderControl(styledTabs) && styledTabs.tabText(0) == en,
          "tab label passes Chinese only to Qt style paint");
    QComboBox styledCombo;
    styledCombo.addItem(en);
    check(renderControl(styledCombo) && styledCombo.currentText() == en &&
          styledCombo.itemText(0) == en,
          "combo button passes Chinese only to Qt style paint");
    QLabel plainLabel(en);
    check(renderControl(plainLabel) && plainLabel.text() == en,
          "plain label passes Chinese only to Qt style paint");
    QLabel selectableLabel(en);
    selectableLabel.setTextFormat(Qt::PlainText);
    selectableLabel.setTextInteractionFlags(Qt::TextSelectableByMouse);
    selectableLabel.setStyle(&recordedStyle);
    selectableLabel.resize(320, 52);
    TranslatorFilter selectableFilter;
    app.installEventFilter(&selectableFilter);
    auto renderSelectable = [&] {
        QImage pixels(selectableLabel.size(), QImage::Format_ARGB32_Premultiplied);
        pixels.fill(Qt::transparent);
        selectableLabel.render(&pixels);
        return pixels;
    };
    recordedBase->drawnTexts.clear();
    renderSelectable();
    check(recordedBase->drawnTexts.contains(zh) && selectableLabel.text() == en &&
          selectableLabel.selectedText().isEmpty(),
          "single-line selectable QLabel paints Chinese without changing source");
    selectableLabel.setSelection(0, 5);
    const QImage selectedChinese = renderSelectable();
    g_enabled = false;
    const QImage selectedEnglish = renderSelectable();
    g_enabled = true;
    check(selectedChinese == selectedEnglish &&
          selectableLabel.selectedText() == QStringLiteral("Smart") &&
          selectableLabel.selectionStart() == 0 && selectableLabel.text() == en,
          "selectable QLabel keeps native highlight and source selection");
    app.removeEventFilter(&selectableFilter);
    QPushButton tipOwner(QStringLiteral("Help"));
    tipOwner.setToolTip(en);
    check(tipOwner.toolTip() == en && translatePaint(nullptr, tipOwner.toolTip()) == zh,
          "tooltip paint lookup preserves host tooltip source");
    QLabel tooltipLabel(en);
    tooltipLabel.setWindowFlags(Qt::ToolTip);
    check(renderControl(tooltipLabel) && tooltipLabel.text() == en,
          "tooltip-style label paints Chinese without changing source");
    QLineEdit filterEdit;
    filterEdit.setPlaceholderText(en);
    filterEdit.setText(QStringLiteral("user-entered search"));
    applyWidget(&filterEdit);
    check(filterEdit.placeholderText() == en &&
          filterEdit.text() == QStringLiteral("user-entered search") &&
          translatePaint(nullptr, filterEdit.placeholderText()) == zh,
          "input placeholder lookup leaves entered text and source unchanged");
    QMenu styledMenu;
    QAction* hostAction = styledMenu.addAction(en);
    QStyleOptionMenuItem menuOption;
    menuOption.rect = QRect(0, 0, 320, 52);
    menuOption.text = hostAction->text();
    menuOption.palette = app.palette();
    QImage menuDiscard(320, 52, QImage::Format_ARGB32_Premultiplied);
    menuDiscard.fill(Qt::transparent);
    recordedBase->menuOptionTexts.clear();
    {
        QPainter painter(&menuDiscard);
        recordedStyle.drawControl(QStyle::CE_MenuItem, &menuOption, &painter, &styledMenu);
    }
    check(recordedBase->menuOptionTexts.contains(zh) && menuOption.text == en &&
          hostAction->text() == en,
          "menu action passes Chinese paint option without modifying QAction");
    recordedBase->drawnTexts.clear();
    {
        QPainter painter(&menuDiscard);
        recordedStyle.drawControl(QStyle::CE_MenuBarItem, &menuOption, &painter, &styledMenu);
    }
    check(recordedBase->drawnTexts.contains(zh) && hostAction->text() == en,
          "menu-bar item paints Chinese without modifying QAction");
    QStyleOptionViewItem viewOption;
    viewOption.rect = QRect(0, 0, 320, 52);
    viewOption.text = en;
    viewOption.palette = app.palette();
    recordedBase->itemViewOptionTexts.clear();
    {
        QPainter painter(&menuDiscard);
        recordedStyle.drawControl(QStyle::CE_ItemViewItem, &viewOption, &painter);
    }
    check(recordedBase->itemViewOptionTexts.contains(zh) && viewOption.text == en,
          "item-view style receives Chinese option without rewriting source");
    QString workerText;
    std::thread worker([&] { workerText = measureText(en); });
    worker.join();
    check(workerText.isEmpty(), "worker thread isolation");
    QListView view;
    auto* delegate = new HostDelegate(&view);
    view.setItemDelegate(delegate);
    applyWidget(&view);
    check(view.itemDelegate() == delegate, "custom delegate preservation");
    QStandardItemModel sourceModel(1, 1);
    sourceModel.setData(sourceModel.index(0, 0), QStringLiteral("Daz Studio Formats"));
    sourceModel.setData(sourceModel.index(0, 0), QStringLiteral("asset-id"), Qt::UserRole);
    QListView paintedView;
    paintedView.setModel(&sourceModel);
    auto* observing = new ObservingDelegate(&paintedView);
    paintedView.setItemDelegate(new HostViewPaintDelegate(&paintedView, observing));
    QImage delegateImage(400, 40, QImage::Format_ARGB32_Premultiplied);
    delegateImage.fill(Qt::transparent);
    {
        QPainter painter(&delegateImage);
        QStyleOptionViewItem paintOption;
        paintOption.rect = delegateImage.rect();
        paintOption.widget = &paintedView;
        paintedView.itemDelegate()->paint(&painter, paintOption, sourceModel.index(0, 0));
    }
    check(observing->displayed == QStringLiteral("Daz Studio 格式") &&
          observing->userData.toString() == QStringLiteral("asset-id") &&
          sourceModel.index(0, 0).data().toString() == QStringLiteral("Daz Studio Formats"),
          "host paint proxy preserves model and non-display roles");
    g_enabled = false;
    {
        QPainter painter(&delegateImage);
        QStyleOptionViewItem paintOption;
        paintOption.rect = delegateImage.rect();
        paintOption.widget = &paintedView;
        paintedView.itemDelegate()->paint(&painter, paintOption, sourceModel.index(0, 0));
    }
    check(observing->displayed == QStringLiteral("Daz Studio Formats"),
          "host paint proxy restores English");
    g_enabled = true;
    sourceModel.setData(sourceModel.index(0, 0), QStringLiteral("Parameters"));
    {
        QPainter painter(&delegateImage);
        QStyleOptionViewItem paintOption;
        paintOption.rect = delegateImage.rect();
        paintOption.widget = &paintedView;
        paintedView.itemDelegate()->paint(&painter, paintOption, sourceModel.index(0, 0));
    }
    check(observing->displayed == translated(QStringLiteral("Parameters")) &&
          observing->userData.toString() == QStringLiteral("asset-id") &&
          sourceModel.index(0, 0).data().toString() == QStringLiteral("Parameters"),
          "host paint proxy follows model updates without writing source data");
    HostViewDisplayProxyModel guardedViewProxy;
    guardedViewProxy.setSourceModel(&sourceModel);
    const QModelIndex viewProxyIndex = guardedViewProxy.index(0, 0);
    const bool viewSetData = guardedViewProxy.setData(viewProxyIndex,
        QStringLiteral("Accidental translation write"), Qt::DisplayRole);
    const bool viewSetItems = guardedViewProxy.setItemData(viewProxyIndex,
        {{Qt::DisplayRole, QStringLiteral("Accidental batch write")}});
    check(!viewSetData && !viewSetItems &&
          sourceModel.index(0, 0).data(Qt::DisplayRole).toString() == QStringLiteral("Parameters") &&
          sourceModel.index(0, 0).data(Qt::UserRole).toString() == QStringLiteral("asset-id"),
          "item-view display proxy rejects all writes to host model");
    QStandardItemModel treeModel;
    auto* parentNode = new QStandardItem(en);
    parentNode->setData(QStringLiteral("parent-node-id"), Qt::UserRole);
    auto* childNode = new QStandardItem(QStringLiteral("Parameters"));
    childNode->setData(QStringLiteral("child-node-id"), Qt::UserRole);
    parentNode->appendRow(childNode);
    treeModel.appendRow(parentNode);
    QTreeView treeView;
    treeView.setModel(&treeModel);
    auto* treeObserver = new ObservingDelegate(&treeView);
    treeView.setItemDelegate(new HostViewPaintDelegate(&treeView, treeObserver));
    const QModelIndex treeParentIndex = treeModel.index(0, 0);
    const QModelIndex treeChildIndex = treeModel.index(0, 0, treeParentIndex);
    auto paintTreeIndex = [&](const QModelIndex& index) {
        QPainter painter(&delegateImage);
        QStyleOptionViewItem option;
        option.rect = delegateImage.rect();
        option.widget = &treeView;
        treeView.itemDelegate()->paint(&painter, option, index);
    };
    paintTreeIndex(treeParentIndex);
    check(treeObserver->displayed == zh &&
          treeObserver->userData == QStringLiteral("parent-node-id") &&
          treeParentIndex.data(Qt::DisplayRole).toString() == en,
          "tree parent paints Chinese while source model stays English");
    paintTreeIndex(treeChildIndex);
    check(treeObserver->displayed == translated(QStringLiteral("Parameters")) &&
          treeObserver->userData == QStringLiteral("child-node-id") &&
          treeChildIndex.data(Qt::DisplayRole).toString() == QStringLiteral("Parameters"),
          "nested tree item paints Chinese without altering model roles");
    QComboBox combo;
    combo.addItems({en, QStringLiteral("Parameters")});
    combo.setItemData(0, QStringLiteral("combo-asset-id"), Qt::UserRole);
    applyWidget(&combo);
    check(combo.itemText(0) == en && combo.currentText() == en &&
          combo.itemData(0, Qt::UserRole) == QStringLiteral("combo-asset-id"),
          "combo source model and selected value preserved");
    auto* comboObserver = new ObservingDelegate(combo.view());
    combo.view()->setItemDelegate(new ComboPaintDelegate(combo.view(), &combo, comboObserver));
    QImage comboImage(260, 40, QImage::Format_ARGB32_Premultiplied);
    comboImage.fill(Qt::transparent);
    auto paintCombo = [&] {
        QPainter painter(&comboImage);
        QStyleOptionViewItem option;
        option.rect = comboImage.rect();
        option.widget = combo.view();
        combo.view()->itemDelegate()->paint(&painter, option, combo.model()->index(0, 0));
    };
    paintCombo();
    check(comboObserver->displayed == zh &&
          comboObserver->userData == QStringLiteral("combo-asset-id") &&
          combo.currentText() == en && combo.itemText(0) == en,
          "combo paint proxy shows Chinese without changing host model or selection");
    g_enabled = false;
    paintCombo();
    check(comboObserver->displayed == en && combo.currentText() == en &&
          combo.itemData(0, Qt::UserRole) == QStringLiteral("combo-asset-id"),
          "combo paint proxy shows English without changing business roles");
    g_enabled = true;
    combo.setItemText(0, QStringLiteral("Parameters"));
    paintCombo();
    check(comboObserver->displayed == translated(QStringLiteral("Parameters")) &&
          combo.currentText() == QStringLiteral("Parameters") &&
          combo.itemText(0) == QStringLiteral("Parameters"),
          "combo paint follows host text update without data writeback");
    ComboPaintProxyModel guardedComboProxy(&combo, &combo);
    guardedComboProxy.setSourceModel(combo.model());
    const QModelIndex comboProxyIndex = guardedComboProxy.index(0, 0);
    const bool comboSetData = guardedComboProxy.setData(comboProxyIndex,
        QStringLiteral("Accidental translation write"), Qt::DisplayRole);
    const bool comboSetItems = guardedComboProxy.setItemData(comboProxyIndex,
        {{Qt::DisplayRole, QStringLiteral("Accidental batch write")}});
    check(!comboSetData && !comboSetItems &&
          combo.itemText(0) == QStringLiteral("Parameters") &&
          combo.itemData(0, Qt::UserRole) == QStringLiteral("combo-asset-id"),
          "combo display proxy rejects all writes to host model");
    {
        QMainWindow ordinary;
        ordinary.menuBar()->addMenu(QStringLiteral("&File"));
        ordinary.menuBar()->addMenu(QStringLiteral("&Help"));
        installAuthorLink();
        check(g_authorLinkBar == ordinary.menuBar() && g_langAction && g_authorAction, "standard menu actions");
    }
    QMainWindow window;
    QWidget menuHost(&window);
    menuHost.setObjectName(QStringLiteral("MainWindowMenuWgt"));
    QMenuBar bar(&menuHost);
    bar.setObjectName(QStringLiteral("ActionMgr"));
    bar.addMenu(QStringLiteral("&File"));
    const auto* help = bar.addMenu(QStringLiteral("&Help"))->menuAction();
    installAuthorLink();
    check(g_authorLinkBar == &bar && g_langAction && g_authorAction, "nested DAZ main menu detected");
    installAuthorLink();
    check(bar.actions().size() == 4 && bar.actions()[1] == help &&
          bar.actions()[2] == g_langAction && bar.actions()[3] == g_authorAction, "actions follow Help once");
    auto* oldLanguageAction = g_langAction.data();
    bar.removeAction(g_langAction);
    bar.removeAction(g_authorAction);
    installAuthorLink();
    check(bar.actions().size() == 4 && g_langAction == oldLanguageAction &&
          bar.actions()[2] == g_langAction && bar.actions()[3] == g_authorAction,
          "menu rebuild restores surviving actions");
    delete g_langAction.data();
    installAuthorLink();
    int mouseFilters = 0;
    for (QObject* child : bar.children())
        if (dynamic_cast<LangMouseFilter*>(child)) ++mouseFilters;
    check(bar.actions().size() == 4 && bar.actions()[2] == g_langAction && mouseFilters == 1,
          "deleted action recreated without duplicate filter");
    for (int width : {900, 1800}) {
        bar.resize(width, 28);
        const QRect hr = bar.actionGeometry(const_cast<QAction*>(help));
        const QRect lr = bar.actionGeometry(g_langAction);
        const QRect ar = bar.actionGeometry(g_authorAction);
        check(lr.left() >= hr.right() && lr.left() - hr.right() < 20 &&
              ar.left() >= lr.right() && ar.right() < width / 2,
              "links stay after Help on resize");
    }
    g_langAction->trigger(); check(!g_enabled, "menu action toggles once"); g_langAction->trigger();
    const QPoint languagePoint = bar.actionGeometry(g_langAction).center();
    QMouseEvent languagePress(QEvent::MouseButtonPress, QPointF(languagePoint),
        QPointF(languagePoint), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent languageRelease(QEvent::MouseButtonRelease, QPointF(languagePoint),
        QPointF(languagePoint), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&bar, &languagePress);
    QApplication::sendEvent(&bar, &languageRelease);
    app.processEvents();
    check(!g_enabled, "DAZ menu mouse click toggles once");
    QApplication::sendEvent(&bar, &languagePress);
    QApplication::sendEvent(&bar, &languageRelease);
    app.processEvents();
    check(g_enabled, "DAZ menu second mouse click restores Chinese");
    ChineseProxyStyle nativeStyle(QStringLiteral("Fusion"));
    auto paintMenu = [&](const QString& label, bool selected) {
        QImage image(200, 28, QImage::Format_ARGB32_Premultiplied);
        image.fill(QColor(30, 30, 30));
        QPainter painter(&image);
        QStyleOptionMenuItem option;
        option.rect = image.rect();
        option.state = QStyle::State_Enabled | (selected ? QStyle::State_Selected : QStyle::State_None);
        option.text = label;
        option.palette = app.palette();
        nativeStyle.drawControl(QStyle::CE_MenuBarItem, &option, &painter);
        return image;
    };
    for (bool selected : {false, true}) {
        const auto original = paintMenu(QStringLiteral("Help"), selected);
        const auto language = paintMenu(QStringLiteral("中/英"), selected);
        const auto author = paintMenu(QStringLiteral("Bilibili 神说要凑数汉化"), selected);
        bool sameEdges = true;
        for (int y = 0; y < 28; ++y)
            for (int x : {0, 1, 198, 199})
                sameEdges &= original.pixel(x, y) == language.pixel(x, y) &&
                             original.pixel(x, y) == author.pixel(x, y);
        check(sameEdges, selected ? "native hover background preserved" : "native idle background preserved");
    }
    TranslatorFilter filter;
    QKeyEvent key(QEvent::ShortcutOverride, Qt::Key_F12, Qt::NoModifier);
    check(filter.eventFilter(&window, &key) && key.isAccepted(), "shortcut priority");
    bool allFunctionKeys = true;
    for (int code = Qt::Key_F1; code <= Qt::Key_F24; ++code) {
        g_toggleKey = code;
        QKeyEvent reserved(QEvent::ShortcutOverride, code, Qt::NoModifier);
        allFunctionKeys &= filter.eventFilter(&window, &reserved) && reserved.isAccepted();
    }
    g_toggleKey = ChineseHotkeyConfig::defaultKey;
    check(allFunctionKeys, "all F1-F24 shortcut priorities");
    QTemporaryDir settings;
    const QString settingsPath = settings.filePath(QStringLiteral("hotkeys.json"));
    check(settings.isValid() && ChineseHotkeyConfig::save(settingsPath, Qt::Key_F7) &&
          ChineseHotkeyConfig::load(settingsPath) == Qt::Key_F7, "shortcut atomic save and reload");
    {
        QFile broken(settingsPath);
        if (broken.open(QIODevice::WriteOnly)) broken.write("{broken}");
    }
    check(ChineseHotkeyConfig::load(settingsPath) == ChineseHotkeyConfig::defaultKey,
          "invalid shortcut config falls back safely");
    QQuickWidget quick;
    auto* root = new QQuickItem;
    root->setSize(QSizeF(400, 200));
    quick.setContent(QUrl(), nullptr, root);
    QQuickItem display;
    display.setParentItem(root);
    display.setProperty("text", en);
    toggleTranslation();
    check(!g_enabled && display.property("text").toString() == en,
          "Quick item source text unchanged in English mode");
    toggleTranslation();
    check(g_enabled && display.property("text").toString() == en,
          "Quick item source text unchanged in Chinese mode");
    display.setProperty("text", QStringLiteral("Parameters"));
    toggleTranslation();
    toggleTranslation();
    check(display.property("text").toString() == QStringLiteral("Parameters") &&
          !display.property("dazstudio6_text_source").isValid(),
          "Quick host text update remains source-owned across toggles");
    // Exercise an actual QQuickText with a live QML binding under the SDK Qt.
    // DAZ's deployed Qt runtime does not ship matching QtQuick QML import
    // plugins, so its pass keeps the C++ item invariant above.
    if (QString::fromLatin1(qVersion()) == QStringLiteral("6.8.3")) {
        QQmlEngine qmlEngine;
        const QString qmlImports = QDir(g_plugInDir).absoluteFilePath(
            QStringLiteral("../../../_ThirdParty/Qt/6.8.3/msvc2022_64/qml"));
        check(QDir(qmlImports).exists(), "SDK QtQuick QML import directory available");
        qmlEngine.addImportPath(qmlImports);
        QQmlComponent component(&qmlEngine);
        component.setData(R"QML(import QtQuick 2.15
Rectangle {
    id: root
    width: 420
    height: 120
    color: "#27272d"
    property string sourceText: "Smart Content"
    Text {
        objectName: "localizedQmlLabel"
        text: root.sourceText
        color: "#ffffff"
        font.pixelSize: 30
        font.family: "Microsoft YaHei"
        x: 10
        y: 10
    }
    TextInput {
        objectName: "untouchedQmlInput"
        text: "Smart Content"
        color: "#ffffff"
        font.pixelSize: 30
        font.family: "Microsoft YaHei"
        focus: false
        cursorVisible: false
        x: 10
        y: 65
    }
})QML", QUrl());
        std::unique_ptr<QObject> rootObject(component.create());
        if (!rootObject) {
            for (const QQmlError& error : component.errors())
                std::cout << "QML " << error.toString().toStdString() << '\n';
        }
        check(rootObject != nullptr, "SDK QtQuick Text component loads");
        if (rootObject) {
            QQuickWidget qmlWidget(&qmlEngine, nullptr);
            qmlWidget.setResizeMode(QQuickWidget::SizeRootObjectToView);
            qmlWidget.resize(420, 120);
            QQuickItem* qmlRoot = qobject_cast<QQuickItem*>(rootObject.release());
            check(qmlRoot != nullptr, "SDK QtQuick component exposes a visual root");
            if (qmlRoot) {
                qmlWidget.setContent(QUrl(), &component, qmlRoot);
                qmlWidget.show();
                app.processEvents();
                auto* qmlLabel = qmlRoot->findChild<QQuickItem*>(
                    QStringLiteral("localizedQmlLabel"));
                auto* qmlInput = qmlRoot->findChild<QQuickItem*>(
                    QStringLiteral("untouchedQmlInput"));
                check(qmlLabel && qmlLabel->inherits("QQuickText") &&
                      qmlLabel->property("text").toString() == en,
                      "real QQuickText begins with host English source");
                check(qmlInput && qmlInput->inherits("QQuickTextInput") &&
                      qmlInput->property("text").toString() == en,
                      "real QQuickTextInput begins with untouched source");
                if (qmlLabel && qmlInput) {
                    const auto capture = [&] {
                        QImage frame;
                        for (int i = 0; i < 4; ++i) {
                            qmlWidget.update();
                            app.processEvents();
                            frame = qmlWidget.grabFramebuffer();
                        }
                        return frame;
                    };
                    const QImage initialChinese = capture();
                    toggleTranslation();
                    const QImage english = capture();
                    check(!english.isNull() && !initialChinese.isNull() &&
                          qmlLabel->property("text").toString() == en &&
                          qmlInput->property("text").toString() == en,
                          "QtQuick scene keeps Text and TextInput source English");
                    qmlRoot->setProperty("sourceText", zh);
                    const QImage explicitChinese = capture();
                    qmlRoot->setProperty("sourceText", en);
                    const QImage englishAfterBinding = capture();
                    check(english == englishAfterBinding &&
                          qmlLabel->property("text").toString() == en,
                          "QtQuick Text binding remains live in English mode");
                    toggleTranslation();
                    const QImage translatedChinese = capture();
                    check(english != explicitChinese &&
                          translatedChinese == explicitChinese &&
                          initialChinese == explicitChinese &&
                          qmlLabel->property("text").toString() == en &&
                          qmlInput->property("text").toString() == en,
                          "QQuickText paints Chinese while TextInput and QML source stay English");
                    toggleTranslation();
                    const QImage restoredEnglish = capture();
                    check(restoredEnglish == english &&
                          qmlLabel->property("text").toString() == en &&
                          qmlInput->property("text").toString() == en,
                          "QtQuick Text restores English pixels without touching QML binding");
                    toggleTranslation();
                    qmlRoot->setProperty("sourceText", QStringLiteral("Parameters"));
                    const QImage updatedFrame = capture();
                    check(qmlLabel->property("text").toString() == QStringLiteral("Parameters") &&
                          qmlInput->property("text").toString() == en &&
                          updatedFrame != translatedChinese,
                          "QQuickText source binding updates after translated paint");
                }
            }
        }
    }
    check(app.findChildren<QTranslator*>().isEmpty(),
          "display-only toggle installs no application translator");
    check(preferences.windowTitle() == QStringLiteral("User supplied title") &&
          directoryLabel.text() == directoryHelp && rich.text() == QStringLiteral("<b>New user value</b>") &&
          tipLabel.text() == tipSource && linkedTip.text() == linkedTipSource &&
          homeButton.icon().cacheKey() == replacementHomeIcon.cacheKey() &&
          info.toHtml() == replacementInfoHtml && info.document() == replacementInfo &&
          info.textCursor().position() == replacementSelection.position() &&
          info.textCursor().anchor() == replacementSelection.anchor() &&
          nodeInfo.toHtml() == nodeInfoHtml && assetInfo.toHtml() == assetInfoHtml &&
          sceneInfo.toHtml() == sceneInfoHtml && browserInfo.toHtml() == browserInfoHtml &&
          combo.currentText() == QStringLiteral("Parameters"),
          "language toggles leave all tested host properties and documents unchanged");
    app.installEventFilter(&filter);
    FontChangeWidget visibleWidget, hiddenWidget;
    visibleWidget.show();
    app.processEvents();
    const int visibleBefore = visibleWidget.fontChanges;
    const int hiddenBefore = hiddenWidget.fontChanges;
    toggleTranslation();
    check(visibleWidget.fontChanges > visibleBefore &&
          hiddenWidget.fontChanges == hiddenBefore &&
          g_hiddenLayoutRefresh.contains(&hiddenWidget),
          "language toggle remeasures visible widgets only");
    hiddenWidget.show();
    app.processEvents();
    check(hiddenWidget.fontChanges > hiddenBefore &&
          !g_hiddenLayoutRefresh.contains(&hiddenWidget),
          "hidden widget remeasured after Show");
    const int shownChanges = hiddenWidget.fontChanges;
    hiddenWidget.hide();
    hiddenWidget.show();
    app.processEvents();
    check(hiddenWidget.fontChanges == shownChanges,
          "repeated Show does not remeasure without language change");
    app.removeEventFilter(&filter);
    toggleTranslation();
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 20; ++i) toggleTranslation();
    const auto elapsed = timer.elapsed();
    check(g_enabled && translated(en) == zh, "bidirectional toggle");
    std::cout << "Qt=" << qVersion() << " toggle_20_ms=" << elapsed << '\n';
    timer.restart();
    for (int i = 0; i < 200000; ++i) translated(en);
    std::cout << "cached_lookup_200000_ms=" << timer.elapsed() << '\n';
    timer.restart();
    for (int i = 0; i < 20; ++i) patchLoadedModuleImports(true, true);
    std::cout << "module_refresh_20_ms=" << timer.elapsed() << '\n';
    g_guiThreadId.store(0);
    return failures ? 1 : 0;
}
