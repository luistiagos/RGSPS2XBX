// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "BuildVersion.h"
#include "CDVD/CDVDcommon.h"
#include "GS/Renderers/Common/GSDevice.h"
#include "GS/Renderers/Common/GSTexture.h"
#include "Achievements.h"
#include "CDVD/CDVDdiscReader.h"
#include "GameList.h"
#include "Host.h"
#include "Host/AudioStream.h"
#include "INISettingsInterface.h"
#include "ImGui/FullscreenUI.h"
#include "ImGui/FullscreenUI_Internal.h"
#include "ImGui/ImGuiFullscreen.h"
#include "ImGui/ImGuiManager.h"
#include "ImGui/ImGuiOverlays.h"
#include "Input/InputManager.h"
#include "MTGS.h"
#include "Patch.h"
#include "SupportURLs.h"
#include "USB/USB.h"
#include "VMManager.h"
#include "ps2/BiosTools.h"

#include "common/Console.h"
#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"
#include "common/SettingsInterface.h"
#include "common/SmallString.h"
#include "common/StringUtil.h"
#include "common/Threading.h"
#include "common/HTTPDownloader.h"
#include "pcsx2/RomDownloader.h"
#include <unordered_set>

#include "SIO/Memcard/MemoryCardFile.h"
#include "SIO/Pad/Pad.h"
#include "SIO/Sio.h"

#include "IconsFontAwesome.h"
#include "IconsPromptFont.h"
#include "imgui.h"
#include "imgui_internal.h"

#include "fmt/chrono.h"

//////////////////////////////////////////////////////////////////////////
// Utility
//////////////////////////////////////////////////////////////////////////

TinyString FullscreenUI::TimeToPrintableString(time_t t)
{
	struct tm lt = {};
#ifdef _MSC_VER
	localtime_s(&lt, &t);
#else
	localtime_r(&t, &lt);
#endif

	TinyString ret;
	std::strftime(ret.data(), ret.buffer_size(), "%c", &lt);
	ret.update_size();
	return ret;
}

void FullscreenUI::GetStandardSelectionFooterText(SmallStringBase& dest, bool back_instead_of_cancel)
{
	if (IsGamepadInputSource())
	{
		const bool circleOK = ImGui::GetIO().ConfigNavSwapGamepadButtons;
		const auto glyphs = GetGamepadGlyphs();
		ImGuiFullscreen::CreateFooterTextString(
			dest,
			std::array{
				std::make_pair(glyphs.dpad_ud, FSUI_VSTR("Mudar Seleção")),
				std::make_pair(glyphs.confirm(circleOK), FSUI_VSTR("Selecionar")),
				std::make_pair(glyphs.cancel(circleOK), back_instead_of_cancel ? FSUI_VSTR("Voltar") : FSUI_VSTR("Cancelar")),
			});
	}
	else
	{
		ImGuiFullscreen::CreateFooterTextString(
			dest, std::array{
					  std::make_pair("[Cima / Baixo]", FSUI_VSTR("Mudar Seleção")),
					  std::make_pair("[Enter]", FSUI_VSTR("Selecionar")),
					  std::make_pair("[Esc]", back_instead_of_cancel ? FSUI_VSTR("Voltar") : FSUI_VSTR("Cancelar")),
				  });
	}
}

void FullscreenUI::SetStandardSelectionFooterText(bool back_instead_of_cancel)
{
	SmallString text;
	GetStandardSelectionFooterText(text, back_instead_of_cancel);
	ImGuiFullscreen::SetFullscreenFooterText(text);
}

void ImGuiFullscreen::GetChoiceDialogHelpText(SmallStringBase& dest)
{
	FullscreenUI::GetStandardSelectionFooterText(dest, false);
}

void ImGuiFullscreen::GetFileSelectorHelpText(SmallStringBase& dest)
{
	if (IsGamepadInputSource())
	{
		const bool circleOK = ImGui::GetIO().ConfigNavSwapGamepadButtons;
		const bool swapNorthWest = ImGuiManager::IsGamepadNorthWestSwapped();
		const auto glyphs = GetGamepadGlyphs();
		ImGuiFullscreen::CreateFooterTextString(
			dest, std::array{
					  std::make_pair(glyphs.dpad_ud, FSUI_VSTR("Mudar Seleção")),
					  std::make_pair(swapNorthWest ? glyphs.west : glyphs.north, FSUI_VSTR("Pasta Anterior")),
					  std::make_pair(glyphs.confirm(circleOK), FSUI_VSTR("Selecionar")),
					  std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Cancelar")),
				  });
	}
	else
	{
		ImGuiFullscreen::CreateFooterTextString(
			dest,
			std::array{
				std::make_pair("[Cima / Baixo]", FSUI_VSTR("Mudar Seleção")),
				std::make_pair("[Backspace]", FSUI_VSTR("Pasta Anterior")),
				std::make_pair("[Enter]", FSUI_VSTR("Selecionar")),
				std::make_pair("[Esc]", FSUI_VSTR("Cancelar")),
			});
	}
}

void ImGuiFullscreen::GetInputDialogHelpText(SmallStringBase& dest, bool input_focused)
{
	if (IsGamepadInputSource())
	{
		const bool circleOK = ImGui::GetIO().ConfigNavSwapGamepadButtons;
		const auto glyphs = GetGamepadGlyphs();
#if defined(WINRT_XBOX)
		const char* select_icon = input_focused ? GetOpenKeyboardButtonIcon() : glyphs.confirm(circleOK);
		const std::string_view select_text = input_focused ? FSUI_VSTR("Abrir Teclado") : FSUI_VSTR("Selecionar");
		CreateFooterTextString(dest, std::array{
										 std::make_pair(select_icon, select_text),
										 std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Cancelar")),
									 });
#else
		CreateFooterTextString(dest, std::array{
										 std::make_pair("[Teclado]", FSUI_VSTR("Digitar Texto")),
										 std::make_pair(glyphs.confirm(circleOK), FSUI_VSTR("Selecionar")),
										 std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Cancelar")),
									 });
#endif
	}
	else
	{
		CreateFooterTextString(dest, std::array{
#if !defined(WINRT_XBOX)
										 std::make_pair("[Teclado]", FSUI_VSTR("Digitar Texto")),
#endif
										 std::make_pair("[Enter]", FSUI_VSTR("Selecionar")),
										 std::make_pair("[Esc]", FSUI_VSTR("Cancelar")),
									 });
	}
}

void FullscreenUI::ApplyLayoutSettings(const SettingsInterface* bsi)
{
	ImGuiIO& io = ImGui::GetIO();
#define GET_SETTINGS_VALUE(type, section, key, default) \
	(bsi ? bsi->Get##type##Value(section, key, default) : Host::GetBase##type##SettingValue(section, key, default))

	SmallString swap_mode = GET_SETTINGS_VALUE(SmallString, "UI", "SwapOKFullscreenUI", "auto");

	// Check Nintendo Setting
	SmallString sdl2_nintendo_mode = GET_SETTINGS_VALUE(SmallString, "UI", "SDL2NintendoLayout", "false");
	// Check glyph preference
	SmallString glyph_mode = GET_SETTINGS_VALUE(SmallString, "UI", "FullscreenUIGlyphStyle", "auto");

	const auto parse_glyph_layout = [](const SmallString& mode) -> InputLayout {
		if (mode == "xbox")
			return InputLayout::Xbox;
		if (mode == "playstation")
			return InputLayout::Playstation;
		if (mode == "nintendo")
			return InputLayout::Nintendo;
		if (mode == "generic")
			return InputLayout::Generic;
		return InputLayout::Unknown;
	};

	InputManager::SetGamepadIconPreference(parse_glyph_layout(glyph_mode));

	const InputLayout layout = ImGuiFullscreen::GetGamepadLayout();

	if ((sdl2_nintendo_mode == "true" || sdl2_nintendo_mode == "auto") && layout == InputLayout::Nintendo)
	{
		// Apply
		ImGuiManager::SwapGamepadNorthWest(true);

		// Check swap_mode if A/B should also be swapped
		if (swap_mode == "auto")
		{
			io.ConfigNavSwapGamepadButtons = true;
			return;
		}
	}
	else
		ImGuiManager::SwapGamepadNorthWest(false);

	if (swap_mode == "true")
		io.ConfigNavSwapGamepadButtons = true;
	else if (swap_mode == "false")
		io.ConfigNavSwapGamepadButtons = false;
	else if (swap_mode == "auto")
	{
		// Check gamepad
		if (layout == InputLayout::Nintendo)
		{
			io.ConfigNavSwapGamepadButtons = true;
			return;
		}

		// Check language
		if (Host::LocaleCircleConfirm())
		{
			io.ConfigNavSwapGamepadButtons = true;
			return;
		}

		// Check BIOS
		SmallString bios_selection = GET_SETTINGS_VALUE(SmallString, "Filenames", "BIOS", "");

		if (bios_selection != "")
		{
			u32 bios_version, bios_region;
			std::string bios_description, bios_zone;
			if (IsBIOS(Path::Combine(EmuFolders::Bios, bios_selection).c_str(), bios_version, bios_description, bios_region, bios_zone))
			{
				// Japan, Asia, China
				if (bios_region == 0 || bios_region == 4 || bios_region == 6)
				{
					io.ConfigNavSwapGamepadButtons = true;
					return;
				}
			}
		}

		// X is confirm
		io.ConfigNavSwapGamepadButtons = false;
		return;
	}
	// Invalid setting
	else
		io.ConfigNavSwapGamepadButtons = false;
#undef GET_SETTINGS_VALUE
}

void FullscreenUI::LocaleChanged()
{
	ApplyLayoutSettings();
}

void FullscreenUI::GamepadLayoutChanged()
{
	ApplyLayoutSettings();
}

void FullscreenUI::PreferEnglishGameListChanged()
{
	s_prefer_english_titles = Host::GetBaseBoolSettingValue("UI", "PreferEnglishGameList", false);
}

// When drawing an svg to a non-integer size, we get a padded texture.
// This function crops off this padding by setting the image UV for the draw.
// We currently only use integer sizes for images, but I wrote this before checking that.
void FullscreenUI::DrawSvgTexture(GSTexture* padded_texture, ImVec2 unpadded_size)
{
	if (padded_texture != GetPlaceholderTexture().get())
	{
		const ImVec2 padded_size(padded_texture->GetWidth(), padded_texture->GetHeight());
		const ImVec2 uv1 = unpadded_size / padded_size;
		ImGui::Image(reinterpret_cast<ImTextureID>(padded_texture->GetNativeHandle()), unpadded_size, ImVec2(0.0f, 0.0f), uv1);
	}
	else
	{
		// Placeholder is a png file and should be scaled by ImGui
		ImGui::Image(reinterpret_cast<ImTextureID>(padded_texture->GetNativeHandle()), unpadded_size);
	}
}

void FullscreenUI::DrawCachedSvgTexture(const std::string& path, ImVec2 size, SvgScaling mode)
{
	DrawSvgTexture(GetCachedSvgTexture(path, size, mode), size);
}

void FullscreenUI::DrawCachedSvgTextureAsync(const std::string& path, ImVec2 size, SvgScaling mode)
{
	DrawSvgTexture(GetCachedSvgTextureAsync(path, size, mode), size);
}

// p_unpadded_max should be equal to p_min + unpadded_size
void FullscreenUI::DrawListSvgTexture(ImDrawList* drawList, GSTexture* padded_texture, const ImVec2& p_min, const ImVec2& p_unpadded_max)
{
	const ImVec2 unpadded_size = p_unpadded_max - p_min;
	if (padded_texture != GetPlaceholderTexture().get())
	{
		const ImVec2 padded_size(padded_texture->GetWidth(), padded_texture->GetHeight());
		const ImVec2 uv1 = unpadded_size / padded_size;
		drawList->AddImage(reinterpret_cast<ImTextureID>(padded_texture->GetNativeHandle()), p_min, p_unpadded_max, ImVec2(0.0f, 0.0f), uv1);
	}
	else
	{
		// Placeholder is a png file and should be scaled by ImGui
		drawList->AddImage(reinterpret_cast<ImTextureID>(padded_texture->GetNativeHandle()), p_min, p_unpadded_max);
	}
}

//////////////////////////////////////////////////////////////////////////
// Main
//////////////////////////////////////////////////////////////////////////

bool FullscreenUI::Initialize()
{
	if (s_initialized)
		return true;

	if (s_tried_to_initialize)
		return false;

	ImGuiFullscreen::SetTheme(Host::GetBaseStringSettingValue("UI", "FullscreenUITheme", "Dark"));
	ImGuiFullscreen::UpdateLayoutScale();
	ImGuiFullscreen::UpdateFontScale();
	ApplyLayoutSettings();
	PreferEnglishGameListChanged();

	if (!ImGuiFullscreen::Initialize("fullscreenui/placeholder.png") || !LoadResources())
	{
		DestroyResources();
		ImGuiFullscreen::Shutdown(true);
		s_tried_to_initialize = true;
		return false;
	}

	s_initialized = true;
	s_hotkey_list_cache = InputManager::GetHotkeyList();
	MTGS::SetRunIdle(true);

	LoadCustomBackground();

#if defined(WINRT_XBOX)
	if (VMManager::HasValidVM() || VMManager::GetState() == VMState::Initializing)
	{
		UpdateGameDetails(VMManager::GetDiscPath(), VMManager::GetDiscSerial(), VMManager::GetTitle(s_prefer_english_titles), VMManager::GetDiscCRC(),
			VMManager::GetCurrentCRC());

		if (!s_pause_menu_was_open)
			s_current_main_window = MainWindowType::None;
	}
	else
	{
		const bool open_main_window = s_current_main_window == MainWindowType::None;
		if (open_main_window)
			ReturnToMainWindow();
	}
#else
	if (VMManager::HasValidVM())
	{
		UpdateGameDetails(VMManager::GetDiscPath(), VMManager::GetDiscSerial(), VMManager::GetTitle(s_prefer_english_titles), VMManager::GetDiscCRC(),
			VMManager::GetCurrentCRC());
	}
	else
	{
		const bool open_main_window = s_current_main_window == MainWindowType::None;
		if (open_main_window)
			ReturnToMainWindow();
	}
#endif

	ForceKeyNavEnabled();
	return true;
}

bool FullscreenUI::IsInitialized()
{
	return s_initialized;
}

void FullscreenUI::ReloadSvgResources()
{
	LoadSvgResources();
}

bool FullscreenUI::HasActiveWindow()
{
	return s_initialized && (s_current_main_window != MainWindowType::None || AreAnyDialogsOpen());
}

bool FullscreenUI::AreAnyDialogsOpen()
{
	return (s_save_state_selector_open || s_about_window_open || s_cover_downloader_open ||
			s_achievements_login_open || s_input_binding_type != InputBindingInfo::Type::Unknown ||
			ImGuiFullscreen::IsChoiceDialogOpen() || ImGuiFullscreen::IsFileSelectorOpen());
}

void FullscreenUI::CheckForConfigChanges(const Pcsx2Config& old_config)
{
	if (!IsInitialized())
		return;

	ImGuiFullscreen::SetTheme(Host::GetBaseStringSettingValue("UI", "FullscreenUITheme", "Dark"));

	MTGS::RunOnGSThread([]() {
		LoadCustomBackground();
	});

	// If achievements got disabled, we might have the menu open...
	// That means we're going to be reaching achievement state.
	if (old_config.Achievements.Enabled && !EmuConfig.Achievements.Enabled)
	{
		// So, wait just in case.
		MTGS::RunOnGSThread([]() {
			if (s_current_main_window == MainWindowType::Achievements || s_current_main_window == MainWindowType::Leaderboards)
			{
				ReturnToPreviousWindow();
			}
		});
		MTGS::WaitGS(false, false, false);
	}

	if (old_config.FullpathToBios() != EmuConfig.FullpathToBios())
	{
		MTGS::RunOnGSThread([]() {
			ApplyLayoutSettings();
		});
	}
}

void FullscreenUI::OnVMStarted()
{
	RomDownloader::Manager::GetInstance().OnVMStarting();

#if defined(WINRT_XBOX)
	MTGS::RunOnGSThread([]() {
		s_current_main_window = MainWindowType::None;
		QueueResetFocus(FocusResetType::WindowChanged);
	});
#else
	if (!IsInitialized())
		return;

	MTGS::RunOnGSThread([]() {
		if (!IsInitialized())
			return;

		s_current_main_window = MainWindowType::None;
		QueueResetFocus(FocusResetType::WindowChanged);
	});
#endif
}

void FullscreenUI::OnVMDestroyed()
{
	RomDownloader::Manager::GetInstance().OnVMDestroyed();

	if (!IsInitialized())
		return;

	MTGS::RunOnGSThread([]() {
		if (!IsInitialized())
			return;

		s_pause_menu_was_open = false;
		s_was_paused_on_quick_menu_open = false;
		s_current_pause_submenu = PauseSubMenu::None;
		ReturnToMainWindow();
	});
}

void FullscreenUI::OnVMResumed()
{
	if (!IsInitialized())
		return;

	MTGS::RunOnGSThread([]() {
		if (!IsInitialized())
			return;

		if (s_current_main_window == MainWindowType::PauseMenu ||
			s_current_main_window == MainWindowType::Settings ||
			s_current_main_window == MainWindowType::Achievements ||
			s_current_main_window == MainWindowType::Leaderboards)
		{
			s_current_main_window = MainWindowType::None;
			s_current_pause_submenu = PauseSubMenu::None;
			s_pause_menu_was_open = false;
			QueueResetFocus(FocusResetType::WindowChanged);
		}
	});
}

void FullscreenUI::GameChanged(std::string path, std::string serial, std::string title, u32 disc_crc, u32 crc)
{
	if (!IsInitialized())
		return;

	MTGS::RunOnGSThread([path = std::move(path), serial = std::move(serial), title = std::move(title), disc_crc, crc]() {
		if (!IsInitialized())
			return;

		UpdateGameDetails(std::move(path), std::move(serial), std::move(title), disc_crc, crc);
	});
}

void FullscreenUI::UpdateGameDetails(std::string path, std::string serial, std::string title, u32 disc_crc, u32 crc)
{
	if (!serial.empty())
		s_current_game_subtitle = fmt::format("{} / {:08X}", serial, crc);
	else
		s_current_game_subtitle = {};

	s_current_game_title = std::move(title);
	s_current_disc_serial = std::move(serial);
	s_current_disc_path = std::move(path);
	s_current_disc_crc = disc_crc;
}

void FullscreenUI::PauseForMenuOpen(bool set_pause_menu_open)
{
	s_was_paused_on_quick_menu_open = (VMManager::GetState() == VMState::Paused);
	if (Host::GetBoolSettingValue("UI", "PauseOnMenu", true) && !s_was_paused_on_quick_menu_open)
		Host::RunOnCPUThread([]() { VMManager::SetPaused(true); });

	s_pause_menu_was_open |= set_pause_menu_open;
}

void FullscreenUI::OpenPauseMenu()
{
	if (!VMManager::HasValidVM())
		return;

	if (SaveStateSelectorUI::IsOpen())
	{
		SaveStateSelectorUI::Close();
		return;
	}

	MTGS::RunOnGSThread([]() {
		if (!ImGuiManager::InitializeFullscreenUI() || s_current_main_window != MainWindowType::None)
			return;

		PauseForMenuOpen(true);
		ForceKeyNavEnabled();
		s_current_main_window = MainWindowType::PauseMenu;
		s_current_pause_submenu = PauseSubMenu::None;
		QueueResetFocus(FocusResetType::WindowChanged);
	});
}

void FullscreenUI::ClosePauseMenu()
{
	if (!IsInitialized() || !VMManager::HasValidVM())
		return;

	if (VMManager::GetState() == VMState::Paused && !s_was_paused_on_quick_menu_open)
		Host::RunOnCPUThread([]() { VMManager::SetPaused(false); });

	s_current_main_window = MainWindowType::None;
	s_current_pause_submenu = PauseSubMenu::None;
	s_pause_menu_was_open = false;
	QueueResetFocus(FocusResetType::WindowChanged);
}

void FullscreenUI::OpenPauseSubMenu(PauseSubMenu submenu)
{
	s_current_main_window = MainWindowType::PauseMenu;
	s_current_pause_submenu = submenu;
	QueueResetFocus(FocusResetType::WindowChanged);
}

void FullscreenUI::Shutdown(bool clear_state)
{
	if (clear_state)
	{
		CancelAllHddOperations();
		CloseSaveStateSelector();
		CloseCoverDownloaderWindow();
		s_cover_image_map.clear();
		s_game_list_sorted_entries = {};
		s_last_unsorted_entries = {};
		s_game_list_directories_cache = {};
		s_game_cheat_unlabelled_count = 0;
		s_enabled_game_cheat_cache = {};
		s_game_cheats_list = {};
		s_enabled_game_patch_cache = {};
		s_game_patch_list = {};
		s_graphics_adapter_list_cache = {};
		s_current_game_title = {};
		s_current_game_subtitle = {};
		s_current_disc_serial = {};
		s_current_disc_path = {};
		s_current_disc_crc = 0;

		s_current_main_window = MainWindowType::None;
		s_current_pause_submenu = PauseSubMenu::None;
		s_pause_menu_was_open = false;
		s_was_paused_on_quick_menu_open = false;
		s_about_window_open = false;
	}
	s_hotkey_list_cache = {};

	s_custom_background_texture.reset();
	s_custom_background_path.clear();
	s_custom_background_enabled = false;

	DestroyResources();
	ImGuiFullscreen::Shutdown(clear_state);
	s_initialized = false;
	s_tried_to_initialize = false;
}

void FullscreenUI::Render()
{
	if (!s_initialized)
		return;

	// see if background setting changed
	static std::string s_last_background_path;
	std::string current_path = Host::GetBaseStringSettingValue("UI", "FSUIBackgroundPath");
	if (s_last_background_path != current_path)
	{
		s_last_background_path = current_path;
		LoadCustomBackground();
	}

	for (std::unique_ptr<GSTexture>& tex : s_cleanup_textures)
		g_gs_device->Recycle(tex.release());
	s_cleanup_textures.clear();
	ImGuiFullscreen::UploadAsyncTextures();

	ImGuiFullscreen::BeginLayout();

	const bool should_draw_background = (s_current_main_window == MainWindowType::Landing ||
		s_current_main_window == MainWindowType::StartGame ||
		s_current_main_window == MainWindowType::Exit ||
		s_current_main_window == MainWindowType::GameList ||
		s_current_main_window == MainWindowType::GameListSettings ||
		s_current_main_window == MainWindowType::Settings) &&
			!VMManager::HasValidVM() && s_custom_background_enabled && s_custom_background_texture;

	ImVec4 original_background_color;
	if (should_draw_background)
	{
		original_background_color = ImGuiFullscreen::UIBackgroundColor;
		DrawCustomBackground();
	}

	// Primed achievements must come first, because we don't want the pause screen to be behind them.
	if (s_current_main_window == MainWindowType::None && (EmuConfig.Achievements.Overlays || EmuConfig.Achievements.LBOverlays))
		Achievements::DrawGameOverlays();

	switch (s_current_main_window)
	{
		case MainWindowType::Landing:
			DrawLandingWindow();
			break;
		case MainWindowType::StartGame:
			DrawStartGameWindow();
			break;
		case MainWindowType::Exit:
			DrawExitWindow();
			break;
		case MainWindowType::GameList:
			DrawGameListWindow();
			break;
		case MainWindowType::GameListSettings:
			DrawGameListSettingsWindow();
			break;
		case MainWindowType::Settings:
			DrawSettingsWindow();
			break;
		case MainWindowType::PauseMenu:
			DrawPauseMenu(s_current_main_window);
			break;
		case MainWindowType::Achievements:
			Achievements::DrawAchievementsWindow();
			break;
		case MainWindowType::Leaderboards:
			Achievements::DrawLeaderboardsWindow();
			break;
		default:
			break;
	}

	if (s_save_state_selector_open)
	{
		if (s_save_state_selector_resuming)
			DrawResumeStateSelector();
		else
			DrawSaveStateSelector(s_save_state_selector_loading);
	}

	if (s_about_window_open)
		DrawAboutWindow();

	if (s_cover_downloader_open)
		DrawCoverDownloaderWindow();

	if (s_achievements_login_open || ImGui::IsPopupOpen("RetroAchievements"))
		DrawAchievementsLoginWindow();

	if (s_input_binding_type != InputBindingInfo::Type::Unknown)
		DrawInputBindingWindow();

	ImGuiFullscreen::EndLayout();

	if (s_settings_changed.load(std::memory_order_relaxed))
	{
		Host::CommitBaseSettingChanges();
		Host::RunOnCPUThread([]() { VMManager::ApplySettings(); });
		s_settings_changed.store(false, std::memory_order_release);
	}
	if (s_game_settings_changed.load(std::memory_order_relaxed))
	{
		if (s_game_settings_interface)
		{
			Host::RunOnCPUThread([]() {
				try
				{
					if (!s_game_settings_interface)
						return;
					Error error;
					s_game_settings_interface->RemoveEmptySections();

					if (s_game_settings_interface->IsEmpty())
					{
						std::string path(s_game_settings_interface->GetFileName());
						if (FileSystem::FileExists(path.c_str()) && !FileSystem::DeleteFilePath(path.c_str(), &error))
						{
							std::string msg(error.GetDescription());
							MTGS::RunOnGSThread([msg]() {
								ImGuiFullscreen::OpenInfoMessageDialog(
									FSUI_STR("Error"),
									fmt::format(FSUI_FSTR("An error occurred while deleting empty game settings:\n{}"), msg));
							});
							return;
						}
					}
					else
					{
						if (!s_game_settings_interface->Save(&error))
						{
							std::string msg(error.GetDescription());
							MTGS::RunOnGSThread([msg]() {
								ImGuiFullscreen::OpenInfoMessageDialog(
									FSUI_STR("Error"),
									fmt::format(FSUI_FSTR("An error occurred while saving game settings:\n{}"), msg));
							});
							return;
						}
					}

					if (VMManager::HasValidVM())
						VMManager::ReloadGameSettings();
				}
				catch (const std::exception& e)
				{
					std::string msg(e.what());
					MTGS::RunOnGSThread([msg]() {
						ImGuiFullscreen::OpenInfoMessageDialog(
							FSUI_STR("Error"),
							fmt::format(FSUI_FSTR("Failed to apply game settings:\n{}"), msg));
					});
				}
				catch (...)
				{
					MTGS::RunOnGSThread([]() {
						ImGuiFullscreen::OpenInfoMessageDialog(
							FSUI_STR("Error"),
							FSUI_STR("Failed to apply game settings (unknown error)."));
					});
				}
			});
		}
		s_game_settings_changed.store(false, std::memory_order_release);
	}

	if (should_draw_background)
		ImGuiFullscreen::UIBackgroundColor = original_background_color;

	ImGuiFullscreen::ResetCloseMenuIfNeeded();
}

void FullscreenUI::InvalidateCoverCache()
{
	if (!IsInitialized())
		return;

	MTGS::RunOnGSThread([]() { s_cover_image_map.clear(); });
}

void FullscreenUI::ReturnToPreviousWindow()
{
	if (VMManager::HasValidVM() && s_pause_menu_was_open)
	{
		s_current_main_window = MainWindowType::PauseMenu;
		QueueResetFocus(FocusResetType::WindowChanged);
	}
	else
	{
		ReturnToMainWindow();
	}
}

void FullscreenUI::ReturnToMainWindow()
{
	ClosePauseMenu();

#if defined(WINRT_XBOX)
	if (VMManager::HasValidVM() || VMManager::GetState() == VMState::Initializing)
#else
	if (VMManager::HasValidVM())
#endif
	{
		s_current_main_window = MainWindowType::None;
		return;
	}

	// Smart startup view: check downloaded count (needs proper testing on console first boot)
	const size_t downloaded_count = Catalog::Manager::GetInstance().GetDownloadedCount();
	if (downloaded_count > 0)
		s_current_main_nav_tab = MainNavTab::Saved;
	else
		s_current_main_nav_tab = MainNavTab::Catalog;

	SwitchToGameList();
}

bool FullscreenUI::LoadResources()
{
	return LoadSvgResources();
}

bool FullscreenUI::LoadSvgResources()
{
	s_banner_texture = LoadSvgTexture("icons/AppBanner.svg", LayoutScale(500.0f, 76.0f), SvgScaling::Fit);

	for (u32 i = static_cast<u32>(GameDatabaseSchema::Compatibility::Nothing);
		 i <= static_cast<u32>(GameDatabaseSchema::Compatibility::Perfect); i++)
	{
		s_game_compatibility_textures[i - 1] = LoadSvgTexture(fmt::format("icons/star-{}.svg", i - 1).c_str(), LayoutScale(64.0f, 16.0f), SvgScaling::Fit);
	}

	return true;
}

void FullscreenUI::DestroyResources()
{
	s_banner_texture.reset();
	for (auto& tex : s_game_compatibility_textures)
		tex.reset();
	for (auto& tex : s_cleanup_textures)
		g_gs_device->Recycle(tex.release());
}

//////////////////////////////////////////////////////////////////////////
// Utility
//////////////////////////////////////////////////////////////////////////

ImGuiFullscreen::FileSelectorFilters FullscreenUI::GetOpenFileFilters()
{
	return {"*.bin", "*.iso", "*.cue", "*.mdf", "*.chd", "*.cso", "*.zso", "*.gz", "*.elf", "*.irx", "*.gs", "*.gs.xz", "*.gs.zst", "*.dump"};
}

ImGuiFullscreen::FileSelectorFilters FullscreenUI::GetDiscImageFilters()
{
	return {"*.bin", "*.iso", "*.cue", "*.mdf", "*.chd", "*.cso", "*.zso", "*.gz"};
}

ImGuiFullscreen::FileSelectorFilters FullscreenUI::GetAudioFileFilters()
{
	return {"*.wav"};
}

ImGuiFullscreen::FileSelectorFilters FullscreenUI::GetImageFileFilters()
{
	return {"*.png", "*.jpg", "*.jpeg", "*.bmp"};
}

void FullscreenUI::DoVMInitialize(const VMBootParameters& boot_params, bool switch_to_landing_on_failure)
{
	auto hardcore_disable_callback = [switch_to_landing_on_failure](
											   std::string reason, VMBootRestartCallback restart_callback) {
		MTGS::RunOnGSThread([reason = std::move(reason),
								restart_callback = std::move(restart_callback),
								switch_to_landing_on_failure]() {
			const auto callback = [restart_callback = std::move(restart_callback),
									  switch_to_landing_on_failure](bool confirmed) {
				if (confirmed)
					Host::RunOnCPUThread(restart_callback);
				else if (switch_to_landing_on_failure)
					SwitchToLanding();
			};

			ImGuiFullscreen::OpenConfirmMessageDialog(
				Achievements::GetHardcoreModeDisableTitle(),
				Achievements::GetHardcoreModeDisableText(reason.c_str()),
				std::move(callback), true,
				fmt::format(ICON_FA_CHECK " {}", TRANSLATE_SV("Achievements", "Yes")),
				fmt::format(ICON_FA_XMARK " {}", TRANSLATE_SV("Achievements", "No")));
		});
	};

	auto done_callback = [switch_to_landing_on_failure](VMBootResult result, const Error& error) {
		if (result != VMBootResult::StartupSuccess)
		{
			ImGuiFullscreen::OpenInfoMessageDialog(
				FSUI_ICONSTR(ICON_FA_TRIANGLE_EXCLAMATION, "Startup Error"), error.GetDescription());

			if (switch_to_landing_on_failure)
				MTGS::RunOnGSThread(SwitchToLanding);

			return;
		}

		VMManager::SetState(VMState::Running);
	};

	VMManager::InitializeAsync(boot_params, std::move(hardcore_disable_callback), std::move(done_callback));
}

void FullscreenUI::DoStartPath(const std::string& path, std::optional<s32> state_index, std::optional<bool> fast_boot)
{
	VMBootParameters params;
	params.filename = path;
	params.state_index = state_index;
	params.fast_boot = fast_boot;

#if defined(WINRT_XBOX)
	// switch to nothing, we'll get brought back if init fails
	s_current_main_window = MainWindowType::None;
#endif

	// switch to nothing, we'll get brought back if init fails
	Host::RunOnCPUThread([params = std::move(params)]() {
		DoVMInitialize(std::move(params), false);
	});
}

void FullscreenUI::DoStartFile()
{
	auto callback = [](const std::string& path) {
		if (!path.empty())
			DoStartPath(path);

		CloseFileSelector();
	};

	OpenFileSelector(FSUI_ICONSTR(ICON_FA_FOLDER_OPEN, "Select Disc Image"), false, std::move(callback), GetOpenFileFilters());
}

void FullscreenUI::DoStartBIOS()
{
	Host::RunOnCPUThread([]() {
		if (VMManager::HasValidVM())
			return;

		VMBootParameters params;
		DoVMInitialize(std::move(params), true);
	});

	// switch to nothing, we'll get brought back if init fails
	s_current_main_window = MainWindowType::None;
}

void FullscreenUI::DoStartDisc(const std::string& drive)
{
#if defined(WINRT_XBOX)
	// switch to nothing, we'll get brought back if init fails
	s_current_main_window = MainWindowType::None;
#endif

	Host::RunOnCPUThread([drive]() {
		if (VMManager::HasValidVM())
			return;

		VMBootParameters params;
		params.filename = std::move(drive);
		params.source_type = CDVD_SourceType::Disc;
		DoVMInitialize(std::move(params), true);
	});
}

void FullscreenUI::DoStartDisc()
{
	std::vector<std::string> devices(GetOpticalDriveList());
	if (devices.empty())
	{
		ShowToast(ICON_FA_COMPACT_DISC, FSUI_STR("Could not find any CD/DVD-ROM devices. Please ensure you have a drive connected and sufficient "
												 "permissions to access it."));
		return;
	}

	// if there's only one, select it automatically
	if (devices.size() == 1)
	{
		DoStartDisc(devices.front());
		return;
	}

	ImGuiFullscreen::ChoiceDialogOptions options;
	for (std::string& drive : devices)
		options.emplace_back(std::move(drive), false);
	OpenChoiceDialog(
		FSUI_ICONSTR(ICON_FA_COMPACT_DISC, "Select Disc Drive"), false, std::move(options), [](s32, const std::string& path, bool) {
			DoStartDisc(path);
			CloseChoiceDialog();
		});
}

void FullscreenUI::DoToggleFrameLimit()
{
	Host::RunOnCPUThread([]() {
		if (!VMManager::HasValidVM())
			return;

		VMManager::SetLimiterMode(
			(VMManager::GetLimiterMode() != LimiterModeType::Unlimited) ? LimiterModeType::Unlimited : LimiterModeType::Nominal);
	});
}

void FullscreenUI::DoToggleSoftwareRenderer()
{
	Host::RunOnCPUThread([]() {
		if (!VMManager::HasValidVM())
			return;

		MTGS::ToggleSoftwareRendering();
	});
}

void FullscreenUI::RequestShutdown(bool save_state)
{
	ConfirmShutdownIfMemcardBusy([save_state](bool result) {
		if (result)
			DoShutdown(save_state);

		ClosePauseMenu();
	});
}

void FullscreenUI::DoShutdown(bool save_state)
{
	Host::RunOnCPUThread([save_state]() { Host::RequestVMShutdown(false, save_state, save_state); });
}

void FullscreenUI::RequestReset()
{
	ConfirmShutdownIfMemcardBusy([](bool result) {
		if (result)
			DoReset();

		ClosePauseMenu();
	});
}

void FullscreenUI::DoReset()
{
	Host::RunOnCPUThread([]() {
		if (!VMManager::HasValidVM())
			return;

		VMManager::Reset();
	});
}

void FullscreenUI::DoChangeDiscFromFile()
{
	auto callback = [](const std::string& path) {
		if (!path.empty())
		{
			if (!VMManager::IsDiscFileName(path))
			{
				ShowToast(ICON_FA_TRIANGLE_EXCLAMATION, fmt::format(FSUI_FSTR("{} is not a valid disc image."), Path::GetFileName(path)));
			}
			else
			{
				Host::RunOnCPUThread([path]() { VMManager::ChangeDisc(CDVD_SourceType::Iso, std::move(path)); });
			}
		}

		CloseFileSelector();
		ReturnToPreviousWindow();
		ClosePauseMenu();
	};

	OpenFileSelector(FSUI_ICONSTR(ICON_FA_COMPACT_DISC, "Select Disc Image"), false, std::move(callback), GetDiscImageFilters(),
		std::string(Path::GetDirectory(s_current_disc_path)));
}

void FullscreenUI::RequestChangeDisc()
{
	ConfirmShutdownIfMemcardBusy([](bool result) {
		if (result)
			DoChangeDiscFromFile();
		else
			ClosePauseMenu();
	});
}

void FullscreenUI::DoRequestExit()
{
	Host::RunOnCPUThread([]() { Host::RequestExitApplication(true); });
}

void FullscreenUI::DoDesktopMode()
{
	Host::RunOnCPUThread([]() { Host::RequestExitBigPicture(); });
}

void FullscreenUI::DoToggleFullscreen()
{
	Host::RunOnCPUThread([]() { Host::SetFullscreen(!Host::IsFullscreen()); });
}

void FullscreenUI::ConfirmShutdownIfMemcardBusy(std::function<void(bool)> callback)
{
	if (!MemcardBusy::IsBusy())
	{
		callback(true);
		return;
	}

	OpenConfirmMessageDialog(FSUI_ICONSTR(ICON_PF_MEMORY_CARD, "WARNING: Memory Card Busy"),
		FSUI_STR("Your memory card is still saving data.\n\n"
			"WARNING: Shutting down now can IRREVERSIBLY CORRUPT YOUR MEMORY CARD.\n\n"
			"You are strongly advised to select 'No' and let the save finish.\n\n"
			"Do you want to shutdown anyway and IRREVERSIBLY CORRUPT YOUR MEMORY CARD?"),
		std::move(callback), false);
}

bool FullscreenUI::ShouldDefaultToGameList()
{
	return Host::GetBaseBoolSettingValue("UI", "FullscreenUIDefaultToGameList", false);
}

//////////////////////////////////////////////////////////////////////////
// Custom Background
//////////////////////////////////////////////////////////////////////////

void FullscreenUI::LoadCustomBackground()
{
	std::string path = Host::GetBaseStringSettingValue("UI", "FSUIBackgroundPath");

	if (path.empty())
	{
		s_custom_background_texture.reset();
		s_custom_background_path.clear();
		s_custom_background_enabled = false;
		return;
	}

	if (s_custom_background_path == path && s_custom_background_texture)
	{
		s_custom_background_enabled = true;
		return;
	}

	if (!Path::IsAbsolute(path))
		path = Path::Combine(EmuFolders::DataRoot, path);

	if (!FileSystem::FileExists(path.c_str()))
	{
		Console.Warning("Custom background file not found: %s", path.c_str());
		s_custom_background_texture.reset();
		s_custom_background_path.clear();
		s_custom_background_enabled = false;
		return;
	}

	if (StringUtil::EndsWithNoCase(path, ".gif"))
	{
		Console.Warning("GIF files aren't supported as backgrounds: %s", path.c_str());
		s_custom_background_texture.reset();
		s_custom_background_path.clear();
		s_custom_background_enabled = false;
		return;
	}

	if (StringUtil::EndsWithNoCase(path, ".webp"))
	{
		Console.Warning("WebP files aren't supported as backgrounds: %s", path.c_str());
		s_custom_background_texture.reset();
		s_custom_background_path.clear();
		s_custom_background_enabled = false;
		return;
	}

	s_custom_background_texture = LoadTexture(path.c_str());
	if (s_custom_background_texture)
	{
		s_custom_background_path = std::move(path);
		s_custom_background_enabled = true;
	}
	else
	{
		Console.Error("Failed to load custom background: %s", path.c_str());
		s_custom_background_path.clear();
		s_custom_background_enabled = false;
	}
}

void FullscreenUI::DrawCustomBackground()
{
	if (!s_custom_background_enabled || !s_custom_background_texture)
		return;

	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 display_size = io.DisplaySize;

	const u8 alpha = static_cast<u8>(Host::GetBaseFloatSettingValue("UI", "FSUIBackgroundOpacity", 100.0f) * 2.55f);
	const std::string mode = Host::GetBaseStringSettingValue("UI", "FSUIBackgroundMode", "fit");

	const float tex_width = static_cast<float>(s_custom_background_texture->GetWidth());
	const float tex_height = static_cast<float>(s_custom_background_texture->GetHeight());

	// Override the UIBackgroundColor that windows use
	// We need to make windows transparent so our background image shows through
	const ImVec4 transparent_bg = ImVec4(UIBackgroundColor.x, UIBackgroundColor.y, UIBackgroundColor.z, 0.0f);
	ImGuiFullscreen::UIBackgroundColor = transparent_bg;

	ImDrawList* bg_draw_list = ImGui::GetBackgroundDrawList();
	const ImU32 col = IM_COL32(255, 255, 255, alpha);
	const ImTextureID tex_id = reinterpret_cast<ImTextureID>(s_custom_background_texture->GetNativeHandle());

	if (mode == "stretch")
	{
		// stretch to fill entire display (ignores aspect ratio)
		bg_draw_list->AddImage(tex_id, ImVec2(0.0f, 0.0f), display_size, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), col);
	}
	else if (mode == "fill")
	{
		// Fill display while preserving aspect ratio (could crop edges)
		const float display_aspect = display_size.x / display_size.y;
		const float tex_aspect = tex_width / tex_height;

		float scale;
		if (tex_aspect > display_aspect)
		{
			// Image is wider scale to height and crop sides
			scale = display_size.y / tex_height;
		}
		else
		{
			// Image is taller scale to width and crop top/bottom
			scale = display_size.x / tex_width;
		}

		const float scaled_width = tex_width * scale;
		const float scaled_height = tex_height * scale;
		const float offset_x = (display_size.x - scaled_width) * 0.5f;
		const float offset_y = (display_size.y - scaled_height) * 0.5f;

		bg_draw_list->AddImage(tex_id,
			ImVec2(offset_x, offset_y),
			ImVec2(offset_x + scaled_width, offset_y + scaled_height),
			ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), col);
	}
	else if (mode == "center")
	{
		// Center image at original size
		const float offset_x = (display_size.x - tex_width) * 0.5f;
		const float offset_y = (display_size.y - tex_height) * 0.5f;

		bg_draw_list->AddImage(tex_id,
			ImVec2(offset_x, offset_y),
			ImVec2(offset_x + tex_width, offset_y + tex_height),
			ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), col);
	}
	else if (mode == "tile")
	{
		// Tile image across entire display
		// If the image is extremely small, this approach can generate millions of quads
		// and overflow the backend stream buffer (e.g. Vulkan assertion in VKStreamBuffer).
		// Since we cannot switch ImGui's sampler to wrap (yet), clamp the maximum number of quads
		constexpr int MAX_TILE_QUADS = 16384;

		float tile_width = tex_width;
		float tile_height = tex_height;
		int tiles_x = static_cast<int>(std::ceil(display_size.x / tile_width));
		int tiles_y = static_cast<int>(std::ceil(display_size.y / tile_height));

		const int total_tiles = tiles_x * tiles_y;
		if (total_tiles > MAX_TILE_QUADS)
		{
			const float scale = std::sqrt(static_cast<float>(total_tiles) / static_cast<float>(MAX_TILE_QUADS));
			tile_width *= scale;
			tile_height *= scale;
			tiles_x = static_cast<int>(std::ceil(display_size.x / tile_width));
			tiles_y = static_cast<int>(std::ceil(display_size.y / tile_height));
		}

		for (int y = 0; y < tiles_y; y++)
		{
			for (int x = 0; x < tiles_x; x++)
			{
				const float tile_x = static_cast<float>(x) * tile_width;
				const float tile_y = static_cast<float>(y) * tile_height;
				const float tile_max_x = std::min(tile_x + tile_width, display_size.x);
				const float tile_max_y = std::min(tile_y + tile_height, display_size.y);

				// get uvs for partial tiles at edges
				const float uv_max_x = (tile_max_x - tile_x) / tile_width;
				const float uv_max_y = (tile_max_y - tile_y) / tile_height;

				bg_draw_list->AddImage(tex_id,
					ImVec2(tile_x, tile_y),
					ImVec2(tile_max_x, tile_max_y),
					ImVec2(0.0f, 0.0f), ImVec2(uv_max_x, uv_max_y), col);
			}
		}
	}
	else // "fit" or default
	{
		// Fit on screen while preserving aspect ratio (no cropping)
		const float display_aspect = display_size.x / display_size.y;
		const float tex_aspect = tex_width / tex_height;

		float scale;
		if (tex_aspect > display_aspect)
		{
			// Image is wider than display
			scale = display_size.x / tex_width;
		}
		else
		{
			// Image is taller than display
			scale = display_size.y / tex_height;
		}

		const float scaled_width = tex_width * scale;
		const float scaled_height = tex_height * scale;
		const float offset_x = (display_size.x - scaled_width) * 0.5f;
		const float offset_y = (display_size.y - scaled_height) * 0.5f;

		bg_draw_list->AddImage(tex_id,
			ImVec2(offset_x, offset_y),
			ImVec2(offset_x + scaled_width, offset_y + scaled_height),
			ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), col);
	}
}

