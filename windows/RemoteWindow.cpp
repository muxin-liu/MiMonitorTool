#include "pch.h"
#include "RemoteWindow.h"

#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <limits>
#include <microsoft.ui.xaml.window.h>

using namespace winrt;
using namespace winrt::Microsoft::UI::Windowing;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Input;
using namespace winrt::Microsoft::UI::Xaml::Media;

using XamlRectangle = winrt::Microsoft::UI::Xaml::Shapes::Rectangle;

namespace
{
    void AddCol(Grid const& g, GridUnitType t, double v)
    {
        ColumnDefinition d;
        d.Width(GridLength{ v, t });
        g.ColumnDefinitions().Append(d);
    }
}

RemoteWindow::RemoteWindow()
{
    m_window = Window();
    m_window.SystemBackdrop(DesktopAcrylicBackdrop());
    check_hresult(m_window.as<IWindowNative>()->get_WindowHandle(&m_hwnd));
    m_appWindow = m_window.AppWindow();
    m_appWindow.Title(L"虚拟遥控器");

    if (auto presenter = m_appWindow.Presenter().try_as<OverlappedPresenter>())
    {
        presenter.IsResizable(false);
        presenter.IsMaximizable(false);
        presenter.IsMinimizable(false);
        presenter.IsAlwaysOnTop(true);
    }

    SetWindowSubclass(m_hwnd, &RemoteWindow::FrameSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));

    m_appWindow.Closing([this](auto const&, AppWindowClosingEventArgs const& args) {
        args.Cancel(true);
        Hide();
    });

    BuildUi();
    ApplyTheme();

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

RemoteWindow::~RemoteWindow()
{
    if (m_hwnd)
    {
        RemoveWindowSubclass(m_hwnd, &RemoteWindow::FrameSubclassProc, 1);
        m_hwnd = nullptr;
    }
}

LRESULT CALLBACK RemoteWindow::FrameSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR subclassId, DWORD_PTR refData)
{
    if (message == WM_NCDESTROY)
    {
        RemoveWindowSubclass(window, &RemoteWindow::FrameSubclassProc, subclassId);
        return DefSubclassProc(window, message, wParam, lParam);
    }
    LRESULT result = DefSubclassProc(window, message, wParam, lParam);
    if (refData && (message == WM_DISPLAYCHANGE || message == WM_DPICHANGED ||
        (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA)))
    {
        reinterpret_cast<RemoteWindow*>(refData)->ScheduleDisplayRelayout();
    }
    return result;
}

void RemoteWindow::Send(std::string const& keycode)
{
    if (OnSendKey) OnSendKey(keycode);
}

