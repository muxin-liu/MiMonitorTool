#include "pch.h"

#include "MainWindow.h"

#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <limits>
#include <microsoft.ui.xaml.window.h>
#include <winrt/Microsoft.UI.Composition.SystemBackdrops.h>

#include "Config.h"
#include "Log.h"

using namespace winrt;
using namespace winrt::Microsoft::UI;
using namespace winrt::Microsoft::UI::Dispatching;
using namespace winrt::Microsoft::UI::Windowing;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Controls::Primitives;
using namespace winrt::Microsoft::UI::Xaml::Media;

using XamlEllipse   = winrt::Microsoft::UI::Xaml::Shapes::Ellipse;
using XamlRectangle = winrt::Microsoft::UI::Xaml::Shapes::Rectangle;

namespace
{
    bool DebugNoAutoHide()
    {
        wchar_t value[8]{};
        DWORD length = GetEnvironmentVariableW(L"GPRO_NO_AUTO_HIDE", value, static_cast<DWORD>(std::size(value)));
        return length > 0 && value[0] == L'1';
    }

    Thumb FindThumbInTree(DependencyObject const& node)
    {
        int count = VisualTreeHelper::GetChildrenCount(node);
        for (int i = 0; i < count; ++i)
        {
            auto child = VisualTreeHelper::GetChild(node, i);
            if (auto thumb = child.try_as<Thumb>()) return thumb;
            if (auto nested = FindThumbInTree(child)) return nested;
        }
        return nullptr;
    }

    std::wstring FormatInt(double v) { return std::to_wstring(static_cast<int>(std::lround(v))); }

    void AddColumn(Grid const& grid, GridUnitType type, double value)
    {
        ColumnDefinition def;
        def.Width(GridLength{ value, type });
        grid.ColumnDefinitions().Append(def);
    }

    void AddRow(Grid const& grid, GridUnitType type, double value)
    {
        RowDefinition def;
        def.Height(GridLength{ value, type });
        grid.RowDefinitions().Append(def);
    }

    constexpr int kColorTempValues[]    = { 0, 1, 2, 8, 3 };
    constexpr int kGamutValues[]        = { 0, 3, 6, 4, 5, 7 };
    constexpr int kResponseValues[]     = { 1, 2, 3 };
    constexpr int kMemcValues[]         = { 0, 1, 2, 3 };
    constexpr int kHdrToneValues[]      = { 0, 1, 2, 3 };
    constexpr int kBlackStretchValues[] = { 0, 1, 2, 3 };
    constexpr int kCrosshairValues[]    = { 0, 1, 2, 3, 4, 5 };
    constexpr int kSniperValues[]       = { 0, 1, 3, 5, 7, 10 };
    constexpr int kFpsValues[]          = { 0, 1, 2 };
    constexpr int kTimerValues[]        = { 0, 60, 300, 1800, 3600 };

    template<size_t N>
    int IndexOfValue(int const (&arr)[N], int value)
    {
        for (size_t i = 0; i < N; ++i) if (arr[i] == value) return static_cast<int>(i);
        return 0;
    }

    // 统一无框下拉控件：右侧内嵌精简选项框，匹配 Miuix Settings 行视觉
    ComboBox CreateCompactCombo(std::vector<std::wstring> const& labels)
    {
        ComboBox cb;
        cb.FontFamily(Ui::BodyFont());
        cb.FontSize(12);
        cb.MinWidth(116);
        cb.HorizontalAlignment(HorizontalAlignment::Right);
        cb.VerticalAlignment(VerticalAlignment::Center);
        cb.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
        for (auto const& l : labels) cb.Items().Append(box_value(l));
        return cb;
    }

    ToggleSwitch CreateCompactSwitch()
    {
        ToggleSwitch sw;
        sw.FontFamily(Ui::BodyFont());
        sw.OnContent(box_value(L""));
        sw.OffContent(box_value(L""));
        sw.MinWidth(0);
        sw.HorizontalAlignment(HorizontalAlignment::Right);
        sw.VerticalAlignment(VerticalAlignment::Center);
        return sw;
    }
}

MainWindow::MainWindow(TrayProtocol::Snapshot const& state, SendCommand send, SendParam sendParam)
    : m_state(state), m_send(std::move(send)), m_sendParam(std::move(sendParam))
{
    m_dark = !Ui::SystemUsesLightTheme();
    m_palette = Ui::Palette(m_dark);

    m_window = Window();
    m_window.Title(L"GProControl");
    m_appWindow = m_window.AppWindow();
    check_hresult(m_window.as<IWindowNative>()->get_WindowHandle(&m_hwnd));

    SetupWindow();
    BuildUi();
    CreateCommitTimers();
    WireSliders();
    ApplyPalette();
    SelectTab(0);
    ResizeToFitContent();
}

MainWindow::~MainWindow()
{
    if (m_hwnd)
    {
        RemoveWindowSubclass(m_hwnd, &MainWindow::FrameSubclassProc, 1);
        m_hwnd = nullptr;
    }
}

LRESULT CALLBACK MainWindow::FrameSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR subclassId, DWORD_PTR refData)
{
    if (message == WM_NCCALCSIZE) return 0;
    if (message == WM_NCDESTROY)
    {
        RemoveWindowSubclass(window, &MainWindow::FrameSubclassProc, subclassId);
        return DefSubclassProc(window, message, wParam, lParam);
    }
    LRESULT result = DefSubclassProc(window, message, wParam, lParam);
    if (refData && (message == WM_DISPLAYCHANGE || message == WM_DPICHANGED ||
        (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA)))
    {
        reinterpret_cast<MainWindow*>(refData)->ScheduleDisplayRelayout();
    }
    return result;
}

void MainWindow::SetupWindow()
{
    if (!m_appWindow || !m_hwnd) return;
    if (auto presenter = m_appWindow.Presenter().try_as<OverlappedPresenter>())
    {
        presenter.SetBorderAndTitleBar(false, false);
        presenter.IsResizable(false);
        presenter.IsMaximizable(false);
        presenter.IsMinimizable(false);
        presenter.IsAlwaysOnTop(true);
    }

    LONG_PTR exStyle = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
    if (DebugNoAutoHide()) exStyle = (exStyle | WS_EX_APPWINDOW) & ~WS_EX_TOOLWINDOW;
    else exStyle = (exStyle | WS_EX_TOOLWINDOW) & ~WS_EX_APPWINDOW;
    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, exStyle);
    check_bool(SetWindowSubclass(m_hwnd, &MainWindow::FrameSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this)));
    check_bool(SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED));

    DWORD corner = DWMWCP_ROUND;
    m_dwmCorners = SUCCEEDED(DwmSetWindowAttribute(m_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner)));
    COLORREF borderColor = DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(m_hwnd, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));

    m_appWindow.Closing([this](auto const&, AppWindowClosingEventArgs const& args) {
        args.Cancel(true);
        HidePanel();
    });
    m_window.Activated([this](auto const&, WindowActivatedEventArgs const& args) {
        if (args.WindowActivationState() == WindowActivationState::Deactivated && !DebugNoAutoHide())
            HidePanel();
    });
    m_window.SystemBackdrop(DesktopAcrylicBackdrop());
}