//////////////////////////////////////////////////////////////////////////
// Landing Window
//////////////////////////////////////////////////////////////////////////

void FullscreenUI::SwitchToLanding()
{
	s_current_main_window = MainWindowType::Landing;
	QueueResetFocus(FocusResetType::WindowChanged);
}

void FullscreenUI::DrawLandingTemplate(ImVec2* menu_pos, ImVec2* menu_size)
{
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 heading_size =
		ImVec2(io.DisplaySize.x, LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY) +
									 (LayoutScale(LAYOUT_MENU_BUTTON_Y_PADDING) * 2.0f) + LayoutScale(2.0f));
	*menu_pos = ImVec2(0.0f, heading_size.y);
	*menu_size = ImVec2(io.DisplaySize.x, io.DisplaySize.y - heading_size.y - LayoutScale(LAYOUT_FOOTER_HEIGHT));

	if (BeginFullscreenWindow(ImVec2(0.0f, 0.0f), heading_size, "landing_heading", UIPrimaryColor))
	{
		const std::pair<ImFont*, float> heading_font = g_large_font;
		ImDrawList* const dl = ImGui::GetWindowDrawList();
		SmallString heading_str;

		ImGui::PushFont(heading_font.first, heading_font.second);
		ImGui::PushStyleColor(ImGuiCol_Text, UIPrimaryTextColor);

		// draw branding
		{
			const ImVec2 logo_pos = LayoutScale(LAYOUT_MENU_BUTTON_X_PADDING, LAYOUT_MENU_BUTTON_Y_PADDING);
			const ImVec2 logo_size = LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY, LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY);
			dl->AddImage(reinterpret_cast<ImTextureID>(GetCachedTexture("icons/AppIconLarge.png")->GetNativeHandle()),
				logo_pos, logo_pos + logo_size);
			const ImVec2 branding_pos(logo_pos.x + logo_size.x + LayoutScale(LAYOUT_MENU_BUTTON_X_PADDING), logo_pos.y);
			ImGuiFullscreen::AddTextWithShadow(dl, heading_font, branding_pos, ImGui::GetColorU32(ImGuiCol_Text), "XBSX2");
		}

		// draw time
		ImVec2 time_pos;
		{
			// Waiting on (apple)clang support for P0355R7
			// Migrate to std::chrono::current_zone and zoned_time then
			const auto utc_now = std::chrono::system_clock::now();
			const auto utc_time_t = std::chrono::system_clock::to_time_t(utc_now);
			std::tm tm_local = {};
#ifdef _MSC_VER
			localtime_s(&tm_local, &utc_time_t);
#else
			localtime_r(&utc_time_t, &tm_local);
#endif
			char buf[256];
			std::strftime(buf, sizeof(buf), "%X", &tm_local);
			heading_str.assign(buf);

			const ImVec2 time_size = heading_font.first->CalcTextSizeA(heading_font.second, FLT_MAX, 0.0f, heading_str.c_str());
			time_pos = ImVec2(heading_size.x - LayoutScale(LAYOUT_MENU_BUTTON_X_PADDING) - time_size.x,
				LayoutScale(LAYOUT_MENU_BUTTON_Y_PADDING));
			ImGuiFullscreen::AddTextWithShadow(
				dl, heading_font, time_pos, ImGui::GetColorU32(ImGuiCol_Text), heading_str.c_str(), heading_str.end_ptr());
			ImGui::RenderTextClipped(time_pos, time_pos + time_size, heading_str.c_str(), heading_str.end_ptr(), &time_size);
		}

		// draw achievements info
		if (Achievements::IsActive())
		{
			const auto lock = Achievements::GetLock();
			const char* username = Achievements::GetLoggedInUserName();
			if (username)
			{
				const ImVec2 name_size = heading_font.first->CalcTextSizeA(heading_font.second, FLT_MAX, 0.0f, username);
				const ImVec2 name_pos =
					ImVec2(time_pos.x - name_size.x - LayoutScale(LAYOUT_MENU_BUTTON_X_PADDING), time_pos.y);
				ImGuiFullscreen::AddTextWithShadow(dl, heading_font, name_pos, ImGui::GetColorU32(ImGuiCol_Text), username, nullptr);
				ImGui::RenderTextClipped(name_pos, name_pos + name_size, username, nullptr, &name_size);

				// TODO: should we cache this? heap allocations bad...
				std::string badge_path = Achievements::GetLoggedInUserBadgePath();
				if (!badge_path.empty()) [[likely]]
				{
					const ImVec2 badge_size =
						LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY, LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY);
					const ImVec2 badge_pos =
						ImVec2(name_pos.x - badge_size.x - LayoutScale(LAYOUT_MENU_BUTTON_X_PADDING), time_pos.y);

					dl->AddImage(reinterpret_cast<ImTextureID>(GetCachedTextureAsync(badge_path)->GetNativeHandle()),
						badge_pos, badge_pos + badge_size);
				}
			}
		}

		ImGui::PopStyleColor();
		ImGui::PopFont();
	}
	EndFullscreenWindow();
}

void FullscreenUI::DrawLandingWindow()
{
	ImVec2 menu_pos, menu_size;
	DrawLandingTemplate(&menu_pos, &menu_size);
	const char* version_txt = BuildVersion::AppVersion; 

	ImGui::PushStyleColor(ImGuiCol_Text, UIBackgroundTextColor);

	if (BeginHorizontalMenu("landing_window", menu_pos, menu_size, 4))
	{
		ResetFocusHere();

		if (HorizontalMenuSvgItem("fullscreenui/media-cdrom.svg", FSUI_CSTR("Game List"),
				FSUI_CSTR("Launch a game from images scanned from your game directories.")))
		{
			SwitchToGameList();
		}

		if (HorizontalMenuSvgItem("fullscreenui/start-game.svg", FSUI_CSTR("Start Game"),
				FSUI_CSTR("Launch a game from a file, disc, or starts the console without any disc inserted.")))
		{
			s_current_main_window = MainWindowType::StartGame;
			QueueResetFocus(FocusResetType::WindowChanged);
		}

		if (HorizontalMenuSvgItem("fullscreenui/applications-system.svg", FSUI_CSTR("Settings"),
				FSUI_CSTR("Changes settings for the application.")))
		{
			SwitchToSettings();
		}

		if (HorizontalMenuSvgItem("fullscreenui/exit.svg", FSUI_CSTR("Exit"),
				FSUI_CSTR("Exit the application and return to Dev Home.")) ||
			(!AreAnyDialogsOpen() && WantsToCloseMenu()))
		{
			s_current_main_window = MainWindowType::Exit;
			QueueResetFocus(FocusResetType::WindowChanged);
		}
		const char* info_text = FSUI_CSTR("XBSX2 is an unofficial fork of PCSX2. Please do not go to the PCSX2 Discord or GitHub for any help with XBSX2 related issues.");
		const float left_margin = LayoutScale(10.0f);
		const float bottom_margin = LayoutScale(10.0f);
		const float y_pos = ImGui::GetWindowSize().y - ImGui::GetTextLineHeightWithSpacing() - bottom_margin;
		ImGui::SetCursorPos(ImVec2(left_margin, y_pos));
		ImGui::PushFont(g_medium_font.first, g_medium_font.second);
		ImGui::PushTextWrapPos(ImGui::GetWindowSize().x - left_margin);
		ImGui::TextWrapped("%s", info_text);
		ImGui::PopTextWrapPos();
		ImGui::PopFont();
	}
	ImGui::PopStyleColor();

	if (ImGui::Shortcut(ImGuiKey_GamepadBack) || ImGui::Shortcut(ImGuiKey_F1))
		OpenAboutWindow();
	if (ImGui::Shortcut(ImGuiKey_NavGamepadContextMenu) || ImGui::Shortcut(ImGuiKey_Space))
		SwitchToGameList();
	else if (ImGui::Shortcut(ImGuiKey_NavGamepadMenu) || ImGui::Shortcut(ImGuiKey_F11))
		DoToggleFullscreen();

	EndHorizontalMenu();

	if (IsGamepadInputSource())
	{
		const bool circleOK = ImGui::GetIO().ConfigNavSwapGamepadButtons;
		const bool swapNorthWest = ImGuiManager::IsGamepadNorthWestSwapped();
		const auto glyphs = GetGamepadGlyphs();
		SetFullscreenFooterText(std::array{
			std::make_pair(glyphs.select, FSUI_VSTR("Sobre")),
			std::make_pair(glyphs.dpad_lr, FSUI_VSTR("Navegar")),
			std::make_pair(swapNorthWest ? glyphs.west : glyphs.north, FSUI_VSTR("Catálogo / Jogos")),
#if !defined(WINRT_XBOX) // Xbox/UWP: We are always fullscreen
			std::make_pair(swapNorthWest ? glyphs.north : glyphs.west, FSUI_VSTR("Tela Cheia")),
#endif
			std::make_pair(glyphs.confirm(circleOK), FSUI_VSTR("Selecionar")),
			std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Sair")),
		});
	}
	else
	{
		SetFullscreenFooterText(std::array{
			std::make_pair("[F1]", FSUI_VSTR("Sobre")),
#if !defined(WINRT_XBOX) // Xbox/UWP: We are always fullscreen
			std::make_pair("[F11]", FSUI_VSTR("Tela Cheia")),
#endif
			std::make_pair("[Esq / Dir]", FSUI_VSTR("Navegar")),
			std::make_pair("[Espaço]", FSUI_VSTR("Catálogo / Jogos")),
			std::make_pair("[Enter]", FSUI_VSTR("Selecionar")),
			std::make_pair("[Esc]", FSUI_VSTR("Sair")),
		});
	}
}

void FullscreenUI::DrawStartGameWindow()
{
	ImVec2 menu_pos, menu_size;
	DrawLandingTemplate(&menu_pos, &menu_size);

	ImGui::PushStyleColor(ImGuiCol_Text, UIBackgroundTextColor);

	if (BeginHorizontalMenu("start_game_window", menu_pos, menu_size, 4))
	{
		ResetFocusHere();

		if (HorizontalMenuSvgItem("fullscreenui/start-file.svg", FSUI_CSTR("Start File"),
				FSUI_CSTR("Launch a game by selecting a file/disc image.")))
		{
			DoStartFile();
		}
#ifndef WINRT_XBOX // XBox/UWP: No disc support
		if (HorizontalMenuSvgItem("fullscreenui/drive-cdrom.svg", FSUI_CSTR("Start Disc"),
				FSUI_CSTR("Start a game from a disc in your PC's DVD drive.")))
		{
			DoStartDisc();
		}
#endif // !WINRT_XBOX
		if (HorizontalMenuSvgItem("fullscreenui/start-bios.svg", FSUI_CSTR("Start BIOS"),
				FSUI_CSTR("Start the console without any disc inserted.")))
		{
			DoStartBIOS();
		}

		if (HorizontalMenuSvgItem("fullscreenui/back-icon.svg", FSUI_CSTR("Back"),
				FSUI_CSTR("Return to the previous menu.")) ||
			(!AreAnyDialogsOpen() && WantsToCloseMenu()))
		{
			s_current_main_window = MainWindowType::Landing;
			QueueResetFocus(FocusResetType::WindowChanged);
		}
	}

	ImGui::PopStyleColor();

	if (ImGui::Shortcut(ImGuiKey_NavGamepadMenu) || ImGui::Shortcut(ImGuiKey_F1))
		OpenSaveStateSelector(true);

	EndHorizontalMenu();

	if (IsGamepadInputSource())
	{
		const bool circleOK = ImGui::GetIO().ConfigNavSwapGamepadButtons;
		const bool swapNorthWest = ImGuiManager::IsGamepadNorthWestSwapped();
		const auto glyphs = GetGamepadGlyphs();
		SetFullscreenFooterText(std::array{
			std::make_pair(glyphs.dpad_lr, FSUI_VSTR("Navegar")),
			std::make_pair(swapNorthWest ? glyphs.north : glyphs.west, FSUI_VSTR("Carregar Save")),
			std::make_pair(glyphs.confirm(circleOK), FSUI_VSTR("Selecionar")),
			std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Voltar")),
		});
	}
	else
	{
		SetFullscreenFooterText(std::array{
			std::make_pair("[Esq / Dir]", FSUI_VSTR("Navegar")),
			std::make_pair("[F1]", FSUI_VSTR("Carregar Save")),
			std::make_pair("[Enter]", FSUI_VSTR("Selecionar")),
			std::make_pair("[Esc]", FSUI_VSTR("Voltar")),
		});
	}
}

void FullscreenUI::DrawExitWindow()
{
	ImVec2 menu_pos, menu_size;
	DrawLandingTemplate(&menu_pos, &menu_size);

	ImGui::PushStyleColor(ImGuiCol_Text, UIBackgroundTextColor);

	if (BeginHorizontalMenu("exit_window", menu_pos, menu_size, (Host::InNoGUIMode()) ? 2 : 3))
	{
		ResetFocusHere();

		if (HorizontalMenuSvgItem("fullscreenui/back-icon.svg", FSUI_CSTR("Back"),
				FSUI_CSTR("Return to the previous menu.")) ||
			WantsToCloseMenu())
		{
			s_current_main_window = MainWindowType::Landing;
			QueueResetFocus(FocusResetType::WindowChanged);
		}

		if (HorizontalMenuSvgItem("fullscreenui/exit.svg", FSUI_CSTR("Exit XBSX2"),
				FSUI_CSTR("Completely exits the application, returning you to Dev Home.")))
		{
			DoRequestExit();
		}
#if !defined(WINRT_XBOX) // Xbox/UWP: No Qt support on UWP
		if (!Host::InNoGUIMode())
		{
			if (HorizontalMenuSvgItem("fullscreenui/desktop-mode.svg", FSUI_CSTR("Desktop Mode"),
					FSUI_CSTR("Exits Big Picture mode, returning to the desktop interface.")))
			{
				DoDesktopMode();
			}
		}
#endif
	}
	EndHorizontalMenu();

	ImGui::PopStyleColor();

	if (IsGamepadInputSource())
	{
		const bool circleOK = ImGui::GetIO().ConfigNavSwapGamepadButtons;
		const auto glyphs = GetGamepadGlyphs();
		SetFullscreenFooterText(std::array{
			std::make_pair(glyphs.dpad_lr, FSUI_VSTR("Navegar")),
			std::make_pair(glyphs.confirm(circleOK), FSUI_VSTR("Selecionar")),
			std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Voltar")),
		});
	}
	else
	{
		SetFullscreenFooterText(std::array{
			std::make_pair("[Esq / Dir]", FSUI_VSTR("Navegar")),
			std::make_pair("[Enter]", FSUI_VSTR("Selecionar")),
			std::make_pair("[Esc]", FSUI_VSTR("Voltar")),
		});
	}
}

