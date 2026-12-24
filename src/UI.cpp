#include "UI.h"
#include "Renderer.h"
#include "Core.h"
#include "AutoStart.h"

#include "imgui.h"
#include "imgui-SFML.h"

#include <cstdio>

UI::UI(Core& core) :
	core(core), osc(core.GetOSC())
{
}

void UI::DisplayTooltip(const char* desc)
{
	ImGui::SameLine();
	ImGui::TextDisabled("(?)");
	if (ImGui::IsItemHovered())
	{
		ImGui::BeginTooltip();
		ImGui::PushTextWrapPos(Renderer::WINDOW_WIDTH - 10);
		ImGui::TextUnformatted(desc);
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}
}

void UI::Render()
{
	static ImGuiWindowFlags flags =
		ImGuiWindowFlags_NoDecoration |
		ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoSavedSettings;

	auto settingsLock = core.LockSettings();

	ImGui::SetNextWindowSize(ImVec2(Renderer::WINDOW_WIDTH, Renderer::WINDOW_HEIGHT));
	ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));
	ImGui::Begin("Window", 0, flags);

	float textWidth = ImGui::CalcTextSize("Shell Protector OSC 1.7").x;
	float windowWidth = ImGui::GetWindowWidth();
	float centerPosX = (windowWidth - textWidth) * 0.5f;
	ImGui::SetCursorPosX(centerPosX);
	ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 255, 0, 255));
	ImGui::Text("Shell Protector OSC 1.8");
	ImGui::PopStyleColor();
	ImGui::Separator();

	ImGui::Text("Password");
	ImGui::SameLine();

	ImGui::SetNextItemWidth(150);
	ImGui::InputText("##Password", core.password, sizeof(core.password), ImGuiInputTextFlags_Password);

	ImGui::Spacing();
	ImGui::SetNextItemWidth(50);
	ImGui::InputInt("OSC port", &core.port, 0);
	ImGui::Spacing();

	ImGui::Text("Save Option");
	ImGui::SameLine();
	ImGui::Checkbox("##save", &core.bSave);

	ImGui::Text("Start & Hide window on start");
	ImGui::SameLine();
	ImGui::Checkbox("##bStartAndHide", &core.bStartAndHide);

#if _WIN32
	ImGui::Text("Run on Windows startup");
#else
	ImGui::Text("Run on login");
#endif
	ImGui::SameLine();
	if (ImGui::Checkbox("##bAutoStart", &core.bAutoStart))
	{
		if (!AutoStart::SetEnabled(core.bAutoStart))
		{
			osc.AddLog("Failed to change the startup entry");
			core.bAutoStart = !core.bAutoStart;
		}
	}

	if (core.IsStarting())
	{
		if (core.IsTestingGestureManager())
			ImGui::Text("Gesture Manager: All avatars (%d salts)", core.GetProtectedAvatarCount());
		else if (core.sendToAll)
			ImGui::Text("All avatars (%d salts)", core.GetProtectedAvatarCount());
		else
			ImGui::Text("OSCQuery: %s", core.queryStatus.c_str());
	}

	ImGui::SetNextItemWidth(100);
	if (!core.IsStarting())
	{
		if (ImGui::Button("Start!"))
		{
			core.StartOSC();
		}
	}
	else
	{
		if (ImGui::Button("Stop"))
			core.StopOSC();
	}

	if (core.HasTray() && ImGui::Button("Hide window"))
		core.bHideWindow = true;

	ImGui::BeginDisabled(core.IsTestingGestureManager());
	if (ImGui::Button("Gesture Manager Test"))
		core.StartGestureManagerTest();
	ImGui::EndDisabled();
	DisplayTooltip("Send to all avatars on the configured OSC port until you press Stop. This does not change your saved settings.");

	ImGui::SetCursorPosY(Renderer::WINDOW_HEIGHT - 30);
	if (ImGui::Button("Logs"))
		core.bShowLog = true;
	ImGui::SameLine();
	if (ImGui::Button("Advanced"))
		core.bShowAdvanced = true;
	ImGui::End();
}

void UI::RenderAdvanced()
{
	static ImGuiWindowFlags flags =
		ImGuiWindowFlags_NoDecoration |
		ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoSavedSettings;

	auto settingsLock = core.LockSettings();

	ImGui::SetNextWindowSize(ImVec2(Renderer::WINDOW_WIDTH, Renderer::WINDOW_HEIGHT));
	ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));

	ImGui::Begin("Advanced", 0, flags);
	if (ImGui::Button("Back"))
	{
		ImGui::End();
		core.bShowAdvanced = false;
		return;
	}
	ImGui::Separator();

	ImGui::Text("OSC IP");
	DisplayTooltip("The address to send OSC data to. Change it only if VRChat runs on another device, such as a standalone Quest on the same network.");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(130);
	ImGui::InputText("##OSC IP", core.ip, sizeof(core.ip), ImGuiInputTextFlags_CharsNoBlank);
	ImGui::SameLine();
	if (ImGui::Button("Reset"))
		std::snprintf(core.ip, sizeof(core.ip), "%s", "127.0.0.1");

	ImGui::Text("Refresh rate(ms)");
	DisplayTooltip("The wait time before sending the next OSC data. If you can't decrypt when viewed by other users, try increasing this value.");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(50);
	ImGui::InputInt("##Refresh rate", &core.refreshRate, 0, 0);

	ImGui::Checkbox("Send to all avatars", &core.sendToAll);
	DisplayTooltip("Use the original sender for Gesture Manager or if OSCQuery is unavailable. Sends every known salt and the legacy protocol.");
	if (!core.sendToAll)
	{
		ImGui::Text("OSCQuery port");
		DisplayTooltip("Leave at 0 for automatic discovery. Only set this if you know the HTTP port of VRChat's OSCQuery service.");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(65);
		ImGui::InputInt("##QueryPort", &core.queryPort, 0, 0);
	}

	ImGui::Text("Parameter-multiplexing");
	DisplayTooltip("Used only by Send to all avatars for ShellProtector 2.7 or earlier. OSCQuery detects the protocol automatically.");
	ImGui::SameLine();
	ImGui::Checkbox("##bParameterMultiplexing", &core.bParameterMultiplexing);

	ImGui::End();
}

void UI::RenderLog()
{
	static ImGuiWindowFlags flags =
		ImGuiWindowFlags_NoDecoration |
		ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoSavedSettings;

	ImGui::SetNextWindowSize(ImVec2(Renderer::WINDOW_WIDTH, Renderer::WINDOW_HEIGHT));
	ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));

	ImGui::Begin("Log", 0, flags);
	if (ImGui::Button("Back"))
	{
		ImGui::End();
		core.bShowLog = false;
		return;
	}
	ImGui::SameLine();
	if (ImGui::Button("Clear"))
		osc.ClearLogs();
	ImGui::SameLine();
	if (ImGui::Button("Lock"))
		osc.bLogLock = !osc.bLogLock;
	ImGui::SameLine();
	ImGui::SetNextItemWidth(100);
	int maxLog = osc.maxLog;
	if (ImGui::InputInt("Max", &maxLog, 0, 0))
		osc.maxLog = maxLog < 1 ? 1 : maxLog;

	ImGui::Separator();
	ImGui::BeginChild("Scrolling", ImVec2(0.f, 0.f), true, ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_HorizontalScrollbar);

	for (auto& log : osc.GetLogs())
	{
		ImGui::TextUnformatted(log.c_str());
		ImGui::Spacing();
	}
	ImGui::EndChild();
	ImGui::End();
}