void MainWindow::BuildUi()
{
    m_root = Grid();
    m_panelRoot = Border();
    m_panelRoot.BorderThickness(Thickness{ 1, 1, 1, 1 });

    Grid layout;
    AddRow(layout, GridUnitType::Auto, 0); // Header + Primary Tabs
    AddRow(layout, GridUnitType::Star, 1); // Scrollable Tab Content
    AddRow(layout, GridUnitType::Auto, 0); // Footer
    m_panelRoot.Child(layout);

    // ===== 顶部状态行 + 更新横幅 + 一级胶囊导航 =====
    m_topArea = StackPanel();
    m_topArea.Spacing(10);
    m_topArea.Padding(Thickness{ 16, 15, 16, 10 });

    Grid header;
    header.ColumnSpacing(9);
    AddColumn(header, GridUnitType::Auto, 0);
    AddColumn(header, GridUnitType::Star, 1);
    AddColumn(header, GridUnitType::Auto, 0);

    m_statusDotRing = Border();
    m_statusDotRing.Width(16);
    m_statusDotRing.Height(16);
    m_statusDotRing.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
    m_statusDotRing.VerticalAlignment(VerticalAlignment::Center);
    m_statusDot = XamlEllipse();
    m_statusDot.Width(8);
    m_statusDot.Height(8);
    m_statusDot.HorizontalAlignment(HorizontalAlignment::Center);
    m_statusDot.VerticalAlignment(VerticalAlignment::Center);
    m_statusDotRing.Child(m_statusDot);
    header.Children().Append(m_statusDotRing);

    StackPanel statusLines;
    statusLines.Spacing(1);
    statusLines.VerticalAlignment(VerticalAlignment::Center);
    m_statusText = TextBlock();
    m_statusText.FontFamily(Ui::BodyFont());
    m_statusText.FontSize(13);
    m_statusText.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_statusText.TextTrimming(TextTrimming::CharacterEllipsis);
    statusLines.Children().Append(m_statusText);

    m_statusMeta = TextBlock();
    m_statusMeta.FontFamily(Ui::BodyFont());
    m_statusMeta.FontSize(11);
    m_statusMeta.TextTrimming(TextTrimming::CharacterEllipsis);
    m_mutedTexts.push_back(m_statusMeta);
    statusLines.Children().Append(m_statusMeta);
    Grid::SetColumn(statusLines, 1);
    header.Children().Append(statusLines);

    StackPanel rightBadgeSlot;
    rightBadgeSlot.Orientation(Orientation::Horizontal);
    rightBadgeSlot.VerticalAlignment(VerticalAlignment::Center);

    m_hdrBadge = Border();
    m_hdrBadge.CornerRadius(CornerRadius{ 999, 999, 999, 999 });
    m_hdrBadge.Padding(Thickness{ 9, 3, 9, 3 });
    m_hdrBadge.VerticalAlignment(VerticalAlignment::Center);
    m_hdrBadgeText = TextBlock();
    m_hdrBadgeText.FontFamily(Ui::BodyFont());
    m_hdrBadgeText.FontSize(10);
    m_hdrBadgeText.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
    m_hdrBadgeText.Text(L"SDR");
    m_hdrBadge.Child(m_hdrBadgeText);
    rightBadgeSlot.Children().Append(m_hdrBadge);

    m_configureButton = Button();
    StackPanel cfgContent;
    cfgContent.Orientation(Orientation::Horizontal);
    cfgContent.Spacing(4);
    cfgContent.Children().Append(Ui::Icon(L"\uE713", 12));
    TextBlock cfgLbl;
    cfgLbl.Text(L"去设置");
    cfgLbl.FontFamily(Ui::BodyFont());
    cfgLbl.FontSize(11);
    cfgLbl.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    cfgContent.Children().Append(cfgLbl);
    m_configureButton.Content(cfgContent);
    m_configureButton.Padding(Thickness{ 10, 4, 10, 4 });
    m_configureButton.MinHeight(26);
    m_configureButton.Visibility(Visibility::Collapsed);
    m_configureButton.Click([this](auto const&, auto const&) { OpenSettings(false); });
    rightBadgeSlot.Children().Append(m_configureButton);

    Grid::SetColumn(rightBadgeSlot, 2);
    header.Children().Append(rightBadgeSlot);
    m_topArea.Children().Append(header);

    // 柔和蓝色更新横幅
    m_updateBanner = Border();
    m_updateBanner.CornerRadius(CornerRadius{ 12, 12, 12, 12 });
    m_updateBanner.BorderThickness(Thickness{ 1, 1, 1, 1 });
    m_updateBanner.Padding(Thickness{ 10, 7, 8, 7 });
    m_updateBanner.Visibility(Visibility::Collapsed);

    Grid bannerGrid;
    bannerGrid.ColumnSpacing(6);
    AddColumn(bannerGrid, GridUnitType::Auto, 0);
    AddColumn(bannerGrid, GridUnitType::Star, 1);
    AddColumn(bannerGrid, GridUnitType::Auto, 0);
    AddColumn(bannerGrid, GridUnitType::Auto, 0);

    m_updateBannerIcon = Ui::Icon(L"\uE896", 13);
    bannerGrid.Children().Append(m_updateBannerIcon);

    m_updateBannerText = TextBlock();
    m_updateBannerText.FontFamily(Ui::BodyFont());
    m_updateBannerText.FontSize(11.5);
    m_updateBannerText.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_updateBannerText.VerticalAlignment(VerticalAlignment::Center);
    m_updateBannerText.TextTrimming(TextTrimming::CharacterEllipsis);
    Grid::SetColumn(m_updateBannerText, 1);
    bannerGrid.Children().Append(m_updateBannerText);

    m_updateDownloadBtn = Button();
    m_updateDownloadBtn.Content(box_value(L"下载"));
    m_updateDownloadBtn.FontFamily(Ui::BodyFont());
    m_updateDownloadBtn.FontSize(11);
    m_updateDownloadBtn.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_updateDownloadBtn.Padding(Thickness{ 9, 3, 9, 3 });
    m_updateDownloadBtn.MinHeight(24);
    m_updateDownloadBtn.Click([this](auto const&, auto const&) {
        std::wstring url = m_state.updateUrl[0] ? std::wstring(m_state.updateUrl)
                                                : L"https://github.com/lingjiameng/MiMonitorTool/releases";
        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    Grid::SetColumn(m_updateDownloadBtn, 2);
    bannerGrid.Children().Append(m_updateDownloadBtn);

    m_updateIgnoreBtn = Button();
    m_updateIgnoreBtn.Content(box_value(L"忽略"));
    m_updateIgnoreBtn.FontFamily(Ui::BodyFont());
    m_updateIgnoreBtn.FontSize(11);
    m_updateIgnoreBtn.Padding(Thickness{ 7, 3, 7, 3 });
    m_updateIgnoreBtn.MinHeight(24);
    m_updateIgnoreBtn.Click([this](auto const&, auto const&) {
        if (m_send) m_send(TrayProtocol::Command::IgnoreUpdate, 0);
    });
    Grid::SetColumn(m_updateIgnoreBtn, 3);
    bannerGrid.Children().Append(m_updateIgnoreBtn);

    m_updateBanner.Child(bannerGrid);
    m_topArea.Children().Append(m_updateBanner);

    // 一级 4-Tab 浮起胶囊导航轨（带 Segoe Fluent Icons 线性小图标）
    m_tabRail = Border();
    m_tabRail.CornerRadius(CornerRadius{ 14, 14, 14, 14 });
    m_tabRail.Padding(Thickness{ 4, 4, 4, 4 });

    Grid tabBar;
    tabBar.ColumnSpacing(3);
    struct TabMeta { wchar_t const* glyph; wchar_t const* title; };
    TabMeta const metas[4] = {
        { L"\uE945", L"快捷" },
        { L"\uE9E9", L"画面" },
        { L"\uE7FC", L"游戏" },
        { L"\uEA80", L"灯效" },
    };
    for (int i = 0; i < 4; ++i)
    {
        AddColumn(tabBar, GridUnitType::Star, 1);
        ToggleButton tab;
        tab.HorizontalAlignment(HorizontalAlignment::Stretch);
        tab.Padding(Thickness{ 4, 6, 4, 6 });
        tab.MinHeight(32);

        StackPanel content;
        content.Orientation(Orientation::Horizontal);
        content.Spacing(4);
        content.HorizontalAlignment(HorizontalAlignment::Center);

        FontIcon ic = Ui::Icon(metas[i].glyph, 12.5);
        TextBlock lbl;
        lbl.Text(metas[i].title);
        lbl.FontFamily(Ui::BodyFont());
        lbl.FontSize(11.5);
        lbl.VerticalAlignment(VerticalAlignment::Center);

        content.Children().Append(ic);
        content.Children().Append(lbl);
        tab.Content(content);
        tab.Click([this, i](auto const&, auto const&) { SelectTab(i); });

        Grid::SetColumn(tab, i);
        tabBar.Children().Append(tab);
        m_tabItems.push_back({ tab, ic, lbl });
    }
    m_tabRail.Child(tabBar);
    m_topArea.Children().Append(m_tabRail);
    layout.Children().Append(m_topArea);

    // ===== 中间滚动内容区 =====
    m_scroll = ScrollViewer();
    m_scroll.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
    m_scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    m_scroll.MaxHeight(540);

    m_contentHost = StackPanel();
    m_contentHost.Padding(Thickness{ 16, 4, 16, 14 });
    m_tabPanels.push_back(BuildQuickTab());
    m_tabPanels.push_back(BuildPictureTab());
    m_tabPanels.push_back(BuildGameTab());
    m_tabPanels.push_back(BuildLightRemoteTab());
    for (auto const& panel : m_tabPanels) m_contentHost.Children().Append(panel);
    m_scroll.Content(m_contentHost);
    Grid::SetRow(m_scroll, 1);
    layout.Children().Append(m_scroll);

    // ===== 轻盈底栏 =====
    m_footerWrap = StackPanel();
    XamlRectangle footerDivider;
    footerDivider.Height(1);
    m_dividers.push_back(footerDivider);
    m_footerWrap.Children().Append(footerDivider);

    Grid footer;
    footer.ColumnSpacing(4);
    AddColumn(footer, GridUnitType::Auto, 0);
    AddColumn(footer, GridUnitType::Auto, 0);
    AddColumn(footer, GridUnitType::Star, 1);
    AddColumn(footer, GridUnitType::Auto, 0);

    auto makeFooterBtn = [](wchar_t const* glyph, wchar_t const* text) {
        Button b;
        b.Padding(Thickness{ 9, 5, 9, 5 });
        b.MinHeight(30);
        StackPanel sp;
        sp.Orientation(Orientation::Horizontal);
        sp.Spacing(5);
        sp.Children().Append(Ui::Icon(glyph, 13));
        TextBlock t;
        t.Text(text);
        t.FontFamily(Ui::BodyFont());
        t.FontSize(12);
        t.VerticalAlignment(VerticalAlignment::Center);
        sp.Children().Append(t);
        b.Content(sp);
        return b;
    };

    m_footerSettingsBtn = makeFooterBtn(L"\uE713", L"设置与预设");
    m_footerSettingsBtn.Click([this](auto const&, auto const&) { OpenSettings(false); });
    footer.Children().Append(m_footerSettingsBtn);

    m_footerRefreshBtn = makeFooterBtn(L"\uE72C", L"刷新");
    m_footerRefreshBtn.Click([this](auto const&, auto const&) { m_send(TrayProtocol::Command::RefreshFull, 0); });
    Grid::SetColumn(m_footerRefreshBtn, 1);
    footer.Children().Append(m_footerRefreshBtn);

    m_footerExitBtn = makeFooterBtn(L"\uE7E8", L"退出");
    m_footerExitBtn.Click([this](auto const&, auto const&) { if (OnExit) OnExit(); });
    Grid::SetColumn(m_footerExitBtn, 3);
    footer.Children().Append(m_footerExitBtn);

    m_footerSurface = Border();
    m_footerSurface.Padding(Thickness{ 12, 9, 12, 11 });
    m_footerSurface.Child(footer);
    m_footerWrap.Children().Append(m_footerSurface);
    Grid::SetRow(m_footerWrap, 2);
    layout.Children().Append(m_footerWrap);

    m_root.Children().Append(m_panelRoot);
    m_window.Content(m_root);

    m_root.Loaded([this](auto const&, auto const&) {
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
        UpdateCapsuleVisual(false);
        UpdateCapsuleVisual(true);
    });
    m_root.ActualThemeChanged([this](auto const&, auto const&) {
        m_dark = !Ui::SystemUsesLightTheme();
        m_palette = Ui::Palette(m_dark);
        ApplyPalette();
    });
}

Grid MainWindow::BuildOptionRow(
    std::vector<std::pair<int, std::wstring>> const& items,
    std::vector<OptionButton>& storage,
    std::function<void(int)> onSelect)
{
    Grid row;
    row.ColumnSpacing(6);
    for (size_t i = 0; i < items.size(); ++i)
    {
        AddColumn(row, GridUnitType::Star, 1);
        ToggleButton btn;
        btn.Content(box_value(items[i].second));
        btn.FontFamily(Ui::BodyFont());
        btn.FontSize(12);
        btn.HorizontalAlignment(HorizontalAlignment::Stretch);
        btn.Padding(Thickness{ 4, 6, 4, 6 });
        btn.MinHeight(31);
        int val = items[i].first;
        btn.Click([this, onSelect, val](auto const&, auto const&) {
            if (!m_syncingControls && onSelect) onSelect(val);
        });
        Grid::SetColumn(btn, static_cast<int>(i));
        row.Children().Append(btn);
        storage.push_back({ val, btn, false });
    }
    return row;
}

StackPanel MainWindow::BuildQuickTab()
{
    StackPanel tab;
    tab.Spacing(11);

    // 预设组标题 + 快捷胶囊操作
    Grid presetHeader;
    presetHeader.ColumnSpacing(5);
    presetHeader.Margin(Thickness{ 5, 2, 0, -3 });
    AddColumn(presetHeader, GridUnitType::Star, 1);
    AddColumn(presetHeader, GridUnitType::Auto, 0);
    AddColumn(presetHeader, GridUnitType::Auto, 0);
    AddColumn(presetHeader, GridUnitType::Auto, 0);

    TextBlock presetTitle;
    presetTitle.Text(L"预设组");
    presetTitle.FontFamily(Ui::BodyFont());
    presetTitle.FontSize(11.5);
    presetTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    presetTitle.VerticalAlignment(VerticalAlignment::Center);
    m_mutedTexts.push_back(presetTitle);
    presetHeader.Children().Append(presetTitle);

    auto makeChip = [](wchar_t const* text, bool withPlus = false) {
        Button b;
        b.Padding(Thickness{ 9, 3, 9, 3 });
        b.MinHeight(24);
        if (withPlus)
        {
            StackPanel sp;
            sp.Orientation(Orientation::Horizontal);
            sp.Spacing(3);
            sp.Children().Append(Ui::Icon(L"\uE710", 10));
            TextBlock t;
            t.Text(text);
            t.FontFamily(Ui::BodyFont());
            t.FontSize(11);
            t.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            sp.Children().Append(t);
            b.Content(sp);
        }
        else
        {
            b.Content(box_value(text));
            b.FontFamily(Ui::BodyFont());
            b.FontSize(11);
        }
        return b;
    };

    m_restoreBaselineBtn = makeChip(L"还原");
    m_restoreBaselineBtn.Visibility(Visibility::Collapsed);
    m_restoreBaselineBtn.Click([this](auto const&, auto const&) {
        m_send(TrayProtocol::Command::RestoreBaseline, 0);
    });
    Grid::SetColumn(m_restoreBaselineBtn, 1);
    presetHeader.Children().Append(m_restoreBaselineBtn);

    m_savePresetBtn = makeChip(L"保存当前", true);
    m_savePresetBtn.Click([this](auto const&, auto const&) {
        if (OnCapturePreset) OnCapturePreset("自定义预设");
    });
    Grid::SetColumn(m_savePresetBtn, 2);
    presetHeader.Children().Append(m_savePresetBtn);

    m_managePresetBtn = makeChip(L"管理");
    m_managePresetBtn.Click([this](auto const&, auto const&) { OpenSettings(true); });
    Grid::SetColumn(m_managePresetBtn, 3);
    presetHeader.Children().Append(m_managePresetBtn);
    tab.Children().Append(presetHeader);

    // 2×2 大圆角预设磁贴网格
    m_presetGrid = Grid();
    m_presetGrid.ColumnSpacing(9);
    m_presetGrid.RowSpacing(9);
    AddColumn(m_presetGrid, GridUnitType::Star, 1);
    AddColumn(m_presetGrid, GridUnitType::Star, 1);
    tab.Children().Append(m_presetGrid);

    // 亮度与音量（HyperOS 42px 粗胶囊一体滑条卡片）
    auto slTitle = Ui::SmallTitle(L"亮度与音量", m_palette);
    m_mutedTexts.push_back(slTitle);
    tab.Children().Append(slTitle);

    Border capsuleCard = Ui::Card(m_palette, Thickness{ 12, 12, 12, 12 }, 17.0);
    m_cards.push_back(capsuleCard);
    StackPanel capsuleStack;
    capsuleStack.Spacing(9);
    capsuleStack.Children().Append(BuildBacklightCapsule());
    capsuleStack.Children().Append(BuildVolumeCapsule());
    capsuleCard.Child(capsuleStack);
    tab.Children().Append(capsuleCard);

    return tab;
}

Border MainWindow::BuildBacklightCapsule()
{
    m_backlightCapsule = Border();
    m_backlightCapsule.Height(42);
    m_backlightCapsule.CornerRadius(CornerRadius{ 14, 14, 14, 14 });
    m_backlightCapsule.BorderThickness(Thickness{ 1, 1, 1, 1 });
    m_backlightCapsule.SizeChanged([this](auto const&, auto const&) { UpdateCapsuleVisual(false); });

    Grid layers;

    m_backlightFill = Border();
    m_backlightFill.CornerRadius(CornerRadius{ 13, 13, 13, 13 });
    m_backlightFill.HorizontalAlignment(HorizontalAlignment::Left);
    m_backlightFill.VerticalAlignment(VerticalAlignment::Stretch);
    m_backlightFill.Width(0);
    layers.Children().Append(m_backlightFill);

    Grid content;
    content.IsHitTestVisible(false);
    content.Margin(Thickness{ 12, 0, 13, 0 });
    AddColumn(content, GridUnitType::Auto, 0);
    AddColumn(content, GridUnitType::Auto, 0);
    AddColumn(content, GridUnitType::Star, 1);
    AddColumn(content, GridUnitType::Auto, 0);
    content.ColumnSpacing(7);

    m_backlightIcon = Ui::Icon(L"\uE706", 15.5);
    content.Children().Append(m_backlightIcon);

    m_backlightLabel = TextBlock();
    m_backlightLabel.Text(L"亮度");
    m_backlightLabel.FontFamily(Ui::BodyFont());
    m_backlightLabel.FontSize(12);
    m_backlightLabel.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
    m_backlightLabel.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(m_backlightLabel, 1);
    content.Children().Append(m_backlightLabel);

    m_backlightValue = TextBlock();
    m_backlightValue.FontFamily(Ui::BodyFont());
    m_backlightValue.FontSize(13);
    m_backlightValue.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
    m_backlightValue.TextAlignment(TextAlignment::Right);
    m_backlightValue.VerticalAlignment(VerticalAlignment::Center);
    m_backlightValue.Text(L"0");
    Grid::SetColumn(m_backlightValue, 3);
    content.Children().Append(m_backlightValue);
    layers.Children().Append(content);

    // 顶层透明交互 Slider（保留原有拖动与防抖提交流程）
    m_backlightSlider = Slider();
    m_backlightSlider.Minimum(1);
    m_backlightSlider.Maximum(100);
    m_backlightSlider.StepFrequency(1);
    m_backlightSlider.IsThumbToolTipEnabled(false);
    m_backlightSlider.Opacity(0.01);
    m_backlightSlider.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_backlightSlider.VerticalAlignment(VerticalAlignment::Stretch);
    m_backlightSlider.MinHeight(42);
    layers.Children().Append(m_backlightSlider);

    m_backlightCapsule.Child(layers);
    return m_backlightCapsule;
}

Border MainWindow::BuildVolumeCapsule()
{
    m_volumeCapsule = Border();
    m_volumeCapsule.Height(42);
    m_volumeCapsule.CornerRadius(CornerRadius{ 14, 14, 14, 14 });
    m_volumeCapsule.BorderThickness(Thickness{ 1, 1, 1, 1 });
    m_volumeCapsule.SizeChanged([this](auto const&, auto const&) { UpdateCapsuleVisual(true); });

    Grid layers;

    m_volumeFill = Border();
    m_volumeFill.CornerRadius(CornerRadius{ 13, 13, 13, 13 });
    m_volumeFill.HorizontalAlignment(HorizontalAlignment::Left);
    m_volumeFill.VerticalAlignment(VerticalAlignment::Stretch);
    m_volumeFill.Width(0);
    layers.Children().Append(m_volumeFill);

    Grid content;
    content.IsHitTestVisible(false);
    content.Margin(Thickness{ 44, 0, 13, 0 });
    AddColumn(content, GridUnitType::Auto, 0);
    AddColumn(content, GridUnitType::Star, 1);
    AddColumn(content, GridUnitType::Auto, 0);

    m_volumeLabel = TextBlock();
    m_volumeLabel.Text(L"音量");
    m_volumeLabel.FontFamily(Ui::BodyFont());
    m_volumeLabel.FontSize(12);
    m_volumeLabel.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
    m_volumeLabel.VerticalAlignment(VerticalAlignment::Center);
    content.Children().Append(m_volumeLabel);

    m_volumeValue = TextBlock();
    m_volumeValue.FontFamily(Ui::BodyFont());
    m_volumeValue.FontSize(13);
    m_volumeValue.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
    m_volumeValue.TextAlignment(TextAlignment::Right);
    m_volumeValue.VerticalAlignment(VerticalAlignment::Center);
    m_volumeValue.Text(L"0");
    Grid::SetColumn(m_volumeValue, 2);
    content.Children().Append(m_volumeValue);
    layers.Children().Append(content);

    // 顶层透明交互 Slider，左留 40px 给静音按钮点击
    m_volumeSlider = Slider();
    m_volumeSlider.Minimum(0);
    m_volumeSlider.Maximum(100);
    m_volumeSlider.StepFrequency(1);
    m_volumeSlider.IsThumbToolTipEnabled(false);
    m_volumeSlider.Opacity(0.01);
    m_volumeSlider.Margin(Thickness{ 40, 0, 0, 0 });
    m_volumeSlider.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_volumeSlider.VerticalAlignment(VerticalAlignment::Stretch);
    m_volumeSlider.MinHeight(42);
    layers.Children().Append(m_volumeSlider);

    m_volumeIcon = Ui::Icon(L"\uE767", 15.5);
    m_muteButton = Button();
    m_muteButton.Background(Ui::Brush(Ui::Rgba(0, 0, 0, 0)));
    m_muteButton.BorderThickness(Thickness{ 0, 0, 0, 0 });
    m_muteButton.Padding(Thickness{ 0, 0, 0, 0 });
    m_muteButton.Width(32);
    m_muteButton.Height(32);
    m_muteButton.Margin(Thickness{ 5, 0, 0, 0 });
    m_muteButton.CornerRadius(CornerRadius{ 9, 9, 9, 9 });
    m_muteButton.HorizontalAlignment(HorizontalAlignment::Left);
    m_muteButton.VerticalAlignment(VerticalAlignment::Center);
    m_muteButton.Content(m_volumeIcon);
    m_muteButton.Click([this](auto const&, auto const&) { m_send(TrayProtocol::Command::ToggleMute, 0); });
    layers.Children().Append(m_muteButton);

    m_volumeCapsule.Child(layers);
    return m_volumeCapsule;
}

void MainWindow::UpdateCapsuleVisual(bool volume)
{
    auto const& capsule = volume ? m_volumeCapsule : m_backlightCapsule;
    auto const& fill    = volume ? m_volumeFill    : m_backlightFill;
    auto const& slider  = volume ? m_volumeSlider  : m_backlightSlider;
    auto const& icon    = volume ? m_volumeIcon    : m_backlightIcon;
    auto const& label   = volume ? m_volumeLabel   : m_backlightLabel;
    auto const& valTxt  = volume ? m_volumeValue   : m_backlightValue;
    if (!capsule || !fill || !slider) return;

    capsule.Background(Ui::Brush(m_palette.CapsuleTrack));
    capsule.BorderBrush(Ui::Brush(m_palette.Outline));

    double minV = slider.Minimum();
    double maxV = std::max(minV + 1.0, slider.Maximum());
    double curV = std::clamp(slider.Value(), minV, maxV);
    bool muted = volume && m_state.monitor.muted;
    double ratio = muted ? 0.0 : (curV - minV) / (maxV - minV);

    double totalW = capsule.ActualWidth();
    if (totalW <= 1.0) totalW = 326.0;
    double innerW = std::max(0.0, totalW - 2.0);
    double fillW = muted ? 0.0 : std::max(0.0, std::min(innerW, innerW * ratio));
    fill.Width(fillW);
    fill.Background(Ui::Brush(muted ? m_palette.CapsuleMutedFill : m_palette.Accent));

    auto white = Ui::Brush(Ui::Rgb(0xFF, 0xFF, 0xFF));
    auto darkFg = Ui::Brush(m_palette.PrimaryText);
    auto secFg = Ui::Brush(m_palette.SecondaryText);

    if (icon) icon.Foreground((!muted && ratio >= 0.11) ? white : darkFg);
    if (label) label.Foreground((!muted && ratio >= 0.25) ? white : secFg);
    if (valTxt) valTxt.Foreground((!muted && ratio >= 0.89) ? white : darkFg);
}

void MainWindow::RebuildPresetCards()
{
    m_presetGrid.Children().Clear();
    m_presetGrid.RowDefinitions().Clear();
    m_presetCards.clear();

    std::vector<GPro::PresetGroup const*> visible;
    for (auto const& p : m_presetStore.Presets())
        if (p.showInQuickPanel) visible.push_back(&p);

    int rows = static_cast<int>((visible.size() + 1) / 2);
    for (int r = 0; r < rows; ++r) AddRow(m_presetGrid, GridUnitType::Auto, 0);

    for (size_t i = 0; i < visible.size(); ++i)
    {
        auto const& p = *visible[i];
        ToggleButton btn;
        btn.MinHeight(58);
        btn.HorizontalAlignment(HorizontalAlignment::Stretch);
        btn.HorizontalContentAlignment(HorizontalAlignment::Left);
        btn.Padding(Thickness{ 11, 10, 10, 10 });
        btn.CornerRadius(CornerRadius{ 16, 16, 16, 16 });
        btn.BorderThickness(Thickness{ 1, 1, 1, 1 });

        StackPanel inner;
        inner.Orientation(Orientation::Horizontal);
        inner.Spacing(10);
        inner.VerticalAlignment(VerticalAlignment::Center);

        Border iconBox;
        iconBox.Width(34);
        iconBox.Height(34);
        iconBox.CornerRadius(CornerRadius{ 11, 11, 11, 11 });
        FontIcon ic = Ui::Icon(
            p.id == "fps_game" ? L"\uE7FC" : p.id == "cinema" ? L"\uE714" : p.id == "night" ? L"\uE708" : L"\uE7F4",
            15.5);
        ic.HorizontalAlignment(HorizontalAlignment::Center);
        iconBox.Child(ic);
        inner.Children().Append(iconBox);

        StackPanel txts;
        txts.Spacing(1);
        txts.VerticalAlignment(VerticalAlignment::Center);

        TextBlock name;
        name.Text(Config::Utf8ToWide(p.name));
        name.FontFamily(Ui::BodyFont());
        name.FontSize(13);
        name.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        name.TextTrimming(TextTrimming::CharacterEllipsis);
        txts.Children().Append(name);

        TextBlock hk;
        hk.FontFamily(Ui::BodyFont());
        hk.FontSize(10.5);
        if (!p.hotkey.Empty())
            hk.Text(Config::Utf8ToWide(p.hotkey.FormatUtf8()));
        else
            hk.Text(L"点击切换");
        txts.Children().Append(hk);

        inner.Children().Append(txts);
        btn.Content(inner);

        std::wstring tip = Config::Utf8ToWide(p.name);
        if (!p.hotkey.Empty()) tip += L" (" + Config::Utf8ToWide(p.hotkey.FormatUtf8()) + L")";
        ToolTipService::SetToolTip(btn, box_value(tip));

        std::string id = p.id;
        btn.Click([this, id](auto const&, auto const&) {
            if (!m_syncingControls && OnApplyPreset) OnApplyPreset(id);
        });

        Grid::SetRow(btn, static_cast<int>(i / 2));
        Grid::SetColumn(btn, static_cast<int>(i % 2));
        m_presetGrid.Children().Append(btn);
        m_presetCards.push_back({ id, btn, iconBox, ic, name, hk });
    }
    RefreshPresetCardStyles();
}

void MainWindow::RefreshPresetCardStyles()
{
    std::string activeId(m_state.activePresetId, strnlen(m_state.activePresetId, sizeof(m_state.activePresetId)));
    for (auto const& card : m_presetCards)
    {
        bool active = (card.id == activeId);
        Ui::SetToggleBrushes(
            card.button,
            m_palette.CardBackground,
            m_palette.ControlFill,
            m_palette.PrimaryText,
            m_palette.CardBorder,
            m_palette.AccentFill,
            m_palette.AccentText,
            m_palette.AccentBorder,
            active);
        if (card.iconBox) card.iconBox.Background(Ui::Brush(active ? m_palette.Accent : m_palette.ControlFill));
        if (card.icon) card.icon.Foreground(Ui::Brush(active ? Ui::Rgb(0xFF, 0xFF, 0xFF) : m_palette.SecondaryText));
        if (card.nameText) card.nameText.Foreground(Ui::Brush(active ? m_palette.AccentText : m_palette.PrimaryText));
        if (card.hotkeyText) card.hotkeyText.Foreground(Ui::Brush(m_palette.MutedText));
    }
}

Grid MainWindow::BuildFineSliderRow(std::wstring const& label, std::string const& key, int minVal, int maxVal, int defaultVal)
{
    Grid row;
    row.ColumnSpacing(10);
    row.Margin(Thickness{ 14, 7, 14, 7 });
    AddColumn(row, GridUnitType::Pixel, 60);
    AddColumn(row, GridUnitType::Star, 1);
    AddColumn(row, GridUnitType::Pixel, 28);

    TextBlock lbl;
    lbl.Text(label);
    lbl.FontFamily(Ui::BodyFont());
    lbl.FontSize(12);
    lbl.VerticalAlignment(VerticalAlignment::Center);
    m_secondaryTexts.push_back(lbl);
    row.Children().Append(lbl);

    Slider slider;
    slider.Minimum(minVal);
    slider.Maximum(maxVal);
    slider.StepFrequency(1);
    slider.Value(defaultVal);
    slider.IsThumbToolTipEnabled(false);
    slider.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(slider, 1);
    row.Children().Append(slider);

    TextBlock valTxt;
    valTxt.Text(std::to_wstring(defaultVal));
    valTxt.FontFamily(Ui::BodyFont());
    valTxt.FontSize(12);
    valTxt.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    valTxt.TextAlignment(TextAlignment::Right);
    valTxt.VerticalAlignment(VerticalAlignment::Center);
    m_secondaryTexts.push_back(valTxt);
    Grid::SetColumn(valTxt, 2);
    row.Children().Append(valTxt);

    slider.ValueChanged([this, key, valTxt](auto const&, RangeBaseValueChangedEventArgs const& args) {
        int v = static_cast<int>(std::lround(args.NewValue()));
        valTxt.Text(std::to_wstring(v));
        if (!m_syncingControls) ScheduleDebouncedParam(key, v);
    });

    m_fineSliders.push_back({ key, slider, valTxt });
    return row;
}

StackPanel MainWindow::BuildPictureTab()
{
    StackPanel tab;
    tab.Spacing(10);

    auto makePrefRow = [this](wchar_t const* title, FrameworkElement const& control) {
        Grid row;
        row.Margin(Thickness{ 14, 9, 14, 9 });
        row.ColumnSpacing(12);
        AddColumn(row, GridUnitType::Star, 1);
        AddColumn(row, GridUnitType::Auto, 0);
        TextBlock lbl;
        lbl.Text(title);
        lbl.FontFamily(Ui::BodyFont());
        lbl.FontSize(13);
        lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
        lbl.VerticalAlignment(VerticalAlignment::Center);
        m_primaryTexts.push_back(lbl);
        row.Children().Append(lbl);
        Grid::SetColumn(control, 1);
        row.Children().Append(control);
        return row;
    };

    auto pushDiv = [this](StackPanel const& parent) {
        auto d = Ui::InsetDivider(m_palette, 14.0);
        m_dividers.push_back(d);
        parent.Children().Append(d);
    };

    // 卡片 1：模式与控光
    Grid modeHead;
    modeHead.Margin(Thickness{ 5, 2, 4, -4 });
    AddColumn(modeHead, GridUnitType::Star, 1);
    AddColumn(modeHead, GridUnitType::Auto, 0);
    TextBlock modeGroupLbl;
    modeGroupLbl.Text(L"模式与控光");
    modeGroupLbl.FontFamily(Ui::BodyFont());
    modeGroupLbl.FontSize(11.5);
    modeGroupLbl.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_mutedTexts.push_back(modeGroupLbl);
    modeHead.Children().Append(modeGroupLbl);

    m_sceneLabel = TextBlock();
    m_sceneLabel.FontFamily(Ui::BodyFont());
    m_sceneLabel.FontSize(11);
    m_sceneLabel.Text(L"--");
    m_mutedTexts.push_back(m_sceneLabel);
    Grid::SetColumn(m_sceneLabel, 1);
    modeHead.Children().Append(m_sceneLabel);
    tab.Children().Append(modeHead);

    Border modeCard = Ui::Card(m_palette, Thickness{ 14, 12, 14, 12 }, 16.0);
    m_cards.push_back(modeCard);
    StackPanel modeBody;
    modeBody.Spacing(10);

    StackPanel pmGroup;
    pmGroup.Spacing(6);
    TextBlock pmLbl;
    pmLbl.Text(L"画面模式");
    pmLbl.FontFamily(Ui::BodyFont());
    pmLbl.FontSize(11.5);
    m_mutedTexts.push_back(pmLbl);
    pmGroup.Children().Append(pmLbl);
    pmGroup.Children().Append(BuildOptionRow(
        { { 14, L"标准" }, { 10, L"游戏" }, { 9, L"电影" } },
        m_picModeButtons,
        [this](int v) { m_sendParam("picture_mode", v); }));
    modeBody.Children().Append(pmGroup);

    StackPanel ldGroup;
    ldGroup.Spacing(6);
    TextBlock ldLbl;
    ldLbl.Text(L"精密控光（分区控光）");
    ldLbl.FontFamily(Ui::BodyFont());
    ldLbl.FontSize(11.5);
    m_mutedTexts.push_back(ldLbl);
    ldGroup.Children().Append(ldLbl);
    ldGroup.Children().Append(BuildOptionRow(
        { { 0, L"关" }, { 1, L"低" }, { 2, L"中" }, { 3, L"高" } },
        m_picLdButtons,
        [this](int v) { m_sendParam("local_dimming", v); }));
    modeBody.Children().Append(ldGroup);

    modeCard.Child(modeBody);
    tab.Children().Append(modeCard);

    // 卡片 2：色彩与动态
    auto colorTitle = Ui::SmallTitle(L"色彩与动态", m_palette);
    m_mutedTexts.push_back(colorTitle);
    tab.Children().Append(colorTitle);

    Border colorCard = Ui::Card(m_palette, Thickness{ 0, 2, 0, 2 }, 16.0);
    m_cards.push_back(colorCard);
    StackPanel colorBody;

    m_colorTempCombo = CreateCompactCombo({ L"冷色", L"标准", L"暖色", L"原色", L"自定义" });
    m_colorTempCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_colorTempCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 5) m_sendParam("color_temp", kColorTempValues[idx]);
    });
    colorBody.Children().Append(makePrefRow(L"色温", m_colorTempCombo));

    // 自定义 RGB 增益展开区（colorTemp == 3）
    m_rgbGainsSection = StackPanel();
    m_rgbGainsSection.Spacing(6);
    m_rgbGainsSection.Padding(Thickness{ 14, 4, 14, 10 });
    m_rgbGainsSection.Visibility(Visibility::Collapsed);
    auto commitRgb = [this] {
        if (!m_syncingControls)
        {
            ScheduleDebouncedRgbGains(
                static_cast<int>(m_redGainSlider.Value()),
                static_cast<int>(m_greenGainSlider.Value()),
                static_cast<int>(m_blueGainSlider.Value()));
        }
    };
    auto addGain = [&](wchar_t const* title, Slider& s) {
        s = Slider();
        s.Header(box_value(title));
        s.FontFamily(Ui::BodyFont());
        s.Minimum(524); s.Maximum(1524); s.StepFrequency(10); s.Value(1024);
        s.ValueChanged([commitRgb](auto const&, auto const&) { commitRgb(); });
        m_rgbGainsSection.Children().Append(s);
    };
    addGain(L"红增益 (524-1524)", m_redGainSlider);
    addGain(L"绿增益 (524-1524)", m_greenGainSlider);
    addGain(L"蓝增益 (524-1524)", m_blueGainSlider);
    colorBody.Children().Append(m_rgbGainsSection);

    pushDiv(colorBody);
    m_gamutCombo = CreateCompactCombo({ L"自动", L"sRGB", L"DCI-P3", L"AdobeRGB", L"BT2020", L"BT709" });
    m_gamutCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_gamutCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 6) m_sendParam("gamut", kGamutValues[idx]);
    });
    colorBody.Children().Append(makePrefRow(L"色域", m_gamutCombo));

    pushDiv(colorBody);
    m_responseCombo = CreateCompactCombo({ L"普通", L"快速", L"高速" });
    m_responseCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_responseCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 3) m_sendParam("response_time", kResponseValues[idx]);
    });
    colorBody.Children().Append(makePrefRow(L"灰阶响应", m_responseCombo));

    pushDiv(colorBody);
    m_memcCombo = CreateCompactCombo({ L"关", L"低", L"中", L"高" });
    m_memcCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_memcCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 4) m_sendParam("memc", kMemcValues[idx]);
    });
    colorBody.Children().Append(makePrefRow(L"运动补偿", m_memcCombo));

    m_hdrToneRow = Border();
    StackPanel hdrWrap;
    auto hdrDiv = Ui::InsetDivider(m_palette, 14.0);
    m_dividers.push_back(hdrDiv);
    hdrWrap.Children().Append(hdrDiv);
    m_hdrToneCombo = CreateCompactCombo({ L"HGIG", L"层次", L"动态", L"明亮" });
    m_hdrToneCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_hdrToneCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 4) m_sendParam("hdr_tone_mapping", kHdrToneValues[idx]);
    });
    hdrWrap.Children().Append(makePrefRow(L"HDR 色调映射", m_hdrToneCombo));
    m_hdrToneRow.Child(hdrWrap);
    m_hdrToneRow.Visibility(Visibility::Collapsed);
    colorBody.Children().Append(m_hdrToneRow);

    pushDiv(colorBody);
    m_lightSensorSwitch = CreateCompactSwitch();
    m_switches.push_back(m_lightSensorSwitch);
    m_lightSensorSwitch.Toggled([this](auto const&, auto const&) {
        if (!m_syncingControls) m_sendParam("light_sensor", m_lightSensorSwitch.IsOn() ? 1 : 0);
    });
    colorBody.Children().Append(makePrefRow(L"自动光感", m_lightSensorSwitch));

    m_dynDefDivider = Border();
    auto ddRect = Ui::InsetDivider(m_palette, 14.0);
    m_dividers.push_back(ddRect);
    m_dynDefDivider.Child(ddRect);
    colorBody.Children().Append(m_dynDefDivider);

    m_dynDefSwitch = CreateCompactSwitch();
    m_switches.push_back(m_dynDefSwitch);
    m_dynDefSwitch.Toggled([this](auto const&, auto const&) {
        if (!m_syncingControls) m_sendParam("dynamic_definition", m_dynDefSwitch.IsOn() ? 1 : 0);
    });
    m_dynDefRow = makePrefRow(L"动态清晰度", m_dynDefSwitch);
    colorBody.Children().Append(m_dynDefRow);

    colorCard.Child(colorBody);
    tab.Children().Append(colorCard);

    // 卡片 3：默认折叠的「进阶画质微调（5 项）」
    Border fineCard = Ui::Card(m_palette, Thickness{ 0, 0, 0, 0 }, 16.0);
    m_cards.push_back(fineCard);
    StackPanel fineWrap;

    m_fineHeaderBtn = Button();
    m_fineHeaderBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_fineHeaderBtn.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    m_fineHeaderBtn.Padding(Thickness{ 14, 11, 14, 11 });
    m_fineHeaderBtn.MinHeight(42);
    Grid fhGrid;
    AddColumn(fhGrid, GridUnitType::Star, 1);
    AddColumn(fhGrid, GridUnitType::Auto, 0);
    AddColumn(fhGrid, GridUnitType::Auto, 0);
    fhGrid.ColumnSpacing(6);

    TextBlock fhTitle;
    fhTitle.Text(L"进阶画质微调（5 项）");
    fhTitle.FontFamily(Ui::BodyFont());
    fhTitle.FontSize(13);
    fhTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
    fhTitle.VerticalAlignment(VerticalAlignment::Center);
    m_primaryTexts.push_back(fhTitle);
    fhGrid.Children().Append(fhTitle);

    m_fineHintText = TextBlock();
    m_fineHintText.Text(L"点击展开");
    m_fineHintText.FontFamily(Ui::BodyFont());
    m_fineHintText.FontSize(11);
    m_fineHintText.VerticalAlignment(VerticalAlignment::Center);
    m_mutedTexts.push_back(m_fineHintText);
    Grid::SetColumn(m_fineHintText, 1);
    fhGrid.Children().Append(m_fineHintText);

    m_fineChevron = Ui::Icon(L"\uE70D", 11);
    m_secondaryIcons.push_back(m_fineChevron);
    Grid::SetColumn(m_fineChevron, 2);
    fhGrid.Children().Append(m_fineChevron);

    m_fineHeaderBtn.Content(fhGrid);
    m_fineHeaderBtn.Click([this](auto const&, auto const&) {
        m_fineExpanded = !m_fineExpanded;
        m_fineBody.Visibility(m_fineExpanded ? Visibility::Visible : Visibility::Collapsed);
        m_fineHintText.Text(m_fineExpanded ? L"点击收起" : L"点击展开");
        m_fineChevron.Glyph(m_fineExpanded ? L"\uE70E" : L"\uE70D");
        ResizeToFitContent();
        if (m_appWindow && m_appWindow.IsVisible()) PositionPanel();
    });
    fineWrap.Children().Append(m_fineHeaderBtn);

    m_fineBody = StackPanel();
    m_fineBody.Visibility(Visibility::Collapsed);
    m_fineBody.Padding(Thickness{ 0, 0, 0, 6 });
    auto addFineRow = [&](wchar_t const* label, std::string const& key) {
        auto d = Ui::InsetDivider(m_palette, 14.0);
        m_dividers.push_back(d);
        m_fineBody.Children().Append(d);
        m_fineBody.Children().Append(BuildFineSliderRow(label, key, 0, 100, 50));
    };
    addFineRow(L"黑色级别", "black_level");
    addFineRow(L"对比度",   "contrast");
    addFineRow(L"饱和度",   "saturation");
    addFineRow(L"色调",     "hue");
    addFineRow(L"锐度",     "sharpness");
    fineWrap.Children().Append(m_fineBody);

    fineCard.Child(fineWrap);
    tab.Children().Append(fineCard);

    m_resetPicBtn = Button();
    m_resetPicBtn.Content(box_value(L"恢复当前画面模式默认"));
    m_resetPicBtn.FontFamily(Ui::BodyFont());
    m_resetPicBtn.FontSize(12.5);
    m_resetPicBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_resetPicBtn.MinHeight(36);
    m_resetPicBtn.Click([this](auto const&, auto const&) { m_send(TrayProtocol::Command::ResetPictureMode, 0); });
    tab.Children().Append(m_resetPicBtn);

    return tab;
}

