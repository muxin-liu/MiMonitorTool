#include "pch.h"
#include "OverlayHud.h"

#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <microsoft.ui.xaml.window.h>

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Windowing;

OverlayHud::OverlayHud()
{
    m_window = Window();
    m_window.Title(L"GProControl HUD");
    check_hresult(m_window.as<IWindowNative>()->get_WindowHandle(&m_hwnd));
    m_appWindow = m_window.AppWindow();
    if (auto presenter = m_appWindow.Presenter().try_as<OverlappedPresenter>())
    {
        presenter.SetBorderAndTitleBar(false, false);
        presenter.IsResizable(false);
        presenter.IsMaximizable(false);
        presenter.IsMinimizable(false);
        presenter.IsAlwaysOnTop(true);
    }
    auto style = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, (style | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT) & ~WS_EX_APPWINDOW);
    SetWindowSubclass(m_hwnd, &OverlayHud::FrameProc, 1, reinterpret_cast<DWORD_PTR>(this));
    SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(m_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    COLORREF borderColor = DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(m_hwnd, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));

    m_card = Border();
    m_card.CornerRadius(CornerRadius{ 20, 20, 20, 20 });
    m_card.BorderThickness(Thickness{ 1, 1, 1, 1 });
    m_card.Padding(Thickness{ 16, 12, 16, 12 });

    Grid content;

    // 音量模式：标题 + 图标 / 圆角粗进度条 / 等宽数值
    m_volumePanel = StackPanel();
    m_volumePanel.Spacing(7);
    m_volumePanel.VerticalAlignment(VerticalAlignment::Center);

    m_title = TextBlock();
    m_title.Text(L"显示器音量");
    m_title.FontFamily(Ui::BodyFont());
    m_title.FontSize(11.5);
    m_title.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_volumePanel.Children().Append(m_title);

    Grid volumeRow;
    volumeRow.ColumnSpacing(11);
    for (auto width : { GridLength{ 22, GridUnitType::Pixel }, GridLength{ 1, GridUnitType::Star }, GridLength{ 30, GridUnitType::Pixel } })
    {
        ColumnDefinition column;
        column.Width(width);
        volumeRow.ColumnDefinitions().Append(column);
    }

    m_icon = Ui::Icon(L"\uE767", 18);
    volumeRow.Children().Append(m_icon);

    m_barTrack = Border();
    m_barTrack.Height(9);
    m_barTrack.CornerRadius(CornerRadius{ 4.5, 4.5, 4.5, 4.5 });
    m_barTrack.VerticalAlignment(VerticalAlignment::Center);
    m_barTrack.SizeChanged([this](auto const&, auto const&) { UpdateBarFill(); });

    m_barFill = Border();
    m_barFill.Height(9);
    m_barFill.CornerRadius(CornerRadius{ 4.5, 4.5, 4.5, 4.5 });
    m_barFill.HorizontalAlignment(HorizontalAlignment::Left);
    m_barFill.Width(0);
    m_barTrack.Child(m_barFill);
    Grid::SetColumn(m_barTrack, 1);
    volumeRow.Children().Append(m_barTrack);

    m_value = TextBlock();
    m_value.FontFamily(Ui::BodyFont());
    m_value.FontSize(13.5);
    m_value.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
    m_value.TextAlignment(TextAlignment::Right);
    m_value.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(m_value, 2);
    volumeRow.Children().Append(m_value);
    m_volumePanel.Children().Append(volumeRow);
    content.Children().Append(m_volumePanel);

    // 动作提示模式：左侧柔和蓝底图标徽章 + 两行文案
    m_actionPanel = Grid();
    m_actionPanel.ColumnSpacing(11);
    m_actionPanel.VerticalAlignment(VerticalAlignment::Center);
    m_actionPanel.Visibility(Visibility::Collapsed);
    ColumnDefinition c0, c1;
    c0.Width(GridLength{ 34, GridUnitType::Pixel });
    c1.Width(GridLength{ 1, GridUnitType::Star });
    m_actionPanel.ColumnDefinitions().Append(c0);
    m_actionPanel.ColumnDefinitions().Append(c1);

    m_actionBadge = Border();
    m_actionBadge.Width(34);
    m_actionBadge.Height(34);
    m_actionBadge.CornerRadius(CornerRadius{ 11, 11, 11, 11 });
    m_actionBadge.VerticalAlignment(VerticalAlignment::Center);
    m_actionIcon = Ui::Icon(L"\uE7F4", 16);
    m_actionIcon.HorizontalAlignment(HorizontalAlignment::Center);
    m_actionBadge.Child(m_actionIcon);
    m_actionPanel.Children().Append(m_actionBadge);

    StackPanel actionTexts;
    actionTexts.Spacing(2);
    actionTexts.VerticalAlignment(VerticalAlignment::Center);

    m_actionTitle = TextBlock();
    m_actionTitle.FontFamily(Ui::BodyFont());
    m_actionTitle.FontSize(11.5);
    m_actionTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    actionTexts.Children().Append(m_actionTitle);

    m_subtitle = TextBlock();
    m_subtitle.FontFamily(Ui::BodyFont());
    m_subtitle.FontSize(13);
    m_subtitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_subtitle.TextWrapping(TextWrapping::Wrap);
    m_subtitle.MaxLines(2);
    m_subtitle.TextTrimming(TextTrimming::CharacterEllipsis);
    actionTexts.Children().Append(m_subtitle);

    Grid::SetColumn(actionTexts, 1);
    m_actionPanel.Children().Append(actionTexts);
    content.Children().Append(m_actionPanel);

    m_card.Child(content);
    m_window.Content(m_card);

    using namespace winrt::Microsoft::UI::Composition::SystemBackdrops;
    if (DesktopAcrylicController::IsSupported())
    {
        m_window.DispatcherQueue().EnsureSystemDispatcherQueue();
        m_backdropConfig = SystemBackdropConfiguration();
        m_backdropConfig.IsInputActive(true);
        m_backdrop = DesktopAcrylicController();
        m_backdrop.Kind(DesktopAcrylicKind::Base);
        m_backdrop.SetSystemBackdropConfiguration(m_backdropConfig);
        m_backdrop.AddSystemBackdropTarget(m_window.as<winrt::Microsoft::UI::Composition::ICompositionSupportsSystemBackdrop>());
    }

    m_card.ActualThemeChanged([this](auto const&, auto const&) { ApplyTheme(); });
    ApplyTheme();

    m_hideTimer = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    m_hideTimer.Interval(std::chrono::milliseconds(1600));
    m_hideTimer.IsRepeating(false);
    m_hideTimer.Tick([this](auto const&, auto const&) { m_appWindow.Hide(); });
}

