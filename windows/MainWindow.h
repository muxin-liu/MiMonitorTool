#pragma once

#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "PanelPlacement.h"
#include "PresetEngine.h"
#include "TrayProtocol.h"
#include "UiTheme.h"

class MainWindow
{
public:
    using SendCommand = std::function<void(TrayProtocol::Command, int)>;
    using SendParam = std::function<void(std::string const&, int)>;

    MainWindow(TrayProtocol::Snapshot const& state, SendCommand send, SendParam sendParam);
    ~MainWindow();

    MainWindow(MainWindow const&) = delete;
    MainWindow& operator=(MainWindow const&) = delete;

    void ApplyState(std::string const& presetsJson);
    void TogglePanel();
    void ShowPanel();
    void HidePanel();
    bool IsVisible() const;

    void SetTrayRectProvider(std::function<bool(RECT&)> provider) { m_trayRectProvider = std::move(provider); }

    std::function<void(std::string const&)> OnApplyPreset;
    std::function<void(std::string const&)> OnCapturePreset;
    std::function<void(int, int, int)> OnSetColorGains;
    std::function<void(int, int, int, int)> OnSetScreenLight;
    std::function<void(int, int)> OnSetBackLight;
    std::function<void(std::string const&)> OnSendKey;
    std::function<void(bool)> OnOpenSettings;
    std::function<void()> OnOpenRemote;
    std::function<void()> OnExit;

private:
    struct TabItem
    {
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton button{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::FontIcon icon{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock label{ nullptr };
    };

    struct OptionButton
    {
        int value{ 0 };
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton button{ nullptr };
        bool isColorDot{ false };
    };

    struct PresetCard
    {
        std::string id;
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton button{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border iconBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::FontIcon icon{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock nameText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock hotkeyText{ nullptr };
    };

    struct SliderControl
    {
        std::string key;
        winrt::Microsoft::UI::Xaml::Controls::Slider slider{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock valueText{ nullptr };
    };

    void SetupWindow();
    void BuildUi();
    winrt::Microsoft::UI::Xaml::Controls::StackPanel BuildQuickTab();
    winrt::Microsoft::UI::Xaml::Controls::StackPanel BuildPictureTab();
    winrt::Microsoft::UI::Xaml::Controls::StackPanel BuildGameTab();
    winrt::Microsoft::UI::Xaml::Controls::StackPanel BuildLightRemoteTab();
    winrt::Microsoft::UI::Xaml::Controls::Border BuildBacklightCapsule();
    winrt::Microsoft::UI::Xaml::Controls::Border BuildVolumeCapsule();
    winrt::Microsoft::UI::Xaml::Controls::Grid BuildFineSliderRow(
        std::wstring const& label, std::string const& key, int minVal, int maxVal, int defaultVal);
    winrt::Microsoft::UI::Xaml::Controls::Grid BuildOptionRow(
        std::vector<std::pair<int, std::wstring>> const& items,
        std::vector<OptionButton>& storage,
        std::function<void(int)> onSelect);

    void SelectTab(int index);
    void RebuildPresetCards();
    void WireSliders();
    void CreateCommitTimers();
    void ApplyPalette();
    void RefreshOptionButtonStyles();
    void RefreshPresetCardStyles();
    void UpdateCapsuleVisual(bool volume);
    void UpdateStatusRow();
    void UpdateQuickControls();
    void UpdatePictureControls();
    void UpdateGameControls();
    void UpdateLightControls();
    void UpdateVolumeGlyph();
    void SyncSliders();
    void ResizeToFitContent();
    void CapturePanelAnchor();
    void PositionPanel();
    void ScheduleDisplayRelayout();
    void RelayoutForDisplayChange();
    static LRESULT CALLBACK FrameSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclassId, DWORD_PTR refData);
    void ApplyRoundedRegion(int width, int height, double scale);
    void OpenSettings(bool presetsTab);
    void StartCommit(bool volume);
    void StopCommit(bool volume);
    void CommitVolume();
    void CommitBacklight();
    void ScheduleDebouncedParam(std::string const& key, int value);
    void ScheduleDebouncedRgbGains(int r, int g, int b);
    void ScheduleDebouncedLight(int mode, int brightness, int colorTemp, int colorValue);
    void FlushDebouncedSliders();
    double ScaleFactor() const;

    TrayProtocol::Snapshot const& m_state;
    SendCommand m_send;
    SendParam m_sendParam;
    GPro::PresetStore m_presetStore;
    std::string m_lastPresetsJson;

    winrt::Microsoft::UI::Xaml::Window m_window{ nullptr };
    winrt::Microsoft::UI::Windowing::AppWindow m_appWindow{ nullptr };
    HWND m_hwnd{ nullptr };
    bool m_dwmCorners{ false };
    std::optional<PanelPlacement::Anchor> m_panelAnchor;
    bool m_resizing{ false };
    bool m_xamlRootHooked{ false };
    bool m_relayoutPending{ false };
    double m_lastScale{ 0.0 };
    bool m_dark{ false };
    UiPalette m_palette{};
    int m_activeTab{ 0 };
    bool m_syncingControls{ false };
    bool m_fineExpanded{ false };

    winrt::Microsoft::UI::Xaml::Controls::Grid m_root{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_panelRoot{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_topArea{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ScrollViewer m_scroll{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_contentHost{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_footerWrap{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_footerSurface{ nullptr };

    winrt::Microsoft::UI::Xaml::Controls::Border m_statusDotRing{ nullptr };
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse m_statusDot{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_statusText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_statusMeta{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_hdrBadge{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_hdrBadgeText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_configureButton{ nullptr };

    winrt::Microsoft::UI::Xaml::Controls::Border m_updateBanner{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_updateBannerIcon{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_updateBannerText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_updateDownloadBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_updateIgnoreBtn{ nullptr };

    winrt::Microsoft::UI::Xaml::Controls::Border m_tabRail{ nullptr };
    std::vector<TabItem> m_tabItems;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::StackPanel> m_tabPanels;

    // Footer buttons
    winrt::Microsoft::UI::Xaml::Controls::Button m_footerSettingsBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_footerRefreshBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_footerExitBtn{ nullptr };

    // Quick Tab
    winrt::Microsoft::UI::Xaml::Controls::Grid m_presetGrid{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_restoreBaselineBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_savePresetBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_managePresetBtn{ nullptr };
    std::vector<PresetCard> m_presetCards;

    // HyperOS 42px 粗胶囊一体滑条
    winrt::Microsoft::UI::Xaml::Controls::Border m_backlightCapsule{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_backlightFill{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_backlightSlider{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_backlightLabel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_backlightValue{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_backlightIcon{ nullptr };

    winrt::Microsoft::UI::Xaml::Controls::Border m_volumeCapsule{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_volumeFill{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_volumeSlider{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_volumeLabel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_volumeValue{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_volumeIcon{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_muteButton{ nullptr };

    // Picture Tab
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_sceneLabel{ nullptr };
    std::vector<OptionButton> m_picModeButtons;
    std::vector<OptionButton> m_picLdButtons;
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_colorTempCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_gamutCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_responseCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_memcCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_hdrToneRow{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_hdrToneCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_lightSensorSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_dynDefSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_dynDefDivider{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Grid m_dynDefRow{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_fineHeaderBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_fineHintText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_fineChevron{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_fineBody{ nullptr };
    std::vector<SliderControl> m_fineSliders;
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_rgbGainsSection{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_redGainSlider{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_greenGainSlider{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_blueGainSlider{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_resetPicBtn{ nullptr };

    // Game Tab
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_mode320Switch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_freesyncSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_crosshairCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_dynCrosshairSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_sniperCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_sniperNightSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_fpsCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_fpsBinarySwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_stopwatchSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_timerCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_blackStretchCombo{ nullptr };

    // Light & Remote Tab
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_screenLightPanel{ nullptr };
    std::vector<OptionButton> m_lightModeButtons;
    winrt::Microsoft::UI::Xaml::Controls::Grid m_lightBrightRow{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_lightBrightSlider{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_lightBrightValue{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_lightTempPanel{ nullptr };
    std::vector<OptionButton> m_lightTempButtons;
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_lightColorPanel{ nullptr };
    std::vector<OptionButton> m_lightColorButtons;
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_backLightPanel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_backLightColorPanel{ nullptr };
    std::vector<OptionButton> m_backLightModeButtons;
    std::vector<OptionButton> m_backLightColorButtons;
    std::vector<OptionButton> m_sourceButtons;
    std::vector<OptionButton> m_soundOutputButtons;
    winrt::Microsoft::UI::Xaml::Controls::Button m_openRemoteBtn{ nullptr };

    // Tracked themed elements for seamless runtime Light/Dark switching
    std::vector<winrt::Microsoft::UI::Xaml::Controls::Border> m_cards;
    std::vector<winrt::Microsoft::UI::Xaml::Shapes::Rectangle> m_dividers;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::TextBlock> m_secondaryTexts;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::TextBlock> m_mutedTexts;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::TextBlock> m_primaryTexts;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::FontIcon> m_secondaryIcons;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch> m_switches;

    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_volumeCommitTimer{ nullptr };
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_backlightCommitTimer{ nullptr };
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_paramDebounceTimer{ nullptr };
    std::map<std::string, int> m_pendingParams;
    std::optional<std::array<int, 3>> m_pendingRgbGains;
    std::optional<std::array<int, 4>> m_pendingScreenLight;

    std::function<bool(RECT&)> m_trayRectProvider;
    bool m_volumeDragging{ false };
    bool m_backlightDragging{ false };
    bool m_volumeThumbWired{ false };
    bool m_backlightThumbWired{ false };
    bool m_syncingVolume{ false };
    bool m_syncingBacklight{ false };
    double m_panelWidthDip{ 384.0 };
    std::chrono::steady_clock::time_point m_lastHidden{};
    std::chrono::steady_clock::time_point m_lastFullRefresh{};
};