StackPanel MainWindow::BuildGameTab()
{
    StackPanel tab;
    tab.Spacing(10);

    auto makePrefRow = [this](wchar_t const* title, wchar_t const* desc, FrameworkElement const& control) {
        Grid row;
        row.Margin(Thickness{ 14, 9, 14, 9 });
        row.ColumnSpacing(12);
        AddColumn(row, GridUnitType::Star, 1);
        AddColumn(row, GridUnitType::Auto, 0);

        StackPanel txts;
        txts.Spacing(2);
        txts.VerticalAlignment(VerticalAlignment::Center);
        TextBlock lbl;
        lbl.Text(title);
        lbl.FontFamily(Ui::BodyFont());
        lbl.FontSize(13);
        lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
        m_primaryTexts.push_back(lbl);
        txts.Children().Append(lbl);

        if (desc && desc[0])
        {
            TextBlock d;
            d.Text(desc);
            d.FontFamily(Ui::BodyFont());
            d.FontSize(11);
            m_mutedTexts.push_back(d);
            txts.Children().Append(d);
        }
        row.Children().Append(txts);
        Grid::SetColumn(control, 1);
        row.Children().Append(control);
        return row;
    };

    auto pushDiv = [this](StackPanel const& parent) {
        auto d = Ui::InsetDivider(m_palette, 14.0);
        m_dividers.push_back(d);
        parent.Children().Append(d);
    };

    // 卡片 1：高刷与同步
    auto syncTitle = Ui::SmallTitle(L"高刷与同步", m_palette);
    m_mutedTexts.push_back(syncTitle);
    tab.Children().Append(syncTitle);

    Border syncCard = Ui::Card(m_palette, Thickness{ 0, 2, 0, 2 }, 16.0);
    m_cards.push_back(syncCard);
    StackPanel syncBody;

    m_mode320Switch = CreateCompactSwitch();
    m_switches.push_back(m_mode320Switch);
    m_mode320Switch.Toggled([this](auto const&, auto const&) {
        if (!m_syncingControls) m_sendParam("mode_320", m_mode320Switch.IsOn() ? 1 : 0);
    });
    syncBody.Children().Append(makePrefRow(L"320Hz 竞技模式", L"切换双模高刷竞技状态", m_mode320Switch));

    pushDiv(syncBody);
    m_freesyncSwitch = CreateCompactSwitch();
    m_switches.push_back(m_freesyncSwitch);
    m_freesyncSwitch.Toggled([this](auto const&, auto const&) {
        if (!m_syncingControls) m_sendParam("freesync", m_freesyncSwitch.IsOn() ? 1 : 0);
    });
    syncBody.Children().Append(makePrefRow(L"FreeSync Pro", L"自适应刷新率防撕裂", m_freesyncSwitch));
    syncCard.Child(syncBody);
    tab.Children().Append(syncCard);

    // 卡片 2：瞄准辅助
    auto aimTitle = Ui::SmallTitle(L"瞄准辅助", m_palette);
    m_mutedTexts.push_back(aimTitle);
    tab.Children().Append(aimTitle);

    Border aimCard = Ui::Card(m_palette, Thickness{ 0, 2, 0, 2 }, 16.0);
    m_cards.push_back(aimCard);
    StackPanel aimBody;

    m_crosshairCombo = CreateCompactCombo({ L"关", L"准星 1", L"准星 2", L"准星 3", L"准星 4", L"准星 5" });
    m_crosshairCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_crosshairCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 6) m_sendParam("crosshair", kCrosshairValues[idx]);
    });
    aimBody.Children().Append(makePrefRow(L"游戏准星", nullptr, m_crosshairCombo));

    pushDiv(aimBody);
    m_dynCrosshairSwitch = CreateCompactSwitch();
    m_switches.push_back(m_dynCrosshairSwitch);
    m_dynCrosshairSwitch.Toggled([this](auto const&, auto const&) {
        if (!m_syncingControls) m_sendParam("dynamic_crosshair", m_dynCrosshairSwitch.IsOn() ? 1 : 0);
    });
    aimBody.Children().Append(makePrefRow(L"动态准星", nullptr, m_dynCrosshairSwitch));

    pushDiv(aimBody);
    m_sniperCombo = CreateCompactCombo({ L"关", L"1.1x", L"1.3x", L"1.5x", L"1.7x", L"2.0x" });
    m_sniperCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_sniperCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 6) m_sendParam("sniper_scope", kSniperValues[idx]);
    });
    aimBody.Children().Append(makePrefRow(L"狙击镜", nullptr, m_sniperCombo));

    pushDiv(aimBody);
    m_sniperNightSwitch = CreateCompactSwitch();
    m_switches.push_back(m_sniperNightSwitch);
    m_sniperNightSwitch.Toggled([this](auto const&, auto const&) {
        if (!m_syncingControls) m_sendParam("sniper_night", m_sniperNightSwitch.IsOn() ? 1 : 0);
    });
    aimBody.Children().Append(makePrefRow(L"狙击夜视", nullptr, m_sniperNightSwitch));
    aimCard.Child(aimBody);
    tab.Children().Append(aimCard);

    // 卡片 3：监测与增强
    auto toolTitle = Ui::SmallTitle(L"监测与增强", m_palette);
    m_mutedTexts.push_back(toolTitle);
    tab.Children().Append(toolTitle);

    Border toolCard = Ui::Card(m_palette, Thickness{ 0, 2, 0, 2 }, 16.0);
    m_cards.push_back(toolCard);
    StackPanel toolBody;

    m_fpsCombo = CreateCompactCombo({ L"关", L"刷新率", L"柱状图" });
    m_fpsCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_fpsCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 3) m_sendParam("fps_counter", kFpsValues[idx]);
    });
    toolBody.Children().Append(makePrefRow(L"FPS 计数器", nullptr, m_fpsCombo));

    m_fpsBinarySwitch = CreateCompactSwitch();
    m_switches.push_back(m_fpsBinarySwitch);
    m_fpsBinarySwitch.Visibility(Visibility::Collapsed);
    m_fpsBinarySwitch.Toggled([this](auto const&, auto const&) {
        if (!m_syncingControls) m_sendParam("fps_counter_legacy", m_fpsBinarySwitch.IsOn() ? 1 : 0);
    });
    toolBody.Children().Append(makePrefRow(L"FPS 帧率显示", nullptr, m_fpsBinarySwitch));

    pushDiv(toolBody);
    m_timerCombo = CreateCompactCombo({ L"关", L"1 分钟", L"5 分钟", L"30 分钟", L"60 分钟" });
    m_timerCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_timerCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 5) m_sendParam("game_timer", kTimerValues[idx]);
    });
    toolBody.Children().Append(makePrefRow(L"游戏定时器", nullptr, m_timerCombo));

    pushDiv(toolBody);
    m_blackStretchCombo = CreateCompactCombo({ L"关闭", L"低", L"中", L"高" });
    m_blackStretchCombo.SelectionChanged([this](auto const&, auto const&) {
        int idx = m_blackStretchCombo.SelectedIndex();
        if (!m_syncingControls && idx >= 0 && idx < 4) m_sendParam("black_stretch", kBlackStretchValues[idx]);
    });
    toolBody.Children().Append(makePrefRow(L"暗场增强 Pro", L"2026 款机型专享", m_blackStretchCombo));

    pushDiv(toolBody);
    m_stopwatchSwitch = CreateCompactSwitch();
    m_switches.push_back(m_stopwatchSwitch);
    m_stopwatchSwitch.Toggled([this](auto const&, auto const&) {
        if (!m_syncingControls) m_sendParam("stopwatch", m_stopwatchSwitch.IsOn() ? 1 : 0);
    });
    toolBody.Children().Append(makePrefRow(L"屏幕秒表", nullptr, m_stopwatchSwitch));

    toolCard.Child(toolBody);
    tab.Children().Append(toolCard);

    return tab;
}

