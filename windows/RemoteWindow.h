#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "UiTheme.h"

class RemoteWindow
{
public:
    RemoteWindow();
    ~RemoteWindow();

    RemoteWindow(RemoteWindow const&) = delete;
    RemoteWindow& operator=(RemoteWindow const&) = delete;

    void Show(std::wstring const& monitorName = {});
    void Hide();
    bool IsVisible() const { return m_appWindow && m_appWindow.IsVisible(); }
    void UpdateTitle(std::wstring const& monitorName);

    std::function<void(std::string const&)> OnSendKey;

private:
    void BuildUi();
    void ApplyTheme();
    void ResizeToContent();
    void CenterOnScreen();
    void EnsureOnScreen();
    void ScheduleDisplayRelayout();
    void RelayoutForDisplayChange();
    void Send(std::string const& keycode);
    static LRESULT CALLBACK FrameSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclassId, DWORD_PTR refData);

    winrt::Microsoft::UI::Xaml::Window m_window{ nullptr };
    winrt::Microsoft::UI::Windowing::AppWindow m_appWindow{ nullptr };
    HWND m_hwnd{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Grid m_root{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_surface{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_powerBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_muteBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_volRocker{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_volDownBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_volUpBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Shapes::Rectangle m_volSep{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_dpadRing{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_okBtn{ nullptr };
    std::vector<winrt::Microsoft::UI::Xaml::Controls::Button> m_dpadDirBtns;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::Button> m_navBtns;
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_hintText{ nullptr };
    std::vector<winrt::Microsoft::UI::Xaml::Shapes::Rectangle> m_dpadLines;
    UiPalette m_palette{};
    bool m_xamlRootHooked{ false };
    bool m_relayoutPending{ false };
    double m_lastScale{ 0.0 };
};