static void DrawShadowedText(
	ImDrawList* dl, std::pair<ImFont*, float> font, const ImVec2& pos, u32 col, const char* text, const char* text_end = nullptr, float wrap_width = 0.0f)
{
	ImGuiFullscreen::AddTextWithShadow(dl, font, pos, col, text, text_end, wrap_width);
}

void FullscreenUI::DrawPauseMenu(MainWindowType type)
{
	ImDrawList* dl = ImGui::GetBackgroundDrawList();
	const ImVec2 display_size(ImGui::GetIO().DisplaySize);
	const ImU32 text_color = IM_COL32(UIBackgroundTextColor.x * 255, UIBackgroundTextColor.y * 255, UIBackgroundTextColor.z * 255, 255);
	dl->AddRectFilled(
		ImVec2(0.0f, 0.0f), display_size, IM_COL32(UIBackgroundColor.x * 255, UIBackgroundColor.y * 255, UIBackgroundColor.z * 255, 200));

	// title info
	{
		const float image_width = 60.0f;
		const float image_height = 90.0f;
		const std::string_view path_string(Path::GetFileName(s_current_disc_path));

		ImVec2 title_pos(LayoutScale(10.0f + image_width + 20.0f), LayoutScale(10.0f));
		ImVec2 path_pos(LayoutScale(10.0f + image_width + 20.0f), title_pos.y + g_large_font.second + LayoutScale(4.0f));
		ImVec2 subtitle_pos(LayoutScale(10.0f + image_width + 20.0f),
			(path_string.empty() ? title_pos.y + g_large_font.second : path_pos.y + g_medium_font.second) + LayoutScale(4.0f));

		float rp_height = 0.0f;
		{
			const auto lock = Achievements::GetLock();
			const std::string& rp = Achievements::IsActive() ? Achievements::GetRichPresenceString() : std::string();

			if (!rp.empty())
			{
				const float wrap_width = LayoutScale(350.0f);
				const ImVec2 rp_size = g_medium_font.first->CalcTextSizeA(
					g_medium_font.second, std::numeric_limits<float>::max(), wrap_width, rp.data(), rp.data() + rp.length());

				// Add a small extra gap if any Rich Presence is displayed
				rp_height = rp_size.y - g_medium_font.second + LayoutScale(2.0f);

				const ImVec2 rp_pos(LayoutScale(10.0f + image_width + 20.0f),
					subtitle_pos.y + g_medium_font.second + LayoutScale(4.0f));

				DrawShadowedText(dl, g_medium_font, rp_pos, text_color, rp.data(), rp.data() + rp.length(), wrap_width);
			}
		}

		DrawShadowedText(dl, g_large_font, title_pos, text_color, s_current_game_title.c_str());
		if (!path_string.empty())
		{
			DrawShadowedText(dl, g_medium_font, path_pos, text_color, path_string.data(), path_string.data() + path_string.length());
		}
		DrawShadowedText(dl, g_medium_font, subtitle_pos, text_color, s_current_game_subtitle.c_str());

		const ImVec2 image_min(LayoutScale(10.0f), LayoutScale(10.0f));
		const ImVec2 image_max(image_min.x + LayoutScale(image_width), image_min.y + LayoutScale(image_height) + rp_height);
		{
			auto lock = GameList::GetLock();

			const GameList::Entry* entry = GameList::GetEntryForPath(s_current_disc_path.c_str());
			if (entry)
				DrawGameCover(entry, dl, image_min, image_max);
			else
				DrawFallbackCover(dl, image_min, image_max);
		}
	}

	// current time / play time
	{
		char buf[256];
		struct tm ltime;
		const std::time_t ctime(std::time(nullptr));
#ifdef _MSC_VER
		localtime_s(&ltime, &ctime);
#else
		localtime_r(&ctime, &ltime);
#endif
		std::strftime(buf, sizeof(buf), "%X", &ltime);

		const ImVec2 time_size(g_large_font.first->CalcTextSizeA(g_large_font.second, std::numeric_limits<float>::max(), -1.0f, buf));
		const ImVec2 time_pos(display_size.x - LayoutScale(10.0f) - time_size.x, LayoutScale(10.0f));
		DrawShadowedText(dl, g_large_font, time_pos, text_color, buf);

		if (!s_current_disc_serial.empty())
		{
			const std::time_t cached_played_time = GameList::GetCachedPlayedTimeForSerial(s_current_disc_serial);
			const std::time_t session_time = static_cast<std::time_t>(VMManager::GetSessionPlayedTime());
			const std::string played_time_str(GameList::FormatTimespan(cached_played_time + session_time, true));
			const std::string session_time_str(GameList::FormatTimespan(session_time, true));

			SmallString buf;
			buf.format(FSUI_FSTR("This Session: {}"), session_time_str);
			const ImVec2 session_size(g_medium_font.first->CalcTextSizeA(g_medium_font.second, std::numeric_limits<float>::max(), -1.0f, buf));
			const ImVec2 session_pos(
				display_size.x - LayoutScale(10.0f) - session_size.x, time_pos.y + g_large_font.second + LayoutScale(4.0f));
			DrawShadowedText(dl, g_medium_font, session_pos, text_color, buf);

			buf.format(FSUI_FSTR("All Time: {}"), played_time_str);
			const ImVec2 total_size(g_medium_font.first->CalcTextSizeA(g_medium_font.second, std::numeric_limits<float>::max(), -1.0f, buf));
			const ImVec2 total_pos(
				display_size.x - LayoutScale(10.0f) - total_size.x, session_pos.y + g_medium_font.second + LayoutScale(4.0f));
			DrawShadowedText(dl, g_medium_font, total_pos, text_color, buf);
		}
	}

	const ImVec2 window_size(LayoutScale(500.0f, LAYOUT_SCREEN_HEIGHT));
	const ImVec2 window_pos(0.0f, display_size.y - LayoutScale(LAYOUT_FOOTER_HEIGHT) - window_size.y);

	if (BeginFullscreenWindow(window_pos, window_size, "pause_menu", ImVec4(0.0f, 0.0f, 0.0f, 0.0f), 0.0f,
			ImVec2(10.0f, 10.0f), ImGuiWindowFlags_NoBackground))
	{
		static constexpr u32 submenu_item_count[] = {
			11, // None
			4, // Exit
			3, // Achievements
		};

		const bool just_focused = ResetFocusHere();
		BeginMenuButtons(submenu_item_count[static_cast<u32>(s_current_pause_submenu)], 1.0f, ImGuiFullscreen::LAYOUT_MENU_BUTTON_X_PADDING,
			ImGuiFullscreen::LAYOUT_MENU_BUTTON_Y_PADDING, ImGuiFullscreen::LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY);

		if (!ImGui::IsPopupOpen(0u, ImGuiPopupFlags_AnyPopup))
		{
			const bool up_pressed = ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp, ImGuiInputFlags_Repeat, ImGuiKeyOwner_NoOwner) ||
									ImGui::IsKeyPressed(ImGuiKey_UpArrow, ImGuiInputFlags_Repeat, ImGuiKeyOwner_NoOwner);
			const bool down_pressed = ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown, ImGuiInputFlags_Repeat, ImGuiKeyOwner_NoOwner) ||
									  ImGui::IsKeyPressed(ImGuiKey_DownArrow, ImGuiInputFlags_Repeat, ImGuiKeyOwner_NoOwner);

			if (up_pressed || down_pressed)
			{
				const ImGuiID current_focus_id = ImGui::GetFocusID();
				ImGuiWindow* window = ImGui::GetCurrentWindow();
				ImGuiID first_id = 0;
				ImGuiID last_id = 0;

				switch (s_current_pause_submenu)
				{
					case PauseSubMenu::None:
						first_id = ImGui::GetID(FSUI_ICONSTR(ICON_FA_PLAY, "Resume Game"));
						last_id = ImGui::GetID(FSUI_ICONSTR(ICON_FA_POWER_OFF, "Close Game"));
						break;
					case PauseSubMenu::Exit:
						first_id = ImGui::GetID(FSUI_ICONSTR(ICON_PF_BACKWARD, "Back To Pause Menu"));
						last_id = ImGui::GetID(FSUI_ICONSTR(ICON_FA_POWER_OFF, "Exit Without Saving"));
						break;
					case PauseSubMenu::Achievements:
						first_id = ImGui::GetID(FSUI_ICONSTR(ICON_PF_BACKWARD, "Back To Pause Menu"));
						last_id = ImGui::GetID(FSUI_ICONSTR(ICON_FA_STOPWATCH, "Leaderboards"));
						break;
				}

				if (first_id != 0 && last_id != 0)
				{
					if (up_pressed && current_focus_id == first_id)
						ImGui::SetFocusID(last_id, window);
					else if (down_pressed && current_focus_id == last_id)
						ImGui::SetFocusID(first_id, window);
				}
			}
		}

		switch (s_current_pause_submenu)
		{
			case PauseSubMenu::None:
			{
				// NOTE: Menu close must come first, because otherwise VM destruction options will race.
				const bool can_load_state = s_current_disc_crc != 0 && !Achievements::IsHardcoreModeActive();
				const bool can_save_state = s_current_disc_crc != 0;

				if (just_focused)
					ImGui::SetFocusID(ImGui::GetID(FSUI_ICONSTR(ICON_FA_PLAY, "Resume Game")), ImGui::GetCurrentWindow());

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_PLAY, "Resume Game"), false) || WantsToCloseMenu())
					ClosePauseMenu();

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_FORWARD_FAST, "Toggle Frame Limit"), false))
				{
					ClosePauseMenu();
					DoToggleFrameLimit();
				}

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_ARROW_ROTATE_LEFT, "Load State"), false, can_load_state))
				{
					if (OpenSaveStateSelector(true))
						s_current_main_window = MainWindowType::None;
				}

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_DOWNLOAD, "Save State"), false, can_save_state))
				{
					if (OpenSaveStateSelector(false))
						s_current_main_window = MainWindowType::None;
				}

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_WRENCH, "Game Properties"), false, can_save_state))
				{
					SwitchToGameSettings();
				}

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_TROPHY, "Achievements"), false, Achievements::HasAchievementsOrLeaderboards()))
				{
					// skip second menu and go straight to cheevos if there's no lbs
					if (!Achievements::HasLeaderboards())
						OpenAchievementsWindow();
					else
						OpenPauseSubMenu(PauseSubMenu::Achievements);
				}

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_CAMERA, "Save Screenshot"), false))
				{
					GSQueueSnapshot(std::string());
					ClosePauseMenu();
				}

				if (ActiveButton(GSIsHardwareRenderer() ? (FSUI_ICONSTR(ICON_FA_PAINTBRUSH, "Switch To Software Renderer")) :
														  (FSUI_ICONSTR(ICON_FA_PAINTBRUSH, "Switch To Hardware Renderer")),
						false))
				{
					ClosePauseMenu();
					DoToggleSoftwareRenderer();
				}

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_COMPACT_DISC, "Change Disc"), false))
				{
					s_current_main_window = MainWindowType::None;
					RequestChangeDisc();
				}

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_SLIDERS, "Settings"), false))
					SwitchToSettings();

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_POWER_OFF, "Close Game"), false))
				{
					// skip submenu when we can't save anyway
					if (!can_save_state)
						RequestShutdown(false);
					else
						OpenPauseSubMenu(PauseSubMenu::Exit);
				}
			}
			break;

			case PauseSubMenu::Exit:
			{
				if (just_focused)
				{
					ImGui::SetFocusID(ImGui::GetID(FSUI_ICONSTR(ICON_FA_POWER_OFF, "Exit Without Saving")), ImGui::GetCurrentWindow());
				}

				if (ActiveButton(FSUI_ICONSTR(ICON_PF_BACKWARD, "Back To Pause Menu"), false) || WantsToCloseMenu())
					OpenPauseSubMenu(PauseSubMenu::None);

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_ARROWS_SPIN, "Reset System"), false))
				{
					RequestReset();
				}

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_FLOPPY_DISK, "Exit And Save State"), false))
					RequestShutdown(true);

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_POWER_OFF, "Exit Without Saving"), false))
					RequestShutdown(false);
			}
			break;

			case PauseSubMenu::Achievements:
			{
				if (just_focused)
					ImGui::SetFocusID(ImGui::GetID(FSUI_ICONSTR(ICON_PF_BACKWARD, "Back To Pause Menu")), ImGui::GetCurrentWindow());

				if (ActiveButton(FSUI_ICONSTR(ICON_PF_BACKWARD, "Back To Pause Menu"), false) || WantsToCloseMenu())
					OpenPauseSubMenu(PauseSubMenu::None);

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_TROPHY, "Achievements"), false))
					OpenAchievementsWindow();

				if (ActiveButton(FSUI_ICONSTR(ICON_FA_STOPWATCH, "Leaderboards"), false))
					OpenLeaderboardsWindow();
			}
			break;
		}

		EndMenuButtons();

		EndFullscreenWindow();
	}

	// Primed achievements must come first, because we don't want the pause screen to be behind them.
	if (Achievements::HasAchievementsOrLeaderboards())
		Achievements::DrawPauseMenuOverlays();

	if (IsGamepadInputSource())
	{
		const bool circleOK = ImGui::GetIO().ConfigNavSwapGamepadButtons;
		const auto glyphs = GetGamepadGlyphs();
		SetFullscreenFooterText(std::array{
			std::make_pair(glyphs.dpad_ud, FSUI_VSTR("Mudar Seleção")),
			std::make_pair(glyphs.confirm(circleOK), FSUI_VSTR("Selecionar")),
			std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Voltar ao Jogo")),
		});
	}
	else
	{
		SetFullscreenFooterText(std::array{
			std::make_pair("[Cima / Baixo]", FSUI_VSTR("Mudar Seleção")),
			std::make_pair("[Enter]", FSUI_VSTR("Selecionar")),
			std::make_pair("[Esc]", FSUI_VSTR("Voltar ao Jogo")),
		});
	}
}

void FullscreenUI::InitializePlaceholderSaveStateListEntry(SaveStateListEntry* li, s32 slot)
{
	li->title = fmt::format("{}##game_slot_{}", TinyString::from_format(FSUI_FSTR("Save Slot {0}"), slot), slot);
	li->summary = FSUI_STR("No save present in this slot.");
	li->path = {};
	li->timestamp = 0;
	li->slot = slot;
	li->preview_texture = {};
}

bool FullscreenUI::InitializeSaveStateListEntry(
	SaveStateListEntry* li, const std::string& title, const std::string& serial, u32 crc, s32 slot, bool backup)
{
	std::string filename(VMManager::GetSaveStateFileName(serial.c_str(), crc, slot, backup));
	FILESYSTEM_STAT_DATA sd;
	if (filename.empty() || !FileSystem::StatFile(filename.c_str(), &sd))
	{
		InitializePlaceholderSaveStateListEntry(li, slot);
		return false;
	}

	li->title = fmt::format("{}##game_slot_{}", TinyString::from_format(FSUI_FSTR("{0} Slot {1}"), backup ? "Backup Save" : "Save", slot), slot);
	li->summary = fmt::format(FSUI_FSTR("Saved {}"), TimeToPrintableString(sd.ModificationTime));
	li->slot = slot;
	li->timestamp = sd.ModificationTime;
	li->path = std::move(filename);

	li->preview_texture.reset();

	u32 screenshot_width, screenshot_height;
	std::vector<u32> screenshot_pixels;
	if (SaveState_ReadScreenshot(li->path, &screenshot_width, &screenshot_height, &screenshot_pixels))
	{
		li->preview_texture =
			std::unique_ptr<GSTexture>(g_gs_device->CreateTexture(screenshot_width, screenshot_height, 1, GSTexture::Format::Color));
		if (!li->preview_texture || !li->preview_texture->Update(GSVector4i(0, 0, screenshot_width, screenshot_height),
										screenshot_pixels.data(), sizeof(u32) * screenshot_width))
		{
			Console.Error("Failed to upload save state image to GPU");
			if (li->preview_texture)
				g_gs_device->Recycle(li->preview_texture.release());
		}
	}

	return true;
}

void FullscreenUI::ClearSaveStateEntryList()
{
	for (SaveStateListEntry& entry : s_save_state_selector_slots)
	{
		if (entry.preview_texture)
			s_cleanup_textures.push_back(std::move(entry.preview_texture));
	}
	s_save_state_selector_slots.clear();
}

u32 FullscreenUI::PopulateSaveStateListEntries(const std::string& title, const std::string& serial, u32 crc)
{
	ClearSaveStateEntryList();

	for (s32 i = 1; i <= VMManager::NUM_SAVE_STATE_SLOTS; i++)
	{
		SaveStateListEntry li;
		if (InitializeSaveStateListEntry(&li, title, serial, crc, i) || !s_save_state_selector_loading)
			s_save_state_selector_slots.push_back(std::move(li));

		if (s_save_state_selector_loading)
		{
			SaveStateListEntry bli;
			if (InitializeSaveStateListEntry(&bli, title, serial, crc, i, true))
				s_save_state_selector_slots.push_back(std::move(bli));
		}
	}

	return static_cast<u32>(s_save_state_selector_slots.size());
}

bool FullscreenUI::OpenLoadStateSelectorForGame(const std::string& game_path)
{
	auto lock = GameList::GetLock();
	const GameList::Entry* entry = GameList::GetEntryForPath(game_path.c_str());
	if (entry)
	{
		s_save_state_selector_loading = true;
		if (PopulateSaveStateListEntries(entry->title.c_str(), entry->serial.c_str(), entry->crc) > 0)
		{
			s_save_state_selector_open = true;
			s_save_state_selector_resuming = false;
			s_save_state_selector_game_path = game_path;
			return true;
		}
	}

	ShowToast(ICON_FA_FLOPPY_DISK, FSUI_STR("No save states found."), 5.0f);
	return false;
}

bool FullscreenUI::OpenSaveStateSelector(bool is_loading)
{
	s_save_state_selector_game_path = {};
	s_save_state_selector_loading = is_loading;
	s_save_state_selector_resuming = false;
	if (PopulateSaveStateListEntries(s_current_game_title.c_str(), s_current_disc_serial.c_str(), s_current_disc_crc) > 0)
	{
		s_save_state_selector_open = true;
		return true;
	}

	ShowToast(ICON_FA_FLOPPY_DISK, FSUI_STR("No save states found."), 5.0f);
	return false;
}

void FullscreenUI::CloseSaveStateSelector()
{
	ClearSaveStateEntryList();
	s_save_state_selector_open = false;
	s_save_state_selector_submenu_index = -1;
	s_save_state_selector_loading = false;
	s_save_state_selector_resuming = false;
	s_save_state_selector_game_path = {};
}

void FullscreenUI::DrawSaveStateSelector(bool is_loading)
{
	ImGuiIO& io = ImGui::GetIO();

	ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
	ImGui::SetNextWindowSize(io.DisplaySize - LayoutScale(0.0f, LAYOUT_FOOTER_HEIGHT));

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);

	const char* window_title = is_loading ? FSUI_CSTR("Load State") : FSUI_CSTR("Save State");
	ImGui::OpenPopup(window_title);

	bool is_open = true;
	const bool valid = ImGui::BeginPopupModal(window_title, &is_open,
		ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar |
			ImGuiWindowFlags_NoBackground);
	if (!valid || !is_open)
	{
		if (valid)
			ImGui::EndPopup();

		ImGui::PopStyleVar(5);
		if (!is_open)
		{
			CloseSaveStateSelector();
			ReturnToPreviousWindow();
		}
		return;
	}

	const ImVec2 heading_size =
		ImVec2(io.DisplaySize.x, LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY) +
									 (LayoutScale(LAYOUT_MENU_BUTTON_Y_PADDING) * 2.0f) + LayoutScale(2.0f));

	ImGui::PushStyleColor(ImGuiCol_ChildBg, ModAlpha(UIPrimaryColor, 0.9f));

	if (ImGui::BeginChild("state_titlebar", heading_size, ImGuiChildFlags_NavFlattened, 0))
	{
		BeginNavBar();
		if (NavButton(ICON_PF_BACKWARD, true, true))
		{
			CloseSaveStateSelector();
			ReturnToPreviousWindow();
		}

		NavTitle(is_loading ? FSUI_CSTR("Load State") : FSUI_CSTR("Save State"));
		EndNavBar();
		ImGui::EndChild();
	}

	ImGui::PopStyleColor();
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ModAlpha(UIBackgroundColor, 0.9f));
	ImGui::SetCursorPos(ImVec2(0.0f, heading_size.y));

	bool close_handled = false;
	if (s_save_state_selector_open &&
		ImGui::BeginChild("state_list", ImVec2(io.DisplaySize.x, io.DisplaySize.y - LayoutScale(LAYOUT_FOOTER_HEIGHT) - heading_size.y),
			ImGuiChildFlags_NavFlattened, 0))
	{
		BeginMenuButtons();

		const ImGuiStyle& style = ImGui::GetStyle();

		const float title_spacing = LayoutScale(10.0f);
		const float summary_spacing = LayoutScale(4.0f);
		const float item_spacing = LayoutScale(20.0f);
		const float item_width_with_spacing = std::floor(LayoutScale(LAYOUT_SCREEN_WIDTH / 4.0f));
		const float item_width = item_width_with_spacing - item_spacing;
		const float image_width = item_width - (style.FramePadding.x * 2.0f);
		const float image_height = image_width / 1.33f;
		const ImVec2 image_size(image_width, image_height);
		const float item_height = (style.FramePadding.y * 2.0f) + image_height + title_spacing + g_large_font.second + summary_spacing +
								  g_medium_font.second;
		const ImVec2 item_size(item_width, item_height);
		const u32 grid_count_x = std::floor(ImGui::GetWindowWidth() / item_width_with_spacing);
		const float start_x =
			(static_cast<float>(ImGui::GetWindowWidth()) - (item_width_with_spacing * static_cast<float>(grid_count_x))) * 0.5f;

		u32 grid_x = 0;
		for (u32 i = 0; i < s_save_state_selector_slots.size();)
		{
			if (i == 0)
				ResetFocusHere();

			if (static_cast<s32>(i) == s_save_state_selector_submenu_index)
			{
				SaveStateListEntry& entry = s_save_state_selector_slots[i];

				// can't use a choice dialog here, because we're already in a modal...
				ImGuiFullscreen::PushResetLayout();
				ImGui::PushFont(g_large_font.first, g_large_font.second);
				ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, LayoutScale(10.0f));
				ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, LayoutScale(LAYOUT_MENU_BUTTON_X_PADDING, LAYOUT_MENU_BUTTON_Y_PADDING));
				ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
				ImGui::PushStyleColor(ImGuiCol_Text, UIPrimaryTextColor);
				ImGui::PushStyleColor(ImGuiCol_TitleBg, UIPrimaryDarkColor);
				ImGui::PushStyleColor(ImGuiCol_TitleBgActive, UIPrimaryColor);
				ImGui::PushStyleColor(ImGuiCol_PopupBg, UIPopupBackgroundColor);

				const float width = LayoutScale(600.0f);
				const float title_height =
					g_large_font.second + ImGui::GetStyle().FramePadding.y * 2.0f + ImGui::GetStyle().WindowPadding.y * 2.0f;
				const float height =
					title_height + LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY + (LAYOUT_MENU_BUTTON_Y_PADDING * 2.0f)) * 3.0f;
				ImGui::SetNextWindowSize(ImVec2(width, height));
				ImGui::SetNextWindowPos(ImGui::GetIO().DisplaySize * 0.5f, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
				ImGui::OpenPopup(entry.title.c_str());

				// don't let the back button flow through to the main window
				bool submenu_open = !WantsToCloseMenu();
				close_handled ^= submenu_open;

				bool closed = false;
				if (ImGui::BeginPopupModal(
						entry.title.c_str(), &is_open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
				{
					ImGui::PushStyleColor(ImGuiCol_Text, UIBackgroundTextColor);

					BeginMenuButtons();

					if (ActiveButton(
							is_loading ? FSUI_ICONSTR(ICON_FA_FOLDER_OPEN, "Load State") : FSUI_ICONSTR(ICON_FA_FOLDER_OPEN, "Save State"),
							false, is_loading ? !Achievements::IsHardcoreModeActive() : true, LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))
					{
						if (is_loading)
							DoLoadState(std::move(entry.path), entry.slot, false);
						else
							DoSaveState(entry.slot);

						CloseSaveStateSelector();
						ReturnToMainWindow();
						closed = true;
					}

					if (ActiveButton(FSUI_ICONSTR(ICON_FA_TRASH, "Delete Save"), false, true, LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))
					{
						if (!FileSystem::FileExists(entry.path.c_str()))
						{
							ShowToast(ICON_FA_TRIANGLE_EXCLAMATION, fmt::format(FSUI_FSTR("{} does not exist."), ImGuiFullscreen::RemoveHash(entry.title)));
							is_open = true;
						}
						else if (FileSystem::DeleteFilePath(entry.path.c_str()))
						{
							ShowToast(ICON_FA_TRASH, fmt::format(FSUI_FSTR("{} deleted."), ImGuiFullscreen::RemoveHash(entry.title)));
							if (s_save_state_selector_loading)
								s_save_state_selector_slots.erase(s_save_state_selector_slots.begin() + i);
							else
								InitializePlaceholderSaveStateListEntry(&entry, entry.slot);

							// Close if this was the last state.
							if (s_save_state_selector_slots.empty())
							{
								CloseSaveStateSelector();
								ReturnToMainWindow();
								closed = true;
							}
							else
							{
								is_open = false;
							}
						}
						else
						{
							ShowToast(ICON_FA_TRIANGLE_EXCLAMATION, fmt::format(FSUI_FSTR("Failed to delete {}."), ImGuiFullscreen::RemoveHash(entry.title)));
							is_open = false;
						}
					}

					if (ActiveButton(FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Close Menu"), false, true, LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))
					{
						is_open = false;
					}

					EndMenuButtons();

					ImGui::PopStyleColor();
					ImGui::EndPopup();
				}
				if (!is_open)
				{
					s_save_state_selector_submenu_index = -1;
					if (!closed)
						QueueResetFocus(FocusResetType::WindowChanged);
				}

				ImGui::PopStyleColor(4);
				ImGui::PopStyleVar(3);
				ImGui::PopFont();
				ImGuiFullscreen::PopResetLayout();

				if (closed || i >= s_save_state_selector_slots.size())
					break;
			}

			ImGuiWindow* window = ImGui::GetCurrentWindow();
			if (window->SkipItems)
			{
				i++;
				continue;
			}

			if (grid_x == grid_count_x)
			{
				grid_x = 0;
				ImGui::SetCursorPosX(start_x);
				ImGui::SetCursorPosY(ImGui::GetCursorPosY() + item_spacing);
			}
			else
			{
				ImGui::SameLine(start_x + static_cast<float>(grid_x) * (item_width + item_spacing));
			}

			const SaveStateListEntry& entry = s_save_state_selector_slots[i];
			const ImGuiID id = window->GetID(static_cast<int>(i));
			const ImVec2 pos(window->DC.CursorPos);
			ImRect bb(pos, pos + item_size);
			ImGui::ItemSize(item_size);
			if (ImGui::ItemAdd(bb, id))
			{
				bool held;
				bool hovered;
				bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held, 0);
				if (hovered)
				{
					const ImU32 col = ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered, 0.7f);

					const float t = std::min<float>(std::abs(std::sin(ImGui::GetTime() * 0.75) * 1.1), 1.0f);
					ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetColorU32(ImGuiCol_Border, t));

					ImGuiFullscreen::DrawMenuButtonFrame(bb.Min, bb.Max, col, true, 0.0f);

					ImGui::PopStyleColor();
				}

				bb.Min += style.FramePadding;
				bb.Max -= style.FramePadding;

				const GSTexture* const screenshot = entry.preview_texture ? entry.preview_texture.get() : GetPlaceholderTexture().get();
				const ImRect image_rect(CenterImage(ImRect(bb.Min, bb.Min + image_size),
					ImVec2(static_cast<float>(screenshot->GetWidth()), static_cast<float>(screenshot->GetHeight()))));

				ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(screenshot->GetNativeHandle()),
					image_rect.Min, image_rect.Max, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32(255, 255, 255, 255));

				const ImVec2 title_pos(bb.Min.x, bb.Min.y + image_height + title_spacing);
				const ImRect title_bb(title_pos, ImVec2(bb.Max.x, title_pos.y + g_large_font.second));
				ImGui::PushFont(g_large_font.first, g_large_font.second);
				ImGuiFullscreen::RenderTextClippedWithShadow(
					title_bb.Min, title_bb.Max, entry.title.c_str(), nullptr, nullptr, ImVec2(0.0f, 0.0f), &title_bb);
				ImGui::PopFont();

				if (!entry.summary.empty())
				{
					const ImVec2 summary_pos(bb.Min.x, title_pos.y + g_large_font.second + summary_spacing);
					const ImRect summary_bb(summary_pos, ImVec2(bb.Max.x, summary_pos.y + g_medium_font.second));
					ImGui::PushFont(g_medium_font.first, g_medium_font.second);
					ImGuiFullscreen::RenderTextClippedWithShadow(
						summary_bb.Min, summary_bb.Max, entry.summary.c_str(), nullptr, nullptr, ImVec2(0.0f, 0.0f), &summary_bb);
					ImGui::PopFont();
				}

				if (pressed)
				{
					if (is_loading)
						DoLoadState(entry.path, entry.slot, false);
					else
						DoSaveState(entry.slot);

					CloseSaveStateSelector();
					ReturnToMainWindow();
					break;
				}
				else if (hovered && (ImGui::IsItemClicked(ImGuiMouseButton_Right) || ImGui::Shortcut(ImGuiKey_NavGamepadMenu) ||
										ImGui::Shortcut(ImGuiKey_F1)))
				{
					s_save_state_selector_submenu_index = static_cast<s32>(i);
				}
			}

			grid_x++;
			i++;
		}

		EndMenuButtons();
		ImGui::EndChild();
	}

	ImGui::PopStyleColor();

	ImGui::EndPopup();
	ImGui::PopStyleVar(5);

	if (!close_handled && WantsToCloseMenu())
	{
		CloseSaveStateSelector();
		ReturnToPreviousWindow();
	}
	else
	{
		if (IsGamepadInputSource())
		{
			const bool circleOK = ImGui::GetIO().ConfigNavSwapGamepadButtons;
			const bool swapNorthWest = ImGuiManager::IsGamepadNorthWestSwapped();
			const auto glyphs = GetGamepadGlyphs();
			SetFullscreenFooterText(std::array{
				std::make_pair(glyphs.dpad, FSUI_VSTR("Escolher Slot")),
				std::make_pair(swapNorthWest ? glyphs.north : glyphs.west, FSUI_VSTR("Opções")),
				std::make_pair(glyphs.confirm(circleOK), FSUI_VSTR("Carregar / Salvar")),
				std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Cancelar")),
			});
		}
		else
		{
			SetFullscreenFooterText(std::array{
				std::make_pair("[Setas]", FSUI_VSTR("Escolher Slot")),
				std::make_pair("[F1]", FSUI_VSTR("Opções")),
				std::make_pair("[Enter]", FSUI_VSTR("Carregar / Salvar")),
				std::make_pair("[Esc]", FSUI_VSTR("Cancelar")),
			});
		}
	}
}