StackPanel MainWindow::BuildLightRemoteTab()
{
    StackPanel tab;
    tab.Spacing(10);

    auto fieldLabel = [this](wchar_t const* txt) {
        TextBlock t;
        t.Text(txt);
        t.FontFamily(Ui::BodyFont());
        t.FontSize(11.5);
        m_mutedTexts.push_back(t);
        return t;
    };

    auto applyLight = [this](int mode, int bright, int temp, int color) {
        if (OnSetScreenLight) OnSetScreenLight(mode, bright, temp, color);
    };

    // 2026 底部屏幕炫彩灯卡片
    m_screenLightPanel = StackPanel();
    m_screenLightPanel.Spacing(10);

    auto slHead = Ui::SmallTitle(L"屏幕炫彩灯", m_palette);
    m_mutedTexts.push_back(slHead);
    m_screenLightPanel.Children().Append(slHead);

    Border slCard = Ui::Card(m_palette, Thickness{ 14, 12, 14, 12 }, 16.0);
    m_cards.push_back(slCard);
    StackPanel slBody;
    slBody.Spacing(10);

    slBody.Children().Append(BuildOptionRow(
        { { 0, L"照明" }, { 1, L"氛围" }, { 2, L"纯色" }, { 3, L"七彩" }, { 4, L"关" } },
        m_lightModeButtons,
        [this, applyLight](int m) {
            applyLight(m, m_state.monitor.lightBrightness, m_state.monitor.lightTemp, m_state.monitor.lightColor);
        }));

    m_lightBrightRow = Grid();
    m_lightBrightRow.ColumnSpacing(10);
    AddColumn(m_lightBrightRow, GridUnitType::Pixel, 56);
    AddColumn(m_lightBrightRow, GridUnitType::Star, 1);
    AddColumn(m_lightBrightRow, GridUnitType::Pixel, 26);
    auto bLbl = fieldLabel(L"灯效亮度");
    bLbl.VerticalAlignment(VerticalAlignment::Center);
    m_lightBrightRow.Children().Append(bLbl);
    m_lightBrightSlider = Slider();
    m_lightBrightSlider.Minimum(1); m_lightBrightSlider.Maximum(15); m_lightBrightSlider.StepFrequency(1);
    m_lightBrightSlider.Value(10); m_lightBrightSlider.IsThumbToolTipEnabled(false);
    m_lightBrightSlider.VerticalAlignment(VerticalAlignment::Center);
    m_lightBrightSlider.ValueChanged([this](auto const&, RangeBaseValueChangedEventArgs const& args) {
        int ui = static_cast<int>(std::lround(args.NewValue()));
        if (m_lightBrightValue) m_lightBrightValue.Text(std::to_wstring(ui));
        if (!m_syncingControls)
            ScheduleDebouncedLight(m_state.monitor.lightMode, ui - 1, m_state.monitor.lightTemp, m_state.monitor.lightColor);
    });
    Grid::SetColumn(m_lightBrightSlider, 1);
    m_lightBrightRow.Children().Append(m_lightBrightSlider);
    m_lightBrightValue = fieldLabel(L"10");
    m_lightBrightValue.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_lightBrightValue.TextAlignment(TextAlignment::Right);
    m_lightBrightValue.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(m_lightBrightValue, 2);
    m_lightBrightRow.Children().Append(m_lightBrightValue);
    slBody.Children().Append(m_lightBrightRow);

    m_lightTempPanel = StackPanel();
    m_lightTempPanel.Spacing(6);
    m_lightTempPanel.Children().Append(fieldLabel(L"照明色温"));
    m_lightTempPanel.Children().Append(BuildOptionRow(
        { { 2, L"冷白" }, { 1, L"标准" }, { 0, L"暖光" } },
        m_lightTempButtons,
        [this, applyLight](int t) {
            applyLight(0, m_state.monitor.lightBrightness, t, m_state.monitor.lightColor);
        }));
    slBody.Children().Append(m_lightTempPanel);

    m_lightColorPanel = StackPanel();
    m_lightColorPanel.Spacing(6);
    m_lightColorPanel.Children().Append(fieldLabel(L"纯色预设"));
    m_lightColorPanel.Children().Append(BuildOptionRow(
        { { 0, L"青" }, { 1, L"橙" }, { 2, L"绿" }, { 3, L"黄" }, { 4, L"红" } },
        m_lightColorButtons,
        [this, applyLight](int c) {
            applyLight(2, m_state.monitor.lightBrightness, m_state.monitor.lightTemp, c);
        }));
    slBody.Children().Append(m_lightColorPanel);
    slCard.Child(slBody);
    m_screenLightPanel.Children().Append(slCard);
    tab.Children().Append(m_screenLightPanel);

    // 2025 款 27U 背部 RGB 氛围灯卡片（圆形色点选中环）
    auto applyBackLight = [this](int mode, int color) {
        if (OnSetBackLight) OnSetBackLight(mode, color);
    };
    m_backLightPanel = StackPanel();
    m_backLightPanel.Spacing(10);
    m_backLightPanel.Visibility(Visibility::Collapsed);

    auto blHead = Ui::SmallTitle(L"背部氛围灯（27U 2025）", m_palette);
    m_mutedTexts.push_back(blHead);
    m_backLightPanel.Children().Append(blHead);

    Border blCard = Ui::Card(m_palette, Thickness{ 14, 12, 14, 12 }, 16.0);
    m_cards.push_back(blCard);
    StackPanel blBody;
    blBody.Spacing(8);
    blBody.Children().Append(BuildOptionRow(
        { { 0, L"关" }, { 1, L"常亮" }, { 2, L"呼吸" } },
        m_backLightModeButtons,
        [this, applyBackLight](int m) {
            applyBackLight(m, m_state.monitor.backLightColor);
        }));
    blBody.Children().Append(BuildOptionRow(
        { { 3, L"七彩梦境" }, { 4, L"跑马灯" }, { 5, L"屏幕同色" } },
        m_backLightModeButtons,
        [this, applyBackLight](int m) {
            applyBackLight(m, m_state.monitor.backLightColor);
        }));

    m_backLightColorPanel = StackPanel();
    m_backLightColorPanel.Spacing(6);
    m_backLightColorPanel.Children().Append(fieldLabel(L"预设颜色（12 色）"));
    static constexpr struct { int idx; uint8_t r; uint8_t g; uint8_t b; wchar_t const* tip; } kBackColors[12] = {
        {  0, 0x1E, 0x64, 0xFF, L"深蓝" },
        {  1, 0x20, 0x96, 0xFF, L"天蓝" },
        {  2, 0x00, 0xE5, 0xD0, L"青色" },
        {  3, 0x14, 0xE0, 0x50, L"绿色" },
        {  4, 0xFF, 0xF2, 0x75, L"浅黄" },
        {  5, 0xFF, 0xE0, 0x1B, L"黄色" },
        {  6, 0xFF, 0xA5, 0x1F, L"橙黄" },
        {  7, 0xFF, 0x5A, 0x1F, L"橙红" },
        {  8, 0xFF, 0x20, 0x20, L"红色" },
        {  9, 0xFF, 0x2A, 0x85, L"玫红" },
        { 10, 0xD9, 0x46, 0xEF, L"粉紫" },
        { 11, 0x8B, 0x3D, 0xFF, L"紫色" },
    };
    for (int row = 0; row < 2; ++row)
    {
        Grid colorRow;
        colorRow.ColumnSpacing(6);
        for (int col = 0; col < 6; ++col)
        {
            AddColumn(colorRow, GridUnitType::Star, 1);
            auto const& c = kBackColors[row * 6 + col];
            ToggleButton btn;
            btn.Width(30);
            btn.Height(30);
            btn.HorizontalAlignment(HorizontalAlignment::Center);
            btn.Padding(Thickness{ 2, 2, 2, 2 });
            btn.CornerRadius(CornerRadius{ 15, 15, 15, 15 });
            btn.BorderThickness(Thickness{ 2, 2, 2, 2 });
            ToolTipService::SetToolTip(btn, box_value(c.tip));
            Border swatch;
            swatch.Width(20);
            swatch.Height(20);
            swatch.CornerRadius(CornerRadius{ 10, 10, 10, 10 });
            swatch.Background(SolidColorBrush(winrt::Windows::UI::Color{ 0xFF, c.r, c.g, c.b }));
            btn.Content(swatch);
            int colorIdx = c.idx;
            btn.Click([this, applyBackLight, colorIdx](auto const&, auto const&) {
                if (m_syncingControls) return;
                int curMode = m_state.monitor.backLightMode;
                int targetMode = (curMode == 1 || curMode == 2) ? curMode : 1;
                applyBackLight(targetMode, colorIdx);
            });
            Grid::SetColumn(btn, col);
            colorRow.Children().Append(btn);
            m_backLightColorButtons.push_back({ colorIdx, btn, true });
        }
        m_backLightColorPanel.Children().Append(colorRow);
    }
    blBody.Children().Append(m_backLightColorPanel);
    blCard.Child(blBody);
    m_backLightPanel.Children().Append(blCard);
    tab.Children().Append(m_backLightPanel);

    // 信号源与声音输出卡片
    auto ioTitle = Ui::SmallTitle(L"信号源与声音输出", m_palette);
    m_mutedTexts.push_back(ioTitle);
    tab.Children().Append(ioTitle);

    Border ioCard = Ui::Card(m_palette, Thickness{ 14, 12, 14, 12 }, 16.0);
    m_cards.push_back(ioCard);
    StackPanel ioBody;
    ioBody.Spacing(10);

    StackPanel srcGrp;
    srcGrp.Spacing(6);
    srcGrp.Children().Append(fieldLabel(L"信号源"));
    srcGrp.Children().Append(BuildOptionRow(
        { { 29, L"DP" }, { 23, L"HDMI 1" }, { 24, L"HDMI 2" }, { 30, L"USB-C" } },
        m_sourceButtons,
        [this](int v) { m_send(TrayProtocol::Command::SwitchSource, v); }));
    ioBody.Children().Append(srcGrp);

    StackPanel sndGrp;
    sndGrp.Spacing(6);
    sndGrp.Children().Append(fieldLabel(L"声音输出设备"));
    sndGrp.Children().Append(BuildOptionRow(
        { { 0, L"扬声器" }, { 8, L"HDMI eARC" }, { 5, L"耳机孔" } },
        m_soundOutputButtons,
        [this](int v) { m_sendParam("sound_output", v); }));
    ioBody.Children().Append(sndGrp);

    ioCard.Child(ioBody);
    tab.Children().Append(ioCard);

    // 虚拟遥控器入口卡片
    auto rmTitle = Ui::SmallTitle(L"虚拟遥控器", m_palette);
    m_mutedTexts.push_back(rmTitle);
    tab.Children().Append(rmTitle);

    Border rmCard = Ui::Card(m_palette, Thickness{ 14, 12, 14, 12 }, 16.0);
    m_cards.push_back(rmCard);
    StackPanel rmBody;
    rmBody.Spacing(8);

    m_openRemoteBtn = Button();
    m_openRemoteBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_openRemoteBtn.MinHeight(38);
    StackPanel rmBtnSp;
    rmBtnSp.Orientation(Orientation::Horizontal);
    rmBtnSp.Spacing(6);
    rmBtnSp.HorizontalAlignment(HorizontalAlignment::Center);
    rmBtnSp.Children().Append(Ui::Icon(L"\uE8AC", 15));
    TextBlock rmBtnTxt;
    rmBtnTxt.Text(L"打开独立遥控器窗口");
    rmBtnTxt.FontFamily(Ui::BodyFont());
    rmBtnTxt.FontSize(12.5);
    rmBtnTxt.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    rmBtnSp.Children().Append(rmBtnTxt);
    m_openRemoteBtn.Content(rmBtnSp);
    m_openRemoteBtn.Click([this](auto const&, auto const&) {
        HidePanel();
        if (OnOpenRemote) OnOpenRemote();
    });
    rmBody.Children().Append(m_openRemoteBtn);

    TextBlock remoteHint;
    remoteHint.Text(L"置顶悬浮、可自由拖动避免遮挡显示器自带菜单；聚焦时支持方向键、回车与退格。");
    remoteHint.FontFamily(Ui::BodyFont());
    remoteHint.FontSize(11);
    remoteHint.TextWrapping(TextWrapping::Wrap);
    m_mutedTexts.push_back(remoteHint);
    rmBody.Children().Append(remoteHint);

    rmCard.Child(rmBody);
    tab.Children().Append(rmCard);

    return tab;
}

