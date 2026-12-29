# DAZ Studio 6 中文补丁 v1.0.2

[下载正式版 v1.0.2](https://github.com/iillya/DazStudio6Chinese/releases/tag/v1.0.2)

安装前请保存工程。软件运行时，只要补丁文件可安全写入就能继续安装，重启软件后生效。仅在文件确实被占用且确认对应进程时，安装器才会询问是否强制关闭。工程关联失败时可用中文快捷方式启动。

通过独立启动器为 DAZ Studio 6 提供中文界面，可在软件内切换中英文。补丁安装在软件目录下的 `ChineseLauncher` 文件夹，不替换 DAZ 主程序或原版 Qt 库。

## 安装与启动

1. 保存工程并关闭 DAZ Studio。
2. 运行 [DazStudio6ChineseInstaller.exe](dist/DazStudio6ChineseInstaller.exe)，允许 Windows 管理员权限提示。
3. 选择包含 `DAZStudio.exe` 的目录。本机路径为 `C:\Program Files\DAZ 3D\DAZStudio6`。
4. 根据需要选择桌面、开始菜单快捷方式和 `.duf` 文件关联。
5. 使用 **DazStudio6 中文版** 快捷方式启动。

直接运行原版 `DAZStudio.exe` 不加载此补丁。软件更新后若中文启动器报告 Qt 不兼容，会保留或启动原版会话，并给出提示。

## 日常使用

| 操作 | 方法 |
| --- | --- |
| 切换中英文 | 点击菜单区域的 **中/英**，或按 **F12** |
| 更换切换快捷键 | 右键点击 **中/英**，录入新按键并保存 |
| 采集未翻译文本 | 按 **Shift + ~**，结果保存到桌面的 `DazStudio6_untranslated_zh.json` |
| 查看作者主页 | 点击菜单区域的 **Bilibili 神说要凑数汉化** |

Shift + ~ 使用键盘左上方与反引号共用的按键。采集只读取当时已创建的界面文本；遇到遗漏时，先打开相关面板再采集。它不会上传文件。

设置的切换键会优先于 DAZ 的同名快捷键生效，建议选用不常用的功能键。快捷键配置保存在 `%LOCALAPPDATA%\DazStudio6Chinese\hotkeys.json`。“中/英”和署名链接位于“帮助”菜单之后，位置和悬停背景跟随主软件菜单。

## 词典与覆盖范围

当前包含 **14,099 条 DAZ 界面与资源词条**和 **2,099 条 Qt 中文词条**，合并去重后为 **16,031 条**，涉及菜单、面板、下拉框、提示、文件对话框和富文本说明。覆盖范围包括插件子目录、已安装资源库和 CMS 元数据，并支持受限的动态参数句式翻译；已提取的资源文件中 471 个界面字符串、已安装的 98 个提示页文件中的 58 段不同正文均有对应译文，153 条富文本通过标签与链接保留检查。已审核的富文本提示写入词条源，重建时不依赖当前打开的是哪个面板。这一统计不代表尚未出现的动态界面或第三方插件已经全部覆盖。

已在本机 DAZ Studio 6 主界面确认显示中文。软件内可按 F12 对照原文。第三方插件、用户资源名称、尚未加载的面板和在线网页仍可能有遗漏；产品名、渲染器名以及必要的技术标识会保留原文。

### 纯显示层边界

补丁在绘制文字、计算显示尺寸、列表委托绘制和补丁自有的富文本显示副本中使用译文。顶层窗口标题是仅用于界面的例外：补丁保存原题，中文模式更新标题，切回英文时还原。Qt Quick 普通 `Text` 的译文只进入排版缓存，中英切换时重新排版；`Text.text`、QML 绑定、输入框、列表源模型、图标、工程文件与资源文件仍保持原样。

Qt Quick 的带格式文字（`StyledText`、`RichText`）、内嵌网页和图片内烘焙的字样，若没有可靠的显示入口，会保持原文。信息页的中文是补丁自有显示副本；其宿主文档仍是原文。工程、模型、资源及可能被业务逻辑读取的文本不能为了覆盖率而写入译文。

可在 `ChineseLauncher\translations` 内添加以 `_zh.json` 结尾的 UTF-8 词典，重启后生效。例如 `zz_custom_zh.json`：

```json
{
  "schema": "sp-translation-v1",
  "language": "zh-CN",
  "translations": {
    "Your English Text": "对应中文"
  }
}
```

词典按文件名排序加载，后面的同名词条覆盖前面。保留原文中的 `%1`、`%n` 等占位符；建议新增自己的文件，避免更新安装包时覆盖修改。

### en-US.pak 是什么

`translations\qtwebengine_locales\en-US.pak` 是内嵌 Chromium 浏览器的英文语言资源包，可以作为词条来源，但不是 DAZ 整个软件的词典。提取结果保存在 [source/review](source/review)：

- `webengine_en_US_resources.json`：12,592 个资源 ID，对应 10,772 段不同文本。
- `webengine_reused_zh.json`：按完整英文匹配、从本机同版本中英浏览器资源中复用的 4,836 条中文。
- `webengine_pending_zh.json`：尚未匹配的 5,878 段英文候选文本，包含浏览器说明及 HTML 内容。

这些文件用于后续审核，未替换原始 `.pak`，也未直接装入运行词典。Qt 绘制层翻译不会自动覆盖网页正文。

## 文件关联、更新与卸载

安装时可让当前用户的 `.duf` 场景、预设等文件通过中文启动器打开。若 Windows 已设置了受保护的默认应用选择，请在“打开方式”中选择 `ChineseLauncher\DazStudio6ChineseLauncher.exe` 并设为默认。

更新前建议关闭 DAZ，再运行新安装包覆盖同一目录。通过 Windows 已安装应用卸载 **DazStudio6 中文补丁**；卸载会恢复仍由补丁管理的旧关联，并保留安装后由用户另行选择的默认应用和自行添加的词典。

## 环境与常见问题

- 面向 Windows 10/11 x64 的 DAZ Studio 6。当前运行时接受版本一致、所需导出齐全的 **Qt 6.8.3–6.10.x**；未知的 Qt 6.11 及以后版本会退回原版启动，待适配后再开放。
- 已查到的 DAZ 6 公共构建使用 Qt **6.9.0、6.9.1、6.9.2、6.10.0、6.10.1、6.10.3**。这些版本都在启动器和 Hook 的允许范围内，但只有本机 DAZ 的 **6.10.3** 完成真实 DAZ 冷启动验证；**6.8.3** 是独立测试运行时。其余版本依据 Qt 6 同一工具链的向后 ABI 兼容规则及运行时导出检查提供条件支持，不能视作逐版实机验证。参考 [DAZ 6 更新记录](https://docs.daz3d.com/public/software/dazstudio/6/change_log)、[首个公共构建的 Qt 日志](https://www.daz3d.com/forums/discussion/728111/daz-studio-2025-alpha-version-6-25-2025-11206) 和 [Qt 二进制兼容规则](https://doc.qt.io/qt-6.10/qt-releases.html#binary-compatibility)。
- 本机验证版本：DAZ Studio **6.25.2026.14722 General Release**。DAZ Studio 4 / Qt 5 不属于这个补丁的支持范围。
- 启动出现 PostgreSQL CMS / Resource Error：这是 DAZ 内容数据库连接提示，与界面汉化分开处理；补丁不会安装或修复内容数据库。
- 完全没有中文：先确认从中文版快捷方式启动，再检查快捷键是否切到了英文，最后检查 `ChineseLauncher\translations` 下是否存在词典。
- 新安装的资源仍显示英文：运行下方的资产扫描命令，批量提取素材名称与参数标签，再重新构建词典。品牌名、人物名、资源代码和资产内部修正器 ID 保留原文；缩略图本身烘焙的英文不属于可绘制文本。

运行时按界面事件处理翻译，使用有上限的缓存，不做定时全界面扫描。尚未完成真实工程下的 CPU、内存及切换延迟对照测量，不将小型测试程序耗时当作日常使用性能。

## 开发与验证

构建依赖 MSVC 2022 x64、Windows SDK、Qt 6.8.3 MSVC 2022 x64、Python 3 和 Inno Setup 7.1.0。本机依赖位置在 `source\build.bat`、`source\build_inno.bat` 与 `source\inno\package.py` 内配置。构建脚本会查找系统 Python、`py` 启动器及本机捆绑运行时；也可通过 `DAZ_PYTHON` 指定 Python 可执行文件。

```bat
python source\tools\build_installed_asset_terms.py
python source\tools\audit_cms_titles.py --generate
python source\tools\build_dictionary.py
python source\tools\audit_cms_titles.py
build.bat
source\tests\run_runtime.bat
source\tests\run_compatibility.bat
python source\tests\test_installed_assets.py
python source\tests\test_pak.py
python source\tests\test_dictionary.py
python source\tests\test_inventory.py
python source\tests\test_support_target.py build\inno\support.dll
```

运行文件关联集成测试前，先用 `python source\inno\package.py --test-mode` 构建隔离安装包，再运行 `python source\tests\test_file_association.py`。该测试使用私有测试注册表和构建目录中的假安装目标，不修改真实 `.duf` 关联。

构建结果位于 `dist`，测试与中间产物位于 `build`。`source\build.bat --probe` 只将诊断构建写入 `build\diagnostic`，不会覆盖正式载荷 `build\out`；正式安装包不包含诊断探针。详细验证范围见 [验证记录](source/review/VALIDATION.md)。

这是第三方中文补丁。DAZ、Qt、Chromium 及相关商标归各自权利人所有；界面图标来源于本机 DAZ 安装，Qt 中文条目来源于其官方语言资源。项目源码许可见 [LICENSE](LICENSE)。
