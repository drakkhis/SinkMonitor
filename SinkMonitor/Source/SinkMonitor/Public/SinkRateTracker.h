#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace SinkMonitorCore
{
/** Supported rolling window durations in completed 1-second buckets. */
inline constexpr std::size_t kShortWindowSeconds = 60;
inline constexpr std::size_t kMediumWindowSeconds = 300;
inline constexpr std::size_t kLongWindowSeconds = 600;
inline constexpr std::size_t kMaxRollingWindowSeconds = kLongWindowSeconds;
/** Alias kept for compatibility with callers referencing the 1-minute window length. */
inline constexpr std::size_t kRollingWindowSeconds = kShortWindowSeconds;

inline constexpr double kDisplaySnapMinRate = 60.0;
inline constexpr double kDisplaySnapStep = 10.0;
inline constexpr double kDisplaySnapRelativeTolerance = 0.0015; // +/- 0.15%
inline constexpr double kDisplaySnapMaxAbsDelta = 4.0;

/**
 * Snaps high-throughput display rates (>= 60/min) that fall within +/-0.15%
 * (capped at +/-4.0 items/min) of a multiple of 10 (covering all Satisfactory
 * belt tiers 60/120/270/480/780/1200 and their multiples) to that clean value.
 * Leaves low/fractional rates and genuine shortfalls untouched.
 */
inline double SnapDisplayRatePerMin(double RawRate)
{
	if (!std::isfinite(RawRate) || RawRate <= 0.0)
	{
		return RawRate;
	}
	const double NearestTen = std::round(RawRate / kDisplaySnapStep) * kDisplaySnapStep;
	if (NearestTen < kDisplaySnapMinRate)
	{
		return RawRate;
	}
	const double MaxDelta = std::min(NearestTen * kDisplaySnapRelativeTolerance, kDisplaySnapMaxAbsDelta);
	if (std::abs(RawRate - NearestTen) <= MaxDelta)
	{
		return NearestTen;
	}
	return RawRate;
}

/**
 * Fixed-size 600-second (10-minute) completed-bucket ring buffer tracking exact
 * O(1) rolling sums for 1m (60s), 5m (300s), and 10m (600s) windows, plus
 * session and lifetime totals without sawtooth artifacts on in-progress seconds.
 */
struct FItemRateRingBuffer
{
	std::array<int64_t, kMaxRollingWindowSeconds> CompletedBuckets{};
	std::size_t WriteIndex = 0;
	int64_t CurrentBucketCount = 0;
	int64_t Sum60 = 0;
	int64_t Sum300 = 0;
	int64_t Sum600 = 0;
	int64_t CompletedSeconds = 0;
	int64_t SessionTotal = 0;
	int64_t LifetimeTotal = 0;
	double AccumulatedSeconds = 0.0;

	/** Records Count sunk items into the in-progress 1-second bucket and cumulative totals. */
	void RecordSunk(int64_t Count = 1)
	{
		if (Count <= 0)
		{
			return;
		}
		CurrentBucketCount += Count;
		SessionTotal += Count;
		LifetimeTotal += Count;
	}

	/** Commits the in-progress second into the completed ring buffer and updates 1m/5m/10m sums. */
	void AdvanceOneSecond()
	{
		const int64_t NewCount = CurrentBucketCount;
		CurrentBucketCount = 0;

		const std::size_t Idx60 =
			(WriteIndex + kMaxRollingWindowSeconds - kShortWindowSeconds) % kMaxRollingWindowSeconds;
		const std::size_t Idx300 =
			(WriteIndex + kMaxRollingWindowSeconds - kMediumWindowSeconds) % kMaxRollingWindowSeconds;
		const int64_t Old60 = CompletedBuckets[Idx60];
		const int64_t Old300 = CompletedBuckets[Idx300];
		const int64_t Old600 = CompletedBuckets[WriteIndex];

		Sum60 += NewCount - Old60;
		Sum300 += NewCount - Old300;
		Sum600 += NewCount - Old600;

		CompletedBuckets[WriteIndex] = NewCount;
		WriteIndex = (WriteIndex + 1) % kMaxRollingWindowSeconds;
		++CompletedSeconds;
	}

	/** Advances the ring buffer by WholeSeconds, committing CurrentBucketCount and expiring stale buckets. */
	void AdvanceWholeSeconds(int32_t WholeSeconds)
	{
		if (WholeSeconds <= 0)
		{
			return;
		}

		if (static_cast<std::size_t>(WholeSeconds) > kMaxRollingWindowSeconds)
		{
			CompletedBuckets.fill(0);
			CurrentBucketCount = 0;
			WriteIndex = 0;
			Sum60 = 0;
			Sum300 = 0;
			Sum600 = 0;
			CompletedSeconds += static_cast<int64_t>(WholeSeconds);
			return;
		}

		for (int32_t Step = 0; Step < WholeSeconds; ++Step)
		{
			AdvanceOneSecond();
		}
	}

	/** Accumulates frame DeltaSeconds and advances completed whole seconds cleanly. */
	void Tick(double DeltaSeconds)
	{
		if (DeltaSeconds <= 0.0 || !std::isfinite(DeltaSeconds))
		{
			return;
		}

		AccumulatedSeconds += DeltaSeconds;
		const double WholeFloor = std::floor(AccumulatedSeconds);
		if (WholeFloor < 1.0)
		{
			return;
		}

		AccumulatedSeconds -= WholeFloor;
		if (WholeFloor > static_cast<double>(kMaxRollingWindowSeconds))
		{
			CompletedBuckets.fill(0);
			CurrentBucketCount = 0;
			WriteIndex = 0;
			Sum60 = 0;
			Sum300 = 0;
			Sum600 = 0;
			CompletedSeconds += static_cast<int64_t>(std::min(WholeFloor, 1e15));
			return;
		}

		AdvanceWholeSeconds(static_cast<int32_t>(WholeFloor));
	}

	/** Returns the exact integer item sum across the requested window (60s, 300s, or 600s). */
	int64_t GetWindowSum(std::size_t WindowSeconds) const
	{
		if (WindowSeconds <= kShortWindowSeconds)
		{
			return Sum60;
		}
		if (WindowSeconds <= kMediumWindowSeconds)
		{
			return Sum300;
		}
		return Sum600;
	}

	/**
	 * Returns average Items/min across completed seconds in WindowSeconds,
	 * normalized by observed session elapsed seconds during initial warmup.
	 */
	double GetItemsPerMinute(
		std::size_t WindowSeconds = kShortWindowSeconds,
		int64_t ObservedSecondsOverride = -1) const
	{
		const int64_t Sum = GetWindowSum(WindowSeconds);
		if (Sum <= 0)
		{
			return 0.0;
		}

		const int64_t Observed = (ObservedSecondsOverride >= 0) ? ObservedSecondsOverride : CompletedSeconds;
		if (Observed <= 0)
		{
			return 0.0;
		}

		const int64_t ClampedWindow = static_cast<int64_t>(
			WindowSeconds <= kShortWindowSeconds
				? kShortWindowSeconds
				: (WindowSeconds <= kMediumWindowSeconds ? kMediumWindowSeconds : kLongWindowSeconds));
		const double EffectiveSeconds = static_cast<double>(std::min<int64_t>(Observed, ClampedWindow));
		return (static_cast<double>(Sum) * 60.0) / EffectiveSeconds;
	}

	double GetItemsPerMinute1m(int64_t ObservedOverride = -1) const
	{
		return GetItemsPerMinute(kShortWindowSeconds, ObservedOverride);
	}

	double GetItemsPerMinute5m(int64_t ObservedOverride = -1) const
	{
		return GetItemsPerMinute(kMediumWindowSeconds, ObservedOverride);
	}

	double GetItemsPerMinute10m(int64_t ObservedOverride = -1) const
	{
		return GetItemsPerMinute(kLongWindowSeconds, ObservedOverride);
	}

	/** Returns true if any item was sunk in the last 10 completed minutes or is in the active second. */
	bool HasRecentActivity() const
	{
		return Sum600 > 0 || CurrentBucketCount > 0;
	}

	/** Returns total items sunk during the current play session. */
	int64_t GetSessionTotal() const
	{
		return SessionTotal;
	}

	/** Returns lifetime items sunk across saves. */
	int64_t GetLifetimeTotal() const
	{
		return LifetimeTotal;
	}

	/** Restores persisted lifetime total (clamped non-negative). */
	void SetLifetimeTotal(int64_t Value)
	{
		LifetimeTotal = Value > 0 ? Value : 0;
	}

	/** Clears rolling rates, elapsed seconds, and session total while preserving LifetimeTotal. */
	void ResetSession()
	{
		CompletedBuckets.fill(0);
		WriteIndex = 0;
		CurrentBucketCount = 0;
		Sum60 = 0;
		Sum300 = 0;
		Sum600 = 0;
		CompletedSeconds = 0;
		SessionTotal = 0;
		AccumulatedSeconds = 0.0;
	}

	/** Resets rolling rates, session total, and lifetime total. */
	void ResetAll()
	{
		ResetSession();
		LifetimeTotal = 0;
	}
};

/**
 * Multi-key container mapping item or source identifiers to 10-minute completed-bucket
 * rate ring buffers advanced in lockstep with a shared session elapsed clock.
 */
template <typename KeyType, typename Hash = std::hash<KeyType>>
class TSinkRateTracker
{
public:
	/** Records Count sunk items for Key. */
	void RecordSunk(const KeyType& Key, int64_t Count = 1)
	{
		if (Count <= 0)
		{
			return;
		}
		Entries[Key].RecordSunk(Count);
	}

	/** Advances the shared clock and all tracked ring buffers by any completed whole seconds. Returns seconds advanced. */
	int32_t Tick(double DeltaSeconds)
	{
		if (DeltaSeconds <= 0.0 || !std::isfinite(DeltaSeconds))
		{
			return 0;
		}

		SessionAccumulatedSeconds += DeltaSeconds;
		const double WholeFloor = std::floor(SessionAccumulatedSeconds);
		if (WholeFloor < 1.0)
		{
			return 0;
		}

		SessionAccumulatedSeconds -= WholeFloor;
		const int32_t ClampedWhole = (WholeFloor > static_cast<double>(kMaxRollingWindowSeconds + 1))
			? static_cast<int32_t>(kMaxRollingWindowSeconds + 1)
			: static_cast<int32_t>(WholeFloor);
		SessionCompletedSeconds += static_cast<int64_t>(std::min(WholeFloor, 1e15));

		for (auto& Pair : Entries)
		{
			Pair.second.AdvanceWholeSeconds(ClampedWhole);
		}
		return ClampedWhole;
	}

	/** Explicitly advances all buffers and the session clock by WholeSeconds (for phase-aligned secondary trackers). */
	void AdvanceWholeSeconds(int32_t WholeSeconds)
	{
		if (WholeSeconds <= 0)
		{
			return;
		}
		SessionCompletedSeconds += static_cast<int64_t>(WholeSeconds);
		for (auto& Pair : Entries)
		{
			Pair.second.AdvanceWholeSeconds(WholeSeconds);
		}
	}

	/** Returns total whole seconds elapsed in this tracker session (used for warmup normalization). */
	int64_t GetSessionCompletedSeconds() const
	{
		return SessionCompletedSeconds;
	}

	/** Computes average Items/min for Key over WindowSeconds using the tracker's shared session elapsed clock. */
	double GetItemsPerMinute(
		const KeyType& Key,
		std::size_t WindowSeconds = kShortWindowSeconds) const
	{
		const FItemRateRingBuffer* Buffer = Find(Key);
		return Buffer ? Buffer->GetItemsPerMinute(WindowSeconds, SessionCompletedSeconds) : 0.0;
	}

	/** Finds an existing buffer for Key, or returns nullptr if unseen. */
	const FItemRateRingBuffer* Find(const KeyType& Key) const
	{
		const auto It = Entries.find(Key);
		return It != Entries.end() ? &It->second : nullptr;
	}

	/** Returns mutable buffer for Key, default-constructing one if absent. */
	FItemRateRingBuffer& GetOrAdd(const KeyType& Key)
	{
		return Entries[Key];
	}

	/** Returns all keys whose rolling rate over WindowSeconds is currently above zero. */
	std::vector<KeyType> GetActiveKeys(std::size_t WindowSeconds = kShortWindowSeconds) const
	{
		std::vector<KeyType> Active;
		for (const auto& Pair : Entries)
		{
			if (Pair.second.GetItemsPerMinute(WindowSeconds, SessionCompletedSeconds) > 0.0)
			{
				Active.push_back(Pair.first);
			}
		}
		return Active;
	}

	/** Clears rolling rates, elapsed clock, and session totals across all keys while keeping LifetimeTotals. */
	void ResetSession()
	{
		SessionAccumulatedSeconds = 0.0;
		SessionCompletedSeconds = 0;
		for (auto& Pair : Entries)
		{
			Pair.second.ResetSession();
		}
	}

	/** Removes all tracked keys, buffers, and elapsed session state. */
	void Clear()
	{
		Entries.clear();
		SessionAccumulatedSeconds = 0.0;
		SessionCompletedSeconds = 0;
	}

	/** Returns read-only view of all tracked entries. */
	const std::unordered_map<KeyType, FItemRateRingBuffer, Hash>& GetEntries() const
	{
		return Entries;
	}

private:
	std::unordered_map<KeyType, FItemRateRingBuffer, Hash> Entries;
	double SessionAccumulatedSeconds = 0.0;
	int64_t SessionCompletedSeconds = 0;
};
} // namespace SinkMonitorCore