void MainWindow::SelectTab(int index)
{
    m_activeTab = std::clamp(index, 0, static_cast<int>(m_tabPanels.size()) - 1);
    for (size_t i = 0; i < m_tabPanels.size(); ++i)
    {
        bool active = static_cast<int>(i) == m_activeTab;
        m_tabItems[i].button.IsChecked(active);
        Ui::StylePrimaryTab(m_tabItems[i].button, active, m_palette);
        auto fg = Ui::Brush(active ? m_palette.PrimaryText : m_palette.MutedText);
        m_tabItems[i].icon.Foreground(fg);
        m_tabItems[i].label.Foreground(fg);
        m_tabItems[i].label.FontWeight(active ? winrt::Windows::UI::Text::FontWeights::SemiBold()
                                              : winrt::Windows::UI::Text::FontWeights::Medium());
        m_tabPanels[i].Visibility(active ? Visibility::Visible : Visibility::Collapsed);
    }
    if (m_scroll) m_scroll.ChangeView(nullptr, 0.0, nullptr, true);
    if (m_activeTab > 0 && m_state.online)
    {
        auto now = std::chrono::steady_clock::now();
        if (!m_state.monitor.fullStateLoaded || now - m_lastFullRefresh >= std::chrono::seconds(2))
        {
            m_lastFullRefresh = now;
            m_send(TrayProtocol::Command::RefreshFull, 0);
        }
    }
    ResizeToFitContent();
    if (m_appWindow && m_appWindow.IsVisible()) PositionPanel();
}