OverlayHud::~OverlayHud()
{
    if (m_hideTimer) m_hideTimer.Stop();
    if (m_backdrop) m_backdrop.Close();
    if (m_hwnd)
    {
        RemoveWindowSubclass(m_hwnd, &OverlayHud::FrameProc, 1);
        m_hwnd = nullptr;
    }
}

void OverlayHud::ApplyTheme()
{
    BOOL dark = !Ui::SystemUsesLightTheme() ? TRUE : FALSE;
    m_palette = Ui::Palette(dark != FALSE);
    DwmSetWindowAttribute(m_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    using namespace winrt::Microsoft::UI::Composition::SystemBackdrops;
    if (m_backdropConfig)
        m_backdropConfig.Theme(dark ? SystemBackdropTheme::Dark : SystemBackdropTheme::Light);

    m_card.Background(Ui::Brush(m_backdrop ? m_palette.HudGlass : m_palette.CardBackground));
    m_card.BorderBrush(Ui::Brush(m_palette.PanelBorder));
    m_title.Foreground(Ui::Brush(m_palette.MutedText));
    m_barTrack.Background(Ui::Brush(m_palette.CapsuleTrack));
    m_barFill.Background(Ui::Brush(m_muted ? m_palette.CapsuleMutedFill : m_palette.Accent));
    m_icon.Foreground(Ui::Brush(m_muted ? m_palette.MutedText : m_palette.Accent));
    m_value.Foreground(Ui::Brush(m_muted ? m_palette.MutedText : m_palette.PrimaryText));

    m_actionBadge.Background(Ui::Brush(m_palette.AccentFill));
    m_actionIcon.Foreground(Ui::Brush(m_palette.AccentText));
    m_actionTitle.Foreground(Ui::Brush(m_palette.MutedText));
    m_subtitle.Foreground(Ui::Brush(m_palette.PrimaryText));
}

void OverlayHud::UpdateBarFill()
{
    if (!m_barTrack || !m_barFill) return;
    double w = m_barTrack.ActualWidth();
    if (w <= 1.0) w = 200.0;
    double fillW = m_muted ? 0.0 : std::clamp(w * m_ratio, 0.0, w);
    m_barFill.Width(fillW);
    m_barFill.Background(Ui::Brush(m_muted ? m_palette.CapsuleMutedFill : m_palette.Accent));
}

LRESULT CALLBACK OverlayHud::FrameProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR subclassId, DWORD_PTR refData)
{
    if (message == WM_NCCALCSIZE) return 0;
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    if (message == WM_NCDESTROY)
    {
        RemoveWindowSubclass(window, &OverlayHud::FrameProc, subclassId);
        return DefSubclassProc(window, message, wParam, lParam);
    }
    LRESULT result = DefSubclassProc(window, message, wParam, lParam);
    if (refData && (message == WM_DISPLAYCHANGE || message == WM_DPICHANGED ||
        (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA)))
    {
        reinterpret_cast<OverlayHud*>(refData)->ScheduleDisplayRelayout();
    }
    return result;
}

