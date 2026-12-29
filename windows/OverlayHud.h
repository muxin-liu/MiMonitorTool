#pragma once

#include <windows.h>

#include <string>

#include <winrt/Microsoft.UI.Composition.SystemBackdrops.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "UiTheme.h"

class OverlayHud
{
public:
    OverlayHud();
    ~OverlayHud();

    OverlayHud(OverlayHud const&) = delete;
    OverlayHud& operator=(OverlayHud const&) = delete;

    void ShowVolume(int volume, int maximum, bool muted, std::wstring const& title = {});
    void UpdateVolume(int volume, int maximum, bool muted, std::wstring const& title = {});
    void ShowAction(std::wstring const& title, std::wstring const& subtitle);
    bool IsVisible() const { return m_appWindow && m_appWindow.IsVisible(); }

private:
    static LRESULT CALLBACK FrameProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclassId, DWORD_PTR refData);
    void PositionAndReveal(int widthDip, int heightDip);
    void UpdateBarFill();
    void ApplyTheme();
    void ScheduleDisplayRelayout();

    winrt::Microsoft::UI::Xaml::Window m_window{ nullptr };
    winrt::Microsoft::UI::Windowing::AppWindow m_appWindow{ nullptr };
    HWND m_hwnd{ nullptr };
    winrt::Microsoft::UI::Composition::SystemBackdrops::DesktopAcrylicController m_backdrop{ nullptr };
    winrt::Microsoft::UI::Composition::SystemBackdrops::SystemBackdropConfiguration m_backdropConfig{ nullptr };

    winrt::Microsoft::UI::Xaml::Controls::Border m_card{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_volumePanel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_title{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_icon{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_barTrack{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_barFill{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_value{ nullptr };

    winrt::Microsoft::UI::Xaml::Controls::Grid m_actionPanel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_actionBadge{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_actionIcon{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_actionTitle{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_subtitle{ nullptr };

    UiPalette m_palette{};
    double m_ratio{ 0.0 };
    bool m_muted{ false };

    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_hideTimer{ nullptr };
    int m_lastWidthDip{ 316 };
    int m_lastHeightDip{ 76 };
    bool m_relayoutPending{ false };
};