void MainWindow::CreateCommitTimers()
{
    auto dispatcher = DispatcherQueue::GetForCurrentThread();
    m_volumeCommitTimer = dispatcher.CreateTimer();
    m_volumeCommitTimer.Interval(std::chrono::milliseconds(250));
    m_volumeCommitTimer.IsRepeating(false);
    m_volumeCommitTimer.Tick([this](auto const&, auto const&) { m_volumeCommitTimer.Stop(); CommitVolume(); });

    m_backlightCommitTimer = dispatcher.CreateTimer();
    m_backlightCommitTimer.Interval(std::chrono::milliseconds(250));
    m_backlightCommitTimer.IsRepeating(false);
    m_backlightCommitTimer.Tick([this](auto const&, auto const&) { m_backlightCommitTimer.Stop(); CommitBacklight(); });

    m_paramDebounceTimer = dispatcher.CreateTimer();
    m_paramDebounceTimer.Interval(std::chrono::milliseconds(120));
    m_paramDebounceTimer.IsRepeating(false);
    m_paramDebounceTimer.Tick([this](auto const&, auto const&) { m_paramDebounceTimer.Stop(); FlushDebouncedSliders(); });
}

void MainWindow::ScheduleDebouncedParam(std::string const& key, int value)
{
    m_pendingParams[key] = value;
    if (m_paramDebounceTimer) { m_paramDebounceTimer.Stop(); m_paramDebounceTimer.Start(); }
    else FlushDebouncedSliders();
}

void MainWindow::ScheduleDebouncedRgbGains(int r, int g, int b)
{
    m_pendingRgbGains = std::array<int, 3>{ r, g, b };
    if (m_paramDebounceTimer) { m_paramDebounceTimer.Stop(); m_paramDebounceTimer.Start(); }
    else FlushDebouncedSliders();
}

void MainWindow::ScheduleDebouncedLight(int mode, int brightness, int colorTemp, int colorValue)
{
    m_pendingScreenLight = std::array<int, 4>{ mode, brightness, colorTemp, colorValue };
    if (m_paramDebounceTimer) { m_paramDebounceTimer.Stop(); m_paramDebounceTimer.Start(); }
    else FlushDebouncedSliders();
}

void MainWindow::FlushDebouncedSliders()
{
    if (!m_pendingParams.empty())
    {
        auto params = std::move(m_pendingParams);
        m_pendingParams.clear();
        for (auto const& [k, v] : params)
            m_sendParam(k, v);
    }
    if (m_pendingRgbGains)
    {
        auto rgb = *m_pendingRgbGains;
        m_pendingRgbGains.reset();
        if (OnSetColorGains) OnSetColorGains(rgb[0], rgb[1], rgb[2]);
    }
    if (m_pendingScreenLight)
    {
        auto lt = *m_pendingScreenLight;
        m_pendingScreenLight.reset();
        if (OnSetScreenLight) OnSetScreenLight(lt[0], lt[1], lt[2], lt[3]);
    }
}

void MainWindow::WireSliders()
{
    if (m_backlightSlider)
    {
        m_backlightSlider.ValueChanged([this](auto const&, RangeBaseValueChangedEventArgs const& args) {
            if (m_backlightValue) m_backlightValue.Text(hstring(FormatInt(args.NewValue())));
            UpdateCapsuleVisual(false);
            if (!m_syncingBacklight && !m_backlightDragging) StartCommit(false);
        });
        m_backlightSlider.Loaded([this](auto const&, auto const&) {
            if (m_backlightThumbWired) return;
            if (auto thumb = FindThumbInTree(m_backlightSlider))
            {
                m_backlightThumbWired = true;
                thumb.DragStarted([this](auto const&, auto const&) {
                    m_backlightDragging = true; StopCommit(false);
                    m_send(TrayProtocol::Command::BeginBacklightDrag, 0);
                });
                thumb.DragCompleted([this](auto const&, auto const&) {
                    m_backlightDragging = false; CommitBacklight();
                });
            }
        });
    }
    if (m_volumeSlider)
    {
        m_volumeSlider.ValueChanged([this](auto const&, RangeBaseValueChangedEventArgs const& args) {
            if (m_volumeValue) m_volumeValue.Text(hstring(FormatInt(args.NewValue())));
            UpdateCapsuleVisual(true);
            if (!m_syncingVolume && !m_volumeDragging) StartCommit(true);
        });
        m_volumeSlider.Loaded([this](auto const&, auto const&) {
            if (m_volumeThumbWired) return;
            if (auto thumb = FindThumbInTree(m_volumeSlider))
            {
                m_volumeThumbWired = true;
                thumb.DragStarted([this](auto const&, auto const&) {
                    m_volumeDragging = true; StopCommit(true);
                    m_send(TrayProtocol::Command::BeginVolumeDrag, 0);
                });
                thumb.DragCompleted([this](auto const&, auto const&) {
                    m_volumeDragging = false; CommitVolume();
                });
            }
        });
    }
}

void MainWindow::RefreshOptionButtonStyles()
{
    auto styleVec = [this](std::vector<OptionButton> const& vec) {
        for (auto const& b : vec)
        {
            auto chk = b.button.IsChecked();
            bool active = chk && chk.Value();
            if (b.isColorDot)
            {
                Ui::SetToggleBrushes(
                    b.button,
                    Ui::Rgba(0, 0, 0, 0),
                    m_palette.ControlFill,
                    m_palette.PrimaryText,
                    Ui::Rgba(0, 0, 0, 0),
                    Ui::Rgba(0, 0, 0, 0),
                    m_palette.PrimaryText,
                    m_palette.Accent,
                    active);
            }
            else
            {
                Ui::StyleOptionPill(b.button, active, m_palette);
            }
        }
    };
    styleVec(m_picModeButtons);
    styleVec(m_picLdButtons);
    styleVec(m_lightModeButtons);
    styleVec(m_lightTempButtons);
    styleVec(m_lightColorButtons);
    styleVec(m_backLightModeButtons);
    styleVec(m_backLightColorButtons);
    styleVec(m_sourceButtons);
    styleVec(m_soundOutputButtons);
}