bool FullscreenUI::OpenLoadStateSelectorForGameResume(const GameList::Entry* entry)
{
	SaveStateListEntry slentry;
	if (!InitializeSaveStateListEntry(&slentry, entry->title, entry->serial, entry->crc, -1))
		return false;

	CloseSaveStateSelector();
	s_save_state_selector_slots.push_back(std::move(slentry));
	s_save_state_selector_game_path = entry->path;
	s_save_state_selector_loading = true;
	s_save_state_selector_open = true;
	s_save_state_selector_resuming = true;
	return true;
}

void FullscreenUI::DrawResumeStateSelector()
{
	ImGui::SetNextWindowSize(LayoutScale(800.0f, 600.0f));
	ImGui::SetNextWindowPos(ImGui::GetIO().DisplaySize * 0.5f, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::OpenPopup(FSUI_CSTR("Load Resume State"));

	ImGui::PushFont(g_large_font.first, g_large_font.second);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, LayoutScale(10.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, LayoutScale(20.0f, 20.0f));

	bool is_open = true;
	if (ImGui::BeginPopupModal(FSUI_CSTR("Load Resume State"), &is_open, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar))
	{
		const SaveStateListEntry& entry = s_save_state_selector_slots.front();
		ImGui::TextWrapped(FSUI_CSTR("A resume save state created at %s was found.\n\nDo you want to load this save and continue?"),
			TimeToPrintableString(entry.timestamp).c_str());

		const GSTexture* image = entry.preview_texture ? entry.preview_texture.get() : GetPlaceholderTexture().get();
		const float image_height = LayoutScale(250.0f);
		const float image_width = image_height * (static_cast<float>(image->GetWidth()) / static_cast<float>(image->GetHeight()));
		const ImVec2 pos(ImGui::GetCursorScreenPos() +
						 ImVec2((ImGui::GetCurrentWindow()->WorkRect.GetWidth() - image_width) * 0.5f, LayoutScale(20.0f)));
		const ImRect image_bb(pos, pos + ImVec2(image_width, image_height));
		ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(entry.preview_texture ? entry.preview_texture->GetNativeHandle() :
																								   GetPlaceholderTexture()->GetNativeHandle()),
			image_bb.Min, image_bb.Max);

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + image_height + LayoutScale(40.0f));

		BeginMenuButtons();

		if (ActiveButton(FSUI_ICONSTR(ICON_FA_PLAY, "Load State"), false))
		{
			DoStartPath(s_save_state_selector_game_path, -1);
			is_open = false;
		}

		if (ActiveButton(FSUI_ICONSTR(ICON_FA_COMPACT_DISC, "Default Boot"), false))
		{
			DoStartPath(s_save_state_selector_game_path);
			is_open = false;
		}

		if (ActiveButton(FSUI_ICONSTR(ICON_FA_TRASH, "Delete State"), false))
		{
			if (FileSystem::DeleteFilePath(entry.path.c_str()))
			{
				DoStartPath(s_save_state_selector_game_path);
				is_open = false;
			}
			else
			{
				ShowToast(ICON_FA_TRIANGLE_EXCLAMATION, FSUI_STR("Failed to delete save state."));
			}
		}

		if (ActiveButton(FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Cancel"), false) || WantsToCloseMenu())
		{
			ImGui::CloseCurrentPopup();
			is_open = false;
		}
		EndMenuButtons();

		ImGui::EndPopup();
	}

	ImGui::PopStyleVar(2);
	ImGui::PopFont();

	if (!is_open)
	{
		ClearSaveStateEntryList();
		s_save_state_selector_open = false;
		s_save_state_selector_loading = false;
		s_save_state_selector_resuming = false;
		s_save_state_selector_game_path = {};
	}
	else
	{
		SetStandardSelectionFooterText(false);
	}
}

void FullscreenUI::DoLoadState(std::string path, std::optional<s32> slot, bool backup)
{
	std::string boot_path = s_save_state_selector_game_path;
	Host::RunOnCPUThread([boot_path = std::move(boot_path), path = std::move(path), slot, backup]() {
		if (VMManager::HasValidVM())
		{
			Error error;
			if (!VMManager::LoadState(path.c_str(), &error))
			{
				ReportStateLoadError(error.GetDescription(), slot, backup);
				return;
			}

			if (!boot_path.empty() && VMManager::GetDiscPath() != boot_path)
				VMManager::ChangeDisc(CDVD_SourceType::Iso, std::move(boot_path));
		}
		else
		{
			VMBootParameters params;
			params.filename = std::move(boot_path);
			params.save_state = std::move(path);
			DoVMInitialize(params, false);
		}
	});
}

void FullscreenUI::DoSaveState(s32 slot)
{
	Host::RunOnCPUThread([slot]() {
		VMManager::SaveStateToSlot(slot, true, [slot](const std::string& error) {
			ReportStateSaveError(error, slot);
		});
	});
}

void FullscreenUI::PopulateGameListEntryList()
{
	const int sort = Host::GetBaseIntSettingValue("UI", "FullscreenUIGameSort", 0);
	const bool reverse = Host::GetBaseBoolSettingValue("UI", "FullscreenUIGameSortReverse", false);
	static int s_last_sort = -1;
	static bool s_last_reverse = false;
	static bool s_last_prefer_eng = false;

	// Sort can be expensive, try to avoid when possible
	const u32 count = GameList::GetEntryCount();
	bool needs_update = sort != s_last_sort || reverse != s_last_reverse || s_last_prefer_eng != s_prefer_english_titles;
	needs_update |= count != s_last_unsorted_entries.size();
	if (!needs_update)
	{
		for (u32 i = 0; i < count; i++)
		{
			if (GameList::GetEntryByIndex(i) != s_last_unsorted_entries[i])
			{
				needs_update = true;
				break;
			}
		}
	}

	if (!needs_update)
		return;

	s_last_sort = sort;
	s_last_reverse = reverse;
	s_last_prefer_eng = s_prefer_english_titles;

	s_game_list_sorted_entries.resize(count);
	s_last_unsorted_entries.resize(count);
	for (u32 i = 0; i < count; i++)
	{
		s_game_list_sorted_entries[i] = GameList::GetEntryByIndex(i);
		s_last_unsorted_entries[i] = s_game_list_sorted_entries[i];
	}

	std::sort(s_game_list_sorted_entries.begin(), s_game_list_sorted_entries.end(),
		[sort, reverse](const GameList::Entry* lhs, const GameList::Entry* rhs) {
			switch (sort)
			{
				case 0: // Type
				{
					if (lhs->type != rhs->type)
						return reverse ? (lhs->type > rhs->type) : (lhs->type < rhs->type);
				}
				break;

				case 1: // Serial
				{
					if (lhs->serial != rhs->serial)
						return reverse ? (lhs->serial > rhs->serial) : (lhs->serial < rhs->serial);
				}
				break;

				case 2: // Title
					break;

				case 3: // File Title
				{
					const std::string_view lhs_title(Path::GetFileTitle(lhs->path));
					const std::string_view rhs_title(Path::GetFileTitle(rhs->path));
					const int res =
						StringUtil::Strncasecmp(lhs_title.data(), rhs_title.data(), std::min(lhs_title.size(), rhs_title.size()));
					if (res != 0)
						return reverse ? (res > 0) : (res < 0);
				}
				break;

				case 4: // CRC
				{
					if (lhs->crc != rhs->crc)
						return reverse ? (lhs->crc > rhs->crc) : (lhs->crc < rhs->crc);
				}
				break;

				case 5: // Time Played
				{
					if (lhs->total_played_time != rhs->total_played_time)
					{
						return reverse ? (lhs->total_played_time > rhs->total_played_time) :
										 (lhs->total_played_time < rhs->total_played_time);
					}
				}
				break;

				case 6: // Last Played (reversed by default)
				{
					if (lhs->last_played_time != rhs->last_played_time)
					{
						return reverse ? (lhs->last_played_time < rhs->last_played_time) : (lhs->last_played_time > rhs->last_played_time);
					}
				}
				break;

				case 7: // Size
				{
					if (lhs->total_size != rhs->total_size)
					{
						return reverse ? (lhs->total_size > rhs->total_size) : (lhs->total_size < rhs->total_size);
					}
				}
				break;
			}

			// fallback to title when all else is equal
			const int res = Host::LocaleSensitiveCompare(lhs->GetTitleSort(s_prefer_english_titles), rhs->GetTitleSort(s_prefer_english_titles));
			return reverse ? (res > 0) : (res < 0);
		});
}

GSTexture* FullscreenUI::GetCatalogCover(const Catalog::Group& group)
{
	const std::string sanitized_title = Path::SanitizeFileName(group.title);
	const std::string local_cover_jpg = Path::Combine(EmuFolders::Covers, sanitized_title + ".jpg");
	const std::string local_cover_png = Path::Combine(EmuFolders::Covers, sanitized_title + ".png");
	const std::string local_cover_webp = Path::Combine(EmuFolders::Covers, sanitized_title + ".webp");

	if (FileSystem::FileExists(local_cover_jpg.c_str()))
		return GetCachedTextureAsync(local_cover_jpg.c_str());
	if (FileSystem::FileExists(local_cover_png.c_str()))
		return GetCachedTextureAsync(local_cover_png.c_str());
	if (FileSystem::FileExists(local_cover_webp.c_str()))
		return GetCachedTextureAsync(local_cover_webp.c_str());

	if (!group.variants.empty())
	{
		const std::string variant_stem = Path::SanitizeFileName(Catalog::Parser::StripExtension(group.variants[0].fileName));
		const std::string variant_cover_jpg = Path::Combine(EmuFolders::Covers, variant_stem + ".jpg");
		const std::string variant_cover_png = Path::Combine(EmuFolders::Covers, variant_stem + ".png");
		const std::string variant_cover_webp = Path::Combine(EmuFolders::Covers, variant_stem + ".webp");
		if (FileSystem::FileExists(variant_cover_jpg.c_str()))
			return GetCachedTextureAsync(variant_cover_jpg.c_str());
		if (FileSystem::FileExists(variant_cover_png.c_str()))
			return GetCachedTextureAsync(variant_cover_png.c_str());
		if (FileSystem::FileExists(variant_cover_webp.c_str()))
			return GetCachedTextureAsync(variant_cover_webp.c_str());
	}

	// Asynchronous lazy-download of cover if not on disk (needs proper testing on console network)
	if (!group.coverUrl.empty())
	{
		static std::unordered_set<std::string> s_requested_covers;
		static std::mutex s_requested_covers_mutex;

		bool should_request = false;
		{
			std::lock_guard<std::mutex> lock(s_requested_covers_mutex);
			if (s_requested_covers.find(group.groupKey) == s_requested_covers.end())
			{
				s_requested_covers.insert(group.groupKey);
				should_request = true;
			}
		}

		if (should_request)
		{
			std::thread([url = group.coverUrl, base_dest = Path::Combine(EmuFolders::Covers, sanitized_title)]() {
				std::unique_ptr<HTTPDownloader> downloader(HTTPDownloader::Create(Host::GetHTTPUserAgent()));
				if (!downloader)
					return;

				downloader->CreateRequest(url, [base_dest](s32 status_code, const std::string&, HTTPDownloader::Request::Data data) {
					if (status_code == HTTPDownloader::HTTP_STATUS_OK && !data.empty())
					{
						FileSystem::EnsureDirectoryExists(EmuFolders::Covers.c_str(), false);
						std::string ext = ".jpg";
						if (data.size() >= 8 && std::memcmp(data.data(), "\x89PNG\r\n\x1a\n", 8) == 0)
							ext = ".png";
						else if (data.size() >= 12 && std::memcmp(data.data(), "RIFF", 4) == 0 && std::memcmp(data.data() + 8, "WEBP", 4) == 0)
							ext = ".webp";
						const std::string target_file = base_dest + ext;
						FileSystem::WriteBinaryFile(target_file.c_str(), data.data(), data.size());
					}
				});
				downloader->WaitForAllRequests();
			}).detach();
		}
	}

	return nullptr;
}

void FullscreenUI::DrawCatalogCover(const Catalog::Group& group, ImDrawList* draw_list, const ImVec2& min, const ImVec2& max)
{
	const GSTexture* cover_texture = GetCatalogCover(group);
	if (cover_texture)
	{
		const ImRect image_rect(CenterImage(ImRect(min, max),
			ImVec2(static_cast<float>(cover_texture->GetWidth()), static_cast<float>(cover_texture->GetHeight()))));

		draw_list->AddImage(reinterpret_cast<ImTextureID>(cover_texture->GetNativeHandle()),
			image_rect.Min, image_rect.Max);
	}
	else
	{
		const float min_size = std::min(max.x - min.x, max.y - min.y);
		const ImVec2 image_square(min_size, min_size);
		const ImRect image_rect(CenterImage(ImRect(min, max), image_square));

		DrawListSvgTexture(draw_list, GetTextureForGameListEntryType(GameList::EntryType::PS2Disc, image_square, SvgScaling::Fit),
			image_rect.Min, image_rect.Max);
	}
}

void FullscreenUI::DrawCatalogCardBadges(const Catalog::Group& group, ImDrawList* draw_list, const ImVec2& min, const ImVec2& max)
{
	const float badge_padding = LayoutScale(6.0f);
	const float badge_radius = LayoutScale(12.0f);
	const ImVec2 tr_pos(max.x - badge_padding - badge_radius * 2.0f, min.y + badge_padding);
	const ImRect badge_rect(tr_pos, tr_pos + ImVec2(badge_radius * 2.0f, badge_radius * 2.0f));

	bool is_downloading = false;
	bool is_paused = false;
	bool is_queued_only = false;
	float download_progress = 0.0f;

	for (const auto& variant : group.variants)
	{
		RomDownloader::Job job_info;
		if (RomDownloader::Manager::GetInstance().GetJob(variant.fileName, &job_info))
		{
			is_downloading = true;
			download_progress = job_info.progress;
			is_paused = job_info.IsPaused();
			is_queued_only = job_info.IsQueued();
			break;
		}
		if (variant.isDownloading || RomDownloader::Manager::GetInstance().IsGameDownloading(variant.fileName))
		{
			is_downloading = true;
			download_progress = variant.downloadProgress;
			if (variant.isPaused || RomDownloader::Manager::GetInstance().IsGamePaused(variant.fileName))
				is_paused = true;
			break;
		}
	}

	if (is_downloading)
	{
		// Top right downloading / paused / queued badge
		if (is_paused)
		{
			draw_list->AddCircleFilled(badge_rect.GetCenter(), badge_radius, IM_COL32(230, 162, 20, 240));
			const char* icon = ICON_FA_PAUSE;
			const ImVec2 isz = ImGui::CalcTextSize(icon);
			draw_list->AddText(badge_rect.GetCenter() - isz * 0.5f, IM_COL32(255, 255, 255, 255), icon);
		}
		else if (is_queued_only)
		{
			draw_list->AddCircleFilled(badge_rect.GetCenter(), badge_radius, IM_COL32(210, 145, 25, 240));
			const char* icon = ICON_FA_CLOCK;
			const ImVec2 isz = ImGui::CalcTextSize(icon);
			draw_list->AddText(badge_rect.GetCenter() - isz * 0.5f, IM_COL32(255, 255, 255, 255), icon);
		}
		else
		{
			draw_list->AddCircleFilled(badge_rect.GetCenter(), badge_radius, IM_COL32(0, 122, 255, 240));
			const char* icon = ICON_FA_CLOUD_ARROW_DOWN;
			const ImVec2 isz = ImGui::CalcTextSize(icon);
			draw_list->AddText(badge_rect.GetCenter() - isz * 0.5f, IM_COL32(255, 255, 255, 255), icon);
		}

		// Progress bar across the bottom of the cover
		const float bar_height = LayoutScale(8.0f);
		const ImVec2 bar_bg_min(min.x, max.y - bar_height);
		const ImVec2 bar_bg_max(max.x, max.y);
		draw_list->AddRectFilled(bar_bg_min, bar_bg_max, IM_COL32(20, 20, 20, 230), LayoutScale(2.0f));

		const float pct = std::clamp(download_progress, 0.0f, 1.0f);
		const ImVec2 bar_fill_max(min.x + (max.x - min.x) * pct, max.y);
		const ImU32 fill_col = is_paused ? IM_COL32(230, 162, 20, 240) : (is_queued_only ? IM_COL32(210, 145, 25, 240) : IM_COL32(0, 122, 255, 240));
		draw_list->AddRectFilled(bar_bg_min, bar_fill_max, fill_col, LayoutScale(2.0f));

		// Text pill showing percent, queued, or downloading status
		std::string pct_text;
		if (is_queued_only)
			pct_text = "Na fila";
		else if (pct > 0.0f)
			pct_text = fmt::format("{:.0f}%", pct * 100.0f);
		else if (is_paused)
			pct_text = "Pausado";
		else
			pct_text = "Baixando...";

		ImGui::PushFont(g_medium_font.first, g_medium_font.second);
		const ImVec2 ptxt_sz = ImGui::CalcTextSize(pct_text.c_str());
		const ImVec2 ptxt_pos(bar_bg_min.x + ((bar_bg_max.x - bar_bg_min.x) - ptxt_sz.x) * 0.5f,
			bar_bg_min.y - ptxt_sz.y - LayoutScale(2.0f));
		draw_list->AddRectFilled(ptxt_pos - LayoutScale(3.0f, 1.0f), ptxt_pos + ptxt_sz + LayoutScale(3.0f, 1.0f),
			IM_COL32(10, 10, 10, 215), LayoutScale(3.0f));
		draw_list->AddText(ptxt_pos, IM_COL32(255, 255, 255, 255), pct_text.c_str());
		ImGui::PopFont();
	}
	else if (group.isDownloaded)
	{
		draw_list->AddCircleFilled(badge_rect.GetCenter(), badge_radius, IM_COL32(40, 167, 69, 235));
		const char* icon = ICON_FA_CHECK;
		const ImVec2 isz = ImGui::CalcTextSize(icon);
		draw_list->AddText(badge_rect.GetCenter() - isz * 0.5f, IM_COL32(255, 255, 255, 255), icon);
	}
	else if (group.hasDirectDownload)
	{
		draw_list->AddCircleFilled(badge_rect.GetCenter(), badge_radius, IM_COL32(0, 122, 255, 235));
		const char* icon = ICON_FA_CLOUD_ARROW_DOWN;
		const ImVec2 isz = ImGui::CalcTextSize(icon);
		draw_list->AddText(badge_rect.GetCenter() - isz * 0.5f, IM_COL32(255, 255, 255, 255), icon);
	}

	if (group.variants.size() > 1)
	{
		std::string vtext = fmt::format("{} vers.", group.variants.size());
		ImGui::PushFont(g_medium_font.first, g_medium_font.second);
		const ImVec2 txt_sz = ImGui::CalcTextSize(vtext.c_str());
		const ImVec2 pill_min(min.x + badge_padding, min.y + badge_padding);
		const ImVec2 pill_max = pill_min + txt_sz + LayoutScale(8.0f, 4.0f);
		draw_list->AddRectFilled(pill_min, pill_max, IM_COL32(30, 30, 30, 215), LayoutScale(4.0f));
		draw_list->AddText(pill_min + LayoutScale(4.0f, 2.0f), IM_COL32(240, 240, 240, 255), vtext.c_str());
		ImGui::PopFont();
	}
}

void FullscreenUI::DrawSavedEntryCover(const Catalog::Entry& entry, ImDrawList* draw_list, const ImVec2& min, const ImVec2& max)
{
	const auto* gl_entry = GameList::GetEntryForPath(entry.localPath.c_str());
	const GSTexture* cover_texture = gl_entry ? GetGameListCover(gl_entry) : nullptr;

	if (!cover_texture)
	{
		const std::string sanitized_title = Path::SanitizeFileName(entry.title);
		const std::string local_cover_jpg = Path::Combine(EmuFolders::Covers, sanitized_title + ".jpg");
		const std::string local_cover_png = Path::Combine(EmuFolders::Covers, sanitized_title + ".png");
		const std::string local_cover_webp = Path::Combine(EmuFolders::Covers, sanitized_title + ".webp");
		if (FileSystem::FileExists(local_cover_jpg.c_str()))
			cover_texture = GetCachedTextureAsync(local_cover_jpg.c_str());
		else if (FileSystem::FileExists(local_cover_png.c_str()))
			cover_texture = GetCachedTextureAsync(local_cover_png.c_str());
		else if (FileSystem::FileExists(local_cover_webp.c_str()))
			cover_texture = GetCachedTextureAsync(local_cover_webp.c_str());
		else if (!entry.fileName.empty())
		{
			const std::string stem = Path::SanitizeFileName(Catalog::Parser::StripExtension(entry.fileName));
			const std::string stem_jpg = Path::Combine(EmuFolders::Covers, stem + ".jpg");
			const std::string stem_png = Path::Combine(EmuFolders::Covers, stem + ".png");
			const std::string stem_webp = Path::Combine(EmuFolders::Covers, stem + ".webp");
			if (FileSystem::FileExists(stem_jpg.c_str()))
				cover_texture = GetCachedTextureAsync(stem_jpg.c_str());
			else if (FileSystem::FileExists(stem_png.c_str()))
				cover_texture = GetCachedTextureAsync(stem_png.c_str());
			else if (FileSystem::FileExists(stem_webp.c_str()))
				cover_texture = GetCachedTextureAsync(stem_webp.c_str());
		}
	}

	if (cover_texture)
	{
		const ImRect image_rect(CenterImage(ImRect(min, max),
			ImVec2(static_cast<float>(cover_texture->GetWidth()), static_cast<float>(cover_texture->GetHeight()))));

		draw_list->AddImage(reinterpret_cast<ImTextureID>(cover_texture->GetNativeHandle()),
			image_rect.Min, image_rect.Max);
	}
	else
	{
		const float min_size = std::min(max.x - min.x, max.y - min.y);
		const ImVec2 image_square(min_size, min_size);
		const ImRect image_rect(CenterImage(ImRect(min, max), image_square));

		DrawListSvgTexture(draw_list, GetTextureForGameListEntryType(GameList::EntryType::PS2Disc, image_square, SvgScaling::Fit),
			image_rect.Min, image_rect.Max);
	}
}

void FullscreenUI::DrawSavedEntryBadges(const Catalog::Entry&, ImDrawList* draw_list, const ImVec2& min, const ImVec2& max)
{
	const float badge_padding = LayoutScale(6.0f);
	const float badge_radius = LayoutScale(12.0f);
	const ImVec2 tr_pos(max.x - badge_padding - badge_radius * 2.0f, min.y + badge_padding);
	const ImRect badge_rect(tr_pos, tr_pos + ImVec2(badge_radius * 2.0f, badge_radius * 2.0f));

	draw_list->AddCircleFilled(badge_rect.GetCenter(), badge_radius, IM_COL32(40, 167, 69, 235));
	const char* icon = ICON_FA_PLAY;
	const ImVec2 isz = ImGui::CalcTextSize(icon);
	draw_list->AddText(badge_rect.GetCenter() - isz * 0.5f, IM_COL32(255, 255, 255, 255), icon);
}

void FullscreenUI::HandleCatalogEntryActivate(size_t group_index)
{
	const Catalog::Group* group = Catalog::Manager::GetInstance().GetGroup(group_index);
	if (!group)
		return;

	auto open_active_download_options = [](const Catalog::Entry& variant, bool confirm_cancel) {
		RomDownloader::Job job_info;
		const bool has_job = RomDownloader::Manager::GetInstance().GetJob(variant.fileName, &job_info);
		const bool is_queued_only = has_job && job_info.IsQueued();
		const bool is_p = RomDownloader::Manager::GetInstance().IsGamePaused(variant.fileName);

		ImGuiFullscreen::ChoiceDialogOptions dl_opts;
		if (is_queued_only)
		{
			dl_opts.emplace_back(FSUI_ICONSTR(ICON_FA_LIST, "Ver Fila de Downloads"), false);
			dl_opts.emplace_back(FSUI_ICONSTR(ICON_FA_XMARK, "Remover da Fila"), false);
			dl_opts.emplace_back(FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Fechar (B)"), false);

			OpenChoiceDialog(variant.fileName.c_str(), false, std::move(dl_opts),
				[variant](s32 idx, const std::string&, bool) {
					CloseChoiceDialog();
					if (idx == 0)
					{
						s_current_main_nav_tab = MainNavTab::Queue;
						QueueResetFocus(FocusResetType::WindowChanged);
					}
					else if (idx == 1)
					{
						RomDownloader::Manager::GetInstance().RemoveJob(variant.fileName);
						ShowToast(FSUI_ICONSTR(ICON_FA_XMARK, "Fila"), FSUI_STR("Item removido da fila."), 3.0f);
					}
				});
			return;
		}

		if (is_p)
			dl_opts.emplace_back(FSUI_ICONSTR(ICON_FA_PLAY, "Retomar Download"), false);
		else
			dl_opts.emplace_back(FSUI_ICONSTR(ICON_FA_PAUSE, "Pausar Download"), false);

		dl_opts.emplace_back(FSUI_ICONSTR(ICON_FA_LIST, "Ver Fila de Downloads"), false);
		dl_opts.emplace_back(FSUI_ICONSTR(ICON_FA_XMARK, "Cancelar Download"), false);
		dl_opts.emplace_back(FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Fechar (B)"), false);

		OpenChoiceDialog(variant.fileName.c_str(), false, std::move(dl_opts),
			[variant, is_p, confirm_cancel](s32 idx, const std::string&, bool) {
				if (idx == 0)
				{
					if (is_p)
						RomDownloader::Manager::GetInstance().ResumeCurrentDownload();
					else
						RomDownloader::Manager::GetInstance().PauseCurrentDownload();
				}
				else if (idx == 1)
				{
					s_current_main_nav_tab = MainNavTab::Queue;
					QueueResetFocus(FocusResetType::WindowChanged);
				}
				else if (idx == 2)
				{
					if (confirm_cancel)
					{
						OpenConfirmMessageDialog(
							FSUI_ICONSTR(ICON_FA_TRIANGLE_EXCLAMATION, "Cancelar Download"),
							fmt::format(FSUI_FSTR("Deseja realmente cancelar o download de '{}'?"), variant.fileName),
							[variant](bool confirmed) {
								if (confirmed)
								{
									RomDownloader::Manager::GetInstance().CancelDownload(variant.fileName);
									ShowToast(FSUI_ICONSTR(ICON_FA_XMARK, "Download"), FSUI_STR("Download cancelado com sucesso."), 3.0f);
								}
							}, false,
							FSUI_ICONSTR(ICON_FA_CHECK, "Sim"),
							FSUI_ICONSTR(ICON_FA_XMARK, "Não"));
					}
					else
					{
						RomDownloader::Manager::GetInstance().CancelDownload(variant.fileName);
						ShowToast(FSUI_ICONSTR(ICON_FA_XMARK, "Download"), FSUI_STR("Download cancelado com sucesso."), 3.0f);
					}
				}
				CloseChoiceDialog();
			});
	};

	auto handle_variant_action = [&open_active_download_options](const Catalog::Entry& variant) {
		if (RomDownloader::Manager::GetInstance().IsGameDownloading(variant.fileName))
		{
			open_active_download_options(variant, true);
			return;
		}

		if (variant.isDownloaded && !variant.localPath.empty())
		{
			DoStartPath(variant.localPath);
		}
		else
		{
			// Check if download mirrors are available (needs proper testing)
			const std::vector<std::string> sources = RomDownloader::Manager::GetInstance().ResolveSources(variant);
			if (sources.empty())
			{
				CloseChoiceDialog();
				ImGuiFullscreen::OpenInfoMessageDialog(
					FSUI_ICONSTR(ICON_FA_CIRCLE_EXCLAMATION, "Download Indisponível"),
					fmt::format(FSUI_FSTR("O jogo '{}' está presente no catálogo para visualização de capa e informações, mas não possui servidor de download direto no momento.\n\nJogos com o ícone de nuvem azul na capa possuem download direto de alta velocidade.\n\nPara este título, você pode copiar sua própria ISO ou CHD para a pasta roms/ e ele aparecerá na aba Salvos pronto para jogar."),
						variant.fileName));
				return;
			}

			CloseChoiceDialog();
			OpenConfirmMessageDialog(
				FSUI_ICONSTR(ICON_FA_CLOUD_ARROW_DOWN, "Confirmar Download"),
				fmt::format(FSUI_FSTR("Deseja baixar '{}'?\n\nO jogo será gravado no seu armazenamento e adicionado à aba Salvos pronto para jogar."),
					variant.fileName),
				[variant](bool confirmed) {
					if (confirmed)
					{
						if (RomDownloader::Manager::GetInstance().EnqueueDownload(variant))
						{
							ShowToast(FSUI_ICONSTR(ICON_FA_CLOUD_ARROW_DOWN, "Download"),
								fmt::format(FSUI_FSTR("Download de '{}' iniciado e adicionado à fila."), variant.fileName), 4.0f);
						}
						else
						{
							ShowToast(FSUI_ICONSTR(ICON_FA_CIRCLE_INFO, "Download"),
								FSUI_STR("O jogo já se encontra na fila de download."), 4.0f);
						}
					}
				}, true,
				FSUI_ICONSTR(ICON_FA_DOWNLOAD, "Baixar"),
				FSUI_ICONSTR(ICON_FA_XMARK, "Cancelar (B)"));
		}
	};

	if (group->variants.size() > 1)
	{
		ImGuiFullscreen::ChoiceDialogOptions options;
		for (size_t i = 0; i < group->variants.size(); ++i)
		{
			const auto& v = group->variants[i];
			RomDownloader::Job vjob;
			const bool has_vjob = RomDownloader::Manager::GetInstance().GetJob(v.fileName, &vjob);
			const bool is_dl = has_vjob || RomDownloader::Manager::GetInstance().IsGameDownloading(v.fileName);
			std::string label;
			if (is_dl)
			{
				const char* state_str = (has_vjob && vjob.IsQueued()) ? "Na Fila" :
										((has_vjob && vjob.IsPaused()) ? "Pausado" : "Baixando...");
				label = fmt::format("{} {} [{}] ({})", ICON_FA_CLOUD_ARROW_DOWN, v.fileName, v.IsChd() ? "CHD" : "ISO", state_str);
			}
			else if (v.isDownloaded)
				label = fmt::format("{} {} [{}] (Baixado)", ICON_FA_PLAY, v.fileName, v.IsChd() ? "CHD" : "ISO");
			else if (RomDownloader::Manager::GetInstance().ResolveSources(v).empty())
				label = fmt::format("{} {} [{}] (Apenas Catálogo)", ICON_FA_BOOK, v.fileName, v.IsChd() ? "CHD" : "ISO");
			else
				label = fmt::format("{} {} [{}] (Baixar)", ICON_FA_CLOUD_ARROW_DOWN, v.fileName, v.IsChd() ? "CHD" : "ISO");
			options.emplace_back(std::move(label), false);
		}
		options.emplace_back(FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Cancelar (B)"), false);

		OpenChoiceDialog(group->title.c_str(), false, std::move(options),
			[group_index, open_active_download_options](s32 index, const std::string&, bool) {
				CloseChoiceDialog();

				const Catalog::Group* g = Catalog::Manager::GetInstance().GetGroup(group_index);
				if (!g || index < 0 || static_cast<size_t>(index) >= g->variants.size())
					return;

				const auto& selected_variant = g->variants[index];
				if (selected_variant.isDownloaded && !selected_variant.localPath.empty())
				{
					DoStartPath(selected_variant.localPath);
				}
				else if (RomDownloader::Manager::GetInstance().IsGameDownloading(selected_variant.fileName))
				{
					open_active_download_options(selected_variant, false);
				}
				else
				{
					if (RomDownloader::Manager::GetInstance().EnqueueDownload(selected_variant))
					{
						ShowToast(FSUI_ICONSTR(ICON_FA_CLOUD_ARROW_DOWN, "Download"),
							fmt::format(FSUI_FSTR("Download de '{}' iniciado e adicionado à fila."), selected_variant.fileName), 4.0f);
					}
					else
					{
						ShowToast(FSUI_ICONSTR(ICON_FA_CIRCLE_INFO, "Download"),
							FSUI_STR("O jogo já se encontra na fila de download."), 4.0f);
					}
				}
			});
	}
	else
	{
		handle_variant_action(group->GetPrimaryEntry());
	}
}

void FullscreenUI::HandleSavedEntryActivate(const Catalog::Entry* entry)
{
	if (!entry || entry->localPath.empty())
		return;

	DoStartPath(entry->localPath);
}

void FullscreenUI::HandleSavedEntryOptions(const Catalog::Entry* entry)
{
	if (!entry || entry->localPath.empty())
		return;

	const std::string entry_path = entry->localPath;
	const std::string entry_title = entry->title;
	const std::string entry_filename = entry->fileName;

	ImGuiFullscreen::ChoiceDialogOptions options = {
		{FSUI_ICONSTR(ICON_FA_PLAY, "Jogar"), false},
		{FSUI_ICONSTR(ICON_FA_FORWARD_FAST, "Jogar (Fast Boot)"), false},
		{FSUI_ICONSTR(ICON_FA_COMPACT_DISC, "Jogar (Full Boot)"), false},
		{FSUI_ICONSTR(ICON_FA_WRENCH, "Configurações do Jogo"), false},
		{FSUI_ICONSTR(ICON_FA_TRASH_CAN, "Excluir do Console"), false},
		{FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Fechar Menu (B)"), false},
	};

	OpenChoiceDialog(entry_title.c_str(), false, std::move(options),
		[entry_path, entry_title, entry_filename](s32 index, const std::string&, bool) {
			switch (index)
			{
				case 0:
					DoStartPath(entry_path);
					break;
				case 1:
					DoStartPath(entry_path, std::nullopt, true);
					break;
				case 2:
					DoStartPath(entry_path, std::nullopt, false);
					break;
				case 3:
					SwitchToGameSettings(entry_path);
					break;
				case 4:
				{
					OpenConfirmMessageDialog(
						FSUI_ICONSTR(ICON_FA_TRASH_CAN, "Confirmar Exclusão"),
						fmt::format(FSUI_FSTR("Tem certeza que deseja apagar a ROM de '{}' do armazenamento para liberar espaço?\n\n"
											  "Seus dados salvos (Memory Card e Save States) serão 100% preservados."),
							entry_title),
						[entry_path, entry_filename](bool result) {
							if (result)
							{
								Error error;
								if (FileSystem::DeleteFilePath(entry_path.c_str(), &error))
								{
									Catalog::Manager::GetInstance().MarkDeleted(entry_filename);
									Catalog::Manager::GetInstance().RescanLocalRoms();
									GameList::Refresh(false);
									ShowToast(FSUI_STR("Excluído"), FSUI_STR("Jogo excluído com sucesso do console. Saves preservados."), 4.0f);
								}
								else
								{
									ShowToast(FSUI_STR("Erro"), fmt::format(FSUI_FSTR("Falha ao excluir arquivo: {}"), error.GetDescription()), 4.0f);
								}
							}
						}, false, ICON_FA_TRASH_CAN " Excluir", ICON_FA_XMARK " Cancelar (B)");
					break;
				}
				default:
					break;
			}
		});
}

static bool s_cleared_search_this_frame = false;

void FullscreenUI::DrawCatalogGrid(const ImVec2& heading_size)
{
	ImGuiIO& io = ImGui::GetIO();
	if (!BeginFullscreenWindow(
			ImVec2(0.0f, heading_size.y),
			ImVec2(io.DisplaySize.x, io.DisplaySize.y - heading_size.y - LayoutScale(LAYOUT_FOOTER_HEIGHT)), "catalog_grid",
			UIBackgroundColor))
	{
		EndFullscreenWindow();
		return;
	}

	if (!AreAnyDialogsOpen() && WantsToCloseMenu())
		SwitchToLanding();

	ResetFocusHere();

	auto& cat_mgr = Catalog::Manager::GetInstance();
	if (!cat_mgr.IsLoaded())
	{
		ImGui::SetCursorPosY(ImGui::GetWindowHeight() * 0.4f);
		ImGui::PushFont(g_large_font.first, g_large_font.second);
		const char* loading_txt = FSUI_CSTR("Carregando catálogo de jogos...");
		const float tw = ImGui::CalcTextSize(loading_txt).x;
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - tw) * 0.5f);
		ImGui::TextUnformatted(loading_txt);
		ImGui::PopFont();
		EndFullscreenWindow();
		return;
	}

	std::vector<size_t> group_indices;
	if (!s_catalog_search_query.empty())
	{
		group_indices = cat_mgr.SearchGroups(s_catalog_search_query);
	}
	else
	{
		const size_t total = cat_mgr.GetGroupCount();
		group_indices.resize(total);
		for (size_t i = 0; i < total; ++i)
			group_indices[i] = i;
	}

	if (group_indices.empty())
	{
		ImGui::SetCursorPosY(ImGui::GetWindowHeight() * 0.35f);
		ImGui::PushFont(g_large_font.first, g_large_font.second);
		const std::string no_results = fmt::format(FSUI_FSTR("Nenhum jogo encontrado para '{}'."), s_catalog_search_query);
		const float tw = ImGui::CalcTextSize(no_results.c_str()).x;
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - tw) * 0.5f);
		ImGui::TextUnformatted(no_results.c_str());
		ImGui::PopFont();

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(10.0f));
		ImGui::PushFont(g_medium_font.first, g_medium_font.second);
		const char* hint_txt = FSUI_CSTR("Pressione [X] para limpar a busca ou [Y] para buscar outro jogo.");
		const float hw = ImGui::CalcTextSize(hint_txt).x;
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - hw) * 0.5f);
		ImGui::TextUnformatted(hint_txt);
		ImGui::PopFont();

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(15.0f));
		const float btn_w = LayoutScale(240.0f);
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - btn_w) * 0.5f);
		if (ImGui::Button(FSUI_ICONSTR(ICON_FA_XMARK, "Limpar Busca (X)"), ImVec2(btn_w, LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))))
		{
			s_catalog_search_query.clear();
		}

		EndFullscreenWindow();
		return;
	}

	const ImGuiStyle& style = ImGui::GetStyle();
	const float title_spacing = LayoutScale(10.0f);
	const float item_spacing = LayoutScale(20.0f);
	const float item_width_with_spacing = std::floor(LayoutScale(LAYOUT_SCREEN_WIDTH / 5.0f));
	const float item_width = item_width_with_spacing - item_spacing;
	const float image_width = item_width - (style.FramePadding.x * 2.0f);
	const float image_height = image_width * 1.33f;
	const ImVec2 image_size(image_width, image_height);
	const float item_height = (style.FramePadding.y * 2.0f) + image_height + title_spacing + g_medium_font.second;
	const ImVec2 item_size(item_width, item_height);
	const u32 grid_count_x = std::floor(ImGui::GetWindowWidth() / item_width_with_spacing);
	const float start_x =
		(static_cast<float>(ImGui::GetWindowWidth()) - (item_width_with_spacing * static_cast<float>(grid_count_x))) * 0.5f;

	SmallString draw_title;
	u32 grid_x = 0;

	for (size_t grp_idx : group_indices)
	{
		const Catalog::Group* group = cat_mgr.GetGroup(grp_idx);
		if (!group)
			continue;

		ImGuiWindow* window = ImGui::GetCurrentWindow();
		if (window->SkipItems)
			continue;

		if (grid_x == grid_count_x)
		{
			grid_x = 0;
			ImGui::SetCursorPosX(start_x);
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + item_spacing);
		}
		else
		{
			ImGui::SameLine(start_x + static_cast<float>(grid_x) * (item_width + item_spacing));
		}

		const ImGuiID id = window->GetID(group->groupKey.c_str(), group->groupKey.c_str() + group->groupKey.length());
		const ImVec2 pos(window->DC.CursorPos);
		ImRect bb(pos, pos + item_size);
		ImGui::ItemSize(item_size);
		if (ImGui::ItemAdd(bb, id))
		{
			bool held;
			bool hovered;
			bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held, 0);
			if (hovered)
			{
				const ImU32 col = ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered, 0.7f);
				const float t = std::min<float>(std::abs(std::sin(ImGui::GetTime() * 0.75) * 1.1), 1.0f);
				ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetColorU32(ImGuiCol_Border, t));
				ImGuiFullscreen::DrawMenuButtonFrame(bb.Min, bb.Max, col, true, LayoutScale(ImGuiFullscreen::LAYOUT_FRAME_ROUNDING));
				ImGui::PopStyleColor();
			}

			bb.Min += style.FramePadding;
			bb.Max -= style.FramePadding;

			DrawCatalogCover(*group, ImGui::GetWindowDrawList(), bb.Min, bb.Min + image_size);
			DrawCatalogCardBadges(*group, ImGui::GetWindowDrawList(), bb.Min, bb.Min + image_size);

			const ImRect title_bb(ImVec2(bb.Min.x, bb.Min.y + image_height + title_spacing), bb.Max);
			const std::string_view full_title(group->title);
			const std::string_view title = TrimString(g_medium_font, full_title, title_bb.GetWidth());
			draw_title.clear();
			fmt::format_to(std::back_inserter(draw_title), "{}{}", title, (title.length() == full_title.length()) ? "" : g_ellipsis);
			ImGui::PushFont(g_medium_font.first, g_medium_font.second);
			ImGuiFullscreen::RenderTextClippedWithShadow(
				title_bb.Min, title_bb.Max, draw_title.c_str(), draw_title.c_str() + draw_title.length(), nullptr, ImVec2(0.5f, 0.0f), &title_bb);
			ImGui::PopFont();

			if (pressed)
			{
				HandleCatalogEntryActivate(grp_idx);
			}
		}

		grid_x++;
	}

	EndFullscreenWindow();
}

