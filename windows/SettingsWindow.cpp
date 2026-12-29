#include "pch.h"
#include "SettingsWindow.h"

#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <limits>
#include <microsoft.ui.xaml.window.h>

#include "Config.h"
#include "Log.h"
#include "Startup.h"
#include "UpdateCore.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Windowing;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Controls::Primitives;
using namespace winrt::Microsoft::UI::Xaml::Input;
using namespace winrt::Microsoft::UI::Xaml::Media;

namespace
{
    constexpr uint32_t kModChoices[] = {
        0,
        GPro::kModControl | GPro::kModAlt,
        GPro::kModControl | GPro::kModShift,
        GPro::kModAlt | GPro::kModShift,
        GPro::kModWin | GPro::kModShift,
    };

    struct KeyChoice { uint32_t vk; wchar_t const* label; };
    std::vector<KeyChoice> const& KeyChoices()
    {
        static std::vector<KeyChoice> list = [] {
            std::vector<KeyChoice> out;
            out.push_back({ 0, L"无" });
            for (wchar_t c = L'1'; c <= L'9'; ++c) out.push_back({ static_cast<uint32_t>(c), nullptr });
            out.push_back({ static_cast<uint32_t>('0'), L"0" });
            for (uint32_t i = 0; i < 12; ++i) out.push_back({ 0x70 + i, nullptr });
            for (wchar_t c = L'A'; c <= L'Z'; ++c) out.push_back({ static_cast<uint32_t>(c), nullptr });
            return out;
        }();
        return list;
    }

    std::wstring KeyChoiceLabel(uint32_t vk)
    {
        if (vk == 0) return L"无";
        if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'))
            return std::wstring(1, static_cast<wchar_t>(vk));
        if (vk >= 0x70 && vk <= 0x7B)
            return L"F" + std::to_wstring(vk - 0x70 + 1);
        return L"VK" + std::to_wstring(vk);
    }

    constexpr int kSdrModes[]        = { 14, 10, 9 };
    constexpr int kHdrModes[]        = { 18, 16, 17 };
    constexpr int kColorTemps[]      = { 0, 1, 2, 8, 3 };
    constexpr int kGamuts[]          = { 0, 3, 6, 4, 5, 7 };
    constexpr int kResponses[]       = { 1, 2, 3 };
    constexpr int kMemcValues[]      = { 0, 1, 2, 3 };
    constexpr int kHdrToneValues[]   = { 0, 1, 2, 3 };
    constexpr int kCrosshairValues[] = { 0, 1, 2, 3, 4, 5 };
    constexpr int kSniperValues[]    = { 0, 1, 3, 5, 7, 10 };
    constexpr int kFpsValues[]       = { 0, 1, 2 };
    constexpr int kTimerValues[]     = { 0, 60, 300, 1800, 3600 };
    constexpr int kSoundOutputs[]    = { 0, 8, 5 };
    constexpr int kSources[]         = { 29, 23, 24, 30 };

    template<size_t N>
    int IndexOf(int const (&arr)[N], int value, int fallback = 0)
    {
        for (size_t i = 0; i < N; ++i) if (arr[i] == value) return static_cast<int>(i);
        return fallback;
    }

    void AddCol(Grid const& g, GridUnitType t, double v)
    {
        ColumnDefinition d; d.Width(GridLength{ v, t }); g.ColumnDefinitions().Append(d);
    }

    Button CreateActionBtn(wchar_t const* text, double minHeight = 32.0)
    {
        Button b;
        b.Content(box_value(text));
        b.FontFamily(Ui::BodyFont());
        b.FontSize(12);
        b.Padding(Thickness{ 11, 5, 11, 5 });
        b.MinHeight(minHeight);
        return b;
    }

    Button CreateIconSqBtn(wchar_t const* glyph, wchar_t const* tip, double size = 30.0)
    {
        Button b;
        b.Content(Ui::Icon(glyph, 13));
        b.Width(size);
        b.Height(size);
        b.Padding(Thickness{ 0, 0, 0, 0 });
        ToolTipService::SetToolTip(b, box_value(tip));
        return b;
    }
}

SettingsWindow::SettingsWindow()
{
    m_palette = Ui::Palette(!Ui::SystemUsesLightTheme());
    m_window = Window();
    m_window.SystemBackdrop(DesktopAcrylicBackdrop());
    check_hresult(m_window.as<IWindowNative>()->get_WindowHandle(&m_hwnd));
    m_appWindow = m_window.AppWindow();
    m_appWindow.Title(L"设置与预设管理 · GProControl");
    if (auto presenter = m_appWindow.Presenter().try_as<OverlappedPresenter>())
    {
        presenter.IsResizable(false);
        presenter.IsMaximizable(false);
        presenter.IsMinimizable(false);
    }
    SetWindowSubclass(m_hwnd, &SettingsWindow::FrameSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
    m_appWindow.Closing([this](auto const&, AppWindowClosingEventArgs const& args) {
        args.Cancel(true);
        Hide();
    });
    BuildUi();
    ApplyTheme();
    SelectTab(0);
    m_root.ActualThemeChanged([this](auto const&, auto const&) { ApplyTheme(); });
    m_root.Loaded([this](auto const&, auto const&) {
        ResizeToContent();
        if (!m_xamlRootHooked)
        {
            if (auto xamlRoot = m_root.XamlRoot())
            {
                m_xamlRootHooked = true;
                m_lastScale = xamlRoot.RasterizationScale();
                xamlRoot.Changed([this](auto const& sender, auto const&) {
                    double scale = sender.RasterizationScale();
                    if (scale > 0.0 && std::abs(scale - m_lastScale) > 0.001)
                    {
                        m_lastScale = scale;
                        ScheduleDisplayRelayout();
                    }
                });
            }
        }
    });
}

SettingsWindow::~SettingsWindow()
{
    if (m_hwnd)
    {
        RemoveWindowSubclass(m_hwnd, &SettingsWindow::FrameSubclassProc, 1);
        m_hwnd = nullptr;
    }
}

LRESULT CALLBACK SettingsWindow::FrameSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR subclassId, DWORD_PTR refData)
{
    if (message == WM_NCDESTROY)
    {
        RemoveWindowSubclass(window, &SettingsWindow::FrameSubclassProc, subclassId);
        return DefSubclassProc(window, message, wParam, lParam);
    }
    LRESULT result = DefSubclassProc(window, message, wParam, lParam);
    if (refData && (message == WM_DISPLAYCHANGE || message == WM_DPICHANGED ||
        (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA)))
    {
        reinterpret_cast<SettingsWindow*>(refData)->ScheduleDisplayRelayout();
    }
    return result;
}

void SettingsWindow::BuildUi()
{
    m_root = Grid();
    m_surface = Border();
    m_surface.Padding(Thickness{ 20, 16, 20, 18 });

    Grid shell;
    RowDefinition r0, r1;
    r0.Height(GridLength{ 0, GridUnitType::Auto });
    r1.Height(GridLength{ 1, GridUnitType::Star });
    shell.RowDefinitions().Append(r0);
    shell.RowDefinitions().Append(r1);
    shell.RowSpacing(14);

    StackPanel topBar;
    topBar.Spacing(12);
    TextBlock heading;
    heading.Text(L"GProControl 设置");
    heading.FontFamily(Ui::BodyFont());
    heading.FontSize(20);
    heading.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_primaryTexts.push_back(heading);
    topBar.Children().Append(heading);

    // 一级 3-Tab 胶囊导航轨（带图标）
    m_tabRail = Border();
    m_tabRail.CornerRadius(CornerRadius{ 14, 14, 14, 14 });
    m_tabRail.Padding(Thickness{ 4, 4, 4, 4 });

    Grid tabBar;
    tabBar.ColumnSpacing(4);
    struct TabMeta { wchar_t const* glyph; wchar_t const* title; };
    TabMeta const metas[3] = {
        { L"\uE945", L"连接设置" },
        { L"\uE9E9", L"预设组管理" },
        { L"\uE713", L"联动与系统" },
    };
    for (int i = 0; i < 3; ++i)
    {
        AddCol(tabBar, GridUnitType::Star, 1);
        ToggleButton btn;
        btn.HorizontalAlignment(HorizontalAlignment::Stretch);
        btn.Padding(Thickness{ 8, 7, 8, 7 });
        btn.MinHeight(34);

        StackPanel sp;
        sp.Orientation(Orientation::Horizontal);
        sp.Spacing(6);
        sp.HorizontalAlignment(HorizontalAlignment::Center);

        FontIcon ic = Ui::Icon(metas[i].glyph, 13.5);
        TextBlock lbl;
        lbl.Text(metas[i].title);
        lbl.FontFamily(Ui::BodyFont());
        lbl.FontSize(12.5);
        lbl.VerticalAlignment(VerticalAlignment::Center);
        sp.Children().Append(ic);
        sp.Children().Append(lbl);
        btn.Content(sp);
        btn.Click([this, i](auto const&, auto const&) { SelectTab(i); });

        Grid::SetColumn(btn, i);
        tabBar.Children().Append(btn);
        m_tabItems.push_back({ btn, ic, lbl });
    }
    m_tabRail.Child(tabBar);
    topBar.Children().Append(m_tabRail);
    shell.Children().Append(topBar);

    ScrollViewer scroll;
    scroll.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
    scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    StackPanel pages;
    pages.Padding(Thickness{ 0, 2, 0, 4 });
    m_tabPanels.push_back(BuildConnectionTab());
    m_tabPanels.push_back(BuildPresetsTab());
    m_tabPanels.push_back(BuildSystemTab());
    for (auto const& p : m_tabPanels) pages.Children().Append(p);
    scroll.Content(pages);
    Grid::SetRow(scroll, 1);
    shell.Children().Append(scroll);

    m_surface.Child(shell);
    m_root.Children().Append(m_surface);
    m_root.KeyDown([this](auto const&, KeyRoutedEventArgs const& args) {
        if (args.Key() == winrt::Windows::System::VirtualKey::Escape) { Hide(); args.Handled(true); }
    });
    m_window.Content(m_root);
}