void RemoteWindow::BuildUi()
{
    m_root = Grid();
    m_surface = Border();
    m_surface.Padding(Thickness{ 16, 14, 16, 16 });

    StackPanel panel;
    panel.Spacing(14);

    // 顶部行：电源（克制红底）+ 静音 + 一体式双端 - / + 音量胶囊键
    Grid topRow;
    topRow.ColumnSpacing(8);
    AddCol(topRow, GridUnitType::Pixel, 42);
    AddCol(topRow, GridUnitType::Pixel, 42);
    AddCol(topRow, GridUnitType::Star, 1);

    m_powerBtn = Button();
    m_powerBtn.Content(Ui::Icon(L"\uE7E8", 16));
    m_powerBtn.Width(42);
    m_powerBtn.Height(40);
    m_powerBtn.Padding(Thickness{ 0, 0, 0, 0 });
    ToolTipService::SetToolTip(m_powerBtn, box_value(L"电源"));
    m_powerBtn.Click([this](auto const&, auto const&) { Send("KEYCODE_POWER"); });
    topRow.Children().Append(m_powerBtn);

    m_muteBtn = Button();
    m_muteBtn.Content(Ui::Icon(L"\uE74F", 16));
    m_muteBtn.Width(42);
    m_muteBtn.Height(40);
    m_muteBtn.Padding(Thickness{ 0, 0, 0, 0 });
    ToolTipService::SetToolTip(m_muteBtn, box_value(L"静音"));
    m_muteBtn.Click([this](auto const&, auto const&) { Send("KEYCODE_VOLUME_MUTE"); });
    Grid::SetColumn(m_muteBtn, 1);
    topRow.Children().Append(m_muteBtn);

    m_volRocker = Border();
    m_volRocker.Height(40);
    m_volRocker.CornerRadius(CornerRadius{ 20, 20, 20, 20 });
    m_volRocker.BorderThickness(Thickness{ 1, 1, 1, 1 });

    Grid rockerGrid;
    AddCol(rockerGrid, GridUnitType::Star, 1);
    AddCol(rockerGrid, GridUnitType::Pixel, 1);
    AddCol(rockerGrid, GridUnitType::Star, 1);

    m_volDownBtn = Button();
    m_volDownBtn.Content(Ui::Icon(L"\uE738", 13));
    m_volDownBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_volDownBtn.VerticalAlignment(VerticalAlignment::Stretch);
    m_volDownBtn.Padding(Thickness{ 0, 0, 0, 0 });
    ToolTipService::SetToolTip(m_volDownBtn, box_value(L"音量减"));
    m_volDownBtn.Click([this](auto const&, auto const&) { Send("KEYCODE_VOLUME_DOWN"); });
    rockerGrid.Children().Append(m_volDownBtn);

    m_volSep = XamlRectangle();
    m_volSep.Width(1);
    m_volSep.Height(18);
    m_volSep.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(m_volSep, 1);
    rockerGrid.Children().Append(m_volSep);

    m_volUpBtn = Button();
    m_volUpBtn.Content(Ui::Icon(L"\uE710", 13));
    m_volUpBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_volUpBtn.VerticalAlignment(VerticalAlignment::Stretch);
    m_volUpBtn.Padding(Thickness{ 0, 0, 0, 0 });
    ToolTipService::SetToolTip(m_volUpBtn, box_value(L"音量加"));
    m_volUpBtn.Click([this](auto const&, auto const&) { Send("KEYCODE_VOLUME_UP"); });
    Grid::SetColumn(m_volUpBtn, 2);
    rockerGrid.Children().Append(m_volUpBtn);

    m_volRocker.Child(rockerGrid);
    Grid::SetColumn(m_volRocker, 2);
    topRow.Children().Append(m_volRocker);
    panel.Children().Append(topRow);

    // 中央圆形方向盘 D-Pad（188×188 圆盘 + 中心 72×72 主色确定键）
    m_dpadRing = Border();
    m_dpadRing.Width(188);
    m_dpadRing.Height(188);
    m_dpadRing.CornerRadius(CornerRadius{ 94, 94, 94, 94 });
    m_dpadRing.BorderThickness(Thickness{ 1, 1, 1, 1 });
    m_dpadRing.HorizontalAlignment(HorizontalAlignment::Center);
    m_dpadRing.Margin(Thickness{ 0, 2, 0, 2 });

    Grid dpadGrid;

    // 两条斜向极细分隔线（45° / -45°）模拟实体四向方向盘分区
    for (double angle : { 45.0, -45.0 })
    {
        XamlRectangle line;
        line.Width(1);
        line.Height(184);
        line.HorizontalAlignment(HorizontalAlignment::Center);
        line.VerticalAlignment(VerticalAlignment::Center);
        line.IsHitTestVisible(false);
        RotateTransform rot;
        rot.Angle(angle);
        line.RenderTransformOrigin(winrt::Windows::Foundation::Point{ 0.5f, 0.5f });
        line.RenderTransform(rot);
        m_dpadLines.push_back(line);
        dpadGrid.Children().Append(line);
    }

    auto makeDirBtn = [this](wchar_t const* glyph, char const* keycode, wchar_t const* tip,
        HorizontalAlignment ha, VerticalAlignment va, Thickness margin) {
        Button b;
        b.Content(Ui::Icon(glyph, 16));
        b.Width(48);
        b.Height(48);
        b.Padding(Thickness{ 0, 0, 0, 0 });
        b.HorizontalAlignment(ha);
        b.VerticalAlignment(va);
        b.Margin(margin);
        ToolTipService::SetToolTip(b, box_value(tip));
        std::string kc(keycode);
        b.Click([this, kc](auto const&, auto const&) { Send(kc); });
        m_dpadDirBtns.push_back(b);
        return b;
    };

    dpadGrid.Children().Append(makeDirBtn(L"\uE70E", "KEYCODE_DPAD_UP",    L"上", HorizontalAlignment::Center, VerticalAlignment::Top,    Thickness{ 0, 8, 0, 0 }));
    dpadGrid.Children().Append(makeDirBtn(L"\uE70D", "KEYCODE_DPAD_DOWN",  L"下", HorizontalAlignment::Center, VerticalAlignment::Bottom, Thickness{ 0, 0, 0, 8 }));
    dpadGrid.Children().Append(makeDirBtn(L"\uE76B", "KEYCODE_DPAD_LEFT",  L"左", HorizontalAlignment::Left,   VerticalAlignment::Center, Thickness{ 8, 0, 0, 0 }));
    dpadGrid.Children().Append(makeDirBtn(L"\uE76C", "KEYCODE_DPAD_RIGHT", L"右", HorizontalAlignment::Right,  VerticalAlignment::Center, Thickness{ 0, 0, 8, 0 }));

    m_okBtn = Button();
    m_okBtn.Content(box_value(L"确定"));
    m_okBtn.FontFamily(Ui::BodyFont());
    m_okBtn.FontSize(13.5);
    m_okBtn.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    m_okBtn.Width(72);
    m_okBtn.Height(72);
    m_okBtn.Padding(Thickness{ 0, 0, 0, 0 });
    m_okBtn.HorizontalAlignment(HorizontalAlignment::Center);
    m_okBtn.VerticalAlignment(VerticalAlignment::Center);
    m_okBtn.Click([this](auto const&, auto const&) { Send("KEYCODE_DPAD_CENTER"); });
    dpadGrid.Children().Append(m_okBtn);

    m_dpadRing.Child(dpadGrid);
    panel.Children().Append(m_dpadRing);

    // 底部导航行：返回 / 主页 / 菜单（单色矢量图标 + 短文案）
    Grid navRow;
    navRow.ColumnSpacing(8);
    struct NavMeta { wchar_t const* glyph; wchar_t const* label; char const* keycode; };
    NavMeta const navs[3] = {
        { L"\uE72B", L"返回", "KEYCODE_BACK" },
        { L"\uE80F", L"主页", "KEYCODE_HOME" },
        { L"\uE700", L"菜单", "KEYCODE_MENU" },
    };
    for (int i = 0; i < 3; ++i)
    {
        AddCol(navRow, GridUnitType::Star, 1);
        Button b;
        b.HorizontalAlignment(HorizontalAlignment::Stretch);
        b.Height(40);
        b.Padding(Thickness{ 4, 0, 4, 0 });
        StackPanel sp;
        sp.Orientation(Orientation::Horizontal);
        sp.Spacing(4);
        sp.HorizontalAlignment(HorizontalAlignment::Center);
        sp.Children().Append(Ui::Icon(navs[i].glyph, 13));
        TextBlock t;
        t.Text(navs[i].label);
        t.FontFamily(Ui::BodyFont());
        t.FontSize(12);
        t.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
        t.VerticalAlignment(VerticalAlignment::Center);
        sp.Children().Append(t);
        b.Content(sp);
        std::string kc(navs[i].keycode);
        b.Click([this, kc](auto const&, auto const&) { Send(kc); });
        Grid::SetColumn(b, i);
        navRow.Children().Append(b);
        m_navBtns.push_back(b);
    }
    panel.Children().Append(navRow);

    m_hintText = TextBlock();
    m_hintText.Text(L"可拖动标题栏移至任意位置 · 聚焦时支持方向键 / 回车 / 退格");
    m_hintText.FontFamily(Ui::BodyFont());
    m_hintText.FontSize(11);
    m_hintText.TextWrapping(TextWrapping::Wrap);
    m_hintText.TextAlignment(TextAlignment::Center);
    panel.Children().Append(m_hintText);

    m_surface.Child(panel);
    m_root.Children().Append(m_surface);

    m_root.KeyDown([this](auto const&, KeyRoutedEventArgs const& args) {
        using winrt::Windows::System::VirtualKey;
        switch (args.Key())
        {
        case VirtualKey::Up:     Send("KEYCODE_DPAD_UP");     args.Handled(true); break;
        case VirtualKey::Down:   Send("KEYCODE_DPAD_DOWN");   args.Handled(true); break;
        case VirtualKey::Left:   Send("KEYCODE_DPAD_LEFT");   args.Handled(true); break;
        case VirtualKey::Right:  Send("KEYCODE_DPAD_RIGHT");  args.Handled(true); break;
        case VirtualKey::Enter:  Send("KEYCODE_DPAD_CENTER"); args.Handled(true); break;
        case VirtualKey::Back:   Send("KEYCODE_BACK");        args.Handled(true); break;
        case VirtualKey::Home:   Send("KEYCODE_HOME");        args.Handled(true); break;
        case VirtualKey::Escape: Hide();                      args.Handled(true); break;
        default: break;
        }
    });

    m_window.Content(m_root);
}

