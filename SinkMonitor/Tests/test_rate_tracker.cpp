#include "SinkRateTracker.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
bool NearlyEqual(double A, double B, double Tol = 1e-6)
{
	return std::abs(A - B) <= Tol;
}

void TestCompletedBucketZeroSawtooth()
{
	SinkMonitorCore::FItemRateRingBuffer Buffer;

	// Before the first completed second, completed rates remain 0 (no premature spike).
	Buffer.RecordSunk(6);
	Buffer.Tick(0.5);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 0.0));
	assert(Buffer.HasRecentActivity());

	// Complete second 1 with 13 items total -> steady 780/min across all windows.
	Buffer.RecordSunk(7);
	Buffer.Tick(0.5);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 780.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 780.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 780.0));

	// Feed 13 items/sec across 700s, checking mid-second AND after rollover.
	for (int32_t Sec = 1; Sec < 700; ++Sec)
	{
		Buffer.RecordSunk(6);
		Buffer.Tick(0.5);
		assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 780.0));
		assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 780.0));
		assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 780.0));

		Buffer.RecordSunk(7);
		Buffer.Tick(0.5);
		assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 780.0));
		assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 780.0));
		assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 780.0));
	}

	assert(Buffer.GetSessionTotal() == 700 * 13);
	assert(Buffer.GetLifetimeTotal() == 700 * 13);
	std::cout << "PASS: TestCompletedBucketZeroSawtooth\n";
}

void TestSingleBurstExpiryAcrossWindows()
{
	SinkMonitorCore::FItemRateRingBuffer Buffer;
	Buffer.RecordSunk(15);

	// In-progress second: cumulative totals updated, completed window still 0.
	assert(Buffer.GetItemsPerMinute1m() == 0.0);
	assert(Buffer.GetItemsPerMinute5m() == 0.0);
	assert(Buffer.GetItemsPerMinute10m() == 0.0);
	assert(Buffer.GetSessionTotal() == 15);
	assert(Buffer.GetLifetimeTotal() == 15);

	// Commit second 1: normalized by 1 completed second -> 15 * 60 / 1 = 900.0/min.
	Buffer.Tick(1.0);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 900.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 900.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 900.0));

	// Advance to t=60s: still in 1m, 5m, 10m windows -> 15 * 60 / 60 = 15.0/min.
	Buffer.Tick(59.0);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 15.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 15.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 15.0));

	// At t=61s: 1m expires, 5m & 10m stay active (15 * 60 / 61).
	Buffer.Tick(1.0);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), (15.0 * 60.0) / 61.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), (15.0 * 60.0) / 61.0));

	// At t=300s: 5m & 10m = 15 * 60 / 300 = 3.0/min.
	Buffer.Tick(239.0);
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 3.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 3.0));

	// At t=301s: 5m expires, 10m stays active (15 * 60 / 301).
	Buffer.Tick(1.0);
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), (15.0 * 60.0) / 301.0));

	// At t=600s: 10m = 15 * 60 / 600 = 1.5/min.
	Buffer.Tick(299.0);
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 1.5));

	// At t=601s: 10m expires cleanly with zero drift, totals preserved.
	Buffer.Tick(1.0);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 0.0));
	assert(!Buffer.HasRecentActivity());
	assert(Buffer.GetSessionTotal() == 15);
	assert(Buffer.GetLifetimeTotal() == 15);
	std::cout << "PASS: TestSingleBurstExpiryAcrossWindows\n";
}