void FullscreenUI::DrawSavedGrid(const ImVec2& heading_size)
{
	ImGuiIO& io = ImGui::GetIO();
	if (!BeginFullscreenWindow(
			ImVec2(0.0f, heading_size.y),
			ImVec2(io.DisplaySize.x, io.DisplaySize.y - heading_size.y - LayoutScale(LAYOUT_FOOTER_HEIGHT)), "saved_grid",
			UIBackgroundColor))
	{
		EndFullscreenWindow();
		return;
	}

	if (!AreAnyDialogsOpen() && WantsToCloseMenu())
		SwitchToLanding();

	ResetFocusHere();

	const std::vector<Catalog::Entry> all_saved = Catalog::Manager::GetInstance().GetDownloadedEntries();
	std::vector<const Catalog::Entry*> filtered_saved;
	filtered_saved.reserve(all_saved.size());

	for (const auto& entry : all_saved)
	{
		if (s_saved_search_query.empty())
		{
			filtered_saved.push_back(&entry);
		}
		else
		{
			const std::string norm_title = Catalog::Parser::NormalizeSearchText(entry.title);
			const std::string norm_q = Catalog::Parser::NormalizeSearchText(s_saved_search_query);
			if (norm_title.find(norm_q) != std::string::npos)
				filtered_saved.push_back(&entry);
		}
	}

	if (filtered_saved.empty())
	{
		ImGui::SetCursorPosY(ImGui::GetWindowHeight() * 0.30f);
		ImGui::PushFont(g_large_font.first, g_large_font.second);
		const char* msg1 = s_saved_search_query.empty() ?
			FSUI_CSTR("Nenhum jogo salvo localmente.") :
			FSUI_CSTR("Nenhum jogo salvo encontrado para esta busca.");
		const float w1 = ImGui::CalcTextSize(msg1).x;
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - w1) * 0.5f);
		ImGui::TextUnformatted(msg1);
		ImGui::PopFont();

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(10.0f));
		ImGui::PushFont(g_medium_font.first, g_medium_font.second);
		const char* msg2 = s_saved_search_query.empty() ?
			FSUI_CSTR("Acesse a aba [ Catálogo ] (pressione [LB / RB]) para explorar e baixar jogos de PS2 prontos para jogar.") :
			FSUI_CSTR("Pressione [X] para limpar a busca atual ou [Y] para buscar outro jogo.");
		const float w2 = ImGui::CalcTextSize(msg2).x;
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - w2) * 0.5f);
		ImGui::TextUnformatted(msg2);
		ImGui::PopFont();

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(25.0f));
		const float btn_w = LayoutScale(250.0f);
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - btn_w) * 0.5f);
		if (s_saved_search_query.empty())
		{
			if (ImGui::Button(FSUI_ICONSTR(ICON_FA_BOOK, "Explorar Catálogo"), ImVec2(btn_w, LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))))
			{
				s_current_main_nav_tab = MainNavTab::Catalog;
				QueueResetFocus(FocusResetType::WindowChanged);
			}
		}
		else
		{
			if (ImGui::Button(FSUI_ICONSTR(ICON_FA_XMARK, "Limpar Busca"), ImVec2(btn_w, LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))))
			{
				s_saved_search_query.clear();
			}
		}

		EndFullscreenWindow();
		return;
	}

	const ImGuiStyle& style = ImGui::GetStyle();
	const float title_spacing = LayoutScale(10.0f);
	const float item_spacing = LayoutScale(20.0f);
	const float item_width_with_spacing = std::floor(LayoutScale(LAYOUT_SCREEN_WIDTH / 5.0f));
	const float item_width = item_width_with_spacing - item_spacing;
	const float image_width = item_width - (style.FramePadding.x * 2.0f);
	const float image_height = image_width * 1.33f;
	const ImVec2 image_size(image_width, image_height);
	const float item_height = (style.FramePadding.y * 2.0f) + image_height + title_spacing + g_medium_font.second;
	const ImVec2 item_size(item_width, item_height);
	const u32 grid_count_x = std::floor(ImGui::GetWindowWidth() / item_width_with_spacing);
	const float start_x =
		(static_cast<float>(ImGui::GetWindowWidth()) - (item_width_with_spacing * static_cast<float>(grid_count_x))) * 0.5f;

	SmallString draw_title;
	u32 grid_x = 0;

	for (const Catalog::Entry* entry : filtered_saved)
	{
		ImGuiWindow* window = ImGui::GetCurrentWindow();
		if (window->SkipItems)
			continue;

		if (grid_x == grid_count_x)
		{
			grid_x = 0;
			ImGui::SetCursorPosX(start_x);
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + item_spacing);
		}
		else
		{
			ImGui::SameLine(start_x + static_cast<float>(grid_x) * (item_width + item_spacing));
		}

		const ImGuiID id = window->GetID(entry->localPath.c_str(), entry->localPath.c_str() + entry->localPath.length());
		const ImVec2 pos(window->DC.CursorPos);
		ImRect bb(pos, pos + item_size);
		ImGui::ItemSize(item_size);
		if (ImGui::ItemAdd(bb, id))
		{
			bool held;
			bool hovered;
			bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held, 0);
			if (hovered)
			{
				const ImU32 col = ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered, 0.7f);
				const float t = std::min<float>(std::abs(std::sin(ImGui::GetTime() * 0.75) * 1.1), 1.0f);
				ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetColorU32(ImGuiCol_Border, t));
				ImGuiFullscreen::DrawMenuButtonFrame(bb.Min, bb.Max, col, true, LayoutScale(ImGuiFullscreen::LAYOUT_FRAME_ROUNDING));
				ImGui::PopStyleColor();
			}

			bb.Min += style.FramePadding;
			bb.Max -= style.FramePadding;

			DrawSavedEntryCover(*entry, ImGui::GetWindowDrawList(), bb.Min, bb.Min + image_size);
			DrawSavedEntryBadges(*entry, ImGui::GetWindowDrawList(), bb.Min, bb.Min + image_size);

			const ImRect title_bb(ImVec2(bb.Min.x, bb.Min.y + image_height + title_spacing), bb.Max);
			const std::string_view full_title(entry->title);
			const std::string_view title = TrimString(g_medium_font, full_title, title_bb.GetWidth());
			draw_title.clear();
			fmt::format_to(std::back_inserter(draw_title), "{}{}", title, (title.length() == full_title.length()) ? "" : g_ellipsis);
			ImGui::PushFont(g_medium_font.first, g_medium_font.second);
			ImGuiFullscreen::RenderTextClippedWithShadow(
				title_bb.Min, title_bb.Max, draw_title.c_str(), draw_title.c_str() + draw_title.length(), nullptr, ImVec2(0.5f, 0.0f), &title_bb);
			ImGui::PopFont();

			if (pressed)
			{
				HandleSavedEntryActivate(entry);
			}
			else if (hovered && (ImGui::IsItemClicked(ImGuiMouseButton_Right) ||
									(!s_cleared_search_this_frame && ImGui::Shortcut(ImGuiKey_NavGamepadMenu)) ||
									ImGui::Shortcut(ImGuiKey_F3) || ImGui::Shortcut(ImGuiKey_GamepadStart)))
			{
				HandleSavedEntryOptions(entry);
			}
		}

		grid_x++;
	}

	EndFullscreenWindow();
}

static std::string FormatDownloadSpeed(u32 bytes_per_sec)
{
	if (bytes_per_sec >= 1024u * 1024u)
		return fmt::format("{:.1f} MB/s", static_cast<double>(bytes_per_sec) / (1024.0 * 1024.0));
	if (bytes_per_sec >= 1024u)
		return fmt::format("{:.0f} KB/s", static_cast<double>(bytes_per_sec) / 1024.0);
	return fmt::format("{} B/s", bytes_per_sec);
}

static std::string FormatDownloadSize(u64 bytes)
{
	if (bytes >= 1024ULL * 1024ULL * 1024ULL)
		return fmt::format("{:.1f} GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
	return fmt::format("{:.0f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
}

void FullscreenUI::DrawQueueView(const ImVec2& heading_size)
{
	ImGuiIO& io = ImGui::GetIO();
	if (!BeginFullscreenWindow(
			ImVec2(0.0f, heading_size.y),
			ImVec2(io.DisplaySize.x, io.DisplaySize.y - heading_size.y - LayoutScale(LAYOUT_FOOTER_HEIGHT)), "queue_view",
			UIBackgroundColor, 0.0f, ImVec2(24.0f, 16.0f)))
	{
		EndFullscreenWindow();
		return;
	}

	if (!AreAnyDialogsOpen() && WantsToCloseMenu())
		SwitchToLanding();

	ResetFocusHere();

	auto& dl_mgr = RomDownloader::Manager::GetInstance();
	const std::vector<RomDownloader::Job> jobs = dl_mgr.GetAllJobs();

	size_t active_or_queued = 0;
	size_t finished_count = 0;
	for (const auto& j : jobs)
	{
		if (j.IsCompleted() || j.IsFailed() || j.IsCancelled())
			++finished_count;
		else
			++active_or_queued;
	}

	ImGui::PushFont(g_large_font.first, g_large_font.second);
	ImGui::AlignTextToFramePadding();
	if (jobs.empty())
	{
		ImGui::TextColored(UIBackgroundTextColor, "%s", FSUI_CSTR("Nenhuma tarefa na fila."));
	}
	else
	{
		const std::string summary = fmt::format(
			FSUI_FSTR("{} {} na fila ({} {})"),
			jobs.size(), jobs.size() == 1 ? "tarefa" : "tarefas",
			active_or_queued, active_or_queued == 1 ? "ativa/aguardando" : "ativas/aguardando");
		ImGui::TextColored(UIBackgroundTextColor, "%s", summary.c_str());
	}

	if (finished_count > 0)
	{
		ImGui::SameLine(0.0f, LayoutScale(20.0f));
		if (ImGui::Button(FSUI_ICONSTR(ICON_FA_BROOM, "Limpar Concluídos"), ImVec2(LayoutScale(220.0f), LayoutScale(32.0f))))
		{
			dl_mgr.ClearFinishedJobs();
		}
	}
	ImGui::PopFont();

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	if (jobs.empty())
	{
		ImGui::SetCursorPosY(ImGui::GetWindowHeight() * 0.28f);
		ImGui::PushFont(g_large_font.first, g_large_font.second);
		const char* empty_title = FSUI_CSTR("Nenhuma tarefa ativa na fila de downloads.");
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(empty_title).x) * 0.5f);
		ImGui::TextUnformatted(empty_title);
		ImGui::PopFont();

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(10.0f));
		ImGui::PushFont(g_medium_font.first, g_medium_font.second);
		const char* empty_hint = FSUI_CSTR("Vá para a aba [ Catálogo ] (pressione [LB / RB]), escolha um jogo e clique em 'Baixar' para adicionar à fila.");
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(empty_hint).x) * 0.5f);
		ImGui::TextUnformatted(empty_hint);
		ImGui::PopFont();

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(22.0f));
		const float btn_w = LayoutScale(240.0f);
		ImGui::SetCursorPosX((ImGui::GetWindowWidth() - btn_w) * 0.5f);
		if (ImGui::Button(FSUI_ICONSTR(ICON_FA_BOOK, "Ir para o Catálogo"), ImVec2(btn_w, LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))))
		{
			s_current_main_nav_tab = MainNavTab::Catalog;
			QueueResetFocus(FocusResetType::WindowChanged);
		}

		EndFullscreenWindow();
		return;
	}

	if (!ImGui::BeginChild("##queue_scroll", ImVec2(-1.0f, -1.0f), false))
	{
		ImGui::EndChild();
		EndFullscreenWindow();
		return;
	}

	const ImGuiStyle& style = ImGui::GetStyle();
	const float large_line_h = GetLineHeight(g_large_font);
	const float med_line_h = GetLineHeight(g_medium_font);
	const float btn_h = LayoutScale(30.0f);
	const float thumb_w = LayoutScale(60.0f);
	const float thumb_h = LayoutScale(80.0f);

	for (size_t i = 0; i < jobs.size(); ++i)
	{
		const RomDownloader::Job& j = jobs[i];
		ImGui::PushID(static_cast<int>(i));

		const bool is_finished = j.IsCompleted() || j.IsFailed() || j.IsCancelled();
		const bool is_error = j.IsFailed();
		const bool is_paused = j.IsPaused();
		const bool is_queued = j.IsQueued();
		const bool is_active = !is_finished && !is_queued;

		ImVec4 status_col(0.45f, 0.78f, 1.0f, 1.0f);
		const char* status_lbl = "Processando";
		if (j.IsCompleted())
		{
			status_col = ImVec4(0.25f, 0.90f, 0.45f, 1.0f);
			status_lbl = "Pronto";
		}
		else if (is_error)
		{
			status_col = ImVec4(1.0f, 0.42f, 0.42f, 1.0f);
			status_lbl = "Erro";
		}
		else if (j.IsCancelled())
		{
			status_col = ImVec4(0.75f, 0.75f, 0.75f, 1.0f);
			status_lbl = "Cancelado";
		}
		else if (is_paused)
		{
			status_col = ImVec4(1.0f, 0.78f, 0.30f, 1.0f);
			status_lbl = "Pausado";
		}
		else if (is_queued)
		{
			status_col = ImVec4(0.95f, 0.80f, 0.35f, 1.0f);
			status_lbl = "Na fila";
		}
		else if (j.IsDownloading())
		{
			status_col = ImVec4(0.35f, 0.82f, 1.0f, 1.0f);
			status_lbl = "Baixando";
		}

		const float right_h = large_line_h + (is_error ? med_line_h * 2.0f : med_line_h) + btn_h + style.ItemSpacing.y * 2.0f;
		const float row_h = std::max(thumb_h, right_h) + style.WindowPadding.y * 2.0f + style.ChildBorderSize * 2.0f + LayoutScale(8.0f);

		ImGui::PushStyleColor(ImGuiCol_ChildBg, MulAlpha(UIPrimaryColor, 0.90f));
		ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, LayoutScale(6.0f));
		if (ImGui::BeginChild("##queue_row", ImVec2(-1.0f, row_h), true,
				ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
		{
			// Cover thumbnail on the left
			const ImVec2 thumb_pos = ImGui::GetCursorScreenPos();
			ImGui::Dummy(ImVec2(thumb_w, thumb_h));
			const Catalog::Group* grp = !j.groupKey.empty() ? Catalog::Manager::GetInstance().FindGroupByGroupKey(j.groupKey) : nullptr;
			if (grp)
			{
				DrawCatalogCover(*grp, ImGui::GetWindowDrawList(), thumb_pos, thumb_pos + ImVec2(thumb_w, thumb_h));
			}
			else
			{
				Catalog::Group fallback_grp;
				fallback_grp.groupKey = j.groupKey;
				fallback_grp.title = j.title;
				fallback_grp.coverUrl = j.sourceEntry.coverUrl;
				if (!j.sourceEntry.fileName.empty())
					fallback_grp.variants.push_back(j.sourceEntry);
				DrawCatalogCover(fallback_grp, ImGui::GetWindowDrawList(), thumb_pos, thumb_pos + ImVec2(thumb_w, thumb_h));
			}
			ImGui::SameLine(0.0f, LayoutScale(14.0f));

			ImGui::BeginGroup();

			// Title + status badge + live download metrics
			ImGui::PushFont(g_large_font.first, g_large_font.second);
			ImGui::TextColored(UIPrimaryTextColor, "%s", j.title.c_str());
			ImGui::PopFont();

			ImGui::PushFont(g_medium_font.first, g_medium_font.second);
			ImGui::SameLine(0.0f, LayoutScale(12.0f));
			ImGui::AlignTextToFramePadding();
			ImGui::TextColored(status_col, "[%s]", status_lbl);

			if (is_active)
			{
				const float pct = std::clamp(j.progress, 0.0f, 1.0f) * 100.0f;
				if (j.totalBytes > 0)
				{
					ImGui::SameLine(0.0f, LayoutScale(12.0f));
					if (j.speedBytesPerSec > 0)
					{
						ImGui::Text("%.1f%% (%s / %s)  %s", pct,
							FormatDownloadSize(j.downloadedBytes).c_str(),
							FormatDownloadSize(j.totalBytes).c_str(),
							FormatDownloadSpeed(j.speedBytesPerSec).c_str());
					}
					else
					{
						ImGui::Text("%.1f%% (%s / %s)", pct,
							FormatDownloadSize(j.downloadedBytes).c_str(),
							FormatDownloadSize(j.totalBytes).c_str());
					}
				}
				else if (j.speedBytesPerSec > 0)
				{
					ImGui::SameLine(0.0f, LayoutScale(12.0f));
					ImGui::Text("%s", FormatDownloadSpeed(j.speedBytesPerSec).c_str());
				}
			}

			// Status / error description
			if (is_error && !j.errorMessage.empty())
			{
				ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.55f, 1.0f), "%s", j.errorMessage.c_str());
			}
			else if (!j.statusMessage.empty())
			{
				ImGui::TextColored(MulAlpha(UIPrimaryTextColor, 0.78f), "%s", j.statusMessage.c_str());
			}

			// Controls row
			if (is_active)
			{
				const float action_btn_w = LayoutScale(125.0f);
				const float buttons_w = action_btn_w * 2.0f + style.ItemSpacing.x * 2.0f + LayoutScale(8.0f);
				const float bar_w = std::max(LayoutScale(120.0f), ImGui::GetContentRegionAvail().x - buttons_w);

				ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
					is_paused ? ImVec4(0.90f, 0.64f, 0.12f, 1.0f) : UISecondaryStrongColor);
				ImGui::ProgressBar(std::clamp(j.progress, 0.0f, 1.0f), ImVec2(bar_w, btn_h), "");
				ImGui::PopStyleColor();

				ImGui::SameLine();
				if (is_paused)
				{
					if (ImGui::Button(FSUI_ICONSTR(ICON_FA_PLAY, "Retomar"), ImVec2(action_btn_w, btn_h)))
						dl_mgr.ResumeCurrentDownload();
				}
				else
				{
					if (ImGui::Button(FSUI_ICONSTR(ICON_FA_PAUSE, "Pausar"), ImVec2(action_btn_w, btn_h)))
						dl_mgr.PauseCurrentDownload();
				}

				ImGui::SameLine();
				if (ImGui::Button(FSUI_ICONSTR(ICON_FA_XMARK, "Cancelar"), ImVec2(action_btn_w, btn_h)))
					dl_mgr.CancelDownload(j.fileName);
			}
			else if (is_error)
			{
				if (ImGui::Button(FSUI_ICONSTR(ICON_FA_ARROW_ROTATE_RIGHT, "Tentar Novamente"), ImVec2(LayoutScale(175.0f), btn_h)))
					dl_mgr.RetryDownload(j.fileName);
				ImGui::SameLine();
				if (ImGui::Button(FSUI_ICONSTR(ICON_FA_TRASH_CAN, "Remover"), ImVec2(LayoutScale(130.0f), btn_h)))
					dl_mgr.RemoveJob(j.fileName);
			}
			else
			{
				if (ImGui::Button(is_queued ? FSUI_ICONSTR(ICON_FA_XMARK, "Remover da Fila") : FSUI_ICONSTR(ICON_FA_TRASH_CAN, "Remover"),
						ImVec2(LayoutScale(165.0f), btn_h)))
				{
					dl_mgr.RemoveJob(j.fileName);
				}
			}

			ImGui::PopFont();
			ImGui::EndGroup();
		}
		ImGui::EndChild();
		ImGui::PopStyleVar();
		ImGui::PopStyleColor();
		ImGui::Spacing();
		ImGui::PopID();
	}

	ImGui::EndChild();
	EndFullscreenWindow();
}