StackPanel SettingsWindow::BuildConnectionTab()
{
    StackPanel tab;
    tab.Spacing(12);

    auto title1 = Ui::SmallTitle(L"连接通道", m_palette);
    m_mutedTexts.push_back(title1);
    tab.Children().Append(title1);

    Border connCard = Ui::Card(m_palette, Thickness{ 16, 14, 16, 14 }, 17.0);
    m_cards.push_back(connCard);
    StackPanel connBody;
    connBody.Spacing(12);

    m_mode = ComboBox();
    m_mode.Header(box_value(L"连接方式"));
    m_mode.FontFamily(Ui::BodyFont());
    m_mode.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_mode.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_mode.Items().Append(box_value(L"局域网直连（推荐 · 极速低延迟，无需蓝牙，支持完整控制）"));
    m_mode.Items().Append(box_value(L"蓝牙直连 BLE（离线低功耗，显示器断网也可控）"));
    m_mode.Items().Append(box_value(L"纯 ADB 模式（免装伴侣 App，依赖无线 ADB 调试）"));
    connBody.Children().Append(m_mode);

    // LAN Direct section
    m_lanSection = StackPanel();
    m_lanSection.Spacing(8);
    Grid lanRow;
    lanRow.ColumnSpacing(8);
    AddCol(lanRow, GridUnitType::Star, 1);
    AddCol(lanRow, GridUnitType::Auto, 0);

    m_lanAddressField = TextBox();
    m_lanAddressField.Header(box_value(L"显示器局域网地址"));
    m_lanAddressField.FontFamily(Ui::BodyFont());
    m_lanAddressField.PlaceholderText(L"例如 192.168.1.100:27892");
    m_lanAddressField.MaxLength(64);
    m_lanAddressField.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_lanAddressField.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_lanAddressField.TextChanged([this](auto const&, auto const&) { ClearError(); });
    lanRow.Children().Append(m_lanAddressField);

    m_discoverLanBtn = CreateActionBtn(L"自动发现", 34.0);
    m_secondaryBtns.push_back(m_discoverLanBtn);
    m_discoverLanBtn.VerticalAlignment(VerticalAlignment::Bottom);
    m_discoverLanBtn.Click([this](auto const&, auto const&) { if (OnStartLanDiscovery) OnStartLanDiscovery(); });
    Grid::SetColumn(m_discoverLanBtn, 1);
    lanRow.Children().Append(m_discoverLanBtn);
    m_lanSection.Children().Append(lanRow);

    m_lanScanResultsPanel = StackPanel();
    m_lanScanResultsPanel.Spacing(4);
    m_lanSection.Children().Append(m_lanScanResultsPanel);

    TextBlock lanHint;
    lanHint.Text(L"电脑与显示器处于同一局域网时，直接连接伴侣 App（默认端口 27892），响应最快且无需电脑蓝牙。");
    lanHint.FontFamily(Ui::BodyFont());
    lanHint.FontSize(11.5);
    lanHint.TextWrapping(TextWrapping::Wrap);
    m_mutedTexts.push_back(lanHint);
    m_lanSection.Children().Append(lanHint);
    connBody.Children().Append(m_lanSection);

    // BLE hint section (shown only in BLE mode)
    m_bleSection = StackPanel();
    m_bleSection.Spacing(8);
    TextBlock bleHint;
    bleHint.Text(L"显示器安装并开启伴侣 App 的蓝牙服务后，即使关闭显示器 Wi-Fi 也能通过低功耗蓝牙控制全部画质/游戏/灯效与预设。");
    bleHint.FontFamily(Ui::BodyFont());
    bleHint.FontSize(11.5);
    bleHint.TextWrapping(TextWrapping::Wrap);
    m_mutedTexts.push_back(bleHint);
    m_bleSection.Children().Append(bleHint);
    connBody.Children().Append(m_bleSection);

    // Shared Companion Token + Status (shown in both LAN and BLE modes)
    m_companionTokenSection = StackPanel();
    m_companionTokenSection.Spacing(8);
    m_tokenField = PasswordBox();
    m_tokenField.Header(box_value(L"伴侣 App 配对 Token"));
    m_tokenField.FontFamily(Ui::BodyFont());
    m_tokenField.PlaceholderText(L"可在显示器端伴侣 App 首页查看，或通过下方一键安装自动同步");
    m_tokenField.MaxLength(113);
    m_tokenField.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_tokenField.PasswordChanged([this](auto const&, auto const&) { ClearError(); });
    m_companionTokenSection.Children().Append(m_tokenField);

    Grid statusRow;
    statusRow.ColumnSpacing(10);
    AddCol(statusRow, GridUnitType::Star, 1);
    AddCol(statusRow, GridUnitType::Auto, 0);
    m_bleDetail = TextBlock();
    m_bleDetail.FontFamily(Ui::BodyFont());
    m_bleDetail.FontSize(11.5);
    m_bleDetail.TextWrapping(TextWrapping::Wrap);
    m_bleDetail.VerticalAlignment(VerticalAlignment::Center);
    m_mutedTexts.push_back(m_bleDetail);
    statusRow.Children().Append(m_bleDetail);

    m_reconnectBtn = CreateActionBtn(L"应用并重连", 32.0);
    m_secondaryBtns.push_back(m_reconnectBtn);
    m_reconnectBtn.Click([this](auto const&, auto const&) { SaveConnection(false); });
    Grid::SetColumn(m_reconnectBtn, 1);
    statusRow.Children().Append(m_reconnectBtn);
    m_companionTokenSection.Children().Append(statusRow);
    connBody.Children().Append(m_companionTokenSection);

    // ADB section
    m_adbSection = StackPanel();
    m_adbSection.Spacing(10);
    Grid addrRow;
    addrRow.ColumnSpacing(8);
    AddCol(addrRow, GridUnitType::Star, 1);
    AddCol(addrRow, GridUnitType::Auto, 0);

    m_addressField = TextBox();
    m_addressField.Header(box_value(L"显示器 ADB 地址"));
    m_addressField.FontFamily(Ui::BodyFont());
    m_addressField.PlaceholderText(L"例如 192.168.1.100:5555");
    m_addressField.MaxLength(64);
    m_addressField.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_addressField.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_addressField.TextChanged([this](auto const&, auto const&) { ClearError(); });
    addrRow.Children().Append(m_addressField);

    m_scanBtn = CreateActionBtn(L"扫描局域网", 34.0);
    m_secondaryBtns.push_back(m_scanBtn);
    m_scanBtn.VerticalAlignment(VerticalAlignment::Bottom);
    m_scanBtn.Click([this](auto const&, auto const&) { if (OnStartLanScan) OnStartLanScan(); });
    Grid::SetColumn(m_scanBtn, 1);
    addrRow.Children().Append(m_scanBtn);
    m_adbSection.Children().Append(addrRow);

    m_scanResultsPanel = StackPanel();
    m_scanResultsPanel.Spacing(4);
    m_adbSection.Children().Append(m_scanResultsPanel);

    TextBlock adbHint;
    adbHint.Text(L"在显示器开启「网络 ADB 调试」，端口默认 5555。首次连接请在显示器遥控器上选「始终允许」。");
    adbHint.FontFamily(Ui::BodyFont());
    adbHint.FontSize(11.5);
    adbHint.TextWrapping(TextWrapping::Wrap);
    m_mutedTexts.push_back(adbHint);
    m_adbSection.Children().Append(adbHint);
    connBody.Children().Append(m_adbSection);

    connCard.Child(connBody);
    tab.Children().Append(connCard);

    // 默认折叠的「首次使用：通过 ADB 一键安装显示器伴侣 App」（次级 Soft 按钮，避免抢主 CTA 焦点）
    m_installCard = Ui::Card(m_palette, Thickness{ 0, 0, 0, 0 }, 17.0);
    m_cards.push_back(m_installCard);
    StackPanel installOuter;

    m_installToggleBtn = Button();
    m_installToggleBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_installToggleBtn.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    m_installToggleBtn.Padding(Thickness{ 16, 12, 16, 12 });
    m_ghostBtns.push_back(m_installToggleBtn);

    Grid itGrid;
    itGrid.ColumnSpacing(8);
    AddCol(itGrid, GridUnitType::Star, 1);
    AddCol(itGrid, GridUnitType::Auto, 0);
    AddCol(itGrid, GridUnitType::Auto, 0);

    StackPanel itTxts;
    itTxts.Spacing(2);
    TextBlock installTitle;
    installTitle.Text(L"首次使用：通过 ADB 一键安装伴侣 App");
    installTitle.FontFamily(Ui::BodyFont());
    installTitle.FontSize(13);
    installTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_primaryTexts.push_back(installTitle);
    itTxts.Children().Append(installTitle);

    TextBlock installSub;
    installSub.Text(L"尚未在显示器端安装伴侣 App？点此展开安装引导");
    installSub.FontFamily(Ui::BodyFont());
    installSub.FontSize(11);
    m_mutedTexts.push_back(installSub);
    itTxts.Children().Append(installSub);
    itGrid.Children().Append(itTxts);

    m_installToggleHint = TextBlock();
    m_installToggleHint.Text(L"展开");
    m_installToggleHint.FontFamily(Ui::BodyFont());
    m_installToggleHint.FontSize(11.5);
    m_installToggleHint.VerticalAlignment(VerticalAlignment::Center);
    m_mutedTexts.push_back(m_installToggleHint);
    Grid::SetColumn(m_installToggleHint, 1);
    itGrid.Children().Append(m_installToggleHint);

    m_installChevron = Ui::Icon(L"\uE70D", 11);
    Grid::SetColumn(m_installChevron, 2);
    itGrid.Children().Append(m_installChevron);

    m_installToggleBtn.Content(itGrid);
    m_installToggleBtn.Click([this](auto const&, auto const&) {
        m_installExpanded = !m_installExpanded;
        m_installBody.Visibility(m_installExpanded ? Visibility::Visible : Visibility::Collapsed);
        m_installToggleHint.Text(m_installExpanded ? L"收起" : L"展开");
        m_installChevron.Glyph(m_installExpanded ? L"\uE70E" : L"\uE70D");
        ResizeToContent();
    });
    installOuter.Children().Append(m_installToggleBtn);

    m_installBody = StackPanel();
    m_installBody.Spacing(10);
    m_installBody.Padding(Thickness{ 16, 0, 16, 14 });
    m_installBody.Visibility(Visibility::Collapsed);

    auto installDiv = Ui::InsetDivider(m_palette, 0.0);
    m_dividers.push_back(installDiv);
    m_installBody.Children().Append(installDiv);

    TextBlock installDesc;
    installDesc.Text(L"在显示器「设置 → 关于 → 连续点击产品型号」开启开发者模式并打开「网络 ADB 调试」后，填入显示器 IP 点击一键安装，将自动推送安装伴侣 App、授权权限、生成随机安全 Token 并同步到本机。装完后建议关闭 ADB。");
    installDesc.FontFamily(Ui::BodyFont());
    installDesc.FontSize(11.5);
    installDesc.TextWrapping(TextWrapping::Wrap);
    m_mutedTexts.push_back(installDesc);
    m_installBody.Children().Append(installDesc);

    Grid installRow;
    installRow.ColumnSpacing(8);
    AddCol(installRow, GridUnitType::Star, 1);
    AddCol(installRow, GridUnitType::Auto, 0);
    AddCol(installRow, GridUnitType::Auto, 0);

    m_installIpField = TextBox();
    m_installIpField.PlaceholderText(L"显示器 IP（如 192.168.1.100）");
    m_installIpField.FontFamily(Ui::BodyFont());
    m_installIpField.MaxLength(64);
    m_installIpField.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_installIpField.HorizontalAlignment(HorizontalAlignment::Stretch);
    installRow.Children().Append(m_installIpField);

    m_installScanBtn = CreateActionBtn(L"扫描 ADB", 34.0);
    m_secondaryBtns.push_back(m_installScanBtn);
    m_installScanBtn.Click([this](auto const&, auto const&) { if (OnStartLanScan) OnStartLanScan(); });
    Grid::SetColumn(m_installScanBtn, 1);
    installRow.Children().Append(m_installScanBtn);

    m_installCompanionBtn = CreateActionBtn(L"一键安装 App", 34.0);
    m_softBtns.push_back(m_installCompanionBtn);
    m_installCompanionBtn.Click([this](auto const&, auto const&) {
        if (OnInstallCompanion)
            OnInstallCompanion(Config::WideToUtf8(std::wstring(m_installIpField.Text())));
    });
    Grid::SetColumn(m_installCompanionBtn, 2);
    installRow.Children().Append(m_installCompanionBtn);
    m_installBody.Children().Append(installRow);

    m_installScanResultsPanel = StackPanel();
    m_installScanResultsPanel.Spacing(4);
    m_installBody.Children().Append(m_installScanResultsPanel);

    m_installStatusText = TextBlock();
    m_installStatusText.FontFamily(Ui::BodyFont());
    m_installStatusText.FontSize(11.5);
    m_installStatusText.TextWrapping(TextWrapping::Wrap);
    m_mutedTexts.push_back(m_installStatusText);
    m_installStatusText.Visibility(Visibility::Collapsed);
    m_installBody.Children().Append(m_installStatusText);

    installOuter.Children().Append(m_installBody);
    m_installCard.Child(installOuter);
    tab.Children().Append(m_installCard);

    m_errorInfo = InfoBar();
    m_errorInfo.Severity(InfoBarSeverity::Error);
    m_errorInfo.IsClosable(false);
    m_errorInfo.IsOpen(false);
    tab.Children().Append(m_errorInfo);

    StackPanel footerBtns;
    footerBtns.Orientation(Orientation::Horizontal);
    footerBtns.HorizontalAlignment(HorizontalAlignment::Right);
    footerBtns.Spacing(8);
    footerBtns.Margin(Thickness{ 0, 2, 0, 0 });

    m_closeConnBtn = CreateActionBtn(L"关闭", 36.0);
    m_closeConnBtn.MinWidth(84);
    m_secondaryBtns.push_back(m_closeConnBtn);
    m_closeConnBtn.Click([this](auto const&, auto const&) { Hide(); });
    footerBtns.Children().Append(m_closeConnBtn);

    m_saveConnBtn = CreateActionBtn(L"保存连接设置", 36.0);
    m_saveConnBtn.MinWidth(120);
    m_saveConnBtn.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_primaryBtns.push_back(m_saveConnBtn);
    m_saveConnBtn.Click([this](auto const&, auto const&) { SaveConnection(true); });
    footerBtns.Children().Append(m_saveConnBtn);
    tab.Children().Append(footerBtns);

    m_mode.SelectionChanged([this](auto const&, auto const&) { ChangeMode(); });
    m_mode.SelectedIndex(Config::Mode() == Config::ConnectionMode::Lan ? 0 : (Config::Mode() == Config::ConnectionMode::Bluetooth ? 1 : 2));
    return tab;
}