void RemoteWindow::ApplyTheme()
{
    BOOL dark = !Ui::SystemUsesLightTheme() ? TRUE : FALSE;
    m_palette = Ui::Palette(dark != FALSE);
    DwmSetWindowAttribute(m_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    m_root.Background(Ui::Brush(Ui::Rgba(0, 0, 0, 0)));
    if (m_surface) m_surface.Background(Ui::Brush(m_palette.PanelSurfaceGlass));

    Ui::StyleButton(m_powerBtn, m_palette, Ui::ButtonKind::Danger, 13.0);
    Ui::StyleButton(m_muteBtn, m_palette, Ui::ButtonKind::Secondary, 13.0);

    if (m_volRocker)
    {
        m_volRocker.Background(Ui::Brush(m_palette.ControlFill));
        m_volRocker.BorderBrush(Ui::Brush(m_palette.Outline));
    }
    if (m_volSep) m_volSep.Fill(Ui::Brush(m_palette.Divider));
    Ui::StyleButton(m_volDownBtn, m_palette, Ui::ButtonKind::Ghost, 20.0);
    Ui::StyleButton(m_volUpBtn, m_palette, Ui::ButtonKind::Ghost, 20.0);

    if (m_dpadRing)
    {
        m_dpadRing.Background(Ui::Brush(m_palette.ControlFill));
        m_dpadRing.BorderBrush(Ui::Brush(m_palette.Outline));
    }
    for (auto const& l : m_dpadLines) l.Fill(Ui::Brush(m_palette.Divider));
    for (auto const& b : m_dpadDirBtns) Ui::StyleButton(b, m_palette, Ui::ButtonKind::Ghost, 24.0);
    Ui::StyleButton(m_okBtn, m_palette, Ui::ButtonKind::Primary, 36.0);
    for (auto const& b : m_navBtns) Ui::StyleButton(b, m_palette, Ui::ButtonKind::Secondary, 13.0);
    if (m_hintText) m_hintText.Foreground(Ui::Brush(m_palette.MutedText));
}

void RemoteWindow::UpdateTitle(std::wstring const& monitorName)
{
    if (!m_appWindow) return;
    if (!monitorName.empty())
        m_appWindow.Title(hstring(monitorName + L" · 虚拟遥控器"));
    else
        m_appWindow.Title(L"虚拟遥控器");
}

void RemoteWindow::Show(std::wstring const& monitorName)
{
    UpdateTitle(monitorName);
    bool wasVisible = m_appWindow.IsVisible();
    if (!wasVisible)
    {
        ResizeToContent();
        CenterOnScreen();
    }
    m_appWindow.Show();
    m_window.Activate();
    SetForegroundWindow(m_hwnd);
    ResizeToContent();
    if (!wasVisible) CenterOnScreen();
    else EnsureOnScreen();
}

void RemoteWindow::Hide()
{
    if (m_appWindow) m_appWindow.Hide();
}

void RemoteWindow::ResizeToContent()
{
    if (!m_root || !m_appWindow || !m_hwnd) return;
    constexpr float widthDip = 276.0f;
    m_root.Measure({ widthDip, std::numeric_limits<float>::infinity() });
    UINT dpi = GetDpiForWindow(m_hwnd);
    double scale = dpi == 0 ? 1.0 : static_cast<double>(dpi) / 96.0;
    float height = std::clamp(m_root.DesiredSize().Height, 330.0f, 440.0f);
    m_appWindow.ResizeClient({
        static_cast<int>(std::ceil(widthDip * scale)),
        static_cast<int>(std::ceil(height * scale))
    });
}

void RemoteWindow::CenterOnScreen()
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

void RemoteWindow::EnsureOnScreen()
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

void RemoteWindow::ScheduleDisplayRelayout()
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

void RemoteWindow::RelayoutForDisplayChange()
{
    if (!m_appWindow || !m_hwnd || !IsVisible()) return;
    ResizeToContent();
    EnsureOnScreen();
    SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (m_root) m_root.UpdateLayout();
}