void FullscreenUI::DrawGameListWindow()
{
	s_cleared_search_this_frame = false;

	auto game_list_lock = GameList::GetLock();
	PopulateGameListEntryList();

	ImGuiIO& io = ImGui::GetIO();
	const ImVec2 heading_size =
		ImVec2(io.DisplaySize.x, LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY) +
									 (LayoutScale(LAYOUT_MENU_BUTTON_Y_PADDING) * 2.0f) + LayoutScale(2.0f));
	const float legend_height = LayoutScale(32.0f);

	const float bg_alpha = VMManager::HasValidVM() ? 0.90f : 1.0f;
	const bool is_gamepad = IsGamepadInputSource();
	const bool circleOK = io.ConfigNavSwapGamepadButtons;
	const auto glyphs = GetGamepadGlyphs();

	auto open_search_dialog = []() {
		if (s_current_main_nav_tab == MainNavTab::Queue)
			return;

		const std::string& active_search = (s_current_main_nav_tab == MainNavTab::Catalog) ? s_catalog_search_query : s_saved_search_query;
		OpenInputStringDialog(
			FSUI_ICONSTR(ICON_FA_MAGNIFYING_GLASS, "Buscar Jogos"),
			FSUI_STR("Digite o nome ou parte do título do jogo para filtrar:"),
			std::string(),
			FSUI_STR("Buscar"),
			[](std::string query) {
				if (s_current_main_nav_tab == MainNavTab::Catalog)
					s_catalog_search_query = std::move(query);
				else if (s_current_main_nav_tab == MainNavTab::Saved)
					s_saved_search_query = std::move(query);
			},
			active_search);
	};

	auto& dl_mgr = RomDownloader::Manager::GetInstance();
	const size_t queue_active_count = dl_mgr.GetActiveAndQueuedCount();
	RomDownloader::Job active_job;
	const bool has_active_job = dl_mgr.GetCurrentJob(&active_job);

	if (BeginFullscreenWindow(ImVec2(0.0f, 0.0f), heading_size, "gamelist_view", MulAlpha(UIPrimaryColor, bg_alpha)))
	{
		const size_t downloaded_count = Catalog::Manager::GetInstance().GetDownloadedCount();
		const std::string saved_label = fmt::format(FSUI_FSTR("Salvos ({})"), downloaded_count);
		const std::string queue_label = (queue_active_count > 0) ?
			fmt::format(FSUI_FSTR("Fila ({})"), queue_active_count) :
			FSUI_STR("Fila");

		BeginNavBar();

		const std::string back_btn = is_gamepad ? fmt::format("{} {}", ICON_PF_BACKWARD, glyphs.cancel(circleOK)) : ICON_PF_BACKWARD;
		if (NavButton(back_btn.c_str(), true, true))
			SwitchToLanding();

		if (NavButton(FSUI_CSTR("Catálogo"), s_current_main_nav_tab == MainNavTab::Catalog, true))
		{
			s_current_main_nav_tab = MainNavTab::Catalog;
			QueueResetFocus(FocusResetType::WindowChanged);
		}

		if (NavButton(saved_label.c_str(), s_current_main_nav_tab == MainNavTab::Saved, true))
		{
			s_current_main_nav_tab = MainNavTab::Saved;
			QueueResetFocus(FocusResetType::WindowChanged);
		}

		if (NavButton(queue_label.c_str(), s_current_main_nav_tab == MainNavTab::Queue, true))
		{
			s_current_main_nav_tab = MainNavTab::Queue;
			QueueResetFocus(FocusResetType::WindowChanged);
		}

		const std::string active_search = (s_current_main_nav_tab == MainNavTab::Catalog) ?
			s_catalog_search_query :
			((s_current_main_nav_tab == MainNavTab::Saved) ? s_saved_search_query : std::string());
		if (!active_search.empty())
		{
			std::string filter_tag = is_gamepad ?
				fmt::format(FSUI_FSTR("{} \"{}\" {}"), ICON_FA_MAGNIFYING_GLASS, active_search, glyphs.west) :
				fmt::format(FSUI_FSTR("{} \"{}\" {}"), ICON_FA_MAGNIFYING_GLASS, active_search, ICON_FA_XMARK);
			if (NavButton(filter_tag.c_str(), true, true))
			{
				if (s_current_main_nav_tab == MainNavTab::Catalog)
					s_catalog_search_query.clear();
				else if (s_current_main_nav_tab == MainNavTab::Saved)
					s_saved_search_query.clear();
			}
		}

		const std::string search_btn_lbl = is_gamepad ?
			fmt::format("{} {} Buscar", ICON_FA_MAGNIFYING_GLASS, glyphs.north) :
			fmt::format("{} Buscar", ICON_FA_MAGNIFYING_GLASS);
		const std::string refresh_btn_lbl = is_gamepad ?
			fmt::format("{} {} Atualizar", ICON_FA_ARROW_ROTATE_RIGHT, glyphs.lt) :
			fmt::format("{} Atualizar", ICON_FA_ARROW_ROTATE_RIGHT);
		const char* config_btn_lbl = ICON_FA_GEAR " Config.";

		const ImGuiStyle& nav_style = ImGui::GetStyle();
		auto calc_nav_w = [&nav_style](const char* text) -> float {
			const ImVec2 tsz = g_large_font.first->CalcTextSizeA(g_large_font.second, std::numeric_limits<float>::max(), 0.0f, text);
			return tsz.x + nav_style.FramePadding.x * 2.0f + nav_style.FrameBorderSize + nav_style.ItemSpacing.x;
		};
		const bool show_search_btn = (s_current_main_nav_tab != MainNavTab::Queue);
		const float right_total_w = (show_search_btn ? calc_nav_w(search_btn_lbl.c_str()) : 0.0f) +
									calc_nav_w(refresh_btn_lbl.c_str()) + calc_nav_w(config_btn_lbl);
		ImGuiWindow* nav_window = ImGui::GetCurrentWindow();
		const float right_x = std::max(
			ImGui::GetCursorPosX() + LayoutScale(8.0f),
			nav_window->InnerClipRect.Max.x - right_total_w - nav_style.FramePadding.x);
		ImGui::SetCursorPosX(right_x);

		if (show_search_btn && NavButton(search_btn_lbl.c_str(), !active_search.empty(), true, -1.0f, LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))
		{
			open_search_dialog();
		}

		if (NavButton(refresh_btn_lbl.c_str(), false, true, -1.0f, LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))
		{
			ShowToast(std::string(), FSUI_STR("Atualizando biblioteca e pastas de ROMs..."), 3.0f);
			Catalog::Manager::GetInstance().RescanLocalRoms();
			Host::RefreshGameListAsync(false);
		}

		if (NavButton(config_btn_lbl, false, true, -1.0f, LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY))
		{
			s_current_main_window = MainWindowType::GameListSettings;
			QueueResetFocus(FocusResetType::WindowChanged);
		}

		EndNavBar();
	}

	EndFullscreenWindow();

	// Control hint legend bar directly below the header (similar to Xenia-UWP) so lay users always see what each button does.
	if (BeginFullscreenWindow(ImVec2(0.0f, heading_size.y), ImVec2(io.DisplaySize.x, legend_height),
			"gamelist_legend", MulAlpha(UIPrimaryDarkColor, bg_alpha), 0.0f, ImVec2(0.0f, 0.0f),
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs))
	{
		const std::string active_search = (s_current_main_nav_tab == MainNavTab::Catalog) ?
			s_catalog_search_query :
			((s_current_main_nav_tab == MainNavTab::Saved) ? s_saved_search_query : std::string());
		std::string legend_text;
		if (is_gamepad)
		{
			if (s_current_main_nav_tab == MainNavTab::Catalog)
			{
				if (!active_search.empty())
				{
					legend_text = fmt::format(
						"{} Navegar   |   {} Baixar / Jogar   |   {} Limpar Busca   |   {} Buscar   |   {} Trocar Aba   |   {} Menu",
						glyphs.dpad, glyphs.confirm(circleOK), glyphs.west, glyphs.north, glyphs.lb_rb, glyphs.cancel(circleOK));
				}
				else
				{
					legend_text = fmt::format(
						"{} Navegar   |   {} Baixar / Jogar   |   {} Buscar   |   {} Trocar Aba   |   {} Atualizar   |   {} Opções   |   {} Menu",
						glyphs.dpad, glyphs.confirm(circleOK), glyphs.north, glyphs.lb_rb, glyphs.lt, glyphs.start, glyphs.cancel(circleOK));
				}
			}
			else if (s_current_main_nav_tab == MainNavTab::Saved)
			{
				if (!active_search.empty())
				{
					legend_text = fmt::format(
						"{} Navegar   |   {} Jogar Agora   |   {} Opções / Excluir   |   {} Limpar Busca   |   {} Buscar   |   {} Trocar Aba",
						glyphs.dpad, glyphs.confirm(circleOK), glyphs.start, glyphs.west, glyphs.north, glyphs.lb_rb);
				}
				else
				{
					legend_text = fmt::format(
						"{} Navegar   |   {} Jogar Agora   |   {} / {} Opções ou Excluir   |   {} Buscar   |   {} Trocar Aba   |   {} Menu",
						glyphs.dpad, glyphs.confirm(circleOK), glyphs.west, glyphs.start, glyphs.north, glyphs.lb_rb, glyphs.cancel(circleOK));
				}
			}
			else
			{
				legend_text = fmt::format(
					"{} Navegar   |   {} Selecionar   |   {} Trocar Aba   |   {} Atualizar   |   {} Menu",
					glyphs.dpad, glyphs.confirm(circleOK), glyphs.lb_rb, glyphs.lt, glyphs.cancel(circleOK));
			}
		}
		else
		{
			if (s_current_main_nav_tab == MainNavTab::Queue)
				legend_text = "[Setas] Navegar   |   [Enter] Selecionar   |   [Q / E] Trocar Aba   |   [F5] Atualizar   |   [Esc] Menu";
			else
				legend_text = "[Setas] Navegar   |   [Enter] Selecionar / Jogar   |   [Y] Buscar   |   [Backspace] Limpar Busca   |   [Q / E] Trocar Aba   |   [F5] Atualizar   |   [Esc] Menu";
		}

		ImGui::PushFont(g_medium_font.first, g_medium_font.second);
		ImGui::PushStyleColor(ImGuiCol_Text, UIPrimaryTextColor);
		const ImVec2 tsz = ImGui::CalcTextSize(legend_text.c_str());
		const float pos_x = std::max(LayoutScale(12.0f), (io.DisplaySize.x - tsz.x) * 0.5f);
		const float pos_y = std::max(0.0f, (legend_height - tsz.y) * 0.5f);
		ImGui::SetCursorPos(ImVec2(pos_x, pos_y));
		ImGui::TextUnformatted(legend_text.c_str());
		ImGui::PopStyleColor();
		ImGui::PopFont();
	}
	EndFullscreenWindow();

	// Active download progress banner (visible outside the Fila tab, matching Xenia-UWP)
	float dl_banner_height = 0.0f;
	if (s_current_main_nav_tab != MainNavTab::Queue && has_active_job)
	{
		const float pad_y = LayoutScale(8.0f);
		const float line_h = GetLineHeight(g_medium_font);
		const float ctrl_h = LayoutScale(28.0f);
		const float spacing_y = LayoutScale(6.0f);
		dl_banner_height = (pad_y * 2.0f) + line_h + spacing_y + ctrl_h;

		if (BeginFullscreenWindow(ImVec2(0.0f, heading_size.y + legend_height), ImVec2(io.DisplaySize.x, dl_banner_height),
				"gamelist_dl_banner", MulAlpha(UISecondaryWeakColor, bg_alpha), 0.0f, ImVec2(14.0f, 8.0f),
				ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNavFocus))
		{
			ImGui::PushFont(g_medium_font.first, g_medium_font.second);

			const float pct = std::clamp(active_job.progress, 0.0f, 1.0f) * 100.0f;
			const std::string speed = FormatDownloadSpeed(active_job.speedBytesPerSec);
			const size_t remaining = queue_active_count > 1 ? queue_active_count - 1 : 0;
			const char* prefix = active_job.IsPaused() ? "Pausado" : "Baixando";
			if (remaining > 0)
			{
				ImGui::Text("%s: %s — %.1f%% (%s) [%s]  (+%zu na fila)",
					prefix, active_job.title.c_str(), pct, speed.c_str(),
					active_job.statusMessage.c_str(), remaining);
			}
			else
			{
				ImGui::Text("%s: %s — %.1f%% (%s) [%s]",
					prefix, active_job.title.c_str(), pct, speed.c_str(),
					active_job.statusMessage.c_str());
			}

			const ImGuiStyle& bstyle = ImGui::GetStyle();
			const float btn_w = LayoutScale(118.0f);
			const float reserve_w = 3.0f * btn_w + 3.0f * bstyle.ItemSpacing.x + LayoutScale(4.0f);
			const float bar_w = std::max(LayoutScale(120.0f), ImGui::GetContentRegionAvail().x - reserve_w);

			ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
				active_job.IsPaused() ? ImVec4(0.90f, 0.64f, 0.12f, 1.0f) : UISecondaryStrongColor);
			ImGui::ProgressBar(std::clamp(active_job.progress, 0.0f, 1.0f), ImVec2(bar_w, ctrl_h), "");
			ImGui::PopStyleColor();

			ImGui::SameLine();
			if (active_job.IsPaused())
			{
				if (ImGui::Button(FSUI_ICONSTR(ICON_FA_PLAY, "Retomar"), ImVec2(btn_w, ctrl_h)))
					dl_mgr.ResumeCurrentDownload();
			}
			else
			{
				if (ImGui::Button(FSUI_ICONSTR(ICON_FA_PAUSE, "Pausar"), ImVec2(btn_w, ctrl_h)))
					dl_mgr.PauseCurrentDownload();
			}

			ImGui::SameLine();
			if (ImGui::Button(FSUI_ICONSTR(ICON_FA_XMARK, "Cancelar"), ImVec2(btn_w, ctrl_h)))
				dl_mgr.CancelDownload(active_job.fileName);

			ImGui::SameLine();
			if (ImGui::Button(FSUI_ICONSTR(ICON_FA_LIST, "Ver Fila"), ImVec2(btn_w, ctrl_h)))
			{
				s_current_main_nav_tab = MainNavTab::Queue;
				QueueResetFocus(FocusResetType::WindowChanged);
			}

			ImGui::PopFont();
		}
		EndFullscreenWindow();
	}

	if (!AreAnyDialogsOpen())
	{
		constexpr u8 tab_count = static_cast<u8>(MainNavTab::Count);
		if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_Q, false))
		{
			s_current_main_nav_tab = static_cast<MainNavTab>((static_cast<u8>(s_current_main_nav_tab) + tab_count - 1) % tab_count);
			QueueResetFocus(FocusResetType::WindowChanged);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_E, false))
		{
			s_current_main_nav_tab = static_cast<MainNavTab>((static_cast<u8>(s_current_main_nav_tab) + 1) % tab_count);
			QueueResetFocus(FocusResetType::WindowChanged);
		}
		else if (s_current_main_nav_tab != MainNavTab::Queue &&
				 (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false) || ImGui::IsKeyPressed(ImGuiKey_F1, false) || ImGui::IsKeyPressed(ImGuiKey_Y, false)))
		{
			open_search_dialog();
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
		{
			if (s_current_main_nav_tab == MainNavTab::Catalog && !s_catalog_search_query.empty())
			{
				s_catalog_search_query.clear();
				s_cleared_search_this_frame = true;
			}
			else if (s_current_main_nav_tab == MainNavTab::Saved && !s_saved_search_query.empty())
			{
				s_saved_search_query.clear();
				s_cleared_search_this_frame = true;
			}
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_GamepadL2, false) || ImGui::IsKeyPressed(ImGuiKey_F5, false))
		{
			ShowToast(std::string(), FSUI_STR("Atualizando biblioteca e pastas de ROMs..."), 4.0f);
			Catalog::Manager::GetInstance().RescanLocalRoms();
			Host::RefreshGameListAsync(false);
		}
		else if ((s_current_main_nav_tab == MainNavTab::Catalog || s_current_main_nav_tab == MainNavTab::Queue) &&
				 ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false))
		{
			const bool has_dl = queue_active_count > 0;

			ImGuiFullscreen::ChoiceDialogOptions cat_opts;
			if (has_dl && s_current_main_nav_tab != MainNavTab::Queue)
				cat_opts.emplace_back(FSUI_ICONSTR(ICON_FA_CLOUD_ARROW_DOWN, "Ver Fila de Downloads"), false);
			cat_opts.emplace_back(FSUI_ICONSTR(ICON_FA_ARROW_ROTATE_RIGHT, "Atualizar Lista de Jogos"), false);
			cat_opts.emplace_back(FSUI_ICONSTR(ICON_FA_FOLDER_OPEN, "Configurações de Pastas e Lista"), false);
			cat_opts.emplace_back(FSUI_ICONSTR(ICON_FA_SLIDERS, "Configurações do Emulador"), false);
			cat_opts.emplace_back(FSUI_ICONSTR(ICON_FA_HOUSE, "Menu Inicial"), false);
			cat_opts.emplace_back(FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Fechar (B)"), false);

			const bool show_queue_opt = has_dl && s_current_main_nav_tab != MainNavTab::Queue;
			OpenChoiceDialog(FSUI_ICONSTR(ICON_FA_GEAR, "Opções"), false, std::move(cat_opts),
				[show_queue_opt](s32 idx, const std::string&, bool) {
					CloseChoiceDialog();
					if (idx < 0)
						return;

					s32 opt = 0;
					if (show_queue_opt && idx == opt++)
					{
						s_current_main_nav_tab = MainNavTab::Queue;
						QueueResetFocus(FocusResetType::WindowChanged);
					}
					else if (idx == opt++)
					{
						ShowToast(std::string(), FSUI_STR("Atualizando biblioteca e pastas de ROMs..."), 4.0f);
						Catalog::Manager::GetInstance().RescanLocalRoms();
						Host::RefreshGameListAsync(false);
					}
					else if (idx == opt++)
					{
						s_current_main_window = MainWindowType::GameListSettings;
						QueueResetFocus(FocusResetType::WindowChanged);
					}
					else if (idx == opt++)
					{
						SwitchToSettings();
					}
					else if (idx == opt++)
					{
						SwitchToLanding();
					}
				});
		}
	}

	const ImVec2 grid_top(heading_size.x, heading_size.y + legend_height + dl_banner_height);
	switch (s_current_main_nav_tab)
	{
		case MainNavTab::Catalog:
			DrawCatalogGrid(grid_top);
			break;
		case MainNavTab::Saved:
			DrawSavedGrid(grid_top);
			break;
		case MainNavTab::Queue:
			DrawQueueView(grid_top);
			break;
		default:
			break;
	}

	if (VMManager::GetState() != VMState::Shutdown)
	{
		ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
		ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
		ImGui::SetNextWindowPos(ImVec2(0, 0));
		ImGui::SetNextWindowBgAlpha(0.25f);
		ImGui::Begin("##dummy", nullptr, ImGuiWindowFlags_NoDecoration);
		ImGui::End();
		ImGui::PopStyleColor();
	}

	if (is_gamepad)
	{
		if (s_current_main_nav_tab == MainNavTab::Queue)
		{
			SetFullscreenFooterText(std::array{
				std::make_pair(glyphs.dpad, FSUI_VSTR("Navegar")),
				std::make_pair(glyphs.confirm(circleOK), FSUI_VSTR("Selecionar")),
				std::make_pair(glyphs.lb_rb, FSUI_VSTR("Trocar Aba")),
				std::make_pair(glyphs.lt, FSUI_VSTR("Atualizar")),
				std::make_pair(glyphs.start, FSUI_VSTR("Opções")),
				std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Voltar")),
			});
		}
		else
		{
			const std::string_view action_text = (s_current_main_nav_tab == MainNavTab::Saved) ? FSUI_VSTR("Jogar") : FSUI_VSTR("Selecionar / Baixar");
			const std::string& active_search = (s_current_main_nav_tab == MainNavTab::Catalog) ? s_catalog_search_query : s_saved_search_query;

			if (!active_search.empty())
			{
				SetFullscreenFooterText(std::array{
					std::make_pair(glyphs.dpad, FSUI_VSTR("Navegar")),
					std::make_pair(glyphs.confirm(circleOK), action_text),
					std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Voltar")),
					std::make_pair(glyphs.west, FSUI_VSTR("Limpar Busca")),
					std::make_pair(glyphs.north, FSUI_VSTR("Buscar")),
					std::make_pair(glyphs.lb_rb, FSUI_VSTR("Trocar Aba")),
				});
			}
			else if (s_current_main_nav_tab == MainNavTab::Saved)
			{
				SetFullscreenFooterText(std::array{
					std::make_pair(glyphs.dpad, FSUI_VSTR("Navegar")),
					std::make_pair(glyphs.confirm(circleOK), action_text),
					std::make_pair(glyphs.west, FSUI_VSTR("Opções / Excluir")),
					std::make_pair(glyphs.start, FSUI_VSTR("Opções / Excluir")),
					std::make_pair(glyphs.north, FSUI_VSTR("Buscar")),
					std::make_pair(glyphs.lb_rb, FSUI_VSTR("Trocar Aba")),
					std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Voltar")),
				});
			}
			else
			{
				SetFullscreenFooterText(std::array{
					std::make_pair(glyphs.dpad, FSUI_VSTR("Navegar")),
					std::make_pair(glyphs.confirm(circleOK), action_text),
					std::make_pair(glyphs.north, FSUI_VSTR("Buscar")),
					std::make_pair(glyphs.lb_rb, FSUI_VSTR("Trocar Aba")),
					std::make_pair(glyphs.lt, FSUI_VSTR("Atualizar")),
					std::make_pair(glyphs.start, FSUI_VSTR("Opções")),
					std::make_pair(glyphs.cancel(circleOK), FSUI_VSTR("Voltar")),
				});
			}
		}
	}
	else
	{
		SetFullscreenFooterText(std::array{
			std::make_pair("[Setas]", FSUI_VSTR("Navegar")),
			std::make_pair("[Enter]", FSUI_VSTR("Confirmar")),
			std::make_pair("[Esc]", FSUI_VSTR("Voltar")),
			std::make_pair("[Y]", FSUI_VSTR("Buscar")),
			std::make_pair("[Q / E]", FSUI_VSTR("Trocar Aba")),
			std::make_pair("[F5]", FSUI_VSTR("Atualizar")),
		});
	}
}

std::string_view FullscreenUI::TrimString(const std::pair<ImFont*, float>& font, std::string_view str, float available_space)
{
	const char* beg = str.data();
	const char* end = beg + str.size();
	float full_width = font.first->CalcTextSizeA(font.second, INFINITY, 0, beg, end).x;
	if (full_width <= available_space)
		return str;
	float ellipsis_width = ImGui::CalcTextSize(g_ellipsis).x;
	const char* trimmed = end;
	font.first->CalcTextSizeA(font.second, available_space - ellipsis_width, 0, beg, end, &trimmed);
	return std::string_view(beg, trimmed);
}