StackPanel SettingsWindow::BuildPresetsTab()
{
    StackPanel tab;
    tab.Spacing(12);

    // 拆解为左右两栏动线：左栏管列表与排序，右栏管当前选中预设
    Grid split;
    split.ColumnSpacing(12);
    AddCol(split, GridUnitType::Pixel, 198);
    AddCol(split, GridUnitType::Star, 1);

    // 左栏：预设列表卡片
    Border listCard = Ui::Card(m_palette, Thickness{ 0, 4, 0, 0 }, 17.0);
    m_cards.push_back(listCard);
    listCard.VerticalAlignment(VerticalAlignment::Top);
    StackPanel listOuter;

    m_presetList = ListView();
    m_presetList.MaxHeight(340);
    m_presetList.MinHeight(150);
    m_presetList.SelectionMode(ListViewSelectionMode::Single);
    m_presetList.SelectionChanged([this](auto const&, auto const&) {
        if (m_syncingEditor) return;
        int idx = m_presetList.SelectedIndex();
        if (idx >= 0 && idx < static_cast<int>(m_store.Presets().size()))
            LoadPresetIntoEditor(m_store.Presets()[idx].id);
    });
    listOuter.Children().Append(m_presetList);

    auto listDiv = Ui::InsetDivider(m_palette, 0.0);
    m_dividers.push_back(listDiv);
    listOuter.Children().Append(listDiv);

    Grid listFoot;
    listFoot.Margin(Thickness{ 8, 8, 8, 8 });
    listFoot.ColumnSpacing(4);
    AddCol(listFoot, GridUnitType::Star, 1);
    AddCol(listFoot, GridUnitType::Auto, 0);
    AddCol(listFoot, GridUnitType::Auto, 0);

    Button snapNewBtn;
    StackPanel snSp;
    snSp.Orientation(Orientation::Horizontal);
    snSp.Spacing(4);
    snSp.HorizontalAlignment(HorizontalAlignment::Center);
    snSp.Children().Append(Ui::Icon(L"\uE710", 11));
    TextBlock snTxt;
    snTxt.Text(L"快照新建");
    snTxt.FontFamily(Ui::BodyFont());
    snTxt.FontSize(11.5);
    snTxt.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    snSp.Children().Append(snTxt);
    snapNewBtn.Content(snSp);
    snapNewBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    snapNewBtn.Height(30);
    snapNewBtn.Padding(Thickness{ 8, 0, 8, 0 });
    m_softBtns.push_back(snapNewBtn);
    snapNewBtn.Click([this](auto const&, auto const&) {
        if (OnCapturePreset) OnCapturePreset("新预设");
    });
    listFoot.Children().Append(snapNewBtn);

    auto upBtn = CreateIconSqBtn(L"\uE70E", L"上移", 30.0);
    m_secondaryBtns.push_back(upBtn);
    upBtn.Click([this](auto const&, auto const&) {
        if (m_store.MoveUp(m_selectedPresetId))
        {
            if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
            RebuildPresetList();
        }
    });
    Grid::SetColumn(upBtn, 1);
    listFoot.Children().Append(upBtn);

    auto dnBtn = CreateIconSqBtn(L"\uE70D", L"下移", 30.0);
    m_secondaryBtns.push_back(dnBtn);
    dnBtn.Click([this](auto const&, auto const&) {
        if (m_store.MoveDown(m_selectedPresetId))
        {
            if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
            RebuildPresetList();
        }
    });
    Grid::SetColumn(dnBtn, 2);
    listFoot.Children().Append(dnBtn);

    listOuter.Children().Append(listFoot);
    listCard.Child(listOuter);
    split.Children().Append(listCard);

    // 右栏：当前预设编辑卡片
    Border editorCard = Ui::Card(m_palette, Thickness{ 16, 13, 16, 15 }, 17.0);
    m_cards.push_back(editorCard);

    StackPanel ed;
    ed.Spacing(11);

    // 右栏顶部：预设名 + 应用 / 覆盖槽位 / 克隆 / 删除
    Grid edHead;
    edHead.ColumnSpacing(6);
    AddCol(edHead, GridUnitType::Star, 1);
    AddCol(edHead, GridUnitType::Auto, 0);
    AddCol(edHead, GridUnitType::Auto, 0);
    AddCol(edHead, GridUnitType::Auto, 0);
    AddCol(edHead, GridUnitType::Auto, 0);

    m_editorTitle = TextBlock();
    m_editorTitle.Text(L"预设详情");
    m_editorTitle.FontFamily(Ui::BodyFont());
    m_editorTitle.FontSize(14);
    m_editorTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_editorTitle.VerticalAlignment(VerticalAlignment::Center);
    m_editorTitle.TextTrimming(TextTrimming::CharacterEllipsis);
    m_primaryTexts.push_back(m_editorTitle);
    edHead.Children().Append(m_editorTitle);

    auto applyBtn = CreateActionBtn(L"应用", 30.0);
    applyBtn.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_primaryBtns.push_back(applyBtn);
    applyBtn.Click([this](auto const&, auto const&) {
        if (!m_selectedPresetId.empty() && OnApplyPreset) OnApplyPreset(m_selectedPresetId);
    });
    Grid::SetColumn(applyBtn, 1);
    edHead.Children().Append(applyBtn);

    auto updateSlotBtn = CreateActionBtn(L"覆盖槽位", 30.0);
    m_secondaryBtns.push_back(updateSlotBtn);
    updateSlotBtn.Click([this](auto const&, auto const&) {
        if (!m_selectedPresetId.empty() && OnUpdatePresetSlot) OnUpdatePresetSlot(m_selectedPresetId);
    });
    Grid::SetColumn(updateSlotBtn, 2);
    edHead.Children().Append(updateSlotBtn);

    auto cloneBtn = CreateIconSqBtn(L"\uE8C8", L"克隆预设", 30.0);
    m_secondaryBtns.push_back(cloneBtn);
    cloneBtn.Click([this](auto const&, auto const&) {
        if (auto newId = m_store.Clone(m_selectedPresetId))
        {
            m_selectedPresetId = *newId;
            if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
            RebuildPresetList();
        }
    });
    Grid::SetColumn(cloneBtn, 3);
    edHead.Children().Append(cloneBtn);

    auto delBtn = CreateIconSqBtn(L"\uE74D", L"删除预设", 30.0);
    m_dangerBtns.push_back(delBtn);
    delBtn.Click([this](auto const&, auto const&) {
        if (m_store.Remove(m_selectedPresetId))
        {
            m_selectedPresetId = m_store.Presets().empty() ? "" : m_store.Presets().front().id;
            if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
            RebuildPresetList();
        }
    });
    Grid::SetColumn(delBtn, 4);
    edHead.Children().Append(delBtn);
    ed.Children().Append(edHead);

    auto edHeadDiv = Ui::InsetDivider(m_palette, 0.0);
    m_dividers.push_back(edHeadDiv);
    ed.Children().Append(edHeadDiv);

    Grid nameRow;
    nameRow.ColumnSpacing(10);
    AddCol(nameRow, GridUnitType::Star, 1);
    AddCol(nameRow, GridUnitType::Auto, 0);
    m_presetNameBox = TextBox();
    m_presetNameBox.Header(box_value(L"预设名称"));
    m_presetNameBox.FontFamily(Ui::BodyFont());
    m_presetNameBox.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    nameRow.Children().Append(m_presetNameBox);
    m_showQuickCheck = CheckBox();
    m_showQuickCheck.Content(box_value(L"托盘首页显示"));
    m_showQuickCheck.FontFamily(Ui::BodyFont());
    m_showQuickCheck.VerticalAlignment(VerticalAlignment::Bottom);
    Grid::SetColumn(m_showQuickCheck, 1);
    nameRow.Children().Append(m_showQuickCheck);
    ed.Children().Append(nameRow);

    // Global Hotkey Row
    Grid hkRow;
    hkRow.ColumnSpacing(8);
    AddCol(hkRow, GridUnitType::Star, 1);
    AddCol(hkRow, GridUnitType::Star, 1);
    m_hkModCombo = ComboBox();
    m_hkModCombo.Header(box_value(L"全局快捷键修饰键"));
    m_hkModCombo.FontFamily(Ui::BodyFont());
    m_hkModCombo.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_hkModCombo.HorizontalAlignment(HorizontalAlignment::Stretch);
    for (auto l : { L"未绑定", L"Ctrl + Alt", L"Ctrl + Shift", L"Alt + Shift", L"Win + Shift" })
        m_hkModCombo.Items().Append(box_value(l));
    hkRow.Children().Append(m_hkModCombo);

    m_hkKeyCombo = ComboBox();
    m_hkKeyCombo.Header(box_value(L"快捷键按键"));
    m_hkKeyCombo.FontFamily(Ui::BodyFont());
    m_hkKeyCombo.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_hkKeyCombo.HorizontalAlignment(HorizontalAlignment::Stretch);
    for (auto const& kc : KeyChoices()) m_hkKeyCombo.Items().Append(box_value(KeyChoiceLabel(kc.vk)));
    Grid::SetColumn(m_hkKeyCombo, 1);
    hkRow.Children().Append(m_hkKeyCombo);
    ed.Children().Append(hkRow);

    m_edSystemHdr = ComboBox();
    m_edSystemHdr.Header(box_value(L"切换时联动电脑系统 HDR"));
    m_edSystemHdr.FontFamily(Ui::BodyFont());
    m_edSystemHdr.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_edSystemHdr.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_edSystemHdr.Items().Append(box_value(L"保持当前系统 HDR 状态不变"));
    m_edSystemHdr.Items().Append(box_value(L"切换时自动关闭系统 HDR（进入 SDR）"));
    m_edSystemHdr.Items().Append(box_value(L"切换时自动开启系统 HDR（进入 HDR）"));
    m_edSystemHdr.SelectedIndex(0);
    ed.Children().Append(m_edSystemHdr);

    // Included Parameter Groups
    TextBlock grpLbl;
    grpLbl.Text(L"切换该预设时包含的参数大项：");
    grpLbl.FontFamily(Ui::BodyFont());
    grpLbl.FontSize(11.5);
    m_mutedTexts.push_back(grpLbl);
    ed.Children().Append(grpLbl);

    Grid grpGrid;
    grpGrid.ColumnSpacing(6);
    for (int i = 0; i < 3; ++i) AddCol(grpGrid, GridUnitType::Star, 1);
    RowDefinition gr0, gr1;
    gr0.Height(GridLength{ 0, GridUnitType::Auto });
    gr1.Height(GridLength{ 0, GridUnitType::Auto });
    grpGrid.RowDefinitions().Append(gr0);
    grpGrid.RowDefinitions().Append(gr1);

    auto makeChk = [this](wchar_t const* text) {
        CheckBox c;
        c.Content(box_value(text));
        c.FontFamily(Ui::BodyFont());
        c.Checked([this](auto const&, auto const&) {
            if (!m_syncingEditor) UpdatePresetSectionVisibility();
        });
        c.Unchecked([this](auto const&, auto const&) {
            if (!m_syncingEditor) UpdatePresetSectionVisibility();
        });
        return c;
    };
    m_optPicture = makeChk(L"画面参数");   Grid::SetRow(m_optPicture, 0); Grid::SetColumn(m_optPicture, 0); grpGrid.Children().Append(m_optPicture);
    m_optSync    = makeChk(L"320Hz/同步"); Grid::SetRow(m_optSync,    0); Grid::SetColumn(m_optSync,    1); grpGrid.Children().Append(m_optSync);
    m_optGame    = makeChk(L"游戏工具");   Grid::SetRow(m_optGame,    0); Grid::SetColumn(m_optGame,    2); grpGrid.Children().Append(m_optGame);
    m_optLight   = makeChk(L"屏幕灯");     Grid::SetRow(m_optLight,   1); Grid::SetColumn(m_optLight,   0); grpGrid.Children().Append(m_optLight);
    m_optAudio   = makeChk(L"音频设置");   Grid::SetRow(m_optAudio,   1); Grid::SetColumn(m_optAudio,   1); grpGrid.Children().Append(m_optAudio);
    m_optSource  = makeChk(L"信号源");     Grid::SetRow(m_optSource,  1); Grid::SetColumn(m_optSource,  2); grpGrid.Children().Append(m_optSource);
    ed.Children().Append(grpGrid);

    m_emptyOptHint = TextBlock();
    m_emptyOptHint.Text(L"未勾选任何参数大项，勾选上方大项后将在此展开对应详细参数。");
    m_emptyOptHint.FontFamily(Ui::BodyFont());
    m_emptyOptHint.FontSize(12);
    m_mutedTexts.push_back(m_emptyOptHint);
    m_emptyOptHint.TextWrapping(TextWrapping::Wrap);
    m_emptyOptHint.Visibility(Visibility::Collapsed);
    ed.Children().Append(m_emptyOptHint);

    auto makeSectionCard = [this](wchar_t const* title, StackPanel& outBody) {
        Border card;
        card.CornerRadius(CornerRadius{ 13, 13, 13, 13 });
        card.Padding(Thickness{ 12, 10, 12, 12 });
        card.BorderThickness(Thickness{ 1, 1, 1, 1 });
        card.Visibility(Visibility::Collapsed);
        m_subCards.push_back(card);

        outBody = StackPanel();
        outBody.Spacing(8);
        TextBlock hdr;
        hdr.Text(title);
        hdr.FontFamily(Ui::BodyFont());
        hdr.FontSize(12.5);
        hdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        m_primaryTexts.push_back(hdr);
        outBody.Children().Append(hdr);
        card.Child(outBody);
        return card;
    };

    auto makeCombo = [](wchar_t const* h, std::vector<std::wstring> const& items) {
        ComboBox cb; cb.Header(box_value(h)); cb.FontFamily(Ui::BodyFont());
        cb.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
        cb.HorizontalAlignment(HorizontalAlignment::Stretch);
        for (auto const& s : items) cb.Items().Append(box_value(s));
        return cb;
    };
    auto makeToggle = [this](wchar_t const* h) {
        ToggleSwitch ts; ts.Header(box_value(h)); ts.FontFamily(Ui::BodyFont());
        ts.OnContent(box_value(L"开")); ts.OffContent(box_value(L"关"));
        m_switches.push_back(ts);
        return ts;
    };
    auto makeSliderRow = [this](wchar_t const* label, int minVal, int maxVal, int defVal, Slider& outSlider, TextBlock& outText) {
        Grid row; row.ColumnSpacing(8);
        AddCol(row, GridUnitType::Pixel, 58);
        AddCol(row, GridUnitType::Star, 1);
        AddCol(row, GridUnitType::Pixel, 30);
        TextBlock lbl; lbl.Text(label); lbl.FontFamily(Ui::BodyFont()); lbl.FontSize(12);
        lbl.VerticalAlignment(VerticalAlignment::Center);
        m_mutedTexts.push_back(lbl);
        row.Children().Append(lbl);
        outSlider = Slider(); outSlider.Minimum(minVal); outSlider.Maximum(maxVal); outSlider.StepFrequency(1); outSlider.Value(defVal);
        outSlider.IsThumbToolTipEnabled(false); outSlider.VerticalAlignment(VerticalAlignment::Center);
        outText = TextBlock(); outText.Text(std::to_wstring(defVal)); outText.FontFamily(Ui::BodyFont()); outText.FontSize(12);
        outText.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        outText.TextAlignment(TextAlignment::Right); outText.VerticalAlignment(VerticalAlignment::Center);
        m_primaryTexts.push_back(outText);
        outSlider.ValueChanged([txt = outText](auto const&, RangeBaseValueChangedEventArgs const& a) {
            txt.Text(std::to_wstring(static_cast<int>(std::lround(a.NewValue()))));
        });
        Grid::SetColumn(outSlider, 1); row.Children().Append(outSlider);
        Grid::SetColumn(outText, 2); row.Children().Append(outText);
        return row;
    };

    // 1. Picture Parameters Section
    StackPanel picBody{ nullptr };
    m_secPicture = makeSectionCard(L"画面参数（SDR / HDR 独立槽位）", picBody);

    Grid slotBar;
    slotBar.ColumnSpacing(8);
    AddCol(slotBar, GridUnitType::Star, 1);
    AddCol(slotBar, GridUnitType::Star, 1);
    m_slotSdrBtn = ToggleButton();
    m_slotSdrBtn.Content(box_value(L"SDR 槽位参数"));
    m_slotSdrBtn.FontFamily(Ui::BodyFont());
    m_slotSdrBtn.FontSize(12);
    m_slotSdrBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_slotSdrBtn.Click([this](auto const&, auto const&) {
        if (!m_editingHdrSlot) { m_slotSdrBtn.IsChecked(true); return; }
        SaveSlotFieldsFromEditor(true);
        m_editingHdrSlot = false;
        LoadSlotFieldsToEditor(false);
    });
    slotBar.Children().Append(m_slotSdrBtn);

    m_slotHdrBtn = ToggleButton();
    m_slotHdrBtn.Content(box_value(L"HDR 槽位参数"));
    m_slotHdrBtn.FontFamily(Ui::BodyFont());
    m_slotHdrBtn.FontSize(12);
    m_slotHdrBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_slotHdrBtn.Click([this](auto const&, auto const&) {
        if (m_editingHdrSlot) { m_slotHdrBtn.IsChecked(true); return; }
        SaveSlotFieldsFromEditor(false);
        m_editingHdrSlot = true;
        LoadSlotFieldsToEditor(true);
    });
    Grid::SetColumn(m_slotHdrBtn, 1);
    slotBar.Children().Append(m_slotHdrBtn);
    picBody.Children().Append(slotBar);

    Grid pRow1; pRow1.ColumnSpacing(8); AddCol(pRow1, GridUnitType::Star, 1); AddCol(pRow1, GridUnitType::Star, 1);
    m_edPicMode = makeCombo(L"画面模式", { L"标准", L"游戏", L"电影" });
    m_edLocalDimming = makeCombo(L"精密控光", { L"关", L"低", L"中", L"高" });
    pRow1.Children().Append(m_edPicMode);
    Grid::SetColumn(m_edLocalDimming, 1); pRow1.Children().Append(m_edLocalDimming);
    picBody.Children().Append(pRow1);

    Grid pRow2; pRow2.ColumnSpacing(8); AddCol(pRow2, GridUnitType::Star, 1); AddCol(pRow2, GridUnitType::Star, 1);
    m_edColorTemp = makeCombo(L"色温", { L"冷色", L"标准", L"暖色", L"原色", L"自定义" });
    m_edColorTemp.SelectionChanged([this](auto const&, auto const&) {
        if (m_edRgbSection)
            m_edRgbSection.Visibility(m_edColorTemp.SelectedIndex() == 4 ? Visibility::Visible : Visibility::Collapsed);
    });
    m_edGamut = makeCombo(L"色域", { L"自动", L"sRGB", L"DCI-P3", L"AdobeRGB", L"BT2020", L"BT709" });
    pRow2.Children().Append(m_edColorTemp);
    Grid::SetColumn(m_edGamut, 1); pRow2.Children().Append(m_edGamut);
    picBody.Children().Append(pRow2);

    m_edRgbSection = StackPanel();
    m_edRgbSection.Spacing(6);
    m_edRgbSection.Visibility(Visibility::Collapsed);
    auto addGain = [&](wchar_t const* title, Slider& s) {
        s = Slider(); s.Header(box_value(title)); s.FontFamily(Ui::BodyFont());
        s.Minimum(524); s.Maximum(1524); s.StepFrequency(10); s.Value(1024);
        m_edRgbSection.Children().Append(s);
    };
    addGain(L"红增益 (524-1524)", m_edRedGain);
    addGain(L"绿增益 (524-1524)", m_edGreenGain);
    addGain(L"蓝增益 (524-1524)", m_edBlueGain);
    picBody.Children().Append(m_edRgbSection);

    Grid pRow3; pRow3.ColumnSpacing(8); AddCol(pRow3, GridUnitType::Star, 1); AddCol(pRow3, GridUnitType::Star, 1);
    m_edResponse = makeCombo(L"灰阶响应", { L"普通", L"快速", L"高速" });
    m_edMemc = makeCombo(L"运动补偿", { L"关", L"低", L"中", L"高" });
    pRow3.Children().Append(m_edResponse);
    Grid::SetColumn(m_edMemc, 1); pRow3.Children().Append(m_edMemc);
    picBody.Children().Append(pRow3);

    m_edHdrTone = makeCombo(L"HDR 色调映射（仅 HDR 槽位生效）", { L"HGIG", L"层次", L"动态", L"明亮" });
    m_edHdrTone.Visibility(Visibility::Collapsed);
    picBody.Children().Append(m_edHdrTone);

    Grid pSwRow; pSwRow.ColumnSpacing(8); AddCol(pSwRow, GridUnitType::Star, 1); AddCol(pSwRow, GridUnitType::Star, 1);
    m_edLightSensor = makeToggle(L"自动光感");
    m_edDynDef = makeToggle(L"动态清晰度");
    pSwRow.Children().Append(m_edLightSensor);
    Grid::SetColumn(m_edDynDef, 1); pSwRow.Children().Append(m_edDynDef);
    picBody.Children().Append(pSwRow);

    picBody.Children().Append(makeSliderRow(L"亮度", 1, 100, 50, m_edBacklight, m_edBacklightText));

    Expander fineExp;
    fineExp.Header(box_value(L"画面微调（黑位 / 对比度 / 饱和度 / 色调 / 锐度）"));
    fineExp.FontFamily(Ui::BodyFont());
    fineExp.HorizontalAlignment(HorizontalAlignment::Stretch);
    fineExp.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    StackPanel fineBody; fineBody.Spacing(6);
    fineBody.Children().Append(makeSliderRow(L"黑色级别", 0, 100, 50, m_edBlackLevel, m_edBlackLevelText));
    fineBody.Children().Append(makeSliderRow(L"对比度",   0, 100, 50, m_edContrast,   m_edContrastText));
    fineBody.Children().Append(makeSliderRow(L"饱和度",   0, 100, 50, m_edSaturation, m_edSaturationText));
    fineBody.Children().Append(makeSliderRow(L"色调",     0, 100, 50, m_edHue,        m_edHueText));
    fineBody.Children().Append(makeSliderRow(L"锐度",     0, 100, 50, m_edSharpness,  m_edSharpnessText));
    fineExp.Content(fineBody);
    picBody.Children().Append(fineExp);
    ed.Children().Append(m_secPicture);

    // 2. Display Sync Section
    StackPanel syncBody{ nullptr };
    m_secSync = makeSectionCard(L"320Hz / 刷新同步", syncBody);
    Grid syncRow; syncRow.ColumnSpacing(8);
    AddCol(syncRow, GridUnitType::Star, 1); AddCol(syncRow, GridUnitType::Star, 1);
    m_edMode320 = makeToggle(L"320Hz 竞技模式");
    m_edFreesync = makeToggle(L"FreeSync Pro");
    syncRow.Children().Append(m_edMode320);
    Grid::SetColumn(m_edFreesync, 1); syncRow.Children().Append(m_edFreesync);
    syncBody.Children().Append(syncRow);
    ed.Children().Append(m_secSync);

    // 3. Game Tools Section
    StackPanel gameBody{ nullptr };
    m_secGame = makeSectionCard(L"游戏工具", gameBody);

    Grid gRow1; gRow1.ColumnSpacing(8); AddCol(gRow1, GridUnitType::Star, 1); AddCol(gRow1, GridUnitType::Auto, 0);
    m_edCrosshair = makeCombo(L"游戏准星", { L"关", L"准星 1", L"准星 2", L"准星 3", L"准星 4", L"准星 5" });
    m_edDynCrosshair = makeToggle(L"动态准星");
    gRow1.Children().Append(m_edCrosshair);
    Grid::SetColumn(m_edDynCrosshair, 1); gRow1.Children().Append(m_edDynCrosshair);
    gameBody.Children().Append(gRow1);

    Grid gRow2; gRow2.ColumnSpacing(8); AddCol(gRow2, GridUnitType::Star, 1); AddCol(gRow2, GridUnitType::Auto, 0);
    m_edSniperScope = makeCombo(L"狙击镜", { L"关", L"1.1x", L"1.3x", L"1.5x", L"1.7x", L"2.0x" });
    m_edSniperNight = makeToggle(L"狙击夜视");
    gRow2.Children().Append(m_edSniperScope);
    Grid::SetColumn(m_edSniperNight, 1); gRow2.Children().Append(m_edSniperNight);
    gameBody.Children().Append(gRow2);

    Grid gRow3; gRow3.ColumnSpacing(8); AddCol(gRow3, GridUnitType::Star, 1); AddCol(gRow3, GridUnitType::Star, 1);
    m_edFpsCounter = makeCombo(L"FPS 计数器", { L"关", L"刷新率", L"柱状图" });
    m_edGameTimer = makeCombo(L"游戏定时器", { L"关", L"1 分钟", L"5 分钟", L"30 分钟", L"60 分钟" });
    gRow3.Children().Append(m_edFpsCounter);
    Grid::SetColumn(m_edGameTimer, 1); gRow3.Children().Append(m_edGameTimer);
    gameBody.Children().Append(gRow3);

    m_edStopwatch = makeToggle(L"屏幕秒表");
    gameBody.Children().Append(m_edStopwatch);
    ed.Children().Append(m_secGame);

    // 4. Screen Light Section
    StackPanel lightBody{ nullptr };
    m_secLight = makeSectionCard(L"屏幕炫彩灯", lightBody);
    m_edLightMode = makeCombo(L"灯效模式", { L"照明", L"氛围", L"纯色", L"循环", L"关" });
    lightBody.Children().Append(m_edLightMode);
    lightBody.Children().Append(makeSliderRow(L"灯效亮度", 1, 15, 10, m_edLightBright, m_edLightBrightText));
    Grid lRow; lRow.ColumnSpacing(8); AddCol(lRow, GridUnitType::Star, 1); AddCol(lRow, GridUnitType::Star, 1);
    m_edLightTemp = makeCombo(L"照明色温", { L"暖光", L"标准", L"冷白" });
    m_edLightColor = makeCombo(L"纯色预设", { L"青", L"橙", L"绿", L"黄", L"红" });
    lRow.Children().Append(m_edLightTemp);
    Grid::SetColumn(m_edLightColor, 1); lRow.Children().Append(m_edLightColor);
    lightBody.Children().Append(lRow);
    ed.Children().Append(m_secLight);

    // 5. Audio Section
    StackPanel audioBody{ nullptr };
    m_secAudio = makeSectionCard(L"音频设置", audioBody);
    m_edSoundOutput = makeCombo(L"声音输出设备", { L"扬声器", L"HDMI eARC", L"耳机孔" });
    audioBody.Children().Append(m_edSoundOutput);
    audioBody.Children().Append(makeSliderRow(L"音量", 0, 100, 20, m_edVolume, m_edVolumeText));
    m_edMuted = makeToggle(L"静音");
    audioBody.Children().Append(m_edMuted);
    ed.Children().Append(m_secAudio);

    // 6. Input Source Section
    StackPanel sourceBody{ nullptr };
    m_secSource = makeSectionCard(L"信号源", sourceBody);
    m_edSource = makeCombo(L"目标信号源", { L"DP", L"HDMI 1", L"HDMI 2", L"USB-C" });
    sourceBody.Children().Append(m_edSource);
    ed.Children().Append(m_secSource);

    m_presetInfo = InfoBar();
    m_presetInfo.Severity(InfoBarSeverity::Success);
    m_presetInfo.IsOpen(false);
    ed.Children().Append(m_presetInfo);

    auto savePresetBtn = CreateActionBtn(L"保存预设修改并注册快捷键", 34.0);
    savePresetBtn.HorizontalAlignment(HorizontalAlignment::Right);
    savePresetBtn.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_softBtns.push_back(savePresetBtn);
    savePresetBtn.Click([this](auto const&, auto const&) { SaveEditorToPreset(); });
    ed.Children().Append(savePresetBtn);

    editorCard.Child(ed);
    Grid::SetColumn(editorCard, 1);
    split.Children().Append(editorCard);

    tab.Children().Append(split);
    return tab;
}