void TestBurstyTrainDeliveryAveraging()
{
	SinkMonitorCore::FItemRateRingBuffer Buffer;

	// Train unloads 300 items every 180s (true long-run rate = 100 items/min).
	for (int32_t Sec = 0; Sec <= 720; ++Sec)
	{
		if (Sec % 180 == 0 && Sec < 720)
		{
			Buffer.RecordSunk(300);
		}
		if (Sec < 720)
		{
			Buffer.Tick(1.0);
		}

		if (Sec == 119)
		{
			// CompletedSeconds = 120: 1m is dead (0), while 5m & 10m capture the delivery.
			assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
			assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 150.0));
			assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 150.0));
		}
		else if (Sec == 359)
		{
			// CompletedSeconds = 360: 2 trains in 6 min -> 10m warmup gives exact 100.0/min.
			assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
			assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 100.0));
		}
		else if (Sec == 479)
		{
			// CompletedSeconds = 480: [180..479] holds 180s and 360s trains -> 600 / 5min = 120.0/min.
			assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
			assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 120.0));
		}
		else if (Sec == 539)
		{
			// CompletedSeconds = 540: 3 trains in 9 min -> 10m warmup gives exact 100.0/min; [240..539] holds 360s train -> 60.0/min.
			assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
			assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 60.0));
			assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 100.0));
		}
		else if (Sec == 719)
		{
			// CompletedSeconds = 720: 1m is 0, while 5m=60 and 10m=90 remain smooth & nonzero.
			assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
			assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 60.0));
			assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 90.0));
		}
	}

	assert(Buffer.GetSessionTotal() == 1200);
	std::cout << "PASS: TestBurstyTrainDeliveryAveraging\n";
}

void TestLargeHitchAndFractionalTick()
{
	SinkMonitorCore::FItemRateRingBuffer Buffer;
	Buffer.SetLifetimeTotal(1000);
	Buffer.RecordSunk(10);

	// First 3 * 0.25s = 0.75s -> completed buckets still unadvanced.
	for (int i = 0; i < 3; ++i)
	{
		Buffer.Tick(0.25);
		assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
	}

	// 4th quarter-second completes second 1 -> 10 * 60 / 1 = 600/min.
	Buffer.Tick(0.25);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 600.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 600.0));

	// Advance 599s (total 600 completed seconds): 10m still retains the initial 10 items.
	Buffer.Tick(599.0);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 1.0));

	// Advance past 600s window with fractional remainder.
	Buffer.Tick(601.5);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute5m(), 0.0));
	assert(NearlyEqual(Buffer.GetItemsPerMinute10m(), 0.0));
	assert(Buffer.GetSessionTotal() == 10);
	assert(Buffer.GetLifetimeTotal() == 1010);
	assert(std::abs(Buffer.AccumulatedSeconds - 0.5) < 1e-9);
	std::cout << "PASS: TestLargeHitchAndFractionalTick\n";
}

void TestInvalidInputsIgnored()
{
	SinkMonitorCore::FItemRateRingBuffer Buffer;
	Buffer.RecordSunk(5);
	Buffer.RecordSunk(0);
	Buffer.RecordSunk(-42);
	Buffer.AdvanceWholeSeconds(0);
	Buffer.AdvanceWholeSeconds(-10);
	Buffer.Tick(0.0);
	Buffer.Tick(-5.0);
	Buffer.Tick(std::numeric_limits<double>::infinity());
	Buffer.Tick(std::numeric_limits<double>::quiet_NaN());

	Buffer.Tick(1.0);
	assert(NearlyEqual(Buffer.GetItemsPerMinute1m(), 300.0));
	assert(Buffer.GetSessionTotal() == 5);
	assert(Buffer.GetLifetimeTotal() == 5);
	std::cout << "PASS: TestInvalidInputsIgnored\n";
}

