# 从源码构建浮笺

在 Windows x64 上准备 PowerShell 7、.NET 10 SDK、Visual Studio 的 MSVC x64 C++ 构建工具，以及带有 C++/WinRT 头文件和 x64 版 `fxc.exe` 的 Windows SDK。首次还原 WebView2 SDK 包需要访问 NuGet，打开设置窗口需要 Microsoft Edge WebView2 Runtime。

## 源码入口

以下路径均位于 [src/FloatNotify](../src/FloatNotify/)。

| 要调整的功能 | 从哪里开始 |
| --- | --- |
| 桌面卡片、问答和多卡排列 | [Card.xaml](../src/FloatNotify/Card.xaml) 定义原生卡片，[DirectChoices.cs](../src/FloatNotify/DirectChoices.cs) 处理选择和提交，[Resident.Deck.cs](../src/FloatNotify/Resident.Deck.cs) 管理同时到达的提醒。 |
| 三种材质与设置预览 | [LiquidLens.cpp](../src/FloatNotify/LiquidLens.cpp) 绘制液态玻璃和清透玻璃的局部像素折射，[GlassSurface.cs](../src/FloatNotify/GlassSurface.cs) 管理磨砂玻璃背景与材质偏好。[SettingsUI/preview.html](../src/FloatNotify/SettingsUI/preview.html) 是设置页内的预览，桌面试弹走原生卡片。 |
| 连接与诊断 | [ConnectionVerification.cs](../src/FloatNotify/ConnectionVerification.cs) 记录各类真实事件的验证，[Resident.Settings.cs](../src/FloatNotify/Resident.Settings.cs) 向设置页提供客户端状态、历史和诊断信息。 |
| 应用内更新 | [ReleaseUpdates.cs](../src/FloatNotify/ReleaseUpdates.cs) 检查 GitHub 正式版，[UpdateInstaller.cs](../src/FloatNotify/UpdateInstaller.cs) 下载并校验附件，[InstallUpdate.ps1](../src/FloatNotify/InstallUpdate.ps1) 在原目录运行安装器并重新打开浮笺。 |

## 构建与自检

从仓库根目录运行以下命令。项目会编译桌面程序、原生玻璃渲染 DLL 和两份嵌入应用的像素着色器，并复制 WebView2 设置页。

```powershell
$publishDir = Join-Path $PWD ('工作资料/临时构建/源码自检/' + [guid]::NewGuid().ToString('N'))
Set-Location ./src/FloatNotify
dotnet publish ./FloatNotify.csproj -c Release -r win-x64 --no-self-contained -o $publishDir
dotnet (Join-Path $publishDir 'FloatNotify.dll') --self-test
```

自检成功时，最后一行显示 `PASS`。

## 生成并复核 x64 安装包

继续在 `src/FloatNotify/` 中执行。打包需要 NSIS 3 Unicode 编译器，解包复核需要 Python 3.9 或以上版本和支持 NSIS 的 7-Zip。示例优先使用项目工作资料中的便携 NSIS，其次从 PATH 查找。示例从 PATH 查找 `7z.exe`，使用便携 7-Zip 时可将 `$sevenZip` 设为其可执行文件的完整路径。

将 `$taskName` 换成本轮的任务名。产物放在仓库根目录的 `工作资料/临时构建/<任务名>/` 下，每次运行都会使用新的子目录。

```powershell
$repoRoot = (Resolve-Path -LiteralPath '../..').Path
$compiler = Join-Path $repoRoot '工作资料/开发工具/NSIS/3.13/compiler/makensis.exe'
if (-not (Test-Path -LiteralPath $compiler -PathType Leaf)) {
    $compiler = (Get-Command makensis.exe -ErrorAction Stop).Source
}
$sevenZip = (Get-Command 7z.exe -ErrorAction Stop).Source

$taskName = '安装包复核'
$taskDir = Join-Path $repoRoot '工作资料/临时构建' $taskName
$run = Join-Path $taskDir ([guid]::NewGuid().ToString('N'))
$build = Join-Path $run 'stage'
$output = Join-Path $run 'out'
./packaging/Build.ps1 -Compiler $compiler -BuildDirectory $build -OutputDirectory $output
$setup = (Get-ChildItem -LiteralPath $output -File -Filter '*-Setup.exe').FullName
python ./packaging/verify_package.py $setup $build $sevenZip
Get-FileHash -LiteralPath $setup -Algorithm SHA256
```

`Build.ps1` 需要全新的暂存目录。它会重新编译程序、运行自检，按 `packaging/files.txt` 装入应用、项目许可证和第三方声明。仓库根目录的 `LICENSE`、`THIRD-PARTY-NOTICES.md` 与 `Notices/` 也会随直接发布的程序输出。打包时会将 WebView2 的两份声明与实际还原的 NuGet 包逐字节比对。`verify_package.py` 解包核对文件清单、逐文件哈希、架构和本机构建路径。本轮验收记录放入 `工作资料/验收/<任务名>/`，验收通过的安装包和对应的 SHA-256 校验文件按版本归入 `工作资料/发布/<版本>/`。同一版本有多轮验收时，各轮安装包分开存放，并保留正式发布所用的安装包和校验文件。

## 事件来源与桌面复核

浮笺通过 Codex 的 `PermissionRequest` 和 `Stop` Hook 处理人工审批和完成提醒，并增量读取本地桌面日志与会话记录，识别提问和处理回执。桌面表单通过 Windows 辅助功能读取。应用设置、提醒历史和诊断文件位于当前用户的 `%LOCALAPPDATA%\FloatNotify`。

接入验证保存在同目录的 `connection.json`。审批记录来自官方审批请求，问答记录来自桌面日志或会话事件，完成验证需要同时收到 Stop 和真实完成事件。修改某类事件的识别或处理约定时，同步更新 `ConnectionVerification.cs` 中对应的处理版本。设置和界面调整沿用原处理版本。

启动应用后，可通过 `python ./verify_windows.py <FloatNotify.exe 的完整路径>` 复核三类卡片的位置和前台焦点。该脚本需要 Python 和 Tk，会短暂显示测试卡片，并最小化、恢复 Codex。要验证对话级的完成提示，运行 `./Verify-ChatCompletion.ps1 -Exe <程序路径> -Chat <测试对话编号>`。

## 更新公开文档

[项目首页](../README.md) 介绍当前正式版。[版本目录](releases/README.md) 按版本收录当时的改动和升级方法。发布新版时，核对首页的下载、校验文件和版本说明链接，并把本版加入目录。

界面有变化时，从该版构建产物重新截取受影响的页面。项目图片存放在 [docs/images](images/)，使用虚构的对话、工作区和路径。材质对照固定使用同一种卡片、同一背景和同一位置，并标明来自设置预览还是桌面卡片。