void MainWindow::ApplyPalette()
{
    if (!m_root) return;
    BOOL darkMode = m_dark ? TRUE : FALSE;
    if (m_hwnd)
        DwmSetWindowAttribute(m_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));

    m_root.Background(Ui::Brush(Ui::Rgba(0, 0, 0, 0)));
    m_panelRoot.Background(Ui::Brush(m_palette.PanelSurfaceGlass));
    m_panelRoot.BorderBrush(Ui::Brush(m_palette.PanelBorder));
    m_footerSurface.Background(Ui::Brush(Ui::Rgba(0, 0, 0, 0)));
    if (m_tabRail) m_tabRail.Background(Ui::Brush(m_palette.ControlFill));

    for (auto const& c : m_cards) Ui::ApplyCardPalette(c, m_palette);
    for (auto const& d : m_dividers) d.Fill(Ui::Brush(m_palette.Divider));
    for (auto const& t : m_primaryTexts) t.Foreground(Ui::Brush(m_palette.PrimaryText));
    for (auto const& t : m_secondaryTexts) t.Foreground(Ui::Brush(m_palette.SecondaryText));
    for (auto const& t : m_mutedTexts) t.Foreground(Ui::Brush(m_palette.MutedText));
    for (auto const& ic : m_secondaryIcons) ic.Foreground(Ui::Brush(m_palette.MutedText));
    for (auto const& sw : m_switches) Ui::StyleToggleSwitchAccent(sw, m_palette);

    Ui::StyleButton(m_configureButton, m_palette, Ui::ButtonKind::Danger, 999.0);
    Ui::StyleButton(m_restoreBaselineBtn, m_palette, Ui::ButtonKind::Secondary, 999.0);
    Ui::StyleButton(m_savePresetBtn, m_palette, Ui::ButtonKind::Soft, 999.0);
    Ui::StyleButton(m_managePresetBtn, m_palette, Ui::ButtonKind::Secondary, 999.0);
    Ui::StyleButton(m_resetPicBtn, m_palette, Ui::ButtonKind::Secondary, 12.0);
    Ui::StyleButton(m_openRemoteBtn, m_palette, Ui::ButtonKind::Soft, 12.0);
    Ui::StyleButton(m_updateDownloadBtn, m_palette, Ui::ButtonKind::Primary, 8.0);
    Ui::StyleButton(m_updateIgnoreBtn, m_palette, Ui::ButtonKind::Ghost, 8.0);
    if (m_updateIgnoreBtn) m_updateIgnoreBtn.Foreground(Ui::Brush(m_palette.AccentText));
    Ui::StyleButton(m_fineHeaderBtn, m_palette, Ui::ButtonKind::Ghost, 16.0);
    Ui::StyleButton(m_footerSettingsBtn, m_palette, Ui::ButtonKind::Ghost, 10.0);
    Ui::StyleButton(m_footerRefreshBtn, m_palette, Ui::ButtonKind::Ghost, 10.0);
    Ui::StyleButton(m_footerExitBtn, m_palette, Ui::ButtonKind::Ghost, 10.0);
    if (m_footerExitBtn) m_footerExitBtn.Foreground(Ui::Brush(m_palette.MutedText));

    for (size_t i = 0; i < m_tabItems.size(); ++i)
    {
        bool active = static_cast<int>(i) == m_activeTab;
        Ui::StylePrimaryTab(m_tabItems[i].button, active, m_palette);
        auto fg = Ui::Brush(active ? m_palette.PrimaryText : m_palette.MutedText);
        m_tabItems[i].icon.Foreground(fg);
        m_tabItems[i].label.Foreground(fg);
    }

    RefreshPresetCardStyles();
    RefreshOptionButtonStyles();
    UpdateCapsuleVisual(false);
    UpdateCapsuleVisual(true);
    UpdateStatusRow();
}

void MainWindow::ApplyState(std::string const& presetsJson)
{
    if (!presetsJson.empty() && presetsJson != m_lastPresetsJson)
    {
        m_lastPresetsJson = presetsJson;
        m_presetStore.LoadFromJson(presetsJson);
        RebuildPresetCards();
    }

    m_syncingControls = true;
    UpdateStatusRow();
    UpdateQuickControls();
    UpdatePictureControls();
    UpdateGameControls();
    UpdateLightControls();
    SyncSliders();
    UpdateVolumeGlyph();
    m_syncingControls = false;

    RefreshPresetCardStyles();
    RefreshOptionButtonStyles();
    UpdateCapsuleVisual(false);
    UpdateCapsuleVisual(true);

    ResizeToFitContent();
    if (m_appWindow && m_appWindow.IsVisible()) PositionPanel();
}

void MainWindow::UpdateStatusRow()
{
    if (!m_statusText) return;
    if (m_updateBanner && m_updateBannerText)
    {
        if (m_state.updateBannerVisible && m_state.latestVersion[0] != L'\0')
        {
            m_updateBanner.Background(Ui::Brush(m_palette.AccentFill));
            m_updateBanner.BorderBrush(Ui::Brush(m_palette.AccentBorder));
            m_updateBannerIcon.Foreground(Ui::Brush(m_palette.AccentText));
            m_updateBannerText.Foreground(Ui::Brush(m_palette.AccentText));
            m_updateBannerText.Text(hstring(L"发现新版本 v" + std::wstring(m_state.latestVersion)));
            m_updateBanner.Visibility(Visibility::Visible);
        }
        else
        {
            m_updateBanner.Visibility(Visibility::Collapsed);
        }
    }

    bool isHdr = m_state.monitor.EffectiveHdr();
    m_hdrBadgeText.Text(isHdr ? L"HDR" : L"SDR");
    m_hdrBadge.Background(Ui::Brush(isHdr ? m_palette.Accent : m_palette.AccentFill));
    m_hdrBadgeText.Foreground(Ui::Brush(isHdr ? Ui::Rgb(255, 255, 255) : m_palette.AccentText));

    auto signalMeta = [&]() -> std::wstring {
        std::wstring s;
        if (m_state.displayWidth > 0 && m_state.displayHeight > 0)
        {
            s.append(std::to_wstring(m_state.displayWidth))
             .append(L" × ")
             .append(std::to_wstring(m_state.displayHeight));
            if (m_state.displayRefreshHz > 0)
                s.append(L" · ").append(std::to_wstring(m_state.displayRefreshHz)).append(L"Hz");
        }
        if (m_state.monitorName[0] != L'\0')
        {
            if (!s.empty()) s.append(L" · ");
            s.append(m_state.monitorName);
        }
        return s.empty() ? std::wstring(L"Redmi G Pro 智能显示器") : s;
    };

    auto setDot = [this](bool ok, bool unknown = false) {
        auto c = unknown ? m_palette.Unknown : (ok ? m_palette.Online : m_palette.Offline);
        m_statusDot.Fill(Ui::Brush(c));
        m_statusDotRing.Background(Ui::Brush(Ui::Rgba(0x2E, c.R, c.G, c.B)));
    };

    bool showCfg = false;
    if (m_state.lan)
    {
        if (!m_state.configured)
        {
            m_statusText.Text(L"局域网未配置");
            m_statusMeta.Text(L"请点击右侧「去设置」完成配对");
            m_statusText.Foreground(Ui::Brush(m_palette.Offline));
            setDot(false, true);
            showCfg = true;
        }
        else if (m_state.online && m_state.bleError == Ble::Error::None)
        {
            m_statusText.Text(hstring(L"局域网已连接 · " + std::wstring(GPro::SourceNameW(m_state.monitor.source))));
            m_statusMeta.Text(hstring(signalMeta()));
            m_statusText.Foreground(Ui::Brush(m_palette.PrimaryText));
            setDot(true);
        }
        else
        {
            m_statusText.Text(hstring(Ble::Detail(m_state.bleStatus, m_state.bleError, m_state.bleCommand, true)));
            m_statusMeta.Text(L"请检查显示器电源与网络，或重新配对");
            m_statusText.Foreground(Ui::Brush(m_palette.Offline));
            setDot(false);
            showCfg = true;
        }
    }
    else if (m_state.bluetooth)
    {
        auto detail = Ble::Detail(m_state.bleStatus, m_state.bleError, m_state.bleCommand);
        bool ok = m_state.online && m_state.bleError == Ble::Error::None;
        m_statusText.Text(hstring(ok ? (L"蓝牙已连接 · " + std::wstring(GPro::SourceNameW(m_state.monitor.source))) : detail));
        m_statusMeta.Text(hstring(ok ? signalMeta() : L"请确认显示器伴侣 App 蓝牙服务已开启"));
        m_statusText.Foreground(Ui::Brush(m_state.online ? m_palette.PrimaryText : m_palette.Offline));
        setDot(m_state.online);
    }
    else if (m_state.adbMissing)
    {
        m_statusText.Text(L"未找到 adb 工具");
        m_statusMeta.Text(L"请安装 platform-tools 或检查 Assets 目录");
        m_statusText.Foreground(Ui::Brush(m_palette.Offline));
        setDot(false, true);
    }
    else if (!m_state.configured)
    {
        m_statusText.Text(L"未配置设备");
        m_statusMeta.Text(L"请点击右侧「去设置」连接显示器");
        m_statusText.Foreground(Ui::Brush(m_palette.Offline));
        setDot(false, true);
        showCfg = true;
    }
    else
    {
        m_statusText.Text(hstring(m_state.online
            ? (L"ADB 已连接 · " + std::wstring(GPro::SourceNameW(m_state.monitor.source)))
            : L"ADB 未连接"));
        m_statusMeta.Text(hstring(m_state.online ? signalMeta() : L"请确认已开启显示器网络 ADB 调试"));
        m_statusText.Foreground(Ui::Brush(m_state.online ? m_palette.PrimaryText : m_palette.Offline));
        setDot(m_state.online);
    }

    m_configureButton.Visibility(showCfg ? Visibility::Visible : Visibility::Collapsed);
    m_hdrBadge.Visibility(showCfg ? Visibility::Collapsed : Visibility::Visible);
}

void MainWindow::UpdateQuickControls()
{
    bool online = m_state.online;
    std::string activeId(m_state.activePresetId, strnlen(m_state.activePresetId, sizeof(m_state.activePresetId)));
    for (auto const& card : m_presetCards)
    {
        card.button.IsChecked(card.id == activeId);
        card.button.IsEnabled(online);
    }
    if (m_restoreBaselineBtn)
        m_restoreBaselineBtn.Visibility(!activeId.empty() && m_presetStore.Baseline() ? Visibility::Visible : Visibility::Collapsed);

    if (m_backlightSlider) m_backlightSlider.IsEnabled(online);
    if (m_volumeSlider) m_volumeSlider.IsEnabled(online);
    if (m_muteButton) m_muteButton.IsEnabled(online);
}

void MainWindow::UpdatePictureControls()
{
    auto const& m = m_state.monitor;
    bool online = m_state.online;
    int sceneId = m.pictureScenario >= 0 ? m.pictureScenario : m.pictureMode;
    if (m_sceneLabel)
        m_sceneLabel.Text(std::wstring(GPro::PictureSceneNameW(sceneId)) + L" (#" + std::to_wstring(sceneId) + L")");

    auto primary = GPro::PrimaryPictureMode(m.pictureMode).value_or(-1);
    for (auto const& b : m_picModeButtons) { b.button.IsChecked(b.value == primary); b.button.IsEnabled(online); }
    for (auto const& b : m_picLdButtons) { b.button.IsChecked(b.value == m.localDimming); b.button.IsEnabled(online); }

    m_colorTempCombo.SelectedIndex(IndexOfValue(kColorTempValues, m.colorTemp));
    m_colorTempCombo.IsEnabled(online);
    m_rgbGainsSection.Visibility(m.colorTemp == 3 ? Visibility::Visible : Visibility::Collapsed);
    m_redGainSlider.Value(m.redGain);
    m_greenGainSlider.Value(m.greenGain);
    m_blueGainSlider.Value(m.blueGain);

    m_gamutCombo.SelectedIndex(IndexOfValue(kGamutValues, m.gamut));       m_gamutCombo.IsEnabled(online);
    m_responseCombo.SelectedIndex(IndexOfValue(kResponseValues, m.responseTime)); m_responseCombo.IsEnabled(online);
    m_memcCombo.SelectedIndex(IndexOfValue(kMemcValues, m.memc));          m_memcCombo.IsEnabled(online);

    bool isHdr = m.EffectiveHdr();
    if (m_hdrToneRow) m_hdrToneRow.Visibility(isHdr ? Visibility::Visible : Visibility::Collapsed);
    m_hdrToneCombo.SelectedIndex(IndexOfValue(kHdrToneValues, m.hdrToneMapping)); m_hdrToneCombo.IsEnabled(online);

    m_lightSensorSwitch.IsOn(m.lightSensor == 1); m_lightSensorSwitch.IsEnabled(online);
    auto ddVis = m_state.hasDynamicDefinition ? Visibility::Visible : Visibility::Collapsed;
    if (m_dynDefDivider) m_dynDefDivider.Visibility(ddVis);
    if (m_dynDefRow) m_dynDefRow.Visibility(ddVis);
    m_dynDefSwitch.IsOn(m.dynamicDefinition == 1); m_dynDefSwitch.IsEnabled(online);

    auto setFine = [&](std::string const& k, int v) {
        for (auto& s : m_fineSliders)
        {
            if (s.key == k) { s.slider.Value(v); s.valueText.Text(std::to_wstring(v)); s.slider.IsEnabled(online); }
        }
    };
    setFine("black_level", m.blackLevel);
    setFine("contrast", m.contrast);
    setFine("saturation", m.saturation);
    setFine("hue", m.hue);
    setFine("sharpness", m.sharpness);
}

