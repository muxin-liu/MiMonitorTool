#pragma once

#include <windows.h>

#include <cstdint>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.h>

// HyperOS / Miuix V2 统一设计令牌与组件样式辅助。
// 亮色：柔润浅灰底 #F5F6F8 + 纯白分组卡片 #FFFFFF + 品牌蓝 #3482FF
// 暗色：冷灰微倾底 #0D0E11 + 卡片 #1E2026 + 品牌蓝 #3B8BFF（告别死黑 #000000）
struct UiPalette
{
    bool Dark{ false };

    winrt::Windows::UI::Color PanelBackground;
    winrt::Windows::UI::Color PanelSurfaceGlass;
    winrt::Windows::UI::Color PanelBorder;
    winrt::Windows::UI::Color Divider;
    winrt::Windows::UI::Color Outline;

    winrt::Windows::UI::Color PrimaryText;
    winrt::Windows::UI::Color SecondaryText;
    winrt::Windows::UI::Color MutedText;

    winrt::Windows::UI::Color CardBackground;
    winrt::Windows::UI::Color CardBorder;
    winrt::Windows::UI::Color ControlFill;
    winrt::Windows::UI::Color ControlFillHover;
    winrt::Windows::UI::Color ActiveTabFill;

    winrt::Windows::UI::Color Accent;
    winrt::Windows::UI::Color AccentFill;
    winrt::Windows::UI::Color AccentBorder;
    winrt::Windows::UI::Color AccentText;

    winrt::Windows::UI::Color CapsuleTrack;
    winrt::Windows::UI::Color CapsuleMutedFill;

    winrt::Windows::UI::Color Online;
    winrt::Windows::UI::Color Offline;
    winrt::Windows::UI::Color ErrorSoft;
    winrt::Windows::UI::Color Unknown;
    winrt::Windows::UI::Color HudGlass;
};

namespace Ui
{
    enum class ButtonKind
    {
        Secondary,
        Primary,
        Soft,
        Danger,
        Ghost,
    };

    inline winrt::Windows::UI::Color Rgb(uint8_t red, uint8_t green, uint8_t blue)
    {
        return winrt::Windows::UI::Color{ 255, red, green, blue };
    }

    inline winrt::Windows::UI::Color Rgba(uint8_t alpha, uint8_t red, uint8_t green, uint8_t blue)
    {
        return winrt::Windows::UI::Color{ alpha, red, green, blue };
    }

    inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush Brush(winrt::Windows::UI::Color const& color)
    {
        return winrt::Microsoft::UI::Xaml::Media::SolidColorBrush(color);
    }

    inline winrt::Microsoft::UI::Xaml::Media::FontFamily BodyFont()
    {
        return winrt::Microsoft::UI::Xaml::Media::FontFamily(L"MiSans, Microsoft YaHei UI");
    }

    inline winrt::Microsoft::UI::Xaml::Media::FontFamily IconFont()
    {
        return winrt::Microsoft::UI::Xaml::Media::FontFamily(L"Segoe Fluent Icons");
    }