void FullscreenUI::DrawGameList(const ImVec2& heading_size)
{
	ImGui::PushStyleColor(ImGuiCol_WindowBg, UIBackgroundColor);

	if (!BeginFullscreenColumns(nullptr, heading_size.y, true, true))
	{
		EndFullscreenColumns();
		ImGui::PopStyleColor();
		return;
	}

	if (!AreAnyDialogsOpen() && WantsToCloseMenu())
		SwitchToLanding();

	const GameList::Entry* selected_entry = nullptr;

	if (BeginFullscreenColumnWindow(0.0f, -530.0f, "game_list_entries"))
	{
		const ImVec2 image_size(LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT * 0.68f, LAYOUT_MENU_BUTTON_HEIGHT));

		ResetFocusHere();

		BeginMenuButtons();

		// TODO: replace with something not heap allocating
		std::string summary;

		for (const GameList::Entry* entry : s_game_list_sorted_entries)
		{
			ImRect bb;
			bool visible, hovered;
			bool pressed = MenuButtonFrame(entry->path.c_str(), true, LAYOUT_MENU_BUTTON_HEIGHT, &visible, &hovered, &bb.Min, &bb.Max);
			if (!visible)
				continue;

			summary.clear();
			if (entry->serial.empty())
				fmt::format_to(std::back_inserter(summary), "{} - ", GameList::RegionToString(entry->region, true));
			else
				fmt::format_to(std::back_inserter(summary), "{} - {} - ", entry->serial, GameList::RegionToString(entry->region, true));

			const std::string_view filename(Path::GetFileName(entry->path));
			summary.append(filename);

			DrawGameCover(entry, ImGui::GetWindowDrawList(), bb.Min, bb.Min + image_size);

			const float midpoint = bb.Min.y + GetLineHeight(g_large_font) + LayoutScale(4.0f);
			const float text_start_x = bb.Min.x + image_size.x + LayoutScale(15.0f);
			const ImRect title_bb(ImVec2(text_start_x, bb.Min.y), ImVec2(bb.Max.x, midpoint));
			const ImRect summary_bb(ImVec2(text_start_x, midpoint), bb.Max);
			const std::string& title = entry->GetTitle(s_prefer_english_titles);

			ImGui::PushFont(g_large_font.first, g_large_font.second);
			ImGui::RenderTextClipped(title_bb.Min, title_bb.Max, title.c_str(), title.c_str() + title.size(), nullptr,
				ImVec2(0.0f, 0.0f), &title_bb);
			ImGui::PopFont();

			if (!summary.empty())
			{
				ImGui::PushFont(g_medium_font.first, g_medium_font.second);
				ImGui::RenderTextClipped(
					summary_bb.Min, summary_bb.Max, summary.c_str(), nullptr, nullptr, ImVec2(0.0f, 0.0f), &summary_bb);
				ImGui::PopFont();
			}

			if (pressed)
				HandleGameListActivate(entry);

			if (hovered)
				selected_entry = entry;

			if (selected_entry &&
				(ImGui::IsItemClicked(ImGuiMouseButton_Right) || ImGui::Shortcut(ImGuiKey_NavGamepadMenu) ||
					ImGui::Shortcut(ImGuiKey_F3)))
			{
				HandleGameListOptions(selected_entry);
			}
		}

		EndMenuButtons();
	}
	EndFullscreenColumnWindow();

	if (BeginFullscreenColumnWindow(-530.0f, 0.0f, "game_list_info", UIPrimaryDarkColor))
	{
		const float img_padding_y = LayoutScale(20.0f);
		// Spacing between each text item
		const float text_spacing_y = LayoutScale(8.0f);
		// Space between title/serial and details, is in addition to text_spacing_y
		const float title_padding_below_y = LayoutScale(12.0f);

		// Estimate how much space is needed for text
		// Do this even when nothing is selected, to ensure cover/icon is in a consistant size/position
		const float title_detail_height =
			LayoutScale(LAYOUT_LARGE_FONT_SIZE) + text_spacing_y + // Title
			LayoutScale(LAYOUT_MEDIUM_FONT_SIZE) + text_spacing_y + // Serial
			title_padding_below_y +
			7.0f * (LayoutScale(LAYOUT_MEDIUM_FONT_SIZE) + text_spacing_y) + // File, CRC, Region, Compat, Time/Last Played, Size
			LayoutScale(12.0f); // Extra padding

		// Limit cover height to avoid pushing text off the screen
		const ImGuiWindow* window = ImGui::GetCurrentWindow();
		// Based on ImGui code for WorkRect, with scrolling logic removed
		const float window_height = std::trunc(window->InnerRect.GetHeight() - 2.0f * std::max(window->WindowPadding.y, window->WindowBorderSize));

		const float free_height = window_height - title_detail_height;
		const float img_height = std::min(free_height - 2.0f * img_padding_y, LayoutScale(400.0f));

		const ImVec2 image_size = ImVec2(LayoutScale(275.0f), img_height);
		ImGui::SetCursorPos(ImVec2(LayoutScale(128.0f), img_padding_y));

		if (selected_entry)
			DrawGameCover(selected_entry, image_size);
		else
			DrawFallbackCover(image_size);

		const float work_width = window->WorkRect.GetWidth();
		const float start_x = LayoutScale(50.0f);
		const float text_y = img_height + 2.0f * img_padding_y;
		float text_width;

		PushPrimaryColor();
		ImGui::SetCursorPos(ImVec2(start_x, text_y));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, text_spacing_y));
		ImGui::PushTextWrapPos(LayoutScale(490.0f));
		ImGui::BeginGroup();

		if (selected_entry)
		{
			// title
			ImGui::PushFont(g_large_font.first, g_large_font.second);
			const std::string_view full_title(selected_entry->GetTitle(s_prefer_english_titles));
			std::string_view title = TrimString(g_large_font, full_title, work_width);
			text_width = ImGui::CalcTextSize(title.data(), title.data() + title.length(), false, work_width).x;
			if (title.length() != full_title.length())
				text_width += ImGui::CalcTextSize(g_ellipsis).x;
			ImGui::SetCursorPosX((work_width - text_width) / 2.0f);
			ImGui::TextWrapped(
				"%.*s%s", static_cast<int>(title.size()), title.data(), (title.length() == full_title.length()) ? "" : g_ellipsis);
			ImGui::PopFont();

			ImGui::PushFont(g_medium_font.first, g_medium_font.second);

			// code
			text_width = ImGui::CalcTextSize(selected_entry->serial.c_str(), nullptr, false, work_width).x;
			ImGui::SetCursorPosX((work_width - text_width) / 2.0f);
			ImGui::TextWrapped("%s", selected_entry->serial.c_str());
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + title_padding_below_y);

			// file tile
			ImGui::TextWrapped("%s", SmallString::from_format(FSUI_FSTR("File: {}"), Path::GetFileName(selected_entry->path)).c_str());

			// crc
			ImGui::TextUnformatted(TinyString::from_format(FSUI_FSTR("CRC: {:08X}"), selected_entry->crc));

			// region
			{
				std::string flag_texture(fmt::format("icons/flags/{}.svg", GameList::RegionToFlagFilename(selected_entry->region)));
				ImGui::TextUnformatted(FSUI_CSTR("Region: "));
				ImGui::SameLine();
				DrawCachedSvgTextureAsync(flag_texture, LayoutScale(23.0f, 16.0f), SvgScaling::Fit);
				ImGui::SameLine();
				ImGui::Text(" (%s)", GameList::RegionToString(selected_entry->region, true));
			}

			// compatibility
			ImGui::TextUnformatted(FSUI_CSTR("Compatibility: "));
			ImGui::SameLine();
			if (selected_entry->compatibility_rating != GameDatabaseSchema::Compatibility::Unknown)
			{
				DrawSvgTexture(s_game_compatibility_textures[static_cast<u32>(selected_entry->compatibility_rating) - 1].get(), LayoutScale(64.0f, 16.0f));
				ImGui::SameLine();
			}
			ImGui::Text(" (%s)", GameList::EntryCompatibilityRatingToString(selected_entry->compatibility_rating, true));

			// play time
			ImGui::TextUnformatted(
				SmallString::from_format(FSUI_FSTR("Time Played: {}"), GameList::FormatTimespan(selected_entry->total_played_time)));
			ImGui::TextUnformatted(
				SmallString::from_format(FSUI_FSTR("Last Played: {}"), GameList::FormatTimestamp(selected_entry->last_played_time)));

			// size
			ImGui::TextUnformatted(
				SmallString::from_format(FSUI_FSTR("Size: {:.2f} MB"), static_cast<float>(selected_entry->total_size) / 1048576.0f));

			ImGui::PopFont();
		}
		else
		{
			// title
			const char* title = FSUI_CSTR("No Game Selected");
			ImGui::PushFont(g_large_font.first, g_large_font.second);
			text_width = ImGui::CalcTextSize(title, nullptr, false, work_width).x;
			ImGui::SetCursorPosX((work_width - text_width) / 2.0f);
			ImGui::TextWrapped("%s", title);
			ImGui::PopFont();
		}

		ImGui::EndGroup();
		ImGui::PopTextWrapPos();
		ImGui::PopStyleVar();
		PopPrimaryColor();
	}
	EndFullscreenColumnWindow();
	EndFullscreenColumns();

	ImGui::PopStyleColor();
}

void FullscreenUI::DrawGameGrid(const ImVec2& heading_size)
{
	ImGuiIO& io = ImGui::GetIO();
	if (!BeginFullscreenWindow(
			ImVec2(0.0f, heading_size.y),
			ImVec2(io.DisplaySize.x, io.DisplaySize.y - heading_size.y - LayoutScale(LAYOUT_FOOTER_HEIGHT)), "game_grid",
			UIBackgroundColor))
	{
		EndFullscreenWindow();
		return;
	}

	if (!AreAnyDialogsOpen() && WantsToCloseMenu())
		SwitchToLanding();

	ResetFocusHere();
	BeginMenuButtons();

	const ImGuiStyle& style = ImGui::GetStyle();

	const float title_spacing = LayoutScale(10.0f);
	const float item_spacing = LayoutScale(20.0f);
	const float item_width_with_spacing = std::floor(LayoutScale(LAYOUT_SCREEN_WIDTH / 5.0f));
	const float item_width = item_width_with_spacing - item_spacing;
	const float image_width = item_width - (style.FramePadding.x * 2.0f);
	const float image_height = image_width * 1.33f;
	const ImVec2 image_size(image_width, image_height);
	const float item_height = (style.FramePadding.y * 2.0f) + image_height + title_spacing + g_medium_font.second;
	const ImVec2 item_size(item_width, item_height);
	const u32 grid_count_x = std::floor(ImGui::GetWindowWidth() / item_width_with_spacing);
	const float start_x =
		(static_cast<float>(ImGui::GetWindowWidth()) - (item_width_with_spacing * static_cast<float>(grid_count_x))) * 0.5f;

	SmallString draw_title;

	u32 grid_x = 0;
	for (const GameList::Entry* entry : s_game_list_sorted_entries)
	{
		ImGuiWindow* window = ImGui::GetCurrentWindow();
		if (window->SkipItems)
			continue;

		if (grid_x == grid_count_x)
		{
			grid_x = 0;
			ImGui::SetCursorPosX(start_x);
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + item_spacing);
		}
		else
		{
			ImGui::SameLine(start_x + static_cast<float>(grid_x) * (item_width + item_spacing));
		}

		const ImGuiID id = window->GetID(entry->path.c_str(), entry->path.c_str() + entry->path.length());
		const ImVec2 pos(window->DC.CursorPos);
		ImRect bb(pos, pos + item_size);
		ImGui::ItemSize(item_size);
		if (ImGui::ItemAdd(bb, id))
		{
			bool held;
			bool hovered;
			bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held, 0);
			if (hovered)
			{
				const ImU32 col = ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered, 0.7f);

				const float t = std::min<float>(std::abs(std::sin(ImGui::GetTime() * 0.75) * 1.1), 1.0f);
				ImGui::PushStyleColor(ImGuiCol_Border, ImGui::GetColorU32(ImGuiCol_Border, t));

				ImGuiFullscreen::DrawMenuButtonFrame(bb.Min, bb.Max, col, true, LayoutScale(ImGuiFullscreen::LAYOUT_FRAME_ROUNDING));

				ImGui::PopStyleColor();
			}

			bb.Min += style.FramePadding;
			bb.Max -= style.FramePadding;

			DrawGameCover(entry, ImGui::GetWindowDrawList(), bb.Min, bb.Min + image_size);

			const bool show_titles = Host::GetBaseBoolSettingValue("UI", "FullscreenUIShowGameGridTitles", true);

			if (show_titles)
			{
				const ImRect title_bb(ImVec2(bb.Min.x, bb.Min.y + image_height + title_spacing), bb.Max);
				const std::string_view full_title(entry->GetTitle(s_prefer_english_titles));
				const std::string_view title = TrimString(g_medium_font, full_title, title_bb.GetWidth());
				draw_title.clear();
				fmt::format_to(std::back_inserter(draw_title), "{}{}", title, (title.length() == full_title.length()) ? "" : g_ellipsis);
				ImGui::PushFont(g_medium_font.first, g_medium_font.second);
				ImGuiFullscreen::RenderTextClippedWithShadow(
					title_bb.Min, title_bb.Max, draw_title.c_str(), draw_title.c_str() + draw_title.length(), nullptr, ImVec2(0.5f, 0.0f), &title_bb);
				ImGui::PopFont();
			}

			if (pressed)
			{
				HandleGameListActivate(entry);
			}
			else if (hovered && (ImGui::IsItemClicked(ImGuiMouseButton_Right) || ImGui::Shortcut(ImGuiKey_NavGamepadMenu) ||
									ImGui::Shortcut(ImGuiKey_F3)))
			{
				HandleGameListOptions(entry);
			}
		}

		grid_x++;
	}

	EndMenuButtons();
	EndFullscreenWindow();
}

void FullscreenUI::HandleGameListActivate(const GameList::Entry* entry)
{
	// launch game
	if (!OpenLoadStateSelectorForGameResume(entry))
		DoStartPath(entry->path);
}

void FullscreenUI::HandleGameListOptions(const GameList::Entry* entry)
{
	ImGuiFullscreen::ChoiceDialogOptions options = {
		{FSUI_ICONSTR(ICON_FA_WRENCH, "Game Properties"), false},
		{FSUI_ICONSTR(ICON_FA_PLAY, "Resume Game"), false},
		{FSUI_ICONSTR(ICON_FA_ARROW_ROTATE_LEFT, "Load State"), false},
		{FSUI_ICONSTR(ICON_PF_STAR, "Default Boot"), false},
		{FSUI_ICONSTR(ICON_FA_FORWARD_FAST, "Fast Boot"), false},
		{FSUI_ICONSTR(ICON_FA_COMPACT_DISC, "Full Boot"), false},
	};

	const time_t entry_played_time = GameList::GetCachedPlayedTimeForSerial(entry->serial);
	if (entry_played_time)
		options.emplace_back(FSUI_ICONSTR(ICON_FA_STOPWATCH, "Reset Play Time"), false);
	options.emplace_back(FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Close Menu"), false);

	const bool has_resume_state = VMManager::HasSaveStateInSlot(entry->serial.c_str(), entry->crc, -1);
	OpenChoiceDialog(entry->GetTitle(s_prefer_english_titles).c_str(), false, std::move(options),
		[has_resume_state, entry_path = entry->path, entry_serial = entry->serial, entry_title = entry->title, entry_played_time]
		(s32 index, const std::string& title, bool checked) {
			switch (index)
			{
				case 0: // Open Game Properties
					SwitchToGameSettings(entry_path);
					break;
				case 1: // Resume Game
					DoStartPath(entry_path, has_resume_state ? std::optional<s32>(-1) : std::optional<s32>());
					break;
				case 2: // Load State
					OpenLoadStateSelectorForGame(entry_path);
					break;
				case 3: // Default Boot
					DoStartPath(entry_path);
					break;
				case 4: // Fast Boot
					DoStartPath(entry_path, std::nullopt, true);
					break;
				case 5: // Full Boot
					DoStartPath(entry_path, std::nullopt, false);
					break;
				case 6:
					{
						// Close Menu
						if (!entry_played_time)
							break;

						// Reset Play Time
						OpenConfirmMessageDialog(FSUI_ICONSTR(ICON_FA_STOPWATCH, "Confirm Reset"),
							fmt::format(FSUI_FSTR("Are you sure you want to reset the play time for '{}' ({})?\n\n"
												  "Your current play time is {}.\n\nThis action cannot be undone."),
											entry_title.empty() ? FSUI_STR("empty title") : entry_title,
											entry_serial.empty() ? FSUI_STR("no serial") : entry_serial,
											GameList::FormatTimespan(entry_played_time, true)),
							[entry_serial](bool result) {
								if (result)
									GameList::ClearPlayedTimeForSerial(entry_serial);
							}, false);
					}
					break;
				default: // Close Menu
					break;
			}

			CloseChoiceDialog();
		});
}

void FullscreenUI::DrawGameListSettingsWindow()
{
	ImGuiIO& io = ImGui::GetIO();
	const ImVec2 heading_size =
		ImVec2(io.DisplaySize.x, LayoutScale(LAYOUT_MENU_BUTTON_HEIGHT_NO_SUMMARY) +
									 (LayoutScale(LAYOUT_MENU_BUTTON_Y_PADDING) * 2.0f) + LayoutScale(2.0f));

	const float bg_alpha = VMManager::HasValidVM() ? 0.90f : 1.0f;

	if (BeginFullscreenWindow(ImVec2(0.0f, 0.0f), heading_size, "gamelist_view", MulAlpha(UIPrimaryColor, bg_alpha)))
	{
		BeginNavBar();

		if (NavButton(ICON_PF_BACKWARD, true, true))
		{
			s_current_main_window = MainWindowType::GameList;
			QueueResetFocus(FocusResetType::WindowChanged);
		}

		NavTitle(FSUI_CSTR("Game List Settings"));
		EndNavBar();
	}

	EndFullscreenWindow();

	if (!BeginFullscreenWindow(
			ImVec2(0.0f, heading_size.y),
			ImVec2(io.DisplaySize.x, io.DisplaySize.y - heading_size.y - LayoutScale(LAYOUT_FOOTER_HEIGHT)),
			"settings_parent", UIBackgroundColor, 0.0f, ImVec2(ImGuiFullscreen::LAYOUT_MENU_WINDOW_X_PADDING, 0.0f)))
	{
		EndFullscreenWindow();
		return;
	}

	if (ImGui::IsWindowFocused() && WantsToCloseMenu())
	{
		s_current_main_window = MainWindowType::GameList;
		QueueResetFocus(FocusResetType::WindowChanged);
	}

	auto lock = Host::GetSettingsLock();
	SettingsInterface* bsi = GetEditingSettingsInterface(false);

	BeginMenuButtons();

	MenuHeading(FSUI_CSTR("Search Directories"));
	if (MenuButton(FSUI_ICONSTR(ICON_FA_FOLDER_PLUS, "Add Search Directory"), FSUI_CSTR("Adds a new directory to the game search list.")))
	{
		OpenFileSelector(FSUI_ICONSTR(ICON_FA_FOLDER_PLUS, "Add Search Directory"), true, [](const std::string& dir) {
			if (!dir.empty())
			{
				auto lock = Host::GetSettingsLock();
				SettingsInterface* bsi = Host::Internal::GetBaseSettingsLayer();

				bsi->AddToStringList("GameList", "RecursivePaths", dir.c_str());
				bsi->RemoveFromStringList("GameList", "Paths", dir.c_str());
				SetSettingsChanged(bsi);
				PopulateGameListDirectoryCache(bsi);
				Host::RefreshGameListAsync(false);
			}

			CloseFileSelector();
		});
	}

	for (const auto& it : s_game_list_directories_cache)
	{
		if (MenuButton(it.first.c_str(), it.second ? FSUI_CSTR("Scanning Subdirectories") : FSUI_CSTR("Not Scanning Subdirectories")))
		{
			ImGuiFullscreen::ChoiceDialogOptions options = {
#if !defined(WINRT_XBOX)
				{FSUI_ICONSTR(ICON_FA_FOLDER_OPEN, "Open in File Browser"), false},
#endif
				{it.second ? (FSUI_ICONSTR(ICON_FA_FOLDER_MINUS, "Disable Subdirectory Scanning")) :
							 (FSUI_ICONSTR(ICON_FA_FOLDER_PLUS, "Enable Subdirectory Scanning")),
					false},
				{FSUI_ICONSTR(ICON_FA_TRASH, "Remove From List"), false},
				{FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Close Menu"), false},
			};

			OpenChoiceDialog(SmallString::from_format(ICON_FA_FOLDER " {}", it.first).c_str(), false, std::move(options),
				[dir = it.first, recursive = it.second](s32 index, const std::string& title, bool checked) {
					if (index < 0)
						return;

					s32 opt = 0;
#if !defined(WINRT_XBOX)
					if (index == opt++)
					{
						// Open In File Browser.
						ExitFullscreenAndOpenURL(Path::CreateFileURL(dir));
					}
					else
#endif
					if (index == opt++)
					{
						// Toggle Subdirectory Scanning.
						{
							auto lock = Host::GetSettingsLock();
							SettingsInterface* bsi = Host::Internal::GetBaseSettingsLayer();
							if (!recursive)
							{
								bsi->RemoveFromStringList("GameList", "Paths", dir.c_str());
								bsi->AddToStringList("GameList", "RecursivePaths", dir.c_str());
							}
							else
							{
								bsi->RemoveFromStringList("GameList", "RecursivePaths", dir.c_str());
								bsi->AddToStringList("GameList", "Paths", dir.c_str());
							}

							SetSettingsChanged(bsi);
							PopulateGameListDirectoryCache(bsi);
						}

						Host::RefreshGameListAsync(false);
					}
					else if (index == opt++)
					{
						// Remove From List.
						auto lock = Host::GetSettingsLock();
						SettingsInterface* bsi = Host::Internal::GetBaseSettingsLayer();
						bsi->RemoveFromStringList("GameList", "Paths", dir.c_str());
						bsi->RemoveFromStringList("GameList", "RecursivePaths", dir.c_str());
						SetSettingsChanged(bsi);
						PopulateGameListDirectoryCache(bsi);
						Host::RefreshGameListAsync(false);
					}

					CloseChoiceDialog();
				});
		}
	}

	static constexpr const char* view_types[] = {
		FSUI_NSTR("Game Grid"),
		FSUI_NSTR("Game List"),
	};
	static constexpr const char* sort_types[] = {
		FSUI_NSTR("Type"),
		FSUI_NSTR("Serial"),
		FSUI_NSTR("Title"),
		FSUI_NSTR("File Title"),
		FSUI_NSTR("CRC"),
		FSUI_NSTR("Time Played"),
		FSUI_NSTR("Last Played"),
		FSUI_NSTR("Size"),
	};

	MenuHeading(FSUI_CSTR("List Settings"));
	{
		DrawIntListSetting(bsi, FSUI_ICONSTR(ICON_FA_BORDER_ALL, "Default View"), FSUI_CSTR("Sets which view the game list will open to."),
			"UI", "DefaultFullscreenUIGameView", 0, view_types, std::size(view_types), true);
		DrawIntListSetting(bsi, FSUI_ICONSTR(ICON_FA_SORT, "Sort By"), FSUI_CSTR("Determines which field the game list will be sorted by."),
			"UI", "FullscreenUIGameSort", 0, sort_types, std::size(sort_types), true);
		DrawToggleSetting(bsi, FSUI_ICONSTR(ICON_FA_ARROW_DOWN_A_Z, "Sort Reversed"),
			FSUI_CSTR("Reverses the game list sort order from the default (usually ascending to descending)."), "UI",
			"FullscreenUIGameSortReverse", false);
		DrawToggleSetting(bsi, FSUI_ICONSTR(ICON_FA_TAG, "Show Titles"),
			FSUI_CSTR("Shows Titles for Games when in Game Grid View Mode"), "UI",
			"FullscreenUIShowGameGridTitles", true);
	}

	MenuHeading(FSUI_CSTR("Operations"));
	{
		if (MenuButton(
				FSUI_ICONSTR(ICON_FA_MAGNIFYING_GLASS, "Scan For New Games"), FSUI_CSTR("Identifies any new files added to the game directories.")))
		{
			Host::RefreshGameListAsync(false);
		}
		if (MenuButton(FSUI_ICONSTR(ICON_FA_ARROW_ROTATE_RIGHT, "Rescan All Games"),
				FSUI_CSTR("Forces a full rescan of all games previously identified.")))
		{
			Host::RefreshGameListAsync(true);
		}
	}

	EndMenuButtons();

	EndFullscreenWindow();

	SetStandardSelectionFooterText(true);
}

void FullscreenUI::SwitchToGameList()
{
	s_current_main_window = MainWindowType::GameList;
	s_game_list_view = static_cast<GameListView>(Host::GetBaseIntSettingValue("UI", "DefaultFullscreenUIGameView", 0));
	{
		auto lock = Host::GetSettingsLock();
		PopulateGameListDirectoryCache(Host::Internal::GetBaseSettingsLayer());
	}
	QueueResetFocus(FocusResetType::WindowChanged);
}

GSTexture* FullscreenUI::GetGameListCover(const GameList::Entry* entry)
{
	// lookup and grab cover image
	auto cover_it = s_cover_image_map.find(entry->path);
	if (cover_it == s_cover_image_map.end())
	{
		std::string cover_path(GameList::GetCoverImagePathForEntry(entry));
		cover_it = s_cover_image_map.emplace(entry->path, std::move(cover_path)).first;
	}

	return (!cover_it->second.empty()) ? GetCachedTextureAsync(cover_it->second.c_str()) : nullptr;
}

GSTexture* FullscreenUI::GetTextureForGameListEntryType(GameList::EntryType type, const ImVec2& size, SvgScaling mode)
{
	switch (type)
	{
		case GameList::EntryType::ELF:
			return GetCachedSvgTexture("fullscreenui/applications-system.svg", size, mode);

		case GameList::EntryType::PS1Disc:
		case GameList::EntryType::PS2Disc:
		default:
			return GetCachedSvgTexture("fullscreenui/media-cdrom.svg", size, mode);
	}
}

void FullscreenUI::DrawGameCover(const GameList::Entry* entry, const ImVec2& size)
{
	// Used in DrawGameList (selected preview)
	const GSTexture* cover_texture = GetGameListCover(entry);

	pxAssert(ImGui::GetCurrentContext()->Style.ImageBorderSize == 0);
	const ImVec2 origin = ImGui::GetCursorPos();

	if (cover_texture)
	{
		const ImRect image_rect(CenterImage(size,
			ImVec2(static_cast<float>(cover_texture->GetWidth()), static_cast<float>(cover_texture->GetHeight()))));

		ImGui::SetCursorPos(origin + image_rect.Min);
		ImGui::Image(reinterpret_cast<ImTextureID>(cover_texture->GetNativeHandle()), image_rect.GetSize());
	}
	else
	{
		const float min_size = std::min(size.x, size.y);
		const ImVec2 image_square(min_size, min_size);
		GSTexture* const icon_texture = GetTextureForGameListEntryType(entry->type, image_square);

		const ImRect image_rect(CenterImage(size, image_square));

		ImGui::SetCursorPos(origin + image_rect.Min);
		DrawSvgTexture(icon_texture, image_square);
	}
	// Pretend the image we drew was the the size passed to us
	ImGui::SetCursorPos(origin);
	ImGui::Dummy(size);
}

void FullscreenUI::DrawGameCover(const GameList::Entry* entry, ImDrawList* draw_list, const ImVec2& min, const ImVec2& max)
{
	// Used in DrawPauseMenu, DrawGameList (list item), DrawGameGrid
	const GSTexture* cover_texture = GetGameListCover(entry);

	if (cover_texture)
	{
		const ImRect image_rect(CenterImage(ImRect(min, max),
			ImVec2(static_cast<float>(cover_texture->GetWidth()), static_cast<float>(cover_texture->GetHeight()))));

		draw_list->AddImage(reinterpret_cast<ImTextureID>(cover_texture->GetNativeHandle()),
			image_rect.Min, image_rect.Max);
	}
	else
	{
		const float min_size = std::min(max.x - min.x, max.y - min.y);
		const ImVec2 image_square(min_size, min_size);

		const ImRect image_rect(CenterImage(ImRect(min, max), image_square));

		DrawListSvgTexture(draw_list, GetTextureForGameListEntryType(entry->type, image_square, SvgScaling::Fit),
			image_rect.Min, image_rect.Max);
	}
}

void FullscreenUI::DrawFallbackCover(const ImVec2& size)
{
	pxAssert(ImGui::GetCurrentContext()->Style.ImageBorderSize == 0);
	const ImVec2 origin = ImGui::GetCursorPos();

	const float min_size = std::min(size.x, size.y);
	const ImVec2 image_square(min_size, min_size);
	GSTexture* const icon_texture = GetTextureForGameListEntryType(GameList::EntryType::PS2Disc, image_square);

	const ImRect image_rect(CenterImage(size, image_square));

	ImGui::SetCursorPos(origin + image_rect.Min);
	DrawSvgTexture(icon_texture, image_square);

	// Pretend the image we drew was the the size passed to us
	ImGui::SetCursorPos(origin);
	ImGui::Dummy(size);
}

void FullscreenUI::DrawFallbackCover(ImDrawList* draw_list, const ImVec2& min, const ImVec2& max)
{
	const float min_size = std::min(max.x - min.x, max.y - min.y);
	const ImVec2 image_square(min_size, min_size);

	const ImRect image_rect(CenterImage(ImRect(min, max), image_square));

	DrawListSvgTexture(draw_list, GetTextureForGameListEntryType(GameList::EntryType::PS2Disc, image_square, SvgScaling::Fit),
		image_rect.Min, image_rect.Max);
}

//////////////////////////////////////////////////////////////////////////
// Overlays
//////////////////////////////////////////////////////////////////////////

void FullscreenUI::ExitFullscreenAndOpenURL(const std::string_view url)
{
	Host::RunOnCPUThread([url = std::string(url)]() {
		if (Host::IsFullscreen())
			Host::SetFullscreen(false);

		Host::OpenURL(url);
	});
}

void FullscreenUI::CopyTextToClipboard(std::string title, const std::string_view text)
{
	if (Host::CopyTextToClipboard(text))
		ShowToast(ICON_FA_CLIPBOARD, std::move(title));
	else
		ShowToast(ICON_FA_TRIANGLE_EXCLAMATION, FSUI_STR("Failed to copy text to clipboard."));
}

void FullscreenUI::OpenAboutWindow()
{
	s_about_window_open = true;
}

void FullscreenUI::DrawAboutWindow()
{
	ImGui::SetNextWindowSize(LayoutScale(1000.0f, 600.0f));
	ImGui::SetNextWindowPos(ImGui::GetIO().DisplaySize * 0.5f, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::OpenPopup(FSUI_CSTR("About XBSX2"));

	ImGui::PushFont(g_large_font.first, g_large_font.second);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, LayoutScale(ImGuiFullscreen::LAYOUT_WINDOW_ROUNDING));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, LayoutScale(30.0f, 30.0f));

	if (ImGui::BeginPopupModal(FSUI_CSTR("About XBSX2"), &s_about_window_open, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize))
	{
		const ImVec2 image_size = LayoutScale(500.0f, 76.0f);
		const ImRect image_bb(ImGui::GetCursorScreenPos(), ImGui::GetCursorScreenPos() + ImVec2(ImGui::GetCurrentWindow()->WorkRect.GetWidth(), image_size.y));
		const ImRect image_rect(CenterImage(image_bb, image_size));
		const float start_y = ImGui::GetCursorPosY();

		DrawListSvgTexture(ImGui::GetWindowDrawList(), s_banner_texture.get(), image_rect.Min, image_rect.Max);

		ImGui::SetCursorPosY(start_y + image_size.y + LayoutScale(2.0f));
		static const std::string version_text = fmt::format(FSUI_FSTR("Version: {}"), BuildVersion::AppVersion);
		const float cursor_start_x = ImGui::GetCursorPosX();
		const float work_width = ImGui::GetCurrentWindow()->WorkRect.GetWidth();
		const float version_center_x = cursor_start_x + ((work_width - ImGui::CalcTextSize(version_text.c_str()).x) * 0.5f);
		ImGui::SetCursorPosX(version_center_x);
		ImGui::TextUnformatted(version_text.c_str());
#if defined(WINRT_XBOX)
		static const std::string pcsx2_base_text = fmt::format("PCSX2 v{}", BuildVersion::Pcsx2BaseVersion);
		const float pcsx2_x = cursor_start_x + work_width - ImGui::CalcTextSize(pcsx2_base_text.c_str()).x;
		ImGui::SameLine();
		ImGui::SetCursorPosX(pcsx2_x);
		ImGui::TextUnformatted(pcsx2_base_text.c_str());
#endif

		const float indent = LayoutScale(12.0f);
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + indent);
		ImGui::TextWrapped("%s", FSUI_CSTR(
									 "XBSX2 is a free and open-source PlayStation 2 (PS2) emulator. Its purpose is to emulate the PS2's hardware, using a "
									 "combination of MIPS CPU Interpreters, Recompilers and a Virtual Machine which manages hardware states and PS2 system memory. "
									 "This allows you to play PS2 games on your PC, with many additional features and benefits."));
		ImGui::NewLine();

		ImGui::TextWrapped("%s",
			FSUI_CSTR("PlayStation 2 and PS2 are registered trademarks of Sony Interactive Entertainment. This application is not "
					  "affiliated in any way with Sony Interactive Entertainment."));

		ImGui::NewLine();

		ImGui::TextWrapped("Credits:");
		ImGui::BulletText("%s", FSUI_CSTR("PCSX2 - For the base PS2 emulation with great performance"));
		ImGui::BulletText("%s", FSUI_CSTR("SirMangler / TheRhysWyrill - For rewriting PCSX2 for UWP"));
		ImGui::BulletText("%s", FSUI_CSTR("Rockso85 / redhood1337 / fffathur - For asset support"));

		ImGui::NewLine();

		ImGui::Separator();

		BeginMenuButtons();

		if (ActiveButton(ICON_FA_PERSON_BOOTH "Discord", false))
			ExitFullscreenAndOpenURL(XBOXEMULATIONHUB_DISCORD_URL);

		if (ActiveButton(ICON_FA_BUG "XBSX2 GitHub Repository", false))
			ExitFullscreenAndOpenURL(XBSX2_GITHUB_URL);

		if (ActiveButton(FSUI_ICONSTR(ICON_FA_NEWSPAPER, "License"), false))
			ExitFullscreenAndOpenURL(PCSX2_LICENSE_URL);

		if (ActiveButton(FSUI_ICONSTR(ICON_FA_SQUARE_XMARK, "Close"), false) || WantsToCloseMenu())
		{
			ImGui::CloseCurrentPopup();
			s_about_window_open = false;
		}
		else
		{
			SetStandardSelectionFooterText(true);
		}

		EndMenuButtons();

		ImGui::EndPopup();
	}

	ImGui::PopStyleVar(2);
	ImGui::PopFont();
}

