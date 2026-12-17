// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "pcsx2/RomDownloader.h"
#include "pcsx2/Catalog.h"
#include "pcsx2/Config.h"
#include "pcsx2/GameList.h"
#include "pcsx2/Host.h"
#include "pcsx2/VMManager.h"
#include "pcsx2/ImGui/ImGuiFullscreen.h"

#include "common/Assertions.h"
#include "common/Console.h"
#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"
#include "common/RedtapeWindows.h"
#include "common/StringUtil.h"
#include "common/Timer.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <iterator>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace RomDownloader
{
	Manager::Manager() = default;

	Manager::~Manager()
	{
		Shutdown();
	}

	Manager& Manager::GetInstance()
	{
		static Manager s_instance;
		return s_instance;
	}

	void Manager::Initialize()
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		if (m_worker_thread && m_worker_thread->joinable())
			return;

		m_stop_requested = false;
		m_pause_requested = false;
		m_cancel_requested = false;

		m_worker_thread = std::make_unique<std::thread>(&Manager::WorkerThreadFunc, this);
		Console.WriteLn("RomDownloader: Initialized streaming download manager");
	}

	void Manager::Shutdown()
	{
		{
			std::lock_guard<std::recursive_mutex> lock(m_mutex);
			m_stop_requested = true;
			m_cancel_requested = true;
		}

		if (m_worker_thread && m_worker_thread->joinable())
		{
			m_worker_thread->join();
			m_worker_thread.reset();
		}

		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		m_current_job.reset();
		m_queue.clear();
	}

	bool Manager::EnqueueDownload(const Catalog::Entry& entry, const std::string& destinationFolder)
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);

		// Prevent duplicate queuing of the same filename
		if (IsGameDownloading(entry.fileName))
		{
			Console.Warning("RomDownloader: '%s' is already in download queue", entry.fileName.c_str());
			return false;
		}

		std::string targetDir = destinationFolder;
		if (targetDir.empty())
		{
			if (!EmuFolders::Roms.empty())
				targetDir = EmuFolders::Roms;
			else
				targetDir = Path::Combine(EmuFolders::DataRoot, "roms");
		}

		FileSystem::EnsureDirectoryExists(targetDir.c_str(), true);

		// Sanitize file name to avoid nested path issues
		const std::string cleanFileName(Path::GetFileName(entry.fileName));

		// Remove any previous finished/failed history entry for this item before re-queuing
		m_history.erase(
			std::remove_if(m_history.begin(), m_history.end(),
				[&](const Job& h) { return h.fileName == cleanFileName || h.catalogFileName == entry.fileName; }),
			m_history.end());

		Job job;
		job.fileName = cleanFileName;
		job.catalogFileName = entry.fileName;
		job.groupKey = entry.groupKey.empty() ? Catalog::Parser::GroupKey(cleanFileName) : entry.groupKey;
		job.title = entry.title.empty() ? Catalog::Parser::BaseTitle(cleanFileName) : entry.title;
		job.directUrl = entry.downloadUrl;
		job.sourceEntry = entry;
		job.destinationFolder = targetDir;
		job.finalPath = Path::Combine(targetDir, cleanFileName);
		job.partPath = Path::Combine(targetDir, cleanFileName + ".part");
		job.status = DownloadStatus::Queued;
		job.statusMessage = "Na fila de download...";

		// Mark active in catalog immediately for responsive UI
		Catalog::Manager::GetInstance().UpdateDownloadProgress(job.catalogFileName, true, false, 0.0f, 0, 0);

		m_queue.push_back(std::move(job));
		Console.WriteLn("RomDownloader: Queued '%s' for download to '%s'", cleanFileName.c_str(), targetDir.c_str());
		return true;
	}

	void Manager::PauseCurrentDownload()
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		m_pause_requested = true;
		if (m_current_job)
		{
			m_current_job->status = DownloadStatus::Paused;
			m_current_job->statusMessage = "Pausado.";
			m_current_job->speedBytesPerSec = 0;
			const std::string& cat_key = m_current_job->catalogFileName.empty() ? m_current_job->fileName : m_current_job->catalogFileName;
			Catalog::Manager::GetInstance().UpdateDownloadProgress(
				cat_key, true, true, m_current_job->progress, m_current_job->downloadedBytes, m_current_job->totalBytes);
		}
	}

	void Manager::ResumeCurrentDownload()
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		m_pause_requested = false;
		m_paused_by_vm = false;
		if (m_current_job && m_current_job->status == DownloadStatus::Paused)
		{
			m_current_job->status = DownloadStatus::Downloading;
			m_current_job->statusMessage = "Retomando download...";
			const std::string& cat_key = m_current_job->catalogFileName.empty() ? m_current_job->fileName : m_current_job->catalogFileName;
			Catalog::Manager::GetInstance().UpdateDownloadProgress(
				cat_key, true, false, m_current_job->progress, m_current_job->downloadedBytes, m_current_job->totalBytes);
		}
	}

	void Manager::CancelDownload(const std::string_view fileName)
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);

		// If cancelling specific queued or history job
		if (!fileName.empty())
		{
			for (auto it = m_queue.begin(); it != m_queue.end(); ++it)
			{
				if (it->fileName == fileName || it->catalogFileName == fileName)
				{
					const std::string cat_key = it->catalogFileName.empty() ? it->fileName : it->catalogFileName;
					Catalog::Manager::GetInstance().UpdateDownloadProgress(cat_key, false, false, 0.0f, 0, 0);
					m_queue.erase(it);
					Console.WriteLn("RomDownloader: Removed '%s' from download queue", std::string(fileName).c_str());
					return;
				}
			}

			for (auto it = m_history.begin(); it != m_history.end(); ++it)
			{
				if (it->fileName == fileName || it->catalogFileName == fileName)
				{
					m_history.erase(it);
					return;
				}
			}
		}

		// Cancelling current active download
		if (m_current_job && (fileName.empty() || m_current_job->fileName == fileName || m_current_job->catalogFileName == fileName))
		{
			if (m_current_job->status == DownloadStatus::Cancelled)
			{
				m_current_job->dismissed = true;
				return;
			}
			m_cancel_requested = true;
			m_pause_requested = false;
			m_current_job->status = DownloadStatus::Cancelled;
			m_current_job->statusMessage = "Download cancelado.";
			const std::string& cat_key = m_current_job->catalogFileName.empty() ? m_current_job->fileName : m_current_job->catalogFileName;
			Catalog::Manager::GetInstance().UpdateDownloadProgress(cat_key, false, false, 0.0f, 0, 0);
			Console.WriteLn("RomDownloader: Cancel requested for active download '%s'", m_current_job->fileName.c_str());
		}
	}

	bool Manager::RetryDownload(const std::string_view fileName)
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		for (auto it = m_history.begin(); it != m_history.end(); ++it)
		{
			if (it->fileName == fileName || it->catalogFileName == fileName)
			{
				Catalog::Entry entry = it->sourceEntry;
				std::string dest = it->destinationFolder;
				if (entry.fileName.empty())
					entry.fileName = it->catalogFileName.empty() ? it->fileName : it->catalogFileName;
				if (entry.title.empty())
					entry.title = it->title;
				if (entry.groupKey.empty())
					entry.groupKey = it->groupKey;
				if (entry.downloadUrl.empty())
					entry.downloadUrl = it->directUrl;
				m_history.erase(it);
				return EnqueueDownload(entry, dest);
			}
		}
		return false;
	}

	void Manager::RemoveJob(const std::string_view fileName)
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		if (fileName.empty())
			return;

		for (auto it = m_queue.begin(); it != m_queue.end(); ++it)
		{
			if (it->fileName == fileName || it->catalogFileName == fileName)
			{
				const std::string cat_key = it->catalogFileName.empty() ? it->fileName : it->catalogFileName;
				Catalog::Manager::GetInstance().UpdateDownloadProgress(cat_key, false, false, 0.0f, 0, 0);
				m_queue.erase(it);
				return;
			}
		}

		m_history.erase(
			std::remove_if(m_history.begin(), m_history.end(),
				[&](const Job& h) { return h.fileName == fileName || h.catalogFileName == fileName; }),
			m_history.end());

		if (m_current_job && (m_current_job->fileName == fileName || m_current_job->catalogFileName == fileName))
		{
			if (m_current_job->status != DownloadStatus::Cancelled &&
				m_current_job->status != DownloadStatus::Completed &&
				m_current_job->status != DownloadStatus::Failed)
			{
				m_cancel_requested = true;
				m_pause_requested = false;
				m_current_job->status = DownloadStatus::Cancelled;
				const std::string& cat_key = m_current_job->catalogFileName.empty() ? m_current_job->fileName : m_current_job->catalogFileName;
				Catalog::Manager::GetInstance().UpdateDownloadProgress(cat_key, false, false, 0.0f, 0, 0);
			}
			m_current_job->dismissed = true;
		}
	}

	void Manager::ClearFinishedJobs()
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		m_history.clear();
		if (m_current_job && (m_current_job->status == DownloadStatus::Cancelled ||
							  m_current_job->status == DownloadStatus::Completed ||
							  m_current_job->status == DownloadStatus::Failed))
		{
			m_current_job->dismissed = true;
		}
	}

	bool Manager::HasActiveDownloads() const
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		const bool cur_active = m_current_job && !m_current_job->dismissed && m_current_job->status != DownloadStatus::Cancelled;
		return cur_active || !m_queue.empty();
	}

	bool Manager::IsGameDownloading(const std::string_view fileName) const
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		if (m_current_job && !m_current_job->dismissed && m_current_job->status != DownloadStatus::Cancelled &&
			(m_current_job->fileName == fileName || m_current_job->catalogFileName == fileName))
		{
			return true;
		}

		for (const auto& job : m_queue)
		{
			if (job.fileName == fileName || job.catalogFileName == fileName)
				return true;
		}
		return false;
	}

	bool Manager::IsGamePaused(const std::string_view fileName) const
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		if (m_current_job && !m_current_job->dismissed &&
			(m_current_job->fileName == fileName || m_current_job->catalogFileName == fileName))
		{
			return (m_current_job->status == DownloadStatus::Paused);
		}

		return false;
	}

	bool Manager::GetCurrentJob(Job* out_job) const
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		if (!m_current_job || m_current_job->dismissed || m_current_job->status == DownloadStatus::Cancelled)
			return false;

		if (out_job)
			*out_job = *m_current_job;
		return true;
	}

	bool Manager::GetJob(const std::string_view fileName, Job* out_job) const
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		if (!out_job)
			return false;

		if (m_current_job && !m_current_job->dismissed && m_current_job->status != DownloadStatus::Cancelled &&
			(m_current_job->fileName == fileName || m_current_job->catalogFileName == fileName))
		{
			*out_job = *m_current_job;
			return true;
		}

		for (const auto& job : m_queue)
		{
			if (job.fileName == fileName || job.catalogFileName == fileName)
			{
				*out_job = job;
				return true;
			}
		}

		return false;
	}

	size_t Manager::GetQueueCount() const
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		return m_queue.size();
	}

	size_t Manager::GetActiveAndQueuedCount() const
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		const size_t cur_active = (m_current_job && !m_current_job->dismissed && m_current_job->status != DownloadStatus::Cancelled) ? 1 : 0;
		return cur_active + m_queue.size();
	}

	std::vector<Job> Manager::GetQueueJobs() const
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		return std::vector<Job>(m_queue.begin(), m_queue.end());
	}

	std::vector<Job> Manager::GetAllJobs() const
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		std::vector<Job> all;
		const bool show_cur = m_current_job && !m_current_job->dismissed;
		all.reserve((show_cur ? 1 : 0) + m_queue.size() + m_history.size());
		if (show_cur)
			all.push_back(*m_current_job);
		for (const auto& j : m_queue)
			all.push_back(j);
		for (const auto& h : m_history)
			all.push_back(h);
		return all;
	}

	void Manager::OnVMStarting()
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		// Auto-pause background downloads when emulation begins to reserve 100% CPU/GPU and I/O
		if (m_current_job && !m_pause_requested)
		{
			m_paused_by_vm = true;
			PauseCurrentDownload();
		}
	}

	void Manager::OnVMDestroyed()
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		// Auto-resume background download when user returns to frontend (only if paused by VM)
		if (m_paused_by_vm)
		{
			m_paused_by_vm = false;
			ResumeCurrentDownload();
		}
	}

	std::vector<std::string> Manager::ResolveSources(const Catalog::Entry& entry)
	{
		std::vector<std::string> sources;

		auto add_unique = [&sources](std::string url) {
			if (!url.empty() && std::find(sources.begin(), sources.end(), url) == sources.end())
				sources.push_back(std::move(url));
		};

		// 1. Direct manifest URL if present and meets strict .chd / .iso format filter
		if (!entry.downloadUrl.empty())
		{
			if (Catalog::Parser::IsSupportedFormat(entry.downloadUrl) && !Catalog::Parser::IsArchiveUrl(entry.downloadUrl))
			{
				add_unique(entry.downloadUrl);
			}
		}

		// 2. If this specific variant doesn't have a direct URL, check if another variant
		// in the same catalog group (e.g. USA release or base version) has an active download mirror
		// (needs proper testing)
		if (sources.empty() && !entry.groupKey.empty())
		{
			const Catalog::Group* grp = Catalog::Manager::GetInstance().FindGroupByGroupKey(entry.groupKey);
			if (grp)
			{
				for (const auto& variant : grp->variants)
				{
					if (!variant.downloadUrl.empty() &&
						Catalog::Parser::IsSupportedFormat(variant.downloadUrl) &&
						!Catalog::Parser::IsArchiveUrl(variant.downloadUrl))
					{
						add_unique(variant.downloadUrl);
						break;
					}
				}
			}
		}

		return sources;
	}

	bool Manager::CheckFreeSpace(const std::string& destinationFolder, u64 requiredBytes, std::string* out_error)
	{
#ifdef _WIN32
		std::wstring wpath = FileSystem::GetWin32Path(destinationFolder);
		ULARGE_INTEGER freeBytesAvailableToCaller = {};
		ULARGE_INTEGER totalNumberOfBytes = {};
		ULARGE_INTEGER totalNumberOfFreeBytes = {};

		if (GetDiskFreeSpaceExW(wpath.c_str(), &freeBytesAvailableToCaller, &totalNumberOfBytes, &totalNumberOfFreeBytes))
		{
			// Require file size + 200 MB safety margin
			const u64 safetyMargin = 200ULL * 1024ULL * 1024ULL;
			const u64 needed = requiredBytes + safetyMargin;

			if (freeBytesAvailableToCaller.QuadPart < needed)
			{
				const double needGB = static_cast<double>(requiredBytes) / (1024.0 * 1024.0 * 1024.0);
				const double freeGB = static_cast<double>(freeBytesAvailableToCaller.QuadPart) / (1024.0 * 1024.0 * 1024.0);
				if (out_error)
				{
					*out_error = fmt::format(
						"Espaço insuficiente no armazenamento. O jogo necessita de {:.2f} GB, mas há apenas {:.2f} GB disponíveis. "
						"Exclua outros jogos na aba Salvos para liberar espaço.",
						needGB, freeGB);
				}
				return false;
			}
			return true;
		}
#endif
		return true;
	}

	void Manager::SyncJobUi(const Job& j)
	{
		std::lock_guard<std::recursive_mutex> lock(m_mutex);
		if (m_current_job)
		{
			const bool keep_dismissed = m_current_job->dismissed;
			const bool was_cancelled = (m_current_job->status == DownloadStatus::Cancelled) && m_cancel_requested;
			*m_current_job = j;
			m_current_job->dismissed = keep_dismissed;
			if (was_cancelled)
			{
				m_current_job->status = DownloadStatus::Cancelled;
				m_current_job->statusMessage = "Download cancelado.";
			}
			else if (m_pause_requested && m_current_job->status == DownloadStatus::Downloading)
			{
				m_current_job->status = DownloadStatus::Paused;
				m_current_job->statusMessage = "Pausado.";
				m_current_job->speedBytesPerSec = 0;
			}
		}
		const std::string& cat_key = j.catalogFileName.empty() ? j.fileName : j.catalogFileName;
		const bool effective_paused = (j.status == DownloadStatus::Paused) ||
									  (m_pause_requested && j.status == DownloadStatus::Downloading);
		const bool active = !(m_cancel_requested || (m_current_job && m_current_job->status == DownloadStatus::Cancelled)) &&
							(j.status == DownloadStatus::Downloading || j.status == DownloadStatus::Paused ||
							 j.status == DownloadStatus::Resolving || j.status == DownloadStatus::CheckingSpace);
		Catalog::Manager::GetInstance().UpdateDownloadProgress(
			cat_key, active, effective_paused, j.progress, j.downloadedBytes, j.totalBytes);
	}

	void Manager::WorkerThreadFunc()
	{
		while (!m_stop_requested)
		{
			std::unique_ptr<Job> next_job;
			{
				std::lock_guard<std::recursive_mutex> lock(m_mutex);
				if (!m_queue.empty())
				{
					next_job = std::make_unique<Job>(std::move(m_queue.front()));
					m_queue.pop_front();
					m_current_job = std::make_unique<Job>(*next_job);
					m_cancel_requested = false;
					if (!m_paused_by_vm)
						m_pause_requested = false;
				}
			}

			if (!next_job)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(150));
				continue;
			}

			ProcessJob(*next_job);
			{
				std::lock_guard<std::recursive_mutex> lock(m_mutex);
				const bool was_dismissed = m_current_job && m_current_job->dismissed;
				if (!was_dismissed &&
					(next_job->status == DownloadStatus::Completed ||
					 next_job->status == DownloadStatus::Failed ||
					 next_job->status == DownloadStatus::Cancelled))
				{
					m_history.erase(
						std::remove_if(m_history.begin(), m_history.end(),
							[&](const Job& h) { return h.fileName == next_job->fileName; }),
						m_history.end());
					m_history.insert(m_history.begin(), *next_job);
					if (m_history.size() > 50)
						m_history.resize(50);
				}
				m_current_job.reset();
			}
		}
	}

	namespace
	{
		// Client-facing texts follow the RetroBatNew standard (superficie-de-usuario.md 4.1, 2026-12-14):
		// one lay sentence for any link/server/network failure, own text only for what the client can fix
		// on the console. Host, URL and error codes go only to the log.
		constexpr const char* MSG_DOWNLOAD_FAILED = "Não foi possível fazer o download, tente novamente mais tarde.";
		constexpr const char* MSG_WRITE_FAILED =
			"Não foi possível gravar o jogo no armazenamento do console. Libere espaço e tente novamente.";
		constexpr const char* MSG_SAVE_FAILED = "O jogo foi baixado, mas não pôde ser salvo no armazenamento. Tente novamente.";

		// Waits between attempts that downloaded nothing. Any attempt that adds bytes to the .part resets the count,
		// so a long download survives several drops. Needs proper testing on console networks.
		constexpr u32 RETRY_DELAYS_MS[] = {2000, 5000, 10000, 20000};
		constexpr u32 MAX_ATTEMPTS_WITHOUT_PROGRESS = 5;

		s64 GetPartSize(const std::string& path)
		{
			if (!FileSystem::FileExists(path.c_str()))
				return 0;
			return std::max<s64>(FileSystem::GetPathFileSize(path.c_str()), 0);
		}
	} // namespace

	bool Manager::ProcessJob(Job& job)
	{
		job.status = DownloadStatus::Resolving;
		job.statusMessage = "Resolvendo fontes de download...";
		job.errorMessage.clear();
		job.technicalError.clear();
		SyncJobUi(job);

		Catalog::Entry entry_snapshot;
		const std::string& lookup_key = job.catalogFileName.empty() ? job.fileName : job.catalogFileName;
		const Catalog::Entry* cat_entry = Catalog::Manager::GetInstance().FindEntryByFileName(lookup_key);
		if (cat_entry)
		{
			entry_snapshot = *cat_entry;
		}
		else
		{
			entry_snapshot.fileName = lookup_key;
			entry_snapshot.title = job.title;
			entry_snapshot.groupKey = job.groupKey;
			entry_snapshot.downloadUrl = job.directUrl;
		}

		const auto fail_with_toast = [&job, this]() {
			job.status = DownloadStatus::Failed;
			job.speedBytesPerSec = 0;
			if (job.errorMessage.empty())
				job.errorMessage = MSG_DOWNLOAD_FAILED;
			job.statusMessage = job.errorMessage;
			SyncJobUi(job);
			Console.Error("RomDownloader: motivo tecnico da falha final de '%s': %s", job.fileName.c_str(),
				job.technicalError.empty() ? "(sem detalhe)" : job.technicalError.c_str());
			ImGuiFullscreen::ShowToast(
				ICON_FA_TRIANGLE_EXCLAMATION " Falha no Download",
				fmt::format("{}: {}", job.title, job.errorMessage),
				8.0f);
		};

		std::vector<std::string> sources = ResolveSources(entry_snapshot);
		if (sources.empty())
		{
			job.technicalError = "no supported (.chd/.iso, non-archive) download URL for this entry";
			fail_with_toast();
			return false;
		}

		bool download_succeeded = false;
		bool fatal = false;
		for (const auto& sourceUrl : sources)
		{
			if (m_stop_requested || m_cancel_requested)
				break;

			// Strict V1 rule: discard any archive links
			if (Catalog::Parser::IsArchiveUrl(sourceUrl))
				continue;

			job.activeUrl = sourceUrl;
			u32 attempts_without_progress = 0;
			while (!m_stop_requested && !m_cancel_requested)
			{
				Console.WriteLn("RomDownloader: Attempting download source '%s'", sourceUrl.c_str());
				const s64 part_before = GetPartSize(job.partPath);
				const AttemptResult result = PerformStreamingDownload(job, sourceUrl);

				if (result == AttemptResult::Completed)
				{
					download_succeeded = true;
					break;
				}
				if (result == AttemptResult::Stopped)
					break;
				if (result == AttemptResult::Fatal)
				{
					fatal = true;
					break;
				}
				if (result == AttemptResult::Paused)
				{
					// The connection is already closed: a server drops an idle one after ~1 minute, which used to
					// fail the download on resume. Wait here and reconnect from the .part afterwards.
					while (m_pause_requested && !m_stop_requested && !m_cancel_requested)
						std::this_thread::sleep_for(std::chrono::milliseconds(200));
					if (m_stop_requested || m_cancel_requested)
						break;
					job.status = DownloadStatus::Downloading;
					job.statusMessage = "Retomando download...";
					SyncJobUi(job);
					attempts_without_progress = 0;
					continue;
				}

				// AttemptResult::Retryable
				const bool progressed = GetPartSize(job.partPath) > part_before;
				attempts_without_progress = progressed ? 0 : (attempts_without_progress + 1);
				Console.Warning("RomDownloader: Attempt for '%s' failed (%s); %u attempt(s) in a row without progress",
					job.fileName.c_str(), job.technicalError.c_str(), attempts_without_progress);
				if (attempts_without_progress >= MAX_ATTEMPTS_WITHOUT_PROGRESS)
					break;

				job.retryCount++;
				const u32 delay_ms = progressed ? 0 :
					RETRY_DELAYS_MS[std::min<size_t>(attempts_without_progress - 1, std::size(RETRY_DELAYS_MS) - 1)];
				job.status = DownloadStatus::Downloading;
				job.speedBytesPerSec = 0;
				job.statusMessage = "Reconectando...";
				SyncJobUi(job);
				for (u32 waited = 0; waited < delay_ms && !m_stop_requested && !m_cancel_requested; waited += 200)
					std::this_thread::sleep_for(std::chrono::milliseconds(200));
			}

			if (download_succeeded || fatal || m_stop_requested || m_cancel_requested)
				break;
		}

		if (download_succeeded)
		{
			// If we downloaded a .chd from mirror for an .iso entry, ensure the extension matches
			if (StringUtil::EndsWithNoCase(job.activeUrl, ".chd") && StringUtil::EndsWithNoCase(job.finalPath, ".iso"))
			{
				job.finalPath = Catalog::Parser::StripExtension(job.finalPath) + ".chd";
			}

			// Atomic rename from .part to final .chd / .iso
			Error rename_error;
			if (FileSystem::RenamePath(job.partPath.c_str(), job.finalPath.c_str(), &rename_error))
			{
				job.status = DownloadStatus::Completed;
				job.progress = 1.0f;
				job.speedBytesPerSec = 0;
				job.statusMessage = "Pronto para jogar!";
				SyncJobUi(job);

				Catalog::Manager::GetInstance().MarkDownloaded(lookup_key, job.finalPath, job.totalBytes);
				Catalog::Manager::GetInstance().RescanLocalRoms();
				GameList::Refresh(false);

				Host::ReportInfoAsync("Download Concluído",
					fmt::format("'{}' foi gravado e está disponível na aba Salvos!", job.title));
				ImGuiFullscreen::ShowToast(
					ICON_FA_CHECK " Download Concluído",
					fmt::format("'{}' pronto para jogar!", job.title), 5.0f);

				Console.WriteLn("RomDownloader: Successfully completed and installed '%s'", job.finalPath.c_str());
				return true;
			}

			// The complete .part stays on disk; a retry gets HTTP 416 for it, deletes it and downloads again.
			job.technicalError = fmt::format("rename of .part failed: {}", rename_error.GetDescription());
			job.errorMessage = MSG_SAVE_FAILED;
			fail_with_toast();
			return false;
		}
		else if (m_cancel_requested)
		{
			job.status = DownloadStatus::Cancelled;
			job.speedBytesPerSec = 0;
			job.statusMessage = "Download cancelado.";
			if (!m_stop_requested)
				FileSystem::DeleteFilePath(job.partPath.c_str());
			SyncJobUi(job);
			return false;
		}
		else
		{
			fail_with_toast();
			return false;
		}
	}

	Manager::AttemptResult Manager::PerformStreamingDownload(Job& job, const std::string& sourceUrl)
	{
		HINTERNET hSession = WinHttpOpen(
			L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36",
			WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		if (!hSession)
		{
			job.technicalError = fmt::format("WinHttpOpen failed ({})", GetLastError());
			return AttemptResult::Retryable;
		}

		// Configure reasonable timeouts
		WinHttpSetTimeouts(hSession, 15000, 15000, 20000, 20000);

		// Check for existing partial file to resume
		s64 existing_bytes = 0;
		if (FileSystem::FileExists(job.partPath.c_str()))
		{
			existing_bytes = FileSystem::GetPathFileSize(job.partPath.c_str());
		}

		std::string current_url = sourceUrl;
		HINTERNET hConnect = nullptr;
		HINTERNET hRequest = nullptr;
		DWORD status_code = 0;

		// Redirect loop supporting up to 10 hops (essential for Hugging Face -> AWS CDN redirects)
		for (int redirect_count = 0; redirect_count < 10; ++redirect_count)
		{
			if (hRequest)
			{
				WinHttpCloseHandle(hRequest);
				hRequest = nullptr;
			}
			if (hConnect)
			{
				WinHttpCloseHandle(hConnect);
				hConnect = nullptr;
			}

			if (m_stop_requested || m_cancel_requested)
			{
				WinHttpCloseHandle(hSession);
				return AttemptResult::Stopped;
			}

			std::wstring host_name;
			std::wstring object_path;
			host_name.resize(current_url.size());
			object_path.resize(current_url.size());

			URL_COMPONENTSW uc = {};
			uc.dwStructSize = sizeof(uc);
			uc.lpszHostName = host_name.data();
			uc.dwHostNameLength = static_cast<DWORD>(host_name.size());
			uc.lpszUrlPath = object_path.data();
			uc.dwUrlPathLength = static_cast<DWORD>(object_path.size());

			const std::wstring url_wide = StringUtil::UTF8StringToWideString(current_url);
			if (!WinHttpCrackUrl(url_wide.c_str(), static_cast<DWORD>(url_wide.size()), 0, &uc))
			{
				job.technicalError = fmt::format("invalid download URL: {}", current_url);
				job.errorMessage = MSG_DOWNLOAD_FAILED;
				WinHttpCloseHandle(hSession);
				return AttemptResult::Fatal;
			}

			host_name.resize(uc.dwHostNameLength);
			object_path.resize(uc.dwUrlPathLength);
			if (uc.dwExtraInfoLength > 0 && uc.lpszExtraInfo)
				object_path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);

			hConnect = WinHttpConnect(hSession, host_name.c_str(), uc.nPort, 0);
			if (!hConnect)
			{
				job.technicalError = fmt::format("WinHttpConnect failed ({})", GetLastError());
				WinHttpCloseHandle(hSession);
				return AttemptResult::Retryable;
			}

			DWORD open_flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
			hRequest = WinHttpOpenRequest(hConnect, L"GET", object_path.c_str(), nullptr,
				WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, open_flags);
			if (!hRequest)
			{
				job.technicalError = fmt::format("WinHttpOpenRequest failed ({})", GetLastError());
				WinHttpCloseHandle(hConnect);
				WinHttpCloseHandle(hSession);
				return AttemptResult::Retryable;
			}

			DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
			WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

			if (existing_bytes > 0)
			{
				std::wstring range_hdr = StringUtil::UTF8StringToWideString(fmt::format("Range: bytes={}-", existing_bytes));
				WinHttpAddRequestHeaders(hRequest, range_hdr.c_str(), static_cast<DWORD>(range_hdr.length()),
					WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
			}

			if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
				!WinHttpReceiveResponse(hRequest, nullptr))
			{
				// DNS, connect, TLS or 20 s without a response: usually transient on console networks.
				const DWORD err = GetLastError();
				Console.Warning("RomDownloader: WinHttpSendRequest/ReceiveResponse failed (%u)", err);
				job.technicalError = fmt::format("WinHttpSendRequest/ReceiveResponse failed ({}) for {}", err, current_url);
				WinHttpCloseHandle(hRequest);
				WinHttpCloseHandle(hConnect);
				WinHttpCloseHandle(hSession);
				return AttemptResult::Retryable;
			}

			status_code = 0;
			DWORD dwSize = sizeof(status_code);
			WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
				WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &dwSize, WINHTTP_NO_HEADER_INDEX);

			// Check for HTTP redirects (301, 302, 303, 307, 308)
			if (status_code == 301 || status_code == 302 || status_code == 303 || status_code == 307 || status_code == 308)
			{
				wchar_t loc_buf[2048] = {};
				DWORD loc_sz = sizeof(loc_buf);
				if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc_buf, &loc_sz, WINHTTP_NO_HEADER_INDEX))
				{
					std::string next_url = StringUtil::WideStringToUTF8String(loc_buf);
					if (!next_url.empty())
					{
						Console.WriteLn("RomDownloader: Following redirect (%u) -> '%s'", status_code, next_url.c_str());
						current_url = std::move(next_url);
						continue; // Follow redirect hop
					}
				}
			}

			break; // Not a redirect or redirect followed successfully
		}

		if (status_code != 200 && status_code != 206)
		{
			Console.Warning("RomDownloader: HTTP response code %u for '%s'", status_code, current_url.c_str());
			job.technicalError = fmt::format("HTTP {} for {}", status_code, current_url);
			WinHttpCloseHandle(hRequest);
			WinHttpCloseHandle(hConnect);
			WinHttpCloseHandle(hSession);

			// 416 on resume: the .part already has the whole file or more (the CDN sends no Content-Range, so the
			// total is unknown). Start over instead of failing on every retry forever.
			if (status_code == 416 && existing_bytes > 0)
			{
				Console.Warning("RomDownloader: Discarding '%s' (%lld bytes) after HTTP 416", job.partPath.c_str(), existing_bytes);
				FileSystem::DeleteFilePath(job.partPath.c_str());
				return AttemptResult::Retryable;
			}

			// The file is gone or access is refused for good; 403/429/5xx and others may pass on a later attempt
			// (each attempt resolves a fresh signed CDN link).
			if (status_code == 401 || status_code == 404 || status_code == 410)
			{
				job.errorMessage = MSG_DOWNLOAD_FAILED;
				return AttemptResult::Fatal;
			}
			return AttemptResult::Retryable;
		}

		// Query total file length
		u64 content_len = 0;
		wchar_t len_buf[64] = {};
		DWORD dwSize = sizeof(len_buf);
		if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
				len_buf, &dwSize, WINHTTP_NO_HEADER_INDEX))
		{
			content_len = _wcstoui64(len_buf, nullptr, 10);
		}

		const bool is_resume = (status_code == 206 && existing_bytes > 0);
		u64 expected_total = is_resume ? (static_cast<u64>(existing_bytes) + content_len) : content_len;

		// Pre-allocation and disk free space check
		if (!is_resume && expected_total > 0)
		{
			std::string space_error;
			job.status = DownloadStatus::CheckingSpace;
			job.statusMessage = "Verificando espaço livre...";
			SyncJobUi(job);
			if (!CheckFreeSpace(job.destinationFolder, expected_total, &space_error))
			{
				job.status = DownloadStatus::Failed;
				job.errorMessage = std::move(space_error);
				job.statusMessage = job.errorMessage;
				SyncJobUi(job);
				// On UWP ReportInfoAsync only logs: ProcessJob shows this text in the toast.
				Host::ReportInfoAsync("Armazenamento Insuficiente", job.errorMessage);
				job.technicalError = fmt::format("not enough free space for {} bytes in {}", expected_total, job.destinationFolder);
				WinHttpCloseHandle(hRequest);
				WinHttpCloseHandle(hConnect);
				WinHttpCloseHandle(hSession);
				return AttemptResult::Fatal;
			}
		}

		// Open output file stream (append for range resume, overwrite for fresh download)
		FILE* fp = nullptr;
		const char* file_mode = is_resume ? "ab" : "wb";
		fp = FileSystem::OpenCFile(job.partPath.c_str(), file_mode);
		if (!fp)
		{
			job.technicalError = fmt::format("cannot open '{}' for writing (errno {})", job.partPath, errno);
			job.errorMessage = MSG_WRITE_FAILED;
			WinHttpCloseHandle(hRequest);
			WinHttpCloseHandle(hConnect);
			WinHttpCloseHandle(hSession);
			return AttemptResult::Fatal;
		}

		job.status = DownloadStatus::Downloading;
		job.downloadedBytes = is_resume ? static_cast<u64>(existing_bytes) : 0;
		job.totalBytes = expected_total;
		job.progress = (expected_total > 0) ? (static_cast<float>(job.downloadedBytes) / static_cast<float>(expected_total)) : 0.0f;
		job.statusMessage = is_resume ? "Retomando download..." : "Baixando...";
		SyncJobUi(job);

		// 128 KB chunk buffer for smooth continuous streaming without memory pressure
		std::vector<u8> chunk(128 * 1024);
		auto last_speed_time = std::chrono::steady_clock::now();
		u64 bytes_since_last_speed = 0;
		u64 bytes_since_flush = 0;

		AttemptResult result = AttemptResult::Completed;
		while (true)
		{
			if (m_stop_requested || m_cancel_requested)
			{
				result = AttemptResult::Stopped;
				break;
			}

			// Pause (button or emulation start): close the connection instead of holding it idle. The server drops an
			// idle connection after ~1 minute (measured 2026-12-17), so ProcessJob reconnects from the .part on resume.
			if (m_pause_requested)
			{
				job.status = DownloadStatus::Paused;
				job.speedBytesPerSec = 0;
				job.statusMessage = m_paused_by_vm ? "Pausado (Emulação em andamento)" : "Pausado.";
				SyncJobUi(job);
				result = AttemptResult::Paused;
				break;
			}

			DWORD bytes_read = 0;
			if (!WinHttpReadData(hRequest, chunk.data(), static_cast<DWORD>(chunk.size()), &bytes_read))
			{
				const DWORD err = GetLastError();
				Console.Error("RomDownloader: WinHttpReadData error %u", err);
				job.technicalError = fmt::format("WinHttpReadData failed ({}) after {} bytes", err, job.downloadedBytes);
				result = AttemptResult::Retryable;
				break;
			}

			if (bytes_read == 0)
			{
				// End of stream reached
				break;
			}

			const size_t written = std::fwrite(chunk.data(), 1, bytes_read, fp);
			if (written != bytes_read)
			{
				Console.Error("RomDownloader: Disk write error on '%s'", job.partPath.c_str());
				job.technicalError = fmt::format("fwrite to '{}' failed (errno {})", job.partPath, errno);
				job.errorMessage = MSG_WRITE_FAILED;
				result = AttemptResult::Fatal;
				break;
			}

			job.downloadedBytes += bytes_read;
			bytes_since_last_speed += bytes_read;
			bytes_since_flush += bytes_read;

			// Flush buffer to disk every 2 MB to ensure safety if console suspends
			if (bytes_since_flush >= (2 * 1024 * 1024))
			{
				std::fflush(fp);
				bytes_since_flush = 0;
			}

			// Calculate transfer speed and update catalog UI every 400ms
			auto now = std::chrono::steady_clock::now();
			auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_speed_time).count();
			if (elapsed_ms >= 400)
			{
				job.speedBytesPerSec = static_cast<u32>((bytes_since_last_speed * 1000) / elapsed_ms);
				if (job.totalBytes > 0)
					job.progress = static_cast<float>(job.downloadedBytes) / static_cast<float>(job.totalBytes);

				const double mb_down = static_cast<double>(job.downloadedBytes) / (1024.0 * 1024.0);
				const double mb_total = static_cast<double>(job.totalBytes) / (1024.0 * 1024.0);
				const double mb_speed = static_cast<double>(job.speedBytesPerSec) / (1024.0 * 1024.0);

				job.statusMessage = fmt::format("{:.0f}% ({:.1f} MB / {:.1f} MB) - {:.1f} MB/s",
					job.progress * 100.0f, mb_down, mb_total, mb_speed);

				SyncJobUi(job);

				last_speed_time = now;
				bytes_since_last_speed = 0;
			}
		}

		std::fflush(fp);
		std::fclose(fp);

		WinHttpCloseHandle(hRequest);
		WinHttpCloseHandle(hConnect);
		WinHttpCloseHandle(hSession);

		// If totalBytes was known, ensure complete payload arrived
		// A server that drops the connection may end the stream cleanly (no read error): the size check catches it.
		if (result == AttemptResult::Completed && job.totalBytes > 0 && job.downloadedBytes < job.totalBytes)
		{
			Console.Warning("RomDownloader: Incomplete transfer (%llu / %llu bytes)", job.downloadedBytes, job.totalBytes);
			job.technicalError = fmt::format("server ended the stream early ({} of {} bytes)", job.downloadedBytes, job.totalBytes);
			return AttemptResult::Retryable;
		}

		return result;
	}
}