void OverlayHud::ScheduleDisplayRelayout()
{
    if (m_relayoutPending) return;
    auto dq = m_window ? m_window.DispatcherQueue() : nullptr;
    if (!dq) return;
    m_relayoutPending = true;
    dq.TryEnqueue([this] {
        m_relayoutPending = false;
        if (IsVisible())
            PositionAndReveal(m_lastWidthDip, m_lastHeightDip);
    });
}

void OverlayHud::PositionAndReveal(int widthDip, int heightDip)
{
    m_lastWidthDip = widthDip;
    m_lastHeightDip = heightDip;
    HWND foreground = GetForegroundWindow();
    MONITORINFO info{ sizeof(info) };
    if (GetMonitorInfoW(MonitorFromWindow(foreground, MONITOR_DEFAULTTOPRIMARY), &info))
    {
        auto place = [&](UINT dpi) {
            double scale = dpi == 0 ? 1.0 : static_cast<double>(dpi) / 96.0;
            int width = static_cast<int>(std::lround(widthDip * scale));
            int height = static_cast<int>(std::lround(heightDip * scale));
            int x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - width) / 2;
            int y = info.rcWork.bottom - height - static_cast<int>(std::lround(28 * scale));
            m_appWindow.MoveAndResize({ x, y, width, height });
        };
        UINT dpiBefore = GetDpiForWindow(m_hwnd);
        place(dpiBefore);
        UINT dpiAfter = GetDpiForWindow(m_hwnd);
        if (dpiAfter != 0 && dpiAfter != dpiBefore)
            place(dpiAfter);
    }
    m_appWindow.Show(false);
    SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    m_hideTimer.Stop();
    m_hideTimer.Start();
}

void OverlayHud::UpdateVolume(int volume, int maximum, bool muted, std::wstring const& title)
{
    m_title.Text(hstring(title.empty() ? L"显示器音量" : title));
    m_volumePanel.Visibility(Visibility::Visible);
    m_actionPanel.Visibility(Visibility::Collapsed);
    m_muted = muted || volume <= 0;
    m_ratio = m_muted ? 0.0 : std::clamp(static_cast<double>(volume) / std::max(1, maximum), 0.0, 1.0);
    m_icon.Glyph(m_muted ? L"\uE74F" : m_ratio < 0.34 ? L"\uE993" : m_ratio < 0.67 ? L"\uE994" : L"\uE995");
    m_icon.Foreground(Ui::Brush(m_muted ? m_palette.MutedText : m_palette.Accent));
    m_value.Text(hstring(std::to_wstring(muted ? 0 : volume)));
    m_value.Foreground(Ui::Brush(m_muted ? m_palette.MutedText : m_palette.PrimaryText));
    UpdateBarFill();
}

void OverlayHud::ShowVolume(int volume, int maximum, bool muted, std::wstring const& title)
{
    UpdateVolume(volume, maximum, muted, title);
    PositionAndReveal(316, 76);
}

void OverlayHud::ShowAction(std::wstring const& title, std::wstring const& subtitle)
{
    m_volumePanel.Visibility(Visibility::Collapsed);
    m_actionPanel.Visibility(Visibility::Visible);
    m_actionTitle.Text(hstring(title));
    m_subtitle.Text(hstring(subtitle));
    m_subtitle.Visibility(subtitle.empty() ? Visibility::Collapsed : Visibility::Visible);
    PositionAndReveal(376, 82);
}
