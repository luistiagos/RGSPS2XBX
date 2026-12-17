// Test harness for RomDownloader (AI-assisted). Compiles the real pcsx2/RomDownloader.cpp with the stubs in
// stubs/ and runs one download against the local fault server (fault_server.py). Prints one result line:
//   RESULT status=<n> bytes_ok=<0|1> error=<errorMessage> toast=<last toast message>
// run_tests.py starts the server, runs every scenario and checks the results. Needs proper testing on Xbox.
#include "pcsx2/RomDownloader.h"
#include "pcsx2/Catalog.h"
#include "pcsx2/Host.h"
#include "pcsx2/ImGui/ImGuiFullscreen.h"

#include "common/FileSystem.h"
#include "common/Path.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>

static std::mutex s_toast_mutex;
static std::string s_last_toast;

void ImGuiFullscreen::ShowToast(std::string title, std::string message, float)
{
	std::lock_guard<std::mutex> lock(s_toast_mutex);
	std::printf("TOAST %s | %s\n", title.c_str(), message.c_str());
	s_last_toast = std::move(message);
}

void Host::ReportInfoAsync(const std::string_view title, const std::string_view message)
{
	std::printf("REPORTINFO %.*s | %.*s\n", (int)title.size(), title.data(), (int)message.size(), message.data());
}

// ---- Catalog stubs: no manifest, the job uses its own URL.
namespace Catalog
{
	Manager& Manager::GetInstance()
	{
		static Manager s_instance;
		return s_instance;
	}
	Manager::~Manager() = default;
	const Entry* Manager::FindEntryByFileName(const std::string_view) const { return nullptr; }
	const Group* Manager::FindGroupByGroupKey(const std::string_view) const { return nullptr; }
	void Manager::UpdateDownloadProgress(const std::string_view, bool, bool, float, u64, u64) {}
	void Manager::MarkDownloaded(const std::string_view, const std::string_view, s64) {}
	void Manager::RescanLocalRoms() {}

	namespace Parser
	{
		static bool EndsWithI(std::string_view s, std::string_view suffix)
		{
			if (s.size() < suffix.size())
				return false;
			for (size_t i = 0; i < suffix.size(); i++)
			{
				if (std::tolower((unsigned char)s[s.size() - suffix.size() + i]) != suffix[i])
					return false;
			}
			return true;
		}
		std::string StripExtension(const std::string_view name)
		{
			const size_t pos = name.rfind('.');
			return std::string(pos == std::string_view::npos ? name : name.substr(0, pos));
		}
		std::string BaseTitle(const std::string_view fileName) { return StripExtension(fileName); }
		std::string GroupKey(const std::string_view fileName) { return StripExtension(fileName); }
		bool IsSupportedFormat(const std::string_view f) { return EndsWithI(f, ".chd") || EndsWithI(f, ".iso"); }
		bool IsArchiveUrl(const std::string_view u) { return EndsWithI(u, ".zip") || EndsWithI(u, ".7z") || EndsWithI(u, ".rar"); }
	} // namespace Parser
} // namespace Catalog

// Same generator as fault_server.py
static u8 ExpectedByte(u64 i) { return static_cast<u8>((i * 7 + 3) & 0xFF); }

static bool CheckFile(const std::string& path, u64 size)
{
	FILE* fp = FileSystem::OpenCFile(path.c_str(), "rb");
	if (!fp)
		return false;
	std::vector<u8> buf(1 << 20);
	u64 pos = 0;
	bool ok = true;
	size_t n;
	while (ok && (n = std::fread(buf.data(), 1, buf.size(), fp)) > 0)
	{
		for (size_t i = 0; i < n; i++)
		{
			if (buf[i] != ExpectedByte(pos + i))
			{
				ok = false;
				break;
			}
		}
		pos += n;
	}
	std::fclose(fp);
	return ok && pos == size;
}

// harness <url> <dest_dir> <expected_size> [--pre-part-full] [--pause-after-ms N --pause-ms M]
int main(int argc, char** argv)
{
	if (argc < 4)
		return 2;
	const std::string url = argv[1];
	// common's recursive CreateDirectoryPath splits on '\' only, like the paths the app builds.
	std::string dest = argv[2];
	std::replace(dest.begin(), dest.end(), '/', '\\');
	const u64 size = std::strtoull(argv[3], nullptr, 10);
	bool pre_part_full = false;
	int pause_after_ms = -1, pause_ms = 0;
	for (int i = 4; i < argc; i++)
	{
		const std::string a = argv[i];
		if (a == "--pre-part-full")
			pre_part_full = true;
		else if (a == "--pause-after-ms" && i + 1 < argc)
			pause_after_ms = std::atoi(argv[++i]);
		else if (a == "--pause-ms" && i + 1 < argc)
			pause_ms = std::atoi(argv[++i]);
	}

	FileSystem::EnsureDirectoryExists(dest.c_str(), true);
	const std::string file_name = "Test Game (USA).chd";
	const std::string final_path = Path::Combine(dest, file_name);
	const std::string part_path = final_path + ".part";
	FileSystem::DeleteFilePath(final_path.c_str());
	FileSystem::DeleteFilePath(part_path.c_str());
	if (pre_part_full)
	{
		FILE* fp = FileSystem::OpenCFile(part_path.c_str(), "wb");
		for (u64 i = 0; i < size; i++)
			std::fputc(ExpectedByte(i), fp);
		std::fclose(fp);
	}

	Catalog::Entry entry;
	entry.fileName = "ps2/" + file_name;
	entry.title = "Test Game";
	entry.downloadUrl = url;

	auto& mgr = RomDownloader::Manager::GetInstance();
	mgr.Initialize();
	mgr.EnqueueDownload(entry, dest);

	const auto start = std::chrono::steady_clock::now();
	bool paused_once = false;
	RomDownloader::Job final_job;
	bool done = false;
	while (!done)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
		if (pause_after_ms >= 0 && !paused_once && elapsed >= pause_after_ms)
		{
			paused_once = true;
			std::printf("HARNESS pause\n");
			mgr.PauseCurrentDownload();
			std::this_thread::sleep_for(std::chrono::milliseconds(pause_ms));
			std::printf("HARNESS resume\n");
			mgr.ResumeCurrentDownload();
		}
		for (const RomDownloader::Job& j : mgr.GetAllJobs())
		{
			if (j.IsCompleted() || j.IsFailed() || j.IsCancelled())
			{
				final_job = j;
				done = true;
			}
		}
		if (elapsed > 180000)
		{
			std::printf("RESULT status=timeout\n");
			mgr.Shutdown();
			return 1;
		}
	}
	mgr.Shutdown();

	std::string toast;
	{
		std::lock_guard<std::mutex> lock(s_toast_mutex);
		toast = s_last_toast;
	}
	const bool bytes_ok = final_job.IsCompleted() && CheckFile(final_path, size);
	std::printf("RESULT status=%d bytes_ok=%d retries=%u error=%s toast=%s\n", static_cast<int>(final_job.status), bytes_ok ? 1 : 0,
		final_job.retryCount, final_job.errorMessage.c_str(), toast.c_str());
	std::fflush(stdout);
	return 0;
}
