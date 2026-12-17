// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/Pcsx2Defs.h"
#include "pcsx2/Catalog.h"

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace RomDownloader
{
	enum class DownloadStatus : u8
	{
		Idle,
		Queued,
		Resolving,
		CheckingSpace,
		Downloading,
		Paused,
		Completed,
		Failed,
		Cancelled
	};

	struct Job
	{
		std::string fileName;          // e.g. "God of War (USA).chd"
		std::string catalogFileName;   // Original catalog entry fileName
		std::string groupKey;          // Catalog group key for cover lookup
		std::string title;             // e.g. "God of War"
		std::string directUrl;         // Initial direct URL if available in manifest
		std::string activeUrl;         // Source URL currently being downloaded
		std::string destinationFolder; // Target directory (EmuFolders::Roms or custom USB drive)
		std::string partPath;          // Full path to .part file
		std::string finalPath;         // Full path to final .chd or .iso file
		Catalog::Entry sourceEntry;    // Snapshot of original catalog entry for retries

		DownloadStatus status = DownloadStatus::Idle;
		std::string statusMessage;     // User-facing progress or error description
		std::string errorMessage;      // User-facing failure text (lay language, no host/URL/codes)
		std::string technicalError;    // Technical reason of the last failed attempt (log only)

		u64 downloadedBytes = 0;
		u64 totalBytes = 0;
		float progress = 0.0f;         // 0.0f to 1.0f
		u32 speedBytesPerSec = 0;
		u32 retryCount = 0;
		bool dismissed = false;

		bool IsCompleted() const { return status == DownloadStatus::Completed; }
		bool IsDownloading() const { return status == DownloadStatus::Downloading; }
		bool IsQueued() const { return status == DownloadStatus::Queued; }
		bool IsPaused() const { return status == DownloadStatus::Paused; }
		bool IsFailed() const { return status == DownloadStatus::Failed; }
		bool IsCancelled() const { return status == DownloadStatus::Cancelled; }
	};

	class Manager
	{
	public:
		static Manager& GetInstance();

		/// Initializes worker thread and restores any interrupted downloads.
		void Initialize();

		/// Shuts down worker thread and flushes buffers safely.
		void Shutdown();

		/// Queues a ROM for streaming download (Módulo 4).
		bool EnqueueDownload(const Catalog::Entry& entry, const std::string& destinationFolder = "");

		/// Pauses the currently active download.
		void PauseCurrentDownload();

		/// Resumes the currently active or paused download.
		void ResumeCurrentDownload();

		/// Cancels the download for the given filename (or current active job if empty).
		void CancelDownload(const std::string_view fileName = "");

		/// Retries a failed or cancelled download from history.
		bool RetryDownload(const std::string_view fileName);

		/// Removes a queued, active, or finished job by filename.
		void RemoveJob(const std::string_view fileName);

		/// Clears all completed, failed, and cancelled jobs from the queue list.
		void ClearFinishedJobs();

		/// Returns true if any download is active or queued.
		bool HasActiveDownloads() const;

		/// Returns true if the specified game is currently downloading or queued.
		bool IsGameDownloading(const std::string_view fileName) const;

		/// Returns true if the specified game is currently paused.
		bool IsGamePaused(const std::string_view fileName) const;

		/// Retrieves snapshot of current active job.
		bool GetCurrentJob(Job* out_job) const;

		/// Retrieves snapshot of job matching filename.
		bool GetJob(const std::string_view fileName, Job* out_job) const;

		/// Returns the number of jobs waiting in the download queue.
		size_t GetQueueCount() const;

		/// Returns the count of active and queued jobs (excluding finished/cancelled/dismissed).
		size_t GetActiveAndQueuedCount() const;

		/// Returns a snapshot of queued jobs.
		std::vector<Job> GetQueueJobs() const;

		/// Returns a snapshot of all jobs (active, queued, and history).
		std::vector<Job> GetAllJobs() const;

		/// Automatic pause hook when emulation starts.
		void OnVMStarting();

		/// Automatic resume hook when emulation terminates.
		void OnVMDestroyed();

		/// Resolves cascading download sources (.chd / .iso strictly).
		static std::vector<std::string> ResolveSources(const Catalog::Entry& entry);

	private:
		Manager();
		~Manager();
		Manager(const Manager&) = delete;
		Manager& operator=(const Manager&) = delete;

		void WorkerThreadFunc();
		bool ProcessJob(Job& job);
		/// Outcome of one HTTP attempt, so ProcessJob can decide whether to retry.
		enum class AttemptResult : u8
		{
			Completed,  // .part holds the whole file
			Paused,     // pause requested: connection closed, resume later from the .part
			Stopped,    // cancel or shutdown
			Retryable,  // network/server hiccup: try the same URL again, resuming from the .part
			Fatal       // retrying will not help (404, bad URL, no space, write error)
		};

		AttemptResult PerformStreamingDownload(Job& job, const std::string& sourceUrl);
		bool CheckFreeSpace(const std::string& destinationFolder, u64 requiredBytes, std::string* out_error);
		void SyncJobUi(const Job& j);

		mutable std::recursive_mutex m_mutex;
		std::atomic<bool> m_stop_requested{false};
		std::atomic<bool> m_pause_requested{false};
		std::atomic<bool> m_cancel_requested{false};
		bool m_paused_by_vm = false;
		std::unique_ptr<std::thread> m_worker_thread;

		std::unique_ptr<Job> m_current_job;
		std::deque<Job> m_queue;
		std::vector<Job> m_history;
	};
}