    inline bool SystemUsesLightTheme()
    {
        DWORD light = 1;
        DWORD size = sizeof(light);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) != ERROR_SUCCESS)
        {
            light = 1;
        }
        return light != 0;
    }

    inline UiPalette Palette(bool dark)
    {
        if (!dark)
        {
            return UiPalette{
                false,
                Rgb(0xF5, 0xF6, 0xF8),          // PanelBackground
                Rgba(0xC8, 0xF5, 0xF6, 0xF8),   // PanelSurfaceGlass (配合 Acrylic 透出壁纸)
                Rgba(0x18, 0x0F, 0x17, 0x2A),   // PanelBorder
                Rgba(0x11, 0x0F, 0x17, 0x2A),   // Divider
                Rgba(0x13, 0x0F, 0x17, 0x2A),   // Outline
                Rgb(0x14, 0x17, 0x1F),          // PrimaryText
                Rgba(0xC7, 0x14, 0x17, 0x1F),   // SecondaryText
                Rgba(0x8A, 0x14, 0x17, 0x1F),   // MutedText
                Rgb(0xFF, 0xFF, 0xFF),          // CardBackground
                Rgba(0x12, 0x0F, 0x17, 0x2A),   // CardBorder
                Rgb(0xEC, 0xEE, 0xF2),          // ControlFill
                Rgb(0xE1, 0xE4, 0xEA),          // ControlFillHover
                Rgb(0xFF, 0xFF, 0xFF),          // ActiveTabFill
                Rgb(0x34, 0x82, 0xFF),          // Accent
                Rgba(0x1C, 0x34, 0x82, 0xFF),   // AccentFill (~11%)
                Rgba(0x3D, 0x34, 0x82, 0xFF),   // AccentBorder (~24%)
                Rgb(0x22, 0x6C, 0xE8),          // AccentText
                Rgb(0xE8, 0xEB, 0xF0),          // CapsuleTrack
                Rgb(0x9A, 0xA3, 0xB2),          // CapsuleMutedFill
                Rgb(0x1F, 0xA4, 0x50),          // Online
                Rgb(0xE5, 0x48, 0x3A),          // Offline
                Rgba(0x1A, 0xE5, 0x48, 0x3A),   // ErrorSoft (~10%)
                Rgb(0x8A, 0x91, 0x9E),          // Unknown
                Rgba(0xB8, 0xFF, 0xFF, 0xFF),   // HudGlass
            };
        }
        return UiPalette{
            true,
            Rgb(0x0D, 0x0E, 0x11),              // PanelBackground（冷灰暗底）
            Rgba(0xC2, 0x12, 0x14, 0x1A),       // PanelSurfaceGlass
            Rgba(0x1A, 0xFF, 0xFF, 0xFF),       // PanelBorder
            Rgba(0x14, 0xFF, 0xFF, 0xFF),       // Divider
            Rgba(0x15, 0xFF, 0xFF, 0xFF),       // Outline
            Rgb(0xF2, 0xF4, 0xF8),              // PrimaryText
            Rgba(0xC7, 0xF2, 0xF4, 0xF8),       // SecondaryText
            Rgba(0x85, 0xF2, 0xF4, 0xF8),       // MutedText
            Rgb(0x1E, 0x20, 0x26),              // CardBackground
            Rgba(0x14, 0xFF, 0xFF, 0xFF),       // CardBorder
            Rgb(0x28, 0x2B, 0x33),              // ControlFill
            Rgb(0x32, 0x36, 0x40),              // ControlFillHover
            Rgb(0x2E, 0x32, 0x3D),              // ActiveTabFill
            Rgb(0x3B, 0x8B, 0xFF),              // Accent
            Rgba(0x2E, 0x3B, 0x8B, 0xFF),       // AccentFill (~18%)
            Rgba(0x57, 0x3B, 0x8B, 0xFF),       // AccentBorder (~34%)
            Rgb(0x7C, 0xB3, 0xFF),              // AccentText
            Rgb(0x26, 0x29, 0x32),              // CapsuleTrack
            Rgb(0x54, 0x5B, 0x6B),              // CapsuleMutedFill
            Rgb(0x42, 0xC9, 0x73),              // Online
            Rgb(0xF2, 0x63, 0x57),              // Offline
            Rgba(0x24, 0xF2, 0x63, 0x57),       // ErrorSoft (~14%)
            Rgb(0x7D, 0x84, 0x94),              // Unknown
            Rgba(0xBD, 0x1C, 0x1E, 0x26),       // HudGlass
        };
    }

    inline winrt::Microsoft::UI::Xaml::Controls::FontIcon Icon(wchar_t const* glyph, double size = 15.0)
    {
        winrt::Microsoft::UI::Xaml::Controls::FontIcon ic;
        ic.FontFamily(IconFont());
        ic.Glyph(glyph);
        ic.FontSize(size);
        ic.VerticalAlignment(winrt::Microsoft::UI::Xaml::VerticalAlignment::Center);
        return ic;
    }

    inline winrt::Microsoft::UI::Xaml::Controls::Border Card(
        UiPalette const& p,
        winrt::Microsoft::UI::Xaml::Thickness padding = { 14, 12, 14, 12 },
        double radius = 16.0)
    {
        winrt::Microsoft::UI::Xaml::Controls::Border b;
        b.CornerRadius(winrt::Microsoft::UI::Xaml::CornerRadius{ radius, radius, radius, radius });
        b.Padding(padding);
        b.Background(Brush(p.CardBackground));
        b.BorderBrush(Brush(p.CardBorder));
        b.BorderThickness(winrt::Microsoft::UI::Xaml::Thickness{ 1, 1, 1, 1 });
        return b;
    }

    inline void ApplyCardPalette(winrt::Microsoft::UI::Xaml::Controls::Border const& b, UiPalette const& p)
    {
        if (!b) return;
        b.Background(Brush(p.CardBackground));
        b.BorderBrush(Brush(p.CardBorder));
    }

    inline winrt::Microsoft::UI::Xaml::Controls::TextBlock SmallTitle(wchar_t const* text, UiPalette const& p)
    {
        winrt::Microsoft::UI::Xaml::Controls::TextBlock t;
        t.Text(text);
        t.FontFamily(BodyFont());
        t.FontSize(11.5);
        t.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        t.Foreground(Brush(p.MutedText));
        t.Margin(winrt::Microsoft::UI::Xaml::Thickness{ 5, 2, 0, -4 });
        return t;
    }

    inline winrt::Microsoft::UI::Xaml::Shapes::Rectangle InsetDivider(
        UiPalette const& p, double horizontalMargin = 14.0)
    {
        winrt::Microsoft::UI::Xaml::Shapes::Rectangle r;
        r.Height(1);
        r.Margin(winrt::Microsoft::UI::Xaml::Thickness{ horizontalMargin, 0, horizontalMargin, 0 });
        r.Fill(Brush(p.Divider));
        return r;
    }

    // 同步 ToggleButton 各个 VisualState 资源，防止 WinUI 默认蓝色抢色。
    inline void SetToggleBrushes(
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton const& btn,
        winrt::Windows::UI::Color const& normalBg,
        winrt::Windows::UI::Color const& hoverBg,
        winrt::Windows::UI::Color const& normalFg,
        winrt::Windows::UI::Color const& normalBorder,
        winrt::Windows::UI::Color const& checkedBg,
        winrt::Windows::UI::Color const& checkedFg,
        winrt::Windows::UI::Color const& checkedBorder,
        bool isActive)
    {
        using winrt::box_value;
        auto res = btn.Resources();
        res.Insert(box_value(L"ToggleButtonBackground"), Brush(normalBg));
        res.Insert(box_value(L"ToggleButtonBackgroundPointerOver"), Brush(hoverBg));
        res.Insert(box_value(L"ToggleButtonBackgroundPressed"), Brush(hoverBg));
        res.Insert(box_value(L"ToggleButtonBackgroundChecked"), Brush(checkedBg));
        res.Insert(box_value(L"ToggleButtonBackgroundCheckedPointerOver"), Brush(checkedBg));
        res.Insert(box_value(L"ToggleButtonBackgroundCheckedPressed"), Brush(checkedBg));
        res.Insert(box_value(L"ToggleButtonForeground"), Brush(normalFg));
        res.Insert(box_value(L"ToggleButtonForegroundPointerOver"), Brush(normalFg));
        res.Insert(box_value(L"ToggleButtonForegroundPressed"), Brush(normalFg));
        res.Insert(box_value(L"ToggleButtonForegroundChecked"), Brush(checkedFg));
        res.Insert(box_value(L"ToggleButtonForegroundCheckedPointerOver"), Brush(checkedFg));
        res.Insert(box_value(L"ToggleButtonForegroundCheckedPressed"), Brush(checkedFg));
        res.Insert(box_value(L"ToggleButtonBorderBrush"), Brush(normalBorder));
        res.Insert(box_value(L"ToggleButtonBorderBrushPointerOver"), Brush(normalBorder));
        res.Insert(box_value(L"ToggleButtonBorderBrushPressed"), Brush(normalBorder));
        res.Insert(box_value(L"ToggleButtonBorderBrushChecked"), Brush(checkedBorder));
        res.Insert(box_value(L"ToggleButtonBorderBrushCheckedPointerOver"), Brush(checkedBorder));
        res.Insert(box_value(L"ToggleButtonBorderBrushCheckedPressed"), Brush(checkedBorder));

        btn.Background(Brush(isActive ? checkedBg : normalBg));
        btn.Foreground(Brush(isActive ? checkedFg : normalFg));
        btn.BorderBrush(Brush(isActive ? checkedBorder : normalBorder));
    }

    inline void StylePrimaryTab(
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton const& btn,
        bool active,
        UiPalette const& p)
    {
        if (!btn) return;
        btn.CornerRadius(winrt::Microsoft::UI::Xaml::CornerRadius{ 10, 10, 10, 10 });
        btn.BorderThickness(winrt::Microsoft::UI::Xaml::Thickness{ 1, 1, 1, 1 });
        SetToggleBrushes(
            btn,
            Rgba(0, 0, 0, 0),
            p.ControlFillHover,
            p.MutedText,
            Rgba(0, 0, 0, 0),
            p.ActiveTabFill,
            p.PrimaryText,
            p.Outline,
            active);
    }

    inline void StyleOptionPill(
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton const& btn,
        bool active,
        UiPalette const& p)
    {
        if (!btn) return;
        btn.CornerRadius(winrt::Microsoft::UI::Xaml::CornerRadius{ 10, 10, 10, 10 });
        btn.BorderThickness(winrt::Microsoft::UI::Xaml::Thickness{ 1, 1, 1, 1 });
        SetToggleBrushes(
            btn,
            p.ControlFill,
            p.ControlFillHover,
            p.SecondaryText,
            Rgba(0, 0, 0, 0),
            p.AccentFill,
            p.AccentText,
            p.AccentBorder,
            active);
    }

    inline void StyleButton(
        winrt::Microsoft::UI::Xaml::Controls::Button const& btn,
        UiPalette const& p,
        ButtonKind kind,
        double radius = 11.0)
    {
        if (!btn) return;
        winrt::Windows::UI::Color bg = p.ControlFill;
        winrt::Windows::UI::Color hover = p.ControlFillHover;
        winrt::Windows::UI::Color fg = p.PrimaryText;
        winrt::Windows::UI::Color border = Rgba(0, 0, 0, 0);

        switch (kind)
        {
        case ButtonKind::Primary:
            bg = p.Accent;
            hover = p.Dark ? Rgb(0x52, 0x9B, 0xFF) : Rgb(0x24, 0x72, 0xF5);
            fg = Rgb(0xFF, 0xFF, 0xFF);
            break;
        case ButtonKind::Soft:
            bg = p.AccentFill;
            hover = p.AccentBorder;
            fg = p.AccentText;
            border = p.AccentBorder;
            break;
        case ButtonKind::Danger:
            bg = p.ErrorSoft;
            hover = p.Dark ? Rgba(0x38, 0xF2, 0x63, 0x57) : Rgba(0x2A, 0xE5, 0x48, 0x3A);
            fg = p.Offline;
            break;
        case ButtonKind::Ghost:
            bg = Rgba(0, 0, 0, 0);
            hover = p.ControlFill;
            fg = p.SecondaryText;
            break;
        case ButtonKind::Secondary:
        default:
            break;
        }

        using winrt::box_value;
        auto res = btn.Resources();
        res.Insert(box_value(L"ButtonBackground"), Brush(bg));
        res.Insert(box_value(L"ButtonBackgroundPointerOver"), Brush(hover));
        res.Insert(box_value(L"ButtonBackgroundPressed"), Brush(hover));
        res.Insert(box_value(L"ButtonForeground"), Brush(fg));
        res.Insert(box_value(L"ButtonForegroundPointerOver"), Brush(fg));
        res.Insert(box_value(L"ButtonForegroundPressed"), Brush(fg));
        res.Insert(box_value(L"ButtonBorderBrush"), Brush(border));
        res.Insert(box_value(L"ButtonBorderBrushPointerOver"), Brush(border));
        res.Insert(box_value(L"ButtonBorderBrushPressed"), Brush(border));

        btn.CornerRadius(winrt::Microsoft::UI::Xaml::CornerRadius{ radius, radius, radius, radius });
        btn.BorderThickness(winrt::Microsoft::UI::Xaml::Thickness{ 1, 1, 1, 1 });
        btn.Background(Brush(bg));
        btn.Foreground(Brush(fg));
        btn.BorderBrush(Brush(border));
    }

    inline void StyleToggleSwitchAccent(
        winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch const& sw,
        UiPalette const& p)
    {
        if (!sw) return;
        using winrt::box_value;
        auto res = sw.Resources();
        res.Insert(box_value(L"ToggleSwitchFillOn"), Brush(p.Accent));
        res.Insert(box_value(L"ToggleSwitchFillOnPointerOver"), Brush(p.Accent));
        res.Insert(box_value(L"ToggleSwitchFillOnPressed"), Brush(p.Accent));
    }
}