StackPanel SettingsWindow::BuildSystemTab()
{
    StackPanel tab;
    tab.Spacing(11);

    auto makePrefRow = [this](wchar_t const* title, wchar_t const* desc, FrameworkElement const& control) {
        Grid row;
        row.Margin(Thickness{ 16, 11, 16, 11 });
        row.ColumnSpacing(14);
        AddCol(row, GridUnitType::Star, 1);
        AddCol(row, GridUnitType::Auto, 0);

        StackPanel txts;
        txts.Spacing(2);
        txts.VerticalAlignment(VerticalAlignment::Center);
        TextBlock lbl;
        lbl.Text(title);
        lbl.FontFamily(Ui::BodyFont());
        lbl.FontSize(13);
        lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
        lbl.TextWrapping(TextWrapping::Wrap);
        m_primaryTexts.push_back(lbl);
        txts.Children().Append(lbl);

        if (desc && desc[0])
        {
            TextBlock d;
            d.Text(desc);
            d.FontFamily(Ui::BodyFont());
            d.FontSize(11);
            d.TextWrapping(TextWrapping::Wrap);
            m_mutedTexts.push_back(d);
            txts.Children().Append(d);
        }
        row.Children().Append(txts);
        Grid::SetColumn(control, 1);
        row.Children().Append(control);
        return row;
    };

    auto pushDiv = [this](StackPanel const& parent) {
        auto d = Ui::InsetDivider(m_palette, 16.0);
        m_dividers.push_back(d);
        parent.Children().Append(d);
    };

    // 卡片 1：显示器识别与 HDR
    auto t1 = Ui::SmallTitle(L"显示器识别与 HDR", m_palette);
    m_mutedTexts.push_back(t1);
    tab.Children().Append(t1);

    Border idCard = Ui::Card(m_palette, Thickness{ 0, 2, 0, 2 }, 17.0);
    m_cards.push_back(idCard);
    StackPanel idBody;

    m_monitorModelCombo = ComboBox();
    m_monitorModelCombo.FontFamily(Ui::BodyFont());
    m_monitorModelCombo.FontSize(12);
    m_monitorModelCombo.MinWidth(210);
    m_monitorModelCombo.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_monitorModelCombo.VerticalAlignment(VerticalAlignment::Center);
    m_monitorModelCombo.Items().Append(box_value(L"自动识别（推荐）"));
    m_monitorModelCombo.Items().Append(box_value(L"Redmi G Pro 27U (2025)"));
    m_monitorModelCombo.Items().Append(box_value(L"Redmi G Pro 27U (2026)"));
    m_monitorModelCombo.Items().Append(box_value(L"Redmi G Pro 32U (2026)"));
    m_monitorModelCombo.SelectionChanged([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        static constexpr char const* kModelKeys[] = { "auto", "27u_2025", "27u_2026", "32u_2026" };
        int idx = m_monitorModelCombo.SelectedIndex();
        if (idx >= 0 && idx < 4)
        {
            Config::SetMonitorModelOverride(kModelKeys[idx]);
            if (OnReloadSettings) OnReloadSettings();
        }
    });

    Grid modelRow;
    modelRow.Margin(Thickness{ 16, 11, 16, 11 });
    modelRow.ColumnSpacing(14);
    AddCol(modelRow, GridUnitType::Star, 1);
    AddCol(modelRow, GridUnitType::Auto, 0);
    StackPanel modelTxts;
    modelTxts.Spacing(2);
    TextBlock modelTitle;
    modelTitle.Text(L"显示器型号");
    modelTitle.FontFamily(Ui::BodyFont());
    modelTitle.FontSize(13);
    modelTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
    m_primaryTexts.push_back(modelTitle);
    modelTxts.Children().Append(modelTitle);

    m_detectedModelText = TextBlock();
    m_detectedModelText.Text(L"当前自动识别：检测中...");
    m_detectedModelText.FontFamily(Ui::BodyFont());
    m_detectedModelText.FontSize(11);
    m_detectedModelText.TextWrapping(TextWrapping::Wrap);
    m_mutedTexts.push_back(m_detectedModelText);
    modelTxts.Children().Append(m_detectedModelText);
    modelRow.Children().Append(modelTxts);
    Grid::SetColumn(m_monitorModelCombo, 1);
    modelRow.Children().Append(m_monitorModelCombo);
    idBody.Children().Append(modelRow);

    pushDiv(idBody);
    m_hdrDisplayCombo = ComboBox();
    m_hdrDisplayCombo.FontFamily(Ui::BodyFont());
    m_hdrDisplayCombo.FontSize(12);
    m_hdrDisplayCombo.MinWidth(210);
    m_hdrDisplayCombo.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_hdrDisplayCombo.VerticalAlignment(VerticalAlignment::Center);
    m_hdrDisplayCombo.SelectionChanged([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        int idx = m_hdrDisplayCombo.SelectedIndex();
        if (idx <= 0) Config::SetHdrTargetDisplayId(L"");
        else if (idx - 1 < static_cast<int>(m_displays.size()))
            Config::SetHdrTargetDisplayId(m_displays[idx - 1].deviceId);
        if (OnReloadSettings) OnReloadSettings();
    });
    idBody.Children().Append(makePrefRow(L"HDR 检测目标显示器", L"多屏环境下仅监听所选显示器", m_hdrDisplayCombo));

    pushDiv(idBody);
    m_hdrAutoPresetSwitch = ToggleSwitch();
    m_hdrAutoPresetSwitch.OnContent(box_value(L""));
    m_hdrAutoPresetSwitch.OffContent(box_value(L""));
    m_hdrAutoPresetSwitch.MinWidth(0);
    m_hdrAutoPresetSwitch.VerticalAlignment(VerticalAlignment::Center);
    m_switches.push_back(m_hdrAutoPresetSwitch);
    m_hdrAutoPresetSwitch.Toggled([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        Config::SetHdrAutoFollowPreset(m_hdrAutoPresetSwitch.IsOn());
        if (OnReloadSettings) OnReloadSettings();
    });
    idBody.Children().Append(makePrefRow(L"HDR 状态自动联动预设", L"Windows 切换 SDR / HDR 时自动应用对应槽位", m_hdrAutoPresetSwitch));

    idCard.Child(idBody);
    tab.Children().Append(idCard);

    // 卡片 2：快捷键与启动
    auto t2 = Ui::SmallTitle(L"快捷键与启动", m_palette);
    m_mutedTexts.push_back(t2);
    tab.Children().Append(t2);

    Border sysCard = Ui::Card(m_palette, Thickness{ 0, 2, 0, 2 }, 17.0);
    m_cards.push_back(sysCard);
    StackPanel sysBody;

    m_volumeKeyModeCombo = ComboBox();
    m_volumeKeyModeCombo.FontFamily(Ui::BodyFont());
    m_volumeKeyModeCombo.FontSize(12);
    m_volumeKeyModeCombo.MinWidth(210);
    m_volumeKeyModeCombo.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
    m_volumeKeyModeCombo.VerticalAlignment(VerticalAlignment::Center);
    m_volumeKeyModeCombo.Items().Append(box_value(L"关闭（仅控制系统音量）"));
    m_volumeKeyModeCombo.Items().Append(box_value(L"直接控制显示器（按 Alt 调系统）"));
    m_volumeKeyModeCombo.Items().Append(box_value(L"按住 Alt 控制显示器"));
    m_volumeKeyModeCombo.SelectionChanged([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        int mode = std::clamp(m_volumeKeyModeCombo.SelectedIndex(), 0, 2);
        if (OnCaptureChanged && OnCaptureChanged(mode))
            Config::SetVolumeKeyCaptureMode(mode);
        else
        {
            m_syncingSystem = true;
            m_volumeKeyModeCombo.SelectedIndex(Config::VolumeKeyCaptureMode());
            m_syncingSystem = false;
        }
    });
    sysBody.Children().Append(makePrefRow(L"键盘音量键控制模式", L"按住 Alt 可临时切换路由", m_volumeKeyModeCombo));

    pushDiv(sysBody);
    m_startupSwitch = ToggleSwitch();
    m_startupSwitch.OnContent(box_value(L""));
    m_startupSwitch.OffContent(box_value(L""));
    m_startupSwitch.MinWidth(0);
    m_startupSwitch.VerticalAlignment(VerticalAlignment::Center);
    m_switches.push_back(m_startupSwitch);
    m_startupSwitch.Toggled([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        Startup::SetEnabled(m_startupSwitch.IsOn());
    });
    sysBody.Children().Append(makePrefRow(L"开机自启动并最小化到系统托盘", nullptr, m_startupSwitch));

    pushDiv(sysBody);
    m_autoUpdateSwitch = ToggleSwitch();
    m_autoUpdateSwitch.OnContent(box_value(L""));
    m_autoUpdateSwitch.OffContent(box_value(L""));
    m_autoUpdateSwitch.MinWidth(0);
    m_autoUpdateSwitch.VerticalAlignment(VerticalAlignment::Center);
    m_switches.push_back(m_autoUpdateSwitch);
    m_autoUpdateSwitch.Toggled([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        Config::SetAutoCheckUpdates(m_autoUpdateSwitch.IsOn());
    });
    sysBody.Children().Append(makePrefRow(L"启动时自动检查新版本（仅正式版）", nullptr, m_autoUpdateSwitch));

    sysCard.Child(sysBody);
    tab.Children().Append(sysCard);

    // 卡片 3：关于与诊断
    auto t3 = Ui::SmallTitle(L"关于与诊断", m_palette);
    m_mutedTexts.push_back(t3);
    tab.Children().Append(t3);

    Border aboutCard = Ui::Card(m_palette, Thickness{ 16, 12, 16, 12 }, 17.0);
    m_cards.push_back(aboutCard);
    StackPanel aboutBody;
    aboutBody.Spacing(8);

    Grid aboutRow;
    aboutRow.ColumnSpacing(8);
    AddCol(aboutRow, GridUnitType::Star, 1);
    AddCol(aboutRow, GridUnitType::Auto, 0);
    AddCol(aboutRow, GridUnitType::Auto, 0);
    AddCol(aboutRow, GridUnitType::Auto, 0);

    StackPanel verTxts;
    verTxts.Spacing(2);
    verTxts.VerticalAlignment(VerticalAlignment::Center);
    m_versionText = TextBlock();
    m_versionText.Text(hstring(L"当前版本 v" + Config::Utf8ToWide(GPRO_APP_VERSION)));
    m_versionText.FontFamily(Ui::BodyFont());
    m_versionText.FontSize(13);
    m_versionText.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_primaryTexts.push_back(m_versionText);
    verTxts.Children().Append(m_versionText);

    TextBlock styleNote;
    styleNote.Text(L"HyperOS / Miuix V2 视觉规范重构版");
    styleNote.FontFamily(Ui::BodyFont());
    styleNote.FontSize(11);
    m_mutedTexts.push_back(styleNote);
    verTxts.Children().Append(styleNote);
    aboutRow.Children().Append(verTxts);

    m_checkUpdateBtn = CreateActionBtn(L"检查更新", 32.0);
    m_secondaryBtns.push_back(m_checkUpdateBtn);
    m_checkUpdateBtn.Click([this](auto const&, auto const&) {
        if (OnCheckForUpdates) OnCheckForUpdates();
    });
    Grid::SetColumn(m_checkUpdateBtn, 1);
    aboutRow.Children().Append(m_checkUpdateBtn);

    m_downloadUpdateBtn = CreateActionBtn(L"前往下载", 32.0);
    m_downloadUpdateBtn.Visibility(Visibility::Collapsed);
    m_softBtns.push_back(m_downloadUpdateBtn);
    m_downloadUpdateBtn.Click([this](auto const&, auto const&) {
        std::wstring url = m_lastSnapshot.updateUrl[0] ? std::wstring(m_lastSnapshot.updateUrl)
                                                       : L"https://github.com/lingjiameng/MiMonitorTool/releases";
        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    Grid::SetColumn(m_downloadUpdateBtn, 2);
    aboutRow.Children().Append(m_downloadUpdateBtn);

    m_openLogsBtn = CreateActionBtn(L"打开日志目录", 32.0);
    m_secondaryBtns.push_back(m_openLogsBtn);
    m_openLogsBtn.Click([](auto const&, auto const&) {
        ShellExecuteW(nullptr, L"open", Log::DirectoryPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    Grid::SetColumn(m_openLogsBtn, 3);
    aboutRow.Children().Append(m_openLogsBtn);

    aboutBody.Children().Append(aboutRow);

    m_updateStatusText = TextBlock();
    m_updateStatusText.FontFamily(Ui::BodyFont());
    m_updateStatusText.FontSize(11.5);
    m_updateStatusText.TextWrapping(TextWrapping::Wrap);
    m_updateStatusText.Visibility(Visibility::Collapsed);
    m_mutedTexts.push_back(m_updateStatusText);
    aboutBody.Children().Append(m_updateStatusText);

    aboutCard.Child(aboutBody);
    tab.Children().Append(aboutCard);

    return tab;
}

void SettingsWindow::SelectTab(int index)
{
    m_activeTab = std::clamp(index, 0, 2);
    for (int i = 0; i < 3; ++i)
    {
        bool act = (i == m_activeTab);
        m_tabItems[i].button.IsChecked(act);
        Ui::StylePrimaryTab(m_tabItems[i].button, act, m_palette);
        auto fg = Ui::Brush(act ? m_palette.PrimaryText : m_palette.MutedText);
        m_tabItems[i].icon.Foreground(fg);
        m_tabItems[i].label.Foreground(fg);
        m_tabItems[i].label.FontWeight(act ? winrt::Windows::UI::Text::FontWeights::SemiBold()
                                           : winrt::Windows::UI::Text::FontWeights::Medium());
        m_tabPanels[i].Visibility(act ? Visibility::Visible : Visibility::Collapsed);
    }
    if (m_activeTab == 2) RefreshDisplaysList();
    ResizeToContent();
}

void SettingsWindow::ApplyTheme()
{
    BOOL dark = !Ui::SystemUsesLightTheme() ? TRUE : FALSE;
    m_palette = Ui::Palette(dark != FALSE);
    DwmSetWindowAttribute(m_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    m_root.Background(Ui::Brush(Ui::Rgba(0, 0, 0, 0)));
    if (m_surface) m_surface.Background(Ui::Brush(m_palette.PanelSurfaceGlass));
    if (m_tabRail) m_tabRail.Background(Ui::Brush(m_palette.ControlFill));

    for (auto const& c : m_cards) Ui::ApplyCardPalette(c, m_palette);
    for (auto const& c : m_subCards)
    {
        c.Background(Ui::Brush(m_palette.ControlFill));
        c.BorderBrush(Ui::Brush(m_palette.Outline));
    }
    for (auto const& d : m_dividers) d.Fill(Ui::Brush(m_palette.Divider));
    for (auto const& t : m_primaryTexts) t.Foreground(Ui::Brush(m_palette.PrimaryText));
    for (auto const& t : m_mutedTexts) t.Foreground(Ui::Brush(m_palette.MutedText));
    for (auto const& sw : m_switches) Ui::StyleToggleSwitchAccent(sw, m_palette);

    for (auto const& b : m_secondaryBtns) Ui::StyleButton(b, m_palette, Ui::ButtonKind::Secondary, 10.0);
    for (auto const& b : m_softBtns) Ui::StyleButton(b, m_palette, Ui::ButtonKind::Soft, 10.0);
    for (auto const& b : m_primaryBtns) Ui::StyleButton(b, m_palette, Ui::ButtonKind::Primary, 11.0);
    for (auto const& b : m_dangerBtns) Ui::StyleButton(b, m_palette, Ui::ButtonKind::Danger, 10.0);
    for (auto const& b : m_ghostBtns) Ui::StyleButton(b, m_palette, Ui::ButtonKind::Ghost, 16.0);
    if (m_installChevron) m_installChevron.Foreground(Ui::Brush(m_palette.MutedText));

    for (size_t i = 0; i < m_tabItems.size(); ++i)
    {
        bool act = (static_cast<int>(i) == m_activeTab);
        Ui::StylePrimaryTab(m_tabItems[i].button, act, m_palette);
        auto fg = Ui::Brush(act ? m_palette.PrimaryText : m_palette.MutedText);
        m_tabItems[i].icon.Foreground(fg);
        m_tabItems[i].label.Foreground(fg);
    }

    if (m_slotSdrBtn) Ui::StyleOptionPill(m_slotSdrBtn, !m_editingHdrSlot, m_palette);
    if (m_slotHdrBtn) Ui::StyleOptionPill(m_slotHdrBtn, m_editingHdrSlot, m_palette);
}

void SettingsWindow::ClearError()
{
    if (m_errorInfo && m_errorInfo.IsOpen()) { m_errorInfo.IsOpen(false); ResizeToContent(); }
}

void SettingsWindow::ChangeMode()
{
    int idx = m_mode.SelectedIndex();
    bool lan = (idx == 0);
    bool ble = (idx == 1);
    bool adb = (idx == 2);
    if (m_lanSection) m_lanSection.Visibility(lan ? Visibility::Visible : Visibility::Collapsed);
    if (m_bleSection) m_bleSection.Visibility(ble ? Visibility::Visible : Visibility::Collapsed);
    if (m_companionTokenSection) m_companionTokenSection.Visibility((lan || ble) ? Visibility::Visible : Visibility::Collapsed);
    if (m_installCard) m_installCard.Visibility((lan || ble) ? Visibility::Visible : Visibility::Collapsed);
    if (m_adbSection) m_adbSection.Visibility(adb ? Visibility::Visible : Visibility::Collapsed);
    m_errorInfo.IsOpen(false);
    ResizeToContent();
}

void SettingsWindow::SaveConnection(bool close)
{
    auto err = [this](wchar_t const* msg) { m_errorInfo.Message(msg); m_errorInfo.IsOpen(true); ResizeToContent(); };
    int idx = m_mode.SelectedIndex();
    bool ok = false;
    if (idx == 0)
    {
        auto addr = Config::NormalizeLan(std::wstring(m_lanAddressField.Text()));
        if (!addr) { err(L"请输入有效的局域网 IPv4 地址（端口默认 27892）。"); return; }
        std::wstring token(m_tokenField.Password());
        if (!Ble::AuthLineUtf8(Config::WideToUtf8(token))) { err(L"Token 需为 1–113 字节且不含控制字符。"); return; }
        ok = Config::SetLanAddress(*addr) && Config::SetBleToken(token) && Config::SetMode(Config::ConnectionMode::Lan);
    }
    else if (idx == 1)
    {
        std::wstring token(m_tokenField.Password());
        if (!Ble::AuthLineUtf8(Config::WideToUtf8(token))) { err(L"Token 需为 1–113 字节且不含控制字符。"); return; }
        ok = Config::SetBleToken(token) && Config::SetMode(Config::ConnectionMode::Bluetooth);
    }
    else
    {
        auto addr = Config::Normalize(std::wstring(m_addressField.Text()));
        if (!addr) { err(L"请输入有效的 IPv4 地址，端口 1–65535。"); return; }
        ok = Config::SetDeviceAddress(*addr) && Config::SetMode(Config::ConnectionMode::Adb);
    }
    if (!ok) { err(L"无法保存设置，请稍后重试。"); return; }
    if (OnSaved) OnSaved();
    if (close) Hide();
}

void SettingsWindow::ApplyState(
    TrayProtocol::Snapshot const& state,
    std::string const& presetsJson,
    std::string const& scanResultsJson)
{
    m_lastSnapshot = state;
    if (m_detectedModelText)
    {
        std::wstring detail(state.detectedModelDetail);
        if (detail.empty()) detail = L"检测中...";
        m_detectedModelText.Text(hstring(L"当前自动识别：" + detail));
    }
    if (m_versionText && state.currentVersion[0] != L'\0')
    {
        m_versionText.Text(hstring(L"当前版本 v" + std::wstring(state.currentVersion)));
    }
    if (m_checkUpdateBtn)
    {
        bool checking = (state.updateStatus == static_cast<int>(GProUpdate::Status::Checking));
        m_checkUpdateBtn.IsEnabled(!checking);
        m_checkUpdateBtn.Content(box_value(checking ? L"检查中…" : L"检查更新"));
    }
    if (m_downloadUpdateBtn)
    {
        bool available = (state.updateStatus == static_cast<int>(GProUpdate::Status::Available));
        m_downloadUpdateBtn.Visibility(available ? Visibility::Visible : Visibility::Collapsed);
    }
    if (m_updateStatusText)
    {
        std::wstring msg(state.updateMessage);
        if (msg.empty())
        {
            m_updateStatusText.Visibility(Visibility::Collapsed);
        }
        else
        {
            m_updateStatusText.Text(hstring(msg));
            m_updateStatusText.Visibility(Visibility::Visible);
        }
    }
    if (m_bleDetail)
    {
        if (state.lan)
            m_bleDetail.Text(hstring(L"局域网状态：" + Ble::Detail(state.bleStatus, state.bleError, state.bleCommand, true)));
        else if (state.bluetooth)
            m_bleDetail.Text(hstring(L"蓝牙状态：" + Ble::Detail(state.bleStatus, state.bleError, state.bleCommand, false)));
        else
            m_bleDetail.Text(L"当前为纯 ADB 模式");
    }
    if (m_discoverLanBtn)
    {
        m_discoverLanBtn.IsEnabled(!state.scanningLan);
        m_discoverLanBtn.Content(box_value(state.scanningLan ? L"发现中…" : L"自动发现"));
    }
    if (m_scanBtn)
    {
        m_scanBtn.IsEnabled(!state.scanningLan);
        m_scanBtn.Content(box_value(state.scanningLan ? L"扫描中…" : L"扫描局域网"));
    }
    if (m_installScanBtn)
    {
        m_installScanBtn.IsEnabled(!state.scanningLan && !state.installingCompanion);
        m_installScanBtn.Content(box_value(state.scanningLan ? L"扫描中…" : L"扫描 ADB"));
    }
    if (m_installCompanionBtn)
    {
        m_installCompanionBtn.IsEnabled(!state.installingCompanion);
        m_installCompanionBtn.Content(box_value(state.installingCompanion ? L"安装中…" : L"一键安装 App"));
    }
    std::wstring installStatus(state.installStatus);
    if (m_installStatusText && installStatus != m_lastInstallStatus)
    {
        m_lastInstallStatus = installStatus;
        if (installStatus.empty())
        {
            m_installStatusText.Visibility(Visibility::Collapsed);
        }
        else
        {
            m_installStatusText.Text(hstring(installStatus));
            m_installStatusText.Visibility(Visibility::Visible);
            if (!m_installExpanded && m_installBody && m_installToggleHint && m_installChevron)
            {
                m_installExpanded = true;
                m_installBody.Visibility(Visibility::Visible);
                m_installToggleHint.Text(L"收起");
                m_installChevron.Glyph(L"\uE70E");
            }
            if (installStatus.rfind(L"安装成功", 0) == 0)
            {
                if (m_lanAddressField) m_lanAddressField.Text(Config::LanAddress().value_or(L""));
                if (m_tokenField) m_tokenField.Password(Config::BleToken());
            }
            ResizeToContent();
        }
    }
    if (!presetsJson.empty() && presetsJson != m_lastPresetsJson)
    {
        m_lastPresetsJson = presetsJson;
        m_store.LoadFromJson(presetsJson);
        RebuildPresetList();
    }
    if (scanResultsJson != m_lastScanJson)
    {
        m_lastScanJson = scanResultsJson;
        RebuildScanResults(scanResultsJson);
    }
}

void SettingsWindow::RebuildScanResults(std::string const& json)
{
    if (m_scanResultsPanel) m_scanResultsPanel.Children().Clear();
    if (m_lanScanResultsPanel) m_lanScanResultsPanel.Children().Clear();
    if (m_installScanResultsPanel) m_installScanResultsPanel.Children().Clear();

    bool isLanDiscovery = json.find("\"kind\":\"lan\"") != std::string::npos;
    size_t pos = 0;
    while ((pos = json.find("\"ip\":\"", pos)) != std::string::npos)
    {
        pos += 6;
        auto endIp = json.find('"', pos);
        if (endIp == std::string::npos) break;
        std::string ip = json.substr(pos, endIp - pos);
        std::string model = isLanDiscovery ? "GProControl 伴侣" : "ADB 设备";
        auto mPos = json.find("\"model\":\"", endIp);
        if (mPos != std::string::npos)
        {
            mPos += 9;
            auto endM = json.find('"', mPos);
            if (endM != std::string::npos) model = json.substr(mPos, endM - mPos);
        }
        std::wstring ipW = Config::Utf8ToWide(ip);
        std::wstring label = L"发现设备：" + ipW + L" (" + Config::Utf8ToWide(model) + L") — 点击填入";

        auto makeFoundBtn = [this, &label]() {
            Button b;
            b.Content(box_value(label));
            b.FontFamily(Ui::BodyFont());
            b.FontSize(12);
            b.HorizontalAlignment(HorizontalAlignment::Stretch);
            Ui::StyleButton(b, m_palette, Ui::ButtonKind::Soft, 10.0);
            return b;
        };

        if (isLanDiscovery)
        {
            if (m_lanScanResultsPanel)
            {
                auto itemBtn = makeFoundBtn();
                itemBtn.Click([this, ipW](auto const&, auto const&) {
                    if (m_lanAddressField) m_lanAddressField.Text(ipW + L":27892");
                });
                m_lanScanResultsPanel.Children().Append(itemBtn);
            }
        }
        else
        {
            if (m_scanResultsPanel)
            {
                auto itemBtn = makeFoundBtn();
                itemBtn.Click([this, ipW](auto const&, auto const&) {
                    if (m_addressField) m_addressField.Text(ipW);
                });
                m_scanResultsPanel.Children().Append(itemBtn);
            }
            if (m_installScanResultsPanel)
            {
                auto itemBtn = makeFoundBtn();
                itemBtn.Click([this, ipW](auto const&, auto const&) {
                    if (m_installIpField) m_installIpField.Text(ipW);
                });
                m_installScanResultsPanel.Children().Append(itemBtn);
            }
        }
        pos = endIp + 1;
    }
    ResizeToContent();
}

void SettingsWindow::RebuildPresetList()
{
    m_syncingEditor = true;
    m_presetList.Items().Clear();
    int selectIdx = -1;
    auto const& presets = m_store.Presets();
    for (size_t i = 0; i < presets.size(); ++i)
    {
        auto const& p = presets[i];
        std::wstring row = Config::Utf8ToWide(p.name);
        if (!p.hotkey.Empty()) row += L"  (" + Config::Utf8ToWide(p.hotkey.FormatUtf8()) + L")";
        m_presetList.Items().Append(box_value(row));
        if (p.id == m_selectedPresetId) selectIdx = static_cast<int>(i);
    }
    if (selectIdx < 0 && !presets.empty())
    {
        selectIdx = 0;
        m_selectedPresetId = presets.front().id;
    }
    if (selectIdx >= 0) m_presetList.SelectedIndex(selectIdx);
    m_syncingEditor = false;
    if (!m_selectedPresetId.empty()) LoadPresetIntoEditor(m_selectedPresetId);
}

void SettingsWindow::LoadPresetIntoEditor(std::string const& id)
{
    auto const* p = m_store.FindById(id);
    if (!p) return;
    m_selectedPresetId = id;
    m_syncingEditor = true;
    if (m_editorTitle) m_editorTitle.Text(Config::Utf8ToWide(p->name));
    m_presetNameBox.Text(Config::Utf8ToWide(p->name));
    m_showQuickCheck.IsChecked(p->showInQuickPanel);
    m_optPicture.IsChecked(p->options.picture);
    m_optSync.IsChecked(p->options.displaySync);
    m_optGame.IsChecked(p->options.gameTools);
    m_optLight.IsChecked(p->options.screenLight);
    m_optAudio.IsChecked(p->options.audio);
    m_optSource.IsChecked(p->options.inputSource);

    int modIdx = 0;
    for (int i = 0; i < 5; ++i) if (kModChoices[i] == p->hotkey.modifiers) { modIdx = i; break; }
    m_hkModCombo.SelectedIndex(modIdx);
    int keyIdx = 0;
    auto const& keys = KeyChoices();
    for (size_t i = 0; i < keys.size(); ++i) if (keys[i].vk == p->hotkey.vkCode) { keyIdx = static_cast<int>(i); break; }
    m_hkKeyCombo.SelectedIndex(keyIdx);
    if (m_edSystemHdr)
        m_edSystemHdr.SelectedIndex(std::clamp(static_cast<int>(p->systemHdr), 0, 2));

    auto sharedOr = [&](char const* k, int def) {
        auto it = p->sharedValues.find(k);
        return it != p->sharedValues.end() ? it->second : def;
    };

    m_edMode320.IsOn(sharedOr("mode_320", 0) == 1);
    m_edFreesync.IsOn(sharedOr("freesync", 0) == 1);

    m_edCrosshair.SelectedIndex(IndexOf(kCrosshairValues, sharedOr("crosshair", 0)));
    m_edDynCrosshair.IsOn(sharedOr("dynamic_crosshair", 0) == 1);
    m_edSniperScope.SelectedIndex(IndexOf(kSniperValues, sharedOr("sniper_scope", 0)));
    m_edSniperNight.IsOn(sharedOr("sniper_night", 0) == 1);
    m_edFpsCounter.SelectedIndex(IndexOf(kFpsValues, sharedOr("fps_counter", 0)));
    m_edGameTimer.SelectedIndex(IndexOf(kTimerValues, sharedOr("game_timer", 0)));
    m_edStopwatch.IsOn(sharedOr("stopwatch", 0) == 1);

    m_edLightMode.SelectedIndex(std::clamp(sharedOr("light_mode", 4), 0, 4));
    int lb = std::clamp(sharedOr("light_brightness", 9), 0, 14) + 1;
    m_edLightBright.Value(lb);
    m_edLightBrightText.Text(std::to_wstring(lb));
    m_edLightTemp.SelectedIndex(std::clamp(sharedOr("light_temp", 1), 0, 2));
    m_edLightColor.SelectedIndex(std::clamp(sharedOr("light_color", 0), 0, 4));

    m_edSoundOutput.SelectedIndex(IndexOf(kSoundOutputs, sharedOr("sound_output", 0)));
    m_edSource.SelectedIndex(IndexOf(kSources, sharedOr("source", 29)));
    int vol = std::clamp(sharedOr("volume", 20), 0, 100);
    m_edVolume.Value(vol);
    m_edVolumeText.Text(std::to_wstring(vol));
    m_edMuted.IsOn(sharedOr("muted", 0) == 1);

    m_syncingEditor = false;
    LoadSlotFieldsToEditor(m_editingHdrSlot);
    UpdatePresetSectionVisibility();
}

void SettingsWindow::UpdatePresetSectionVisibility()
{
    auto isChecked = [](CheckBox const& box) {
        if (!box) return false;
        auto v = box.IsChecked();
        return v && v.Value();
    };
    bool pic = isChecked(m_optPicture);
    bool sync = isChecked(m_optSync);
    bool game = isChecked(m_optGame);
    bool light = isChecked(m_optLight);
    bool audio = isChecked(m_optAudio);
    bool source = isChecked(m_optSource);

    if (m_secPicture) m_secPicture.Visibility(pic ? Visibility::Visible : Visibility::Collapsed);
    if (m_secSync)    m_secSync.Visibility(sync ? Visibility::Visible : Visibility::Collapsed);
    if (m_secGame)    m_secGame.Visibility(game ? Visibility::Visible : Visibility::Collapsed);
    if (m_secLight)   m_secLight.Visibility(light ? Visibility::Visible : Visibility::Collapsed);
    if (m_secAudio)   m_secAudio.Visibility(audio ? Visibility::Visible : Visibility::Collapsed);
    if (m_secSource)  m_secSource.Visibility(source ? Visibility::Visible : Visibility::Collapsed);
    if (m_emptyOptHint)
    {
        bool any = pic || sync || game || light || audio || source;
        m_emptyOptHint.Visibility(any ? Visibility::Collapsed : Visibility::Visible);
    }
    if (m_appWindow && m_appWindow.IsVisible()) ResizeToContent();
}

void SettingsWindow::LoadSlotFieldsToEditor(bool hdrSlot)
{
    auto const* p = m_store.FindById(m_selectedPresetId);
    if (!p) return;
    m_slotSdrBtn.IsChecked(!hdrSlot);
    m_slotHdrBtn.IsChecked(hdrSlot);
    Ui::StyleOptionPill(m_slotSdrBtn, !hdrSlot, m_palette);
    Ui::StyleOptionPill(m_slotHdrBtn, hdrSlot, m_palette);

    auto const& vals = hdrSlot ? p->hdrPicture.values : p->sdrPicture.values;
    auto getOr = [&](char const* k, int def) {
        auto it = vals.find(k);
        return it != vals.end() ? it->second : def;
    };

    int pm = getOr("picture_mode", hdrSlot ? 18 : 14);
    auto primary = GPro::PrimaryPictureMode(pm).value_or(14);
    m_edPicMode.SelectedIndex(primary == 10 ? 1 : primary == 9 ? 2 : 0);
    m_edLocalDimming.SelectedIndex(std::clamp(getOr("local_dimming", hdrSlot ? 2 : 0), 0, 3));

    int ct = getOr("color_temp", 1);
    m_edColorTemp.SelectedIndex(IndexOf(kColorTemps, ct, 1));
    m_edRgbSection.Visibility(ct == 3 ? Visibility::Visible : Visibility::Collapsed);
    m_edRedGain.Value(std::clamp(getOr("red_gain", 1024), 524, 1524));
    m_edGreenGain.Value(std::clamp(getOr("green_gain", 1024), 524, 1524));
    m_edBlueGain.Value(std::clamp(getOr("blue_gain", 1024), 524, 1524));

    m_edGamut.SelectedIndex(IndexOf(kGamuts, getOr("gamut", 0), 0));
    m_edResponse.SelectedIndex(IndexOf(kResponses, getOr("response_time", 2), 1));
    m_edMemc.SelectedIndex(IndexOf(kMemcValues, getOr("memc", 0), 0));

    m_edHdrTone.Visibility(hdrSlot ? Visibility::Visible : Visibility::Collapsed);
    m_edHdrTone.SelectedIndex(IndexOf(kHdrToneValues, getOr("hdr_tone_mapping", 0), 0));

    m_edLightSensor.IsOn(getOr("light_sensor", 0) == 1);
    m_edDynDef.Visibility(m_lastSnapshot.hasDynamicDefinition ? Visibility::Visible : Visibility::Collapsed);
    m_edDynDef.IsOn(getOr("dynamic_definition", 0) == 1);

    auto setSlider = [](Slider const& s, TextBlock const& t, int v) {
        s.Value(v);
        t.Text(std::to_wstring(v));
    };
    setSlider(m_edBacklight,  m_edBacklightText,  std::clamp(getOr("backlight", hdrSlot ? 80 : 50), 1, 100));
    setSlider(m_edBlackLevel, m_edBlackLevelText, std::clamp(getOr("black_level", 50), 0, 100));
    setSlider(m_edContrast,   m_edContrastText,   std::clamp(getOr("contrast", 50), 0, 100));
    setSlider(m_edSaturation, m_edSaturationText, std::clamp(getOr("saturation", 50), 0, 100));
    setSlider(m_edHue,        m_edHueText,        std::clamp(getOr("hue", 50), 0, 100));
    setSlider(m_edSharpness,  m_edSharpnessText,  std::clamp(getOr("sharpness", 1), 0, 100));
}

void SettingsWindow::SaveSlotFieldsFromEditor(bool hdrSlot)
{
    auto* p = m_store.FindById(m_selectedPresetId);
    if (!p) return;
    auto& slot = hdrSlot ? p->hdrPicture : p->sdrPicture;
    slot.populated = true;
    int pmIdx = std::clamp(m_edPicMode.SelectedIndex(), 0, 2);
    slot.values["picture_mode"] = hdrSlot ? kHdrModes[pmIdx] : kSdrModes[pmIdx];
    slot.values["local_dimming"] = std::clamp(m_edLocalDimming.SelectedIndex(), 0, 3);
    int ct = kColorTemps[std::clamp(m_edColorTemp.SelectedIndex(), 0, 4)];
    slot.values["color_temp"] = ct;
    if (ct == 3)
    {
        slot.values["red_gain"] = std::clamp(static_cast<int>(std::lround(m_edRedGain.Value())), 524, 1524);
        slot.values["green_gain"] = std::clamp(static_cast<int>(std::lround(m_edGreenGain.Value())), 524, 1524);
        slot.values["blue_gain"] = std::clamp(static_cast<int>(std::lround(m_edBlueGain.Value())), 524, 1524);
    }
    slot.values["gamut"] = kGamuts[std::clamp(m_edGamut.SelectedIndex(), 0, 5)];
    slot.values["response_time"] = kResponses[std::clamp(m_edResponse.SelectedIndex(), 0, 2)];
    slot.values["memc"] = kMemcValues[std::clamp(m_edMemc.SelectedIndex(), 0, 3)];
    if (hdrSlot)
        slot.values["hdr_tone_mapping"] = kHdrToneValues[std::clamp(m_edHdrTone.SelectedIndex(), 0, 3)];
    slot.values["light_sensor"] = m_edLightSensor.IsOn() ? 1 : 0;
    slot.values["dynamic_definition"] = m_edDynDef.IsOn() ? 1 : 0;
    slot.values["backlight"] = std::clamp(static_cast<int>(std::lround(m_edBacklight.Value())), 1, 100);
    slot.values["black_level"] = std::clamp(static_cast<int>(std::lround(m_edBlackLevel.Value())), 0, 100);
    slot.values["contrast"] = std::clamp(static_cast<int>(std::lround(m_edContrast.Value())), 0, 100);
    slot.values["saturation"] = std::clamp(static_cast<int>(std::lround(m_edSaturation.Value())), 0, 100);
    slot.values["hue"] = std::clamp(static_cast<int>(std::lround(m_edHue.Value())), 0, 100);
    slot.values["sharpness"] = std::clamp(static_cast<int>(std::lround(m_edSharpness.Value())), 0, 100);
}

void SettingsWindow::SaveEditorToPreset()
{
    auto* p = m_store.FindById(m_selectedPresetId);
    if (!p) return;
    auto nameUtf8 = Config::WideToUtf8(std::wstring(m_presetNameBox.Text()));
    if (!nameUtf8.empty()) p->name = nameUtf8;
    auto checked = [](CheckBox const& box) {
        auto v = box.IsChecked();
        return v && v.Value();
    };
    p->showInQuickPanel    = checked(m_showQuickCheck);
    p->options.picture     = checked(m_optPicture);
    p->options.displaySync = checked(m_optSync);
    p->options.gameTools   = checked(m_optGame);
    p->options.screenLight = checked(m_optLight);
    p->options.audio       = checked(m_optAudio);
    p->options.inputSource = checked(m_optSource);

    int modIdx = std::clamp(m_hkModCombo.SelectedIndex(), 0, 4);
    int keyIdx = std::clamp(m_hkKeyCombo.SelectedIndex(), 0, static_cast<int>(KeyChoices().size()) - 1);
    p->hotkey.modifiers = kModChoices[modIdx];
    p->hotkey.vkCode = (modIdx == 0) ? 0 : KeyChoices()[keyIdx].vk;
    if (m_edSystemHdr)
        p->systemHdr = static_cast<GPro::SystemHdrAction>(std::clamp(m_edSystemHdr.SelectedIndex(), 0, 2));

    p->sharedValues["mode_320"] = m_edMode320.IsOn() ? 1 : 0;
    p->sharedValues["freesync"] = m_edFreesync.IsOn() ? 1 : 0;

    p->sharedValues["crosshair"] = kCrosshairValues[std::clamp(m_edCrosshair.SelectedIndex(), 0, 5)];
    p->sharedValues["dynamic_crosshair"] = m_edDynCrosshair.IsOn() ? 1 : 0;
    p->sharedValues["sniper_scope"] = kSniperValues[std::clamp(m_edSniperScope.SelectedIndex(), 0, 5)];
    p->sharedValues["sniper_night"] = m_edSniperNight.IsOn() ? 1 : 0;
    p->sharedValues["fps_counter"] = kFpsValues[std::clamp(m_edFpsCounter.SelectedIndex(), 0, 2)];
    p->sharedValues["game_timer"] = kTimerValues[std::clamp(m_edGameTimer.SelectedIndex(), 0, 4)];
    p->sharedValues["stopwatch"] = m_edStopwatch.IsOn() ? 1 : 0;

    p->sharedValues["light_mode"] = std::clamp(m_edLightMode.SelectedIndex(), 0, 4);
    p->sharedValues["light_brightness"] = std::clamp(static_cast<int>(std::lround(m_edLightBright.Value())) - 1, 0, 14);
    p->sharedValues["light_temp"] = std::clamp(m_edLightTemp.SelectedIndex(), 0, 2);
    p->sharedValues["light_color"] = std::clamp(m_edLightColor.SelectedIndex(), 0, 4);

    p->sharedValues["sound_output"] = kSoundOutputs[std::clamp(m_edSoundOutput.SelectedIndex(), 0, 2)];
    p->sharedValues["source"] = kSources[std::clamp(m_edSource.SelectedIndex(), 0, 3)];
    p->sharedValues["volume"] = std::clamp(static_cast<int>(std::lround(m_edVolume.Value())), 0, 100);
    p->sharedValues["muted"] = m_edMuted.IsOn() ? 1 : 0;

    SaveSlotFieldsFromEditor(m_editingHdrSlot);

    if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
    RebuildPresetList();
    m_presetInfo.Message(L"预设已保存，全局快捷键已同步更新。");
    m_presetInfo.IsOpen(true);
}

void SettingsWindow::RefreshDisplaysList()
{
    m_syncingSystem = true;
    m_displays = HdrMonitor::EnumerateDisplays();
    m_hdrDisplayCombo.Items().Clear();
    m_hdrDisplayCombo.Items().Append(box_value(L"自动识别小米系显示器（EDID: XMI*）"));
    auto configured = Config::HdrTargetDisplayId();
    int sel = 0;
    for (size_t i = 0; i < m_displays.size(); ++i)
    {
        m_hdrDisplayCombo.Items().Append(box_value(m_displays[i].label));
        if (!configured.empty() && m_displays[i].deviceId == configured) sel = static_cast<int>(i) + 1;
    }
    m_hdrDisplayCombo.SelectedIndex(sel);
    m_syncingSystem = false;
}

void SettingsWindow::SyncSystemSwitches()
{
    m_syncingSystem = true;
    if (m_monitorModelCombo)
    {
        auto model = GPro::ParseMonitorModel(Config::MonitorModelOverride());
        int idx = 0;
        if (model == GPro::MonitorModel::RedmiGPro27U_2025) idx = 1;
        else if (model == GPro::MonitorModel::RedmiGPro27U_2026) idx = 2;
        else if (model == GPro::MonitorModel::RedmiGPro32U_2026) idx = 3;
        m_monitorModelCombo.SelectedIndex(idx);
    }
    if (m_detectedModelText && m_lastSnapshot.detectedModelDetail[0] != L'\0')
    {
        m_detectedModelText.Text(hstring(L"当前自动识别：" + std::wstring(m_lastSnapshot.detectedModelDetail)));
    }
    m_hdrAutoPresetSwitch.IsOn(Config::HdrAutoFollowPreset());
    m_volumeKeyModeCombo.SelectedIndex(Config::VolumeKeyCaptureMode());
    m_startupSwitch.IsOn(Startup::IsEnabled().value_or(false));
    if (m_autoUpdateSwitch) m_autoUpdateSwitch.IsOn(Config::AutoCheckUpdates());
    m_syncingSystem = false;
    RefreshDisplaysList();
}

void SettingsWindow::Show(int initialTab)
{
    SyncSystemSwitches();
    bool wasVisible = m_appWindow.IsVisible();
    if (!wasVisible)
    {
        auto adbAddr = Config::DeviceAddress().value_or(L"");
        auto lanAddr = Config::LanAddress().value_or(L"");
        m_addressField.Text(adbAddr);
        if (m_lanAddressField) m_lanAddressField.Text(lanAddr);
        if (m_installIpField)
        {
            std::wstring ipOnly = !adbAddr.empty() ? adbAddr : lanAddr;
            auto colon = ipOnly.find(L':');
            if (colon != std::wstring::npos) ipOnly = ipOnly.substr(0, colon);
            m_installIpField.Text(ipOnly);
        }
        m_tokenField.Password(Config::BleToken());
        auto mode = Config::Mode();
        int modeIdx = (mode == Config::ConnectionMode::Lan) ? 0 : (mode == Config::ConnectionMode::Bluetooth ? 1 : 2);
        m_mode.SelectedIndex(modeIdx);
        ChangeMode();
        m_errorInfo.IsOpen(false);
        m_presetInfo.IsOpen(false);
        SelectTab(initialTab);
        ResizeToContent();
        CenterOnScreen();
    }
    else
    {
        SelectTab(initialTab);
    }
    m_appWindow.Show();
    m_window.Activate();
    SetForegroundWindow(m_hwnd);
    ResizeToContent();
    if (!wasVisible) CenterOnScreen();
    else EnsureOnScreen();
}

void SettingsWindow::Hide() { m_appWindow.Hide(); }

void SettingsWindow::ResizeToContent()
{
    if (!m_root || !m_appWindow || !m_hwnd) return;
    UINT dpi = GetDpiForWindow(m_hwnd);
    double scale = dpi == 0 ? 1.0 : static_cast<double>(dpi) / 96.0;
    float widthDip = 680.0f;
    float maxH = 720.0f;
    MONITORINFO monitor{ sizeof(monitor) };
    if (GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
    {
        float workW = static_cast<float>((monitor.rcWork.right - monitor.rcWork.left) / scale - 40.0);
        float workH = static_cast<float>((monitor.rcWork.bottom - monitor.rcWork.top) / scale - 60.0);
        widthDip = std::min(widthDip, std::max(520.0f, workW));
        maxH = std::min(maxH, std::max(360.0f, workH));
    }
    m_root.Measure({ widthDip, std::numeric_limits<float>::infinity() });
    auto height = std::clamp(m_root.DesiredSize().Height, 440.0f, maxH);
    m_appWindow.ResizeClient({ static_cast<int>(std::ceil(widthDip * scale)), static_cast<int>(std::ceil(height * scale)) });
}

void SettingsWindow::CenterOnScreen()
{
    if (!m_appWindow) return;
    POINT cursor{}; GetCursorPos(&cursor);
    MONITORINFO info{ sizeof(info) };
    if (!GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &info)) return;
    auto size = m_appWindow.Size();
    int x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - size.Width) / 2;
    int y = info.rcWork.top + (info.rcWork.bottom - info.rcWork.top - size.Height) / 2;
    int maxX = std::max<int>(info.rcWork.left, info.rcWork.right - size.Width);
    int maxY = std::max<int>(info.rcWork.top, info.rcWork.bottom - size.Height);
    m_appWindow.Move({ std::clamp(x, static_cast<int>(info.rcWork.left), maxX),
                       std::clamp(y, static_cast<int>(info.rcWork.top), maxY) });
}

void SettingsWindow::EnsureOnScreen()
{
    if (!m_appWindow || !m_hwnd) return;
    MONITORINFO info{ sizeof(info) };
    if (!GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &info)) return;
    auto pos = m_appWindow.Position();
    auto size = m_appWindow.Size();
    int maxX = std::max<int>(info.rcWork.left, info.rcWork.right - size.Width);
    int maxY = std::max<int>(info.rcWork.top, info.rcWork.bottom - size.Height);
    int clampedX = std::clamp(pos.X, static_cast<int>(info.rcWork.left), maxX);
    int clampedY = std::clamp(pos.Y, static_cast<int>(info.rcWork.top), maxY);
    if (clampedX != pos.X || clampedY != pos.Y)
        m_appWindow.Move({ clampedX, clampedY });
}

void SettingsWindow::ScheduleDisplayRelayout()
{
    if (m_relayoutPending) return;
    auto dq = m_window ? m_window.DispatcherQueue() : nullptr;
    if (!dq) return;
    m_relayoutPending = true;
    dq.TryEnqueue([this] {
        m_relayoutPending = false;
        RelayoutForDisplayChange();
    });
}

void SettingsWindow::RelayoutForDisplayChange()
{
    if (!m_appWindow || !m_hwnd || !IsVisible()) return;
    ResizeToContent();
    EnsureOnScreen();
    SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (m_root) m_root.UpdateLayout();
}