void TestMultiKeyTrackerLockstepAndReset()
{
	SinkMonitorCore::TSinkRateTracker<std::string> Tracker;
	Tracker.RecordSunk("Desc_IronPlate_C", 60);
	Tracker.RecordSunk("Desc_Screw_C", 120);
	Tracker.RecordSunk("Desc_Ignored_C", 0);
	assert(Tracker.Find("Desc_Ignored_C") == nullptr);

	// Advance 600s in 1-second steps so session clock reaches 600s.
	for (int32_t Sec = 0; Sec < 600; ++Sec)
	{
		const int32_t Adv = Tracker.Tick(1.0);
		assert(Adv == 1);
	}
	assert(Tracker.GetSessionCompletedSeconds() == 600);
	assert(NearlyEqual(Tracker.GetItemsPerMinute("Desc_IronPlate_C", SinkMonitorCore::kLongWindowSeconds), 6.0));
	assert(NearlyEqual(Tracker.GetItemsPerMinute("Desc_Screw_C", SinkMonitorCore::kLongWindowSeconds), 12.0));
	assert(Tracker.GetActiveKeys(SinkMonitorCore::kShortWindowSeconds).empty());
	assert(Tracker.GetActiveKeys(SinkMonitorCore::kLongWindowSeconds).size() == 2);

	// A late-arriving single stray item at t=600s uses shared session clock (601s), NOT a false 60/min spike.
	Tracker.RecordSunk("Desc_LateItem_C", 1);
	Tracker.Tick(1.0);
	assert(Tracker.GetSessionCompletedSeconds() == 601);
	assert(NearlyEqual(Tracker.GetItemsPerMinute("Desc_LateItem_C", SinkMonitorCore::kShortWindowSeconds), 1.0));
	assert(NearlyEqual(Tracker.GetItemsPerMinute("Desc_LateItem_C", SinkMonitorCore::kMediumWindowSeconds), 0.2));
	assert(NearlyEqual(Tracker.GetItemsPerMinute("Desc_LateItem_C", SinkMonitorCore::kLongWindowSeconds), 0.1));

	// ResetSession clears elapsed clock, rolling rates, and session totals while preserving LifetimeTotal.
	const auto* Iron = Tracker.Find("Desc_IronPlate_C");
	const auto* Late = Tracker.Find("Desc_LateItem_C");
	assert(Iron != nullptr && Late != nullptr);
	Tracker.ResetSession();
	assert(Tracker.GetSessionCompletedSeconds() == 0);
	assert(Tracker.GetActiveKeys(SinkMonitorCore::kLongWindowSeconds).empty());
	assert(Iron->GetSessionTotal() == 0 && Iron->GetLifetimeTotal() == 60);
	assert(Late->GetSessionTotal() == 0 && Late->GetLifetimeTotal() == 1);

	Tracker.Clear();
	assert(Tracker.Find("Desc_IronPlate_C") == nullptr);
	assert(Tracker.GetSessionCompletedSeconds() == 0);
	std::cout << "PASS: TestMultiKeyTrackerLockstepAndReset\n";
}

void TestDisplayRateSnapping()
{
	using SinkMonitorCore::SnapDisplayRatePerMin;

	// Non-positive and slow/fractional rates must remain untouched.
	assert(NearlyEqual(SnapDisplayRatePerMin(0.0), 0.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(0.1), 0.1));
	assert(NearlyEqual(SnapDisplayRatePerMin(0.5), 0.5));
	assert(NearlyEqual(SnapDisplayRatePerMin(7.5), 7.5));
	assert(NearlyEqual(SnapDisplayRatePerMin(22.5), 22.5));
	assert(NearlyEqual(SnapDisplayRatePerMin(37.5), 37.5));
	assert(NearlyEqual(SnapDisplayRatePerMin(59.5), 59.5));

	// Belt tiers & multiples within +/-0.15% snap cleanly.
	assert(NearlyEqual(SnapDisplayRatePerMin(59.95), 60.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(119.9), 120.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(269.7), 270.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(479.5), 480.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(779.0), 780.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(1199.0), 1200.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(1199.2), 1200.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(1201.5), 1200.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(2398.0), 2400.0));

	// Genuine shortfalls outside +/-0.15% remain untouched.
	assert(NearlyEqual(SnapDisplayRatePerMin(59.8), 59.8));
	assert(NearlyEqual(SnapDisplayRatePerMin(119.5), 119.5));
	assert(NearlyEqual(SnapDisplayRatePerMin(478.0), 478.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(778.0), 778.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(1195.0), 1195.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(1190.0), 1190.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(1180.0), 1180.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(2390.0), 2390.0));

	// High-rate absolute cap (+/- 4.0 max).
	assert(NearlyEqual(SnapDisplayRatePerMin(4796.5), 4800.0));
	assert(NearlyEqual(SnapDisplayRatePerMin(4805.0), 4805.0));
	std::cout << "PASS: TestDisplayRateSnapping\n";
}
} // namespace

int main()
{
	TestCompletedBucketZeroSawtooth();
	TestSingleBurstExpiryAcrossWindows();
	TestBurstyTrainDeliveryAveraging();
	TestLargeHitchAndFractionalTick();
	TestInvalidInputsIgnored();
	TestMultiKeyTrackerLockstepAndReset();
	TestDisplayRateSnapping();
	std::cout << "ALL TESTS PASSED\n";
	return 0;
}