void FullscreenUI::OpenCoverDownloaderWindow()
{
	s_cover_downloader_open = true;
	s_cover_downloader_urls_buffer.fill('\0');
	{
		std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
		s_cover_downloader_use_title_filenames = false;
		s_cover_downloader_downloading = false;
		s_cover_downloader_has_error = false;
	}
	QueueResetFocus(FocusResetType::PopupOpened);
}

void FullscreenUI::CloseCoverDownloaderWindow()
{
	if (s_cover_downloader_thread)
	{
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			s_cover_downloader_downloading = false;
		}
		if (s_cover_downloader_thread->joinable())
		{
			s_cover_downloader_thread->join();
		}
		s_cover_downloader_thread.reset();
	}

	s_cover_downloader_open = false;
	s_cover_downloader_urls_buffer.fill('\0');
	{
		std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
		s_cover_downloader_use_title_filenames = false;
		s_cover_downloader_has_error = false;
	}
}

void FullscreenUI::CoverDownloaderThreadFunc(const std::vector<std::string>& urls)
{
	class CoverDownloaderProgressCallback : public ProgressCallback
	{
	public:
		CoverDownloaderProgressCallback() = default;
		~CoverDownloaderProgressCallback() = default;

		void PushState() override {}
		void PopState() override {}

		bool IsCancelled() const override
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			return !s_cover_downloader_downloading;
		}

		bool IsCancellable() const override
		{
			return true;
		}

		void SetCancellable(bool cancellable) override
		{
		}

		void SetTitle(const char* title) override
		{
		}

		void SetStatusText(const char* text) override
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			s_cover_downloader_status = text;
		}

		void SetProgressRange(u32 range) override
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			s_cover_downloader_progress_max = range;
			s_cover_downloader_progress_value = 0;
		}

		void SetProgressValue(u32 value) override
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			s_cover_downloader_progress_value = value;
		}

		void IncrementProgressValue() override
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			s_cover_downloader_progress_value++;
		}

		void SetProgressState(ProgressState state) override
		{
		}

		void DisplayError(const char* message) override
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			s_cover_downloader_status = fmt::format(FSUI_FSTR("Error: {}"), message);
			s_cover_downloader_has_error = true;
		}

		void DisplayWarning(const char* message) override
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			s_cover_downloader_status = fmt::format(FSUI_FSTR("Warning: {}"), message);
			s_cover_downloader_has_error = false;
		}

		void DisplayInformation(const char* message) override
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			s_cover_downloader_status = message;
			s_cover_downloader_has_error = false;
		}

		void DisplayDebugMessage(const char* message) override
		{
		}

		void ModalError(const char* message) override
		{
			DisplayError(message);
		}

		bool ModalConfirmation(const char* message) override
		{
			return false;
		}

		void ModalInformation(const char* message) override
		{
			DisplayInformation(message);
		}
	};

	CoverDownloaderProgressCallback callback;
	bool use_title_filenames;
	{
		std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
		use_title_filenames = s_cover_downloader_use_title_filenames;
	}
	GameList::DownloadCovers(urls, !use_title_filenames, &callback);

	{
		std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
		if (s_cover_downloader_has_error && !s_cover_downloader_status.empty())
		{
			std::string error_message = s_cover_downloader_status;
			MTGS::RunOnGSThread([error_message]() {
				ShowToast(FSUI_STR("Download Failed"), error_message, 5.0f);
			});
		}
		// We clear the cover image cache so the newly downloaded covers are picked up
		MTGS::RunOnGSThread([]() {
			s_cover_image_map.clear();
		});
		s_cover_downloader_downloading = false;
	}
}

void FullscreenUI::DrawCoverDownloaderWindow()
{
	if (!s_cover_downloader_open)
		return;

	ImGui::SetNextWindowSize(LayoutScale(700.0f, 0.0f));
	ImGui::SetNextWindowPos(
		(ImGui::GetIO().DisplaySize - LayoutScale(0.0f, ImGuiFullscreen::LAYOUT_FOOTER_HEIGHT)) * 0.5f,
		ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::OpenPopup(FSUI_ICONSTR(ICON_FA_DOWNLOAD, "Cover Downloader"));

	ImGui::PushFont(g_large_font.first, g_large_font.second);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, LayoutScale(20.0f, 20.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, LayoutScale(10.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
		LayoutScale(ImGuiFullscreen::LAYOUT_MENU_BUTTON_X_PADDING, ImGuiFullscreen::LAYOUT_MENU_BUTTON_Y_PADDING));
	ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
	ImGui::PushStyleColor(ImGuiCol_Text, UIPrimaryTextColor);
	ImGui::PushStyleColor(ImGuiCol_TitleBg, UIPrimaryDarkColor);
	ImGui::PushStyleColor(ImGuiCol_TitleBgActive, UIPrimaryColor);
	ImGui::PushStyleColor(ImGuiCol_PopupBg, UIPopupBackgroundColor);

	bool is_open = !WantsToCloseMenu();
	const u32 flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar;

	if (ImGui::BeginPopupModal(FSUI_ICONSTR(ICON_FA_DOWNLOAD, "Cover Downloader"), &is_open, flags))
	{
		ImGui::PushStyleColor(ImGuiCol_Text, UIBackgroundTextColor);
		BeginMenuButtons();
		ResetFocusHere();

		ImGui::TextWrapped("%s", FSUI_CSTR("XBSX2 can automatically download covers for games which do not currently have a cover set. We do not host any cover images, the user must provide their own source for images."));
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(8.0f));
		ImGui::TextWrapped("%s", FSUI_CSTR("Enter one or more cover image URL templates below. Variables such as ${serial} and ${title} are supported. See the Qt Cover Downloader for more information."));

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(10.0f));


		// URLs input section
		bool is_downloading;
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			is_downloading = s_cover_downloader_downloading;
		}

		{
			ImGui::TextUnformatted(FSUI_CSTR("URLs:"));
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(4.0f));

			const float text_box_height = LayoutScale(55.0f);
			ImGui::SetNextItemWidth(-1.0f);

			ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, LayoutScale(8.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, LayoutScale(12.0f, 10.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, LayoutScale(1.0f));
			ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.2f, 0.2f, 0.2f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.25f, 0.25f, 0.25f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.3f, 0.3f, 0.3f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.4f, 0.4f, 0.4f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));

			if (is_downloading)
				ImGui::BeginDisabled();
			ImGui::InputTextMultiline("##urls", s_cover_downloader_urls_buffer.data(), s_cover_downloader_urls_buffer.size(),
				ImVec2(-1.0f, text_box_height), ImGuiInputTextFlags_AllowTabInput);
			if (is_downloading)
				ImGui::EndDisabled();

			ImGui::PopStyleColor(5);
			ImGui::PopStyleVar(3);
		}

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(10.0f));

		// Use Title File Names toggle
		{
			bool use_title;
			{
				std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
				use_title = s_cover_downloader_use_title_filenames;
			}

			if (ToggleButton(FSUI_ICONSTR(ICON_FA_FILE_SIGNATURE, "Use Title File Names"),
					FSUI_CSTR("Saves covers using the game's title instead of serial number."),
					&use_title, !is_downloading))
			{
				std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
				s_cover_downloader_use_title_filenames = use_title;
			}
		}

		// Progress display
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);

			if (s_cover_downloader_downloading)
			{
				ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(10.0f));

				if (!s_cover_downloader_status.empty())
					ImGui::TextUnformatted(s_cover_downloader_status.c_str());
				else
					ImGui::TextUnformatted(FSUI_CSTR("Downloading covers..."));

				if (s_cover_downloader_progress_max > 0)
				{
					const float progress = static_cast<float>(s_cover_downloader_progress_value) /
					                       static_cast<float>(s_cover_downloader_progress_max);
					const int percent = static_cast<int>(std::round(progress * 100.0f));
					ImGui::ProgressBar(progress, ImVec2(-1.0f, LayoutScale(30.0f)), fmt::format("{}%", percent).c_str());
				}
				else
				{
					const float fraction = std::fmod(ImGui::GetTime(), 2.0f) * 0.5f;
					ImGui::ProgressBar(fraction, ImVec2(-1.0f, LayoutScale(30.0f)));
				}
			}
		}

		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + LayoutScale(20.0f));

		const bool has_urls = (s_cover_downloader_urls_buffer[0] != '\0');
		bool start_enabled;
		{
			std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
			start_enabled = !s_cover_downloader_downloading && has_urls;
		}

		if (is_downloading)
		{
			if (ActiveButton(FSUI_ICONSTR(ICON_FA_STOP, "Stop"), false))
			{
				{
					std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
					s_cover_downloader_downloading = false;
				}
				if (s_cover_downloader_thread && s_cover_downloader_thread->joinable())
					s_cover_downloader_thread->join();
				s_cover_downloader_thread.reset();
			}
		}
		else
		{
			if (ActiveButton(FSUI_ICONSTR(ICON_FA_PLAY, "Start"), false, start_enabled))
			{
				std::vector<std::string> urls;
				std::string urls_text(s_cover_downloader_urls_buffer.data());
				for (const auto& line : StringUtil::SplitString(urls_text, '\n', true))
				{
					if (!line.empty())
						urls.push_back(std::string(line));
				}

				if (s_cover_downloader_thread && s_cover_downloader_thread->joinable())
				{
					s_cover_downloader_thread->join();
					s_cover_downloader_thread.reset();
				}

				bool should_start_download = false;
				{
					std::lock_guard<std::mutex> lock(s_cover_downloader_mutex);
					if (!s_cover_downloader_downloading)
					{
						s_cover_downloader_progress_max = 0;
						s_cover_downloader_progress_value = 0;
						s_cover_downloader_status.clear();
						s_cover_downloader_has_error = false;
						s_cover_downloader_downloading = true;
						should_start_download = true;
					}
				}

				if (should_start_download)
					s_cover_downloader_thread = std::make_unique<std::thread>(CoverDownloaderThreadFunc, urls);
			}
		}

		if (ActiveButton(FSUI_ICONSTR(ICON_FA_XMARK, "Close"), false))
		{
			is_open = false;
		}

		EndMenuButtons();
		ImGui::PopStyleColor(1);

		ImGui::EndPopup();
	}
	else
	{
		is_open = false;
	}

	ImGui::PopStyleColor(4);
	ImGui::PopStyleVar(4);
	ImGui::PopFont();

	if (!is_open)
	{
		ImGui::CloseCurrentPopup();
		s_cover_downloader_open = false;
		CloseCoverDownloaderWindow();
	}
}

bool FullscreenUI::OpenAchievementsWindow()
{
	if (!VMManager::HasValidVM() || !Achievements::IsActive())
		return false;

	MTGS::RunOnGSThread([]() {
		if (!ImGuiManager::InitializeFullscreenUI())
			return;

		SwitchToAchievementsWindow();
	});

	return true;
}

bool FullscreenUI::IsAchievementsWindowOpen()
{
	return (s_current_main_window == MainWindowType::Achievements);
}

void FullscreenUI::SwitchToAchievementsWindow()
{
	if (!VMManager::HasValidVM())
		return;

	if (!Achievements::HasAchievements())
	{
		ShowToast(ICON_FA_TROPHY, FSUI_STR("This game has no achievements."));
		return;
	}

	if (!Achievements::PrepareAchievementsWindow())
		return;

	if (s_current_main_window != MainWindowType::PauseMenu)
	{
		PauseForMenuOpen(false);
		ForceKeyNavEnabled();
	}

	s_current_main_window = MainWindowType::Achievements;
	QueueResetFocus(FocusResetType::WindowChanged);
}

bool FullscreenUI::OpenLeaderboardsWindow()
{
	if (!VMManager::HasValidVM() || !Achievements::IsActive())
		return false;

	MTGS::RunOnGSThread([]() {
		if (!ImGuiManager::InitializeFullscreenUI())
			return;

		SwitchToLeaderboardsWindow();
	});

	return true;
}

bool FullscreenUI::IsLeaderboardsWindowOpen()
{
	return (s_current_main_window == MainWindowType::Leaderboards);
}

void FullscreenUI::SwitchToLeaderboardsWindow()
{
	if (!VMManager::HasValidVM())
		return;

	if (!Achievements::HasLeaderboards())
	{
		ShowToast(ICON_FA_TROPHY, FSUI_STR("This game has no leaderboards."));
		return;
	}

	if (!Achievements::PrepareLeaderboardsWindow())
		return;

	if (s_current_main_window != MainWindowType::PauseMenu)
	{
		PauseForMenuOpen(false);
		ForceKeyNavEnabled();
	}

	s_current_main_window = MainWindowType::Leaderboards;
	QueueResetFocus(FocusResetType::WindowChanged);
}

void FullscreenUI::ReportStateLoadError(const std::string& message, std::optional<s32> slot, bool backup)
{
	MTGS::RunOnGSThread([message, slot, backup]() {
		const bool prompt_on_error = Host::GetBaseBoolSettingValue("UI", "PromptOnStateLoadSaveFailure", true);
		if (!prompt_on_error || !ImGuiManager::InitializeFullscreenUI())
		{
			SaveState_ReportLoadErrorOSD(message, slot, backup);
			return;
		}

		std::string title;
		if (slot.has_value())
		{
			if (backup)
				title = fmt::format(FSUI_FSTR("Failed to Load State From Backup Slot {}"), *slot);
			else
				title = fmt::format(FSUI_FSTR("Failed to Load State From Slot {}"), *slot);
		}
		else
		{
			title = FSUI_STR("Failed to Load State");
		}

		ImGuiFullscreen::InfoMessageDialogCallback callback;
		if (VMManager::GetState() == VMState::Running)
		{
			Host::RunOnCPUThread([]() { VMManager::SetPaused(true); });
			callback = []() {
				Host::RunOnCPUThread([]() { VMManager::SetPaused(false); });
			};
		}

		ImGuiFullscreen::OpenInfoMessageDialog(
			fmt::format("{} {}", ICON_FA_TRIANGLE_EXCLAMATION, title),
			std::move(message), std::move(callback));
	});
}

void FullscreenUI::ReportStateSaveError(const std::string& message, std::optional<s32> slot)
{
	MTGS::RunOnGSThread([message, slot]() {
		const bool prompt_on_error = Host::GetBaseBoolSettingValue("UI", "PromptOnStateLoadSaveFailure", true);
		if (!prompt_on_error || !ImGuiManager::InitializeFullscreenUI())
		{
			SaveState_ReportSaveErrorOSD(message, slot);
			return;
		}

		std::string title;
		if (slot.has_value())
			title = fmt::format(FSUI_FSTR("Failed to Save State To Slot {}"), *slot);
		else
			title = FSUI_STR("Failed to Save State");

		ImGuiFullscreen::InfoMessageDialogCallback callback;
		if (VMManager::GetState() == VMState::Running)
		{
			Host::RunOnCPUThread([]() { VMManager::SetPaused(true); });
			callback = []() {
				Host::RunOnCPUThread([]() { VMManager::SetPaused(false); });
			};
		}

		ImGuiFullscreen::OpenInfoMessageDialog(
			fmt::format("{} {}", ICON_FA_TRIANGLE_EXCLAMATION, title),
			std::move(message), std::move(callback));
	});
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// Translation String Area
// To avoid having to type T_RANSLATE("FullscreenUI", ...) everywhere, we use the shorter macros in the internal
// header file, then preprocess and generate a bunch of noops here to define the strings. Sadly that means
// the view in Linguist is gonna suck, but you can search the file for the string for more context.
////////////////////////////////////////////////////////////////////////////////////////////////////////////////

#if 0
// TRANSLATION-STRING-AREA-BEGIN
TRANSLATE_NOOP("FullscreenUI", "Error");
TRANSLATE_NOOP("FullscreenUI", "Failed to apply game settings (unknown error).");
TRANSLATE_NOOP("FullscreenUI", "Could not find any CD/DVD-ROM devices. Please ensure you have a drive connected and sufficient permissions to access it.");
TRANSLATE_NOOP("FullscreenUI", "Your memory card is still saving data.\n\nWARNING: Shutting down now can IRREVERSIBLY CORRUPT YOUR MEMORY CARD.\n\nYou are strongly advised to select 'No' and let the save finish.\n\nDo you want to shutdown anyway and IRREVERSIBLY CORRUPT YOUR MEMORY CARD?");
TRANSLATE_NOOP("FullscreenUI", "No save present in this slot.");
TRANSLATE_NOOP("FullscreenUI", "No save states found.");
TRANSLATE_NOOP("FullscreenUI", "Failed to delete save state.");
TRANSLATE_NOOP("FullscreenUI", "Scanning for new games...");
TRANSLATE_NOOP("FullscreenUI", "empty title");
TRANSLATE_NOOP("FullscreenUI", "no serial");
TRANSLATE_NOOP("FullscreenUI", "Failed to copy text to clipboard.");
TRANSLATE_NOOP("FullscreenUI", "Download Failed");
TRANSLATE_NOOP("FullscreenUI", "This game has no achievements.");
TRANSLATE_NOOP("FullscreenUI", "This game has no leaderboards.");
TRANSLATE_NOOP("FullscreenUI", "Failed to Load State");
TRANSLATE_NOOP("FullscreenUI", "Failed to Save State");
TRANSLATE_NOOP("FullscreenUI", "Game List");
TRANSLATE_NOOP("FullscreenUI", "Launch a game from images scanned from your game directories.");
TRANSLATE_NOOP("FullscreenUI", "Start Game");
TRANSLATE_NOOP("FullscreenUI", "Launch a game from a file, disc, or starts the console without any disc inserted.");
TRANSLATE_NOOP("FullscreenUI", "Settings");
TRANSLATE_NOOP("FullscreenUI", "Changes settings for the application.");
TRANSLATE_NOOP("FullscreenUI", "Exit");
TRANSLATE_NOOP("FullscreenUI", "Exit the application and return to Dev Home.");
TRANSLATE_NOOP("FullscreenUI", "XBSX2 is an unofficial fork of PCSX2. Please do not go to the PCSX2 Discord or GitHub for any help with XBSX2 related issues.");
TRANSLATE_NOOP("FullscreenUI", "Start File");
TRANSLATE_NOOP("FullscreenUI", "Launch a game by selecting a file/disc image.");
TRANSLATE_NOOP("FullscreenUI", "Start Disc");
TRANSLATE_NOOP("FullscreenUI", "Start a game from a disc in your PC's DVD drive.");
TRANSLATE_NOOP("FullscreenUI", "Start BIOS");
TRANSLATE_NOOP("FullscreenUI", "Start the console without any disc inserted.");
TRANSLATE_NOOP("FullscreenUI", "Back");
TRANSLATE_NOOP("FullscreenUI", "Return to the previous menu.");
TRANSLATE_NOOP("FullscreenUI", "Exit XBSX2");
TRANSLATE_NOOP("FullscreenUI", "Completely exits the application, returning you to Dev Home.");
TRANSLATE_NOOP("FullscreenUI", "Desktop Mode");
TRANSLATE_NOOP("FullscreenUI", "Exits Big Picture mode, returning to the desktop interface.");
TRANSLATE_NOOP("FullscreenUI", "Load State");
TRANSLATE_NOOP("FullscreenUI", "Save State");
TRANSLATE_NOOP("FullscreenUI", "Load Resume State");
TRANSLATE_NOOP("FullscreenUI", "A resume save state created at %s was found.\n\nDo you want to load this save and continue?");
TRANSLATE_NOOP("FullscreenUI", "Region: ");
TRANSLATE_NOOP("FullscreenUI", "Compatibility: ");
TRANSLATE_NOOP("FullscreenUI", "No Game Selected");
TRANSLATE_NOOP("FullscreenUI", "Game List Settings");
TRANSLATE_NOOP("FullscreenUI", "Search Directories");
TRANSLATE_NOOP("FullscreenUI", "Adds a new directory to the game search list.");
TRANSLATE_NOOP("FullscreenUI", "Scanning Subdirectories");
TRANSLATE_NOOP("FullscreenUI", "Not Scanning Subdirectories");
TRANSLATE_NOOP("FullscreenUI", "List Settings");
TRANSLATE_NOOP("FullscreenUI", "Sets which view the game list will open to.");
TRANSLATE_NOOP("FullscreenUI", "Determines which field the game list will be sorted by.");
TRANSLATE_NOOP("FullscreenUI", "Reverses the game list sort order from the default (usually ascending to descending).");
TRANSLATE_NOOP("FullscreenUI", "Shows Titles for Games when in Game Grid View Mode");
TRANSLATE_NOOP("FullscreenUI", "Operations");
TRANSLATE_NOOP("FullscreenUI", "Identifies any new files added to the game directories.");
TRANSLATE_NOOP("FullscreenUI", "Forces a full rescan of all games previously identified.");
TRANSLATE_NOOP("FullscreenUI", "About XBSX2");
TRANSLATE_NOOP("FullscreenUI", "XBSX2 is a free and open-source PlayStation 2 (PS2) emulator. Its purpose is to emulate the PS2's hardware, using a combination of MIPS CPU Interpreters, Recompilers and a Virtual Machine which manages hardware states and PS2 system memory. This allows you to play PS2 games on your PC, with many additional features and benefits.");
TRANSLATE_NOOP("FullscreenUI", "PlayStation 2 and PS2 are registered trademarks of Sony Interactive Entertainment. This application is not affiliated in any way with Sony Interactive Entertainment.");
TRANSLATE_NOOP("FullscreenUI", "PCSX2 - For the base PS2 emulation with great performance");
TRANSLATE_NOOP("FullscreenUI", "SirMangler / TheRhysWyrill - For rewriting PCSX2 for UWP");
TRANSLATE_NOOP("FullscreenUI", "Rockso85 / redhood1337 / fffathur - For asset support");
TRANSLATE_NOOP("FullscreenUI", "PCSX2 can automatically download covers for games which do not currently have a cover set. We do not host any cover images, the user must provide their own source for images.");
TRANSLATE_NOOP("FullscreenUI", "Enter one or more cover image URL templates below. Variables such as ${serial} and ${title} are supported. See the Qt Cover Downloader for more information.");
TRANSLATE_NOOP("FullscreenUI", "URLs:");
TRANSLATE_NOOP("FullscreenUI", "Saves covers using the game's title instead of serial number.");
TRANSLATE_NOOP("FullscreenUI", "Downloading covers...");
TRANSLATE_NOOP("FullscreenUI", "An error occurred while deleting empty game settings:\n{}");
TRANSLATE_NOOP("FullscreenUI", "An error occurred while saving game settings:\n{}");
TRANSLATE_NOOP("FullscreenUI", "Failed to apply game settings:\n{}");
TRANSLATE_NOOP("FullscreenUI", "{} is not a valid disc image.");
TRANSLATE_NOOP("FullscreenUI", "This Session: {}");
TRANSLATE_NOOP("FullscreenUI", "All Time: {}");
TRANSLATE_NOOP("FullscreenUI", "Save Slot {0}");
TRANSLATE_NOOP("FullscreenUI", "{0} Slot {1}");
TRANSLATE_NOOP("FullscreenUI", "Saved {}");
TRANSLATE_NOOP("FullscreenUI", "{} does not exist.");
TRANSLATE_NOOP("FullscreenUI", "{} deleted.");
TRANSLATE_NOOP("FullscreenUI", "Failed to delete {}.");
TRANSLATE_NOOP("FullscreenUI", "File: {}");
TRANSLATE_NOOP("FullscreenUI", "CRC: {:08X}");
TRANSLATE_NOOP("FullscreenUI", "Time Played: {}");
TRANSLATE_NOOP("FullscreenUI", "Last Played: {}");
TRANSLATE_NOOP("FullscreenUI", "Size: {:.2f} MB");
TRANSLATE_NOOP("FullscreenUI", "Are you sure you want to reset the play time for '{}' ({})?\n\nYour current play time is {}.\n\nThis action cannot be undone.");
TRANSLATE_NOOP("FullscreenUI", "Version: {}");
TRANSLATE_NOOP("FullscreenUI", "Error: {}");
TRANSLATE_NOOP("FullscreenUI", "Warning: {}");
TRANSLATE_NOOP("FullscreenUI", "Failed to Load State From Backup Slot {}");
TRANSLATE_NOOP("FullscreenUI", "Failed to Load State From Slot {}");
TRANSLATE_NOOP("FullscreenUI", "Failed to Save State To Slot {}");
TRANSLATE_NOOP("FullscreenUI", "Game Grid");
TRANSLATE_NOOP("FullscreenUI", "Type");
TRANSLATE_NOOP("FullscreenUI", "Serial");
TRANSLATE_NOOP("FullscreenUI", "Title");
TRANSLATE_NOOP("FullscreenUI", "File Title");
TRANSLATE_NOOP("FullscreenUI", "CRC");
TRANSLATE_NOOP("FullscreenUI", "Time Played");
TRANSLATE_NOOP("FullscreenUI", "Last Played");
TRANSLATE_NOOP("FullscreenUI", "Size");
TRANSLATE_NOOP("FullscreenUI", "Change Selection");
TRANSLATE_NOOP("FullscreenUI", "Select");
TRANSLATE_NOOP("FullscreenUI", "Cancel");
TRANSLATE_NOOP("FullscreenUI", "Parent Directory");
TRANSLATE_NOOP("FullscreenUI", "Open Keyboard");
TRANSLATE_NOOP("FullscreenUI", "Enter Value");
TRANSLATE_NOOP("FullscreenUI", "About");
TRANSLATE_NOOP("FullscreenUI", "Navigate");
TRANSLATE_NOOP("FullscreenUI", "Toggle Fullscreen");
TRANSLATE_NOOP("FullscreenUI", "Load Global State");
TRANSLATE_NOOP("FullscreenUI", "Return To Game");
TRANSLATE_NOOP("FullscreenUI", "Select State");
TRANSLATE_NOOP("FullscreenUI", "Options");
TRANSLATE_NOOP("FullscreenUI", "Load/Save State");
TRANSLATE_NOOP("FullscreenUI", "Select Game");
TRANSLATE_NOOP("FullscreenUI", "Cover Downloader");
TRANSLATE_NOOP("FullscreenUI", "Refresh List");
TRANSLATE_NOOP("FullscreenUI", "Change View");
TRANSLATE_NOOP("FullscreenUI", "Launch Options");
TRANSLATE_NOOP("FullscreenUI", "Startup Error");
TRANSLATE_NOOP("FullscreenUI", "Select Disc Image");
TRANSLATE_NOOP("FullscreenUI", "Select Disc Drive");
TRANSLATE_NOOP("FullscreenUI", "WARNING: Memory Card Busy");
TRANSLATE_NOOP("FullscreenUI", "Resume Game");
TRANSLATE_NOOP("FullscreenUI", "Close Game");
TRANSLATE_NOOP("FullscreenUI", "Back To Pause Menu");
TRANSLATE_NOOP("FullscreenUI", "Exit Without Saving");
TRANSLATE_NOOP("FullscreenUI", "Leaderboards");
TRANSLATE_NOOP("FullscreenUI", "Toggle Frame Limit");
TRANSLATE_NOOP("FullscreenUI", "Game Properties");
TRANSLATE_NOOP("FullscreenUI", "Achievements");
TRANSLATE_NOOP("FullscreenUI", "Save Screenshot");
TRANSLATE_NOOP("FullscreenUI", "Switch To Software Renderer");
TRANSLATE_NOOP("FullscreenUI", "Switch To Hardware Renderer");
TRANSLATE_NOOP("FullscreenUI", "Change Disc");
TRANSLATE_NOOP("FullscreenUI", "Reset System");
TRANSLATE_NOOP("FullscreenUI", "Exit And Save State");
TRANSLATE_NOOP("FullscreenUI", "Delete Save");
TRANSLATE_NOOP("FullscreenUI", "Close Menu");
TRANSLATE_NOOP("FullscreenUI", "Default Boot");
TRANSLATE_NOOP("FullscreenUI", "Delete State");
TRANSLATE_NOOP("FullscreenUI", "Fast Boot");
TRANSLATE_NOOP("FullscreenUI", "Full Boot");
TRANSLATE_NOOP("FullscreenUI", "Reset Play Time");
TRANSLATE_NOOP("FullscreenUI", "Confirm Reset");
TRANSLATE_NOOP("FullscreenUI", "Add Search Directory");
TRANSLATE_NOOP("FullscreenUI", "Open in File Browser");
TRANSLATE_NOOP("FullscreenUI", "Disable Subdirectory Scanning");
TRANSLATE_NOOP("FullscreenUI", "Enable Subdirectory Scanning");
TRANSLATE_NOOP("FullscreenUI", "Remove From List");
TRANSLATE_NOOP("FullscreenUI", "Default View");
TRANSLATE_NOOP("FullscreenUI", "Sort By");
TRANSLATE_NOOP("FullscreenUI", "Sort Reversed");
TRANSLATE_NOOP("FullscreenUI", "Show Titles");
TRANSLATE_NOOP("FullscreenUI", "Scan For New Games");
TRANSLATE_NOOP("FullscreenUI", "Rescan All Games");
TRANSLATE_NOOP("FullscreenUI", "License");
TRANSLATE_NOOP("FullscreenUI", "Close");
TRANSLATE_NOOP("FullscreenUI", "Use Title File Names");
TRANSLATE_NOOP("FullscreenUI", "Stop");
TRANSLATE_NOOP("FullscreenUI", "Start");
// TRANSLATION-STRING-AREA-END
#endif