void MainWindow::UpdateGameControls()
{
    auto const& m = m_state.monitor;
    bool online = m_state.online;
    m_mode320Switch.IsOn(m.mode320 == 1);          m_mode320Switch.IsEnabled(online);
    m_freesyncSwitch.IsOn(m.freesync == 1);        m_freesyncSwitch.IsEnabled(online);
    m_crosshairCombo.SelectedIndex(IndexOfValue(kCrosshairValues, m.crosshair)); m_crosshairCombo.IsEnabled(online);
    m_dynCrosshairSwitch.IsOn(m.dynamicCrosshair == 1); m_dynCrosshairSwitch.IsEnabled(online);
    m_sniperCombo.SelectedIndex(IndexOfValue(kSniperValues, m.sniperScope));     m_sniperCombo.IsEnabled(online);
    m_sniperNightSwitch.IsOn(m.sniperNight == 1);  m_sniperNightSwitch.IsEnabled(online);
    if (m_state.fpsBinaryOnly)
    {
        m_fpsCombo.Visibility(Visibility::Collapsed);
        m_fpsBinarySwitch.Visibility(Visibility::Visible);
        m_fpsBinarySwitch.IsOn(m.fpsCounterLegacy == 1);
        m_fpsBinarySwitch.IsEnabled(online);
    }
    else
    {
        m_fpsCombo.Visibility(Visibility::Visible);
        m_fpsBinarySwitch.Visibility(Visibility::Collapsed);
        m_fpsCombo.SelectedIndex(IndexOfValue(kFpsValues, m.fpsCounter));
        m_fpsCombo.IsEnabled(online);
    }
    m_stopwatchSwitch.Visibility(m_state.hasStopwatch ? Visibility::Visible : Visibility::Collapsed);
    m_stopwatchSwitch.IsOn(m.stopwatch == 1);      m_stopwatchSwitch.IsEnabled(online);
    m_timerCombo.Visibility(m_state.hasGameTimer ? Visibility::Visible : Visibility::Collapsed);
    m_timerCombo.SelectedIndex(IndexOfValue(kTimerValues, m.gameTimer));         m_timerCombo.IsEnabled(online);
    if (m_blackStretchCombo)
    {
        m_blackStretchCombo.Visibility(m_state.hasBlackStretch ? Visibility::Visible : Visibility::Collapsed);
        m_blackStretchCombo.SelectedIndex(IndexOfValue(kBlackStretchValues, m.blackStretch));
        m_blackStretchCombo.IsEnabled(online);
    }
}

void MainWindow::UpdateLightControls()
{
    auto const& m = m_state.monitor;
    bool online = m_state.online;
    if (m_screenLightPanel)
        m_screenLightPanel.Visibility(m_state.hasBackRgbLight ? Visibility::Collapsed : Visibility::Visible);
    if (m_lightBrightRow)
        m_lightBrightRow.Visibility((m.lightMode == 0 || m.lightMode == 2) ? Visibility::Visible : Visibility::Collapsed);
    if (m_lightTempPanel)
        m_lightTempPanel.Visibility(m.lightMode == 0 ? Visibility::Visible : Visibility::Collapsed);
    if (m_lightColorPanel)
        m_lightColorPanel.Visibility(m.lightMode == 2 ? Visibility::Visible : Visibility::Collapsed);
    if (m_backLightPanel)
        m_backLightPanel.Visibility(m_state.hasBackRgbLight ? Visibility::Visible : Visibility::Collapsed);
    if (m_backLightColorPanel)
        m_backLightColorPanel.Visibility((m.backLightMode == 1 || m.backLightMode == 2) ? Visibility::Visible : Visibility::Collapsed);

    for (auto const& b : m_lightModeButtons) { b.button.IsChecked(b.value == m.lightMode); b.button.IsEnabled(online); }
    for (auto const& b : m_lightTempButtons) { b.button.IsChecked(b.value == m.lightTemp); b.button.IsEnabled(online); }
    for (auto const& b : m_lightColorButtons) { b.button.IsChecked(b.value == m.lightColor); b.button.IsEnabled(online); }
    for (auto const& b : m_backLightModeButtons) { b.button.IsChecked(b.value == m.backLightMode); b.button.IsEnabled(online); }
    for (auto const& b : m_backLightColorButtons) { b.button.IsChecked(b.value == m.backLightColor); b.button.IsEnabled(online); }
    for (auto const& b : m_sourceButtons)
    {
        b.button.Visibility((b.value == 30 && !m_state.hasUsbC) ? Visibility::Collapsed : Visibility::Visible);
        b.button.IsChecked(b.value == m.source);
        b.button.IsEnabled(online);
    }
    for (auto const& b : m_soundOutputButtons)
    {
        b.button.Visibility((b.value == 8 && !m_state.hasEarc) ? Visibility::Collapsed : Visibility::Visible);
        b.button.IsChecked(b.value == m.soundOutput);
        b.button.IsEnabled(online);
    }
    m_lightBrightSlider.Value(m.lightBrightness + 1);
    m_lightBrightSlider.IsEnabled(online);
    m_lightBrightValue.Text(std::to_wstring(m.lightBrightness + 1));
}

void MainWindow::UpdateVolumeGlyph()
{
    if (!m_volumeIcon) return;
    m_volumeIcon.Glyph(m_state.monitor.muted || m_state.monitor.volume <= 0 ? L"\uE74F" : L"\uE767");
}

void MainWindow::SyncSliders()
{
    if (m_backlightSlider)
    {
        if (!m_backlightDragging)
        {
            m_syncingBacklight = true;
            m_backlightSlider.Value(std::max(1, m_state.monitor.backlight));
            m_syncingBacklight = false;
        }
        if (m_backlightValue) m_backlightValue.Text(hstring(FormatInt(m_backlightSlider.Value())));
    }
    if (m_volumeSlider)
    {
        if (!m_volumeDragging)
        {
            m_syncingVolume = true;
            double mx = std::max(1, m_state.monitor.volumeMax);
            if (std::abs(m_volumeSlider.Maximum() - mx) > 0.5) m_volumeSlider.Maximum(mx);
            m_volumeSlider.Value(m_state.monitor.volume);
            m_syncingVolume = false;
        }
        if (m_volumeValue) m_volumeValue.Text(hstring(FormatInt(m_state.monitor.muted ? 0 : m_volumeSlider.Value())));
    }
}

void MainWindow::OpenSettings(bool presetsTab)
{
    HidePanel();
    if (OnOpenSettings) OnOpenSettings(presetsTab);
}

void MainWindow::StartCommit(bool volume)
{
    auto& t = volume ? m_volumeCommitTimer : m_backlightCommitTimer;
    if (t) { t.Stop(); t.Start(); }
}
void MainWindow::StopCommit(bool volume)
{
    auto& t = volume ? m_volumeCommitTimer : m_backlightCommitTimer;
    if (t) t.Stop();
}
void MainWindow::CommitVolume()
{
    if (!m_volumeSlider || m_syncingVolume) return;
    m_send(TrayProtocol::Command::SetVolume, static_cast<int>(std::lround(m_volumeSlider.Value())));
}
void MainWindow::CommitBacklight()
{
    if (!m_backlightSlider || m_syncingBacklight) return;
    m_send(TrayProtocol::Command::SetBacklight, static_cast<int>(std::lround(m_backlightSlider.Value())));
}

double MainWindow::ScaleFactor() const
{
    UINT dpi = m_hwnd ? GetDpiForWindow(m_hwnd) : 96;
    if (dpi != 0) return static_cast<double>(dpi) / 96.0;
    if (m_root && m_root.XamlRoot())
    {
        double s = m_root.XamlRoot().RasterizationScale();
        if (s > 0.0) return s;
    }
    return 1.0;
}

void MainWindow::ResizeToFitContent()
{
    if (!m_panelRoot || !m_appWindow || m_resizing) return;
    m_resizing = true;
    struct Reset { bool& f; ~Reset() { f = false; } } r{ m_resizing };

    double scale = ScaleFactor();
    double maxPanelH = 700.0;
    if (m_panelAnchor)
    {
        double workH = static_cast<double>(m_panelAnchor->workArea.bottom - m_panelAnchor->workArea.top) / scale;
        if (workH > 100.0)
            maxPanelH = std::clamp(std::floor(workH - 24.0), 260.0, 700.0);
    }
    else if (m_hwnd)
    {
        MONITORINFO info{ sizeof(info) };
        if (GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &info))
        {
            double workH = static_cast<double>(info.rcWork.bottom - info.rcWork.top) / scale;
            if (workH > 100.0)
                maxPanelH = std::clamp(std::floor(workH - 24.0), 260.0, 700.0);
        }
    }

    float width = static_cast<float>(m_panelWidthDip);
    float inf = std::numeric_limits<float>::infinity();
    double height = 240.0;

    if (m_topArea && m_scroll && m_footerWrap && m_activeTab >= 0 && m_activeTab < static_cast<int>(m_tabPanels.size()))
    {
        m_topArea.Measure({ width, inf });
        m_footerWrap.Measure({ width, inf });

        auto activePanel = m_tabPanels[static_cast<size_t>(m_activeTab)];
        activePanel.InvalidateMeasure();
        float innerWidth = std::max(100.0f, width - 32.0f); // m_contentHost Padding: 16 left + 16 right
        activePanel.Measure({ innerWidth, inf });

        double topH = std::ceil(static_cast<double>(m_topArea.DesiredSize().Height));
        double footerH = std::ceil(static_cast<double>(m_footerWrap.DesiredSize().Height));
        double contentH = std::ceil(static_cast<double>(activePanel.DesiredSize().Height)) + 18.0; // 4 top + 14 bottom
        double maxScrollH = std::max(80.0, std::min(540.0, maxPanelH - topH - footerH));
        double scrollH = std::clamp(contentH, 80.0, maxScrollH);

        m_scroll.MaxHeight(maxScrollH);
        m_scroll.Height(scrollH);
        m_scroll.InvalidateMeasure();
        height = std::clamp(std::ceil(topH + scrollH + footerH), 240.0, maxPanelH);
    }
    else
    {
        m_panelRoot.Measure({ width, inf });
        height = std::clamp(std::ceil(static_cast<double>(m_panelRoot.DesiredSize().Height)), 240.0, maxPanelH);
    }

    int w = static_cast<int>(std::ceil(m_panelWidthDip * scale));
    int h = static_cast<int>(std::ceil(height * scale));
    m_appWindow.Resize({ w, h });
    ApplyRoundedRegion(w, h, scale);
}

void MainWindow::ApplyRoundedRegion(int width, int height, double scale)
{
    if (m_dwmCorners || !m_hwnd) return;
    int radius = static_cast<int>(std::lround(20.0 * scale));
    HRGN rgn = CreateRoundRectRgn(0, 0, width + 1, height + 1, radius, radius);
    if (rgn) SetWindowRgn(m_hwnd, rgn, TRUE);
}

void MainWindow::CapturePanelAnchor()
{
    RECT trayRect{};
    HMONITOR monitor = nullptr;
    if (m_trayRectProvider && m_trayRectProvider(trayRect))
    {
        POINT center{ (trayRect.left + trayRect.right) / 2, (trayRect.top + trayRect.bottom) / 2 };
        monitor = MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST);
    }
    if (!monitor)
    {
        POINT cursor{}; GetCursorPos(&cursor);
        monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO info{ sizeof(info) };
    if (GetMonitorInfoW(monitor, &info))
    {
        PanelPlacement::Rect mon{ info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right, info.rcMonitor.bottom };
        PanelPlacement::Rect work{ info.rcWork.left, info.rcWork.top, info.rcWork.right, info.rcWork.bottom };
        m_panelAnchor = PanelPlacement::FromMonitor(mon, work);
    }
}

void MainWindow::PositionPanel()
{
    if (!m_appWindow) return;
    if (!m_panelAnchor) CapturePanelAnchor();
    if (!m_panelAnchor) return;
    auto size = m_appWindow.Size();
    int margin = static_cast<int>(std::lround(12.0 * ScaleFactor()));
    auto pos = PanelPlacement::Place(*m_panelAnchor, size.Width, size.Height, margin);
    m_appWindow.Move({ pos.x, pos.y });
}

void MainWindow::ScheduleDisplayRelayout()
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

void MainWindow::RelayoutForDisplayChange()
{
    if (!m_appWindow || !m_hwnd) return;
    m_panelAnchor.reset();
    if (!IsVisible()) return;
    CapturePanelAnchor();
    ResizeToFitContent();
    PositionPanel();
    SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (m_root) m_root.UpdateLayout();
}

void MainWindow::TogglePanel()
{
    auto now = std::chrono::steady_clock::now();
    if (IsVisible()) { HidePanel(); return; }
    if (now - m_lastHidden < std::chrono::milliseconds(180)) return;
    ShowPanel();
}

void MainWindow::ShowPanel()
{
    if (!m_appWindow) return;
    double scaleBefore = ScaleFactor();
    CapturePanelAnchor();
    ResizeToFitContent();
    PositionPanel();
    m_appWindow.Show();
    m_window.Activate();
    SetForegroundWindow(m_hwnd);
    if (std::abs(ScaleFactor() - scaleBefore) > 0.001)
        ScheduleDisplayRelayout();
    m_send(TrayProtocol::Command::Refresh, 0);
}

void MainWindow::HidePanel()
{
    if (m_paramDebounceTimer) m_paramDebounceTimer.Stop();
    FlushDebouncedSliders();
    if (!m_appWindow || !m_appWindow.IsVisible()) return;
    m_lastHidden = std::chrono::steady_clock::now();
    m_appWindow.Hide();
}

bool MainWindow::IsVisible() const
{
    return m_appWindow && m_appWindow.IsVisible();
}
