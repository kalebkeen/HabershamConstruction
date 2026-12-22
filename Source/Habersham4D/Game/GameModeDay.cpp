// Time of day: the real sun for the site on the date shown, dusk and night, and the day / night
// cycle during the timelapse. The site is in Beaufort County, South Carolina (Cherokee Farms Rd; position from
// the civil drawing, which is in South Carolina state plane feet, north up). Until a time is picked the viewer keeps its standard daylight.
#include "Game/Habersham4DGameMode.h"
#include "Data/HabershamCoords.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	// Building 10 in the civil drawing (E 2068102, N 217125 ft, NAD83 South Carolina).
	constexpr double SiteLat = 32.4293;
	constexpr double SiteLon = -80.7784;

	/** Eastern Daylight Time from the second Sunday in March to the first Sunday in November. */
	bool IsDaylightTime(const FDateTime& D)
	{
		auto Sunday = [](int32 Year, int32 Month, int32 Nth)
		{
			const FDateTime First(Year, Month, 1);
			const int32 ToSunday = (7 - ((int32)First.GetDayOfWeek() + 1) % 7) % 7;   // EDayOfWeek: Monday = 0
			return First + FTimespan::FromDays(ToSunday + 7 * (Nth - 1));
		};
		return D >= Sunday(D.GetYear(), 3, 2) && D < Sunday(D.GetYear(), 11, 1);
	}
}

FHabershamSun AHabersham4DGameMode::SunAt(double DateT, double HourLocal) const
{
	// NOAA's general solar position equations (good to a fraction of a degree).
	FHabershamSun S;
	const FDateTime D = FDateTime::FromUnixTimestamp((int64)DateT);
	S.bDaylightTime = IsDaylightTime(FDateTime(D.GetYear(), D.GetMonth(), D.GetDay()));
	const double Tz = S.bDaylightTime ? -4.0 : -5.0;
	const double G = 2.0 * PI / 365.0 * (D.GetDayOfYear() - 1 + (HourLocal - 12.0) / 24.0);
	const double EqTime = 229.18 * (0.000075 + 0.001868 * FMath::Cos(G) - 0.032077 * FMath::Sin(G) - 0.014615 * FMath::Cos(2 * G) - 0.040849 * FMath::Sin(2 * G));
	const double Decl = 0.006918 - 0.399912 * FMath::Cos(G) + 0.070257 * FMath::Sin(G) - 0.006758 * FMath::Cos(2 * G) + 0.000907 * FMath::Sin(2 * G)
		- 0.002697 * FMath::Cos(3 * G) + 0.00148 * FMath::Sin(3 * G);
	const double Lat = FMath::DegreesToRadians(SiteLat);
	const double Offset = EqTime + 4.0 * SiteLon - 60.0 * Tz;   // minutes
	const double Ha = FMath::DegreesToRadians((HourLocal * 60.0 + Offset) / 4.0 - 180.0);
	const double Up = FMath::Sin(Lat) * FMath::Sin(Decl) + FMath::Cos(Lat) * FMath::Cos(Decl) * FMath::Cos(Ha);
	const double East = -FMath::Cos(Decl) * FMath::Sin(Ha);
	const double North = FMath::Cos(Lat) * FMath::Sin(Decl) - FMath::Sin(Lat) * FMath::Cos(Decl) * FMath::Cos(Ha);
	S.ToSun = FVector(East, Up, -North);   // plan north is -z
	S.Elevation = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Up, -1.0, 1.0)));
	S.Azimuth = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(East, North)) + 360.0, 360.0);
	const double CosH = FMath::Cos(FMath::DegreesToRadians(90.833)) / (FMath::Cos(Lat) * FMath::Cos(Decl)) - FMath::Tan(Lat) * FMath::Tan(Decl);
	const double H0 = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(CosH, -1.0, 1.0)));
	S.Sunrise = (720.0 - 4.0 * H0 - Offset) / 60.0;
	S.Sunset = (720.0 + 4.0 * H0 - Offset) / 60.0;
	return S;
}

FString AHabersham4DGameMode::ClockText(double HourLocal)
{
	const int32 M = FMath::RoundToInt(HourLocal * 60.0) % 1440;
	const int32 H = M / 60;
	return FString::Printf(TEXT("%d:%02d %s"), H % 12 == 0 ? 12 : H % 12, M % 60, H < 12 ? TEXT("AM") : TEXT("PM"));
}

void AHabersham4DGameMode::SetHour(double NewHour)
{
	if (IsTimeHeld()) { return; }
	Hour = FMath::Fmod(NewHour + 48.0, 24.0);
	bSunClock = true;
	bEvening = false;
	bLightDirty = true;
}

void AHabersham4DGameMode::UseStandardLight()
{
	if (IsTimeHeld()) { return; }
	bSunClock = false;
	bLightDirty = true;
}

void AHabersham4DGameMode::ReadDayArgs()
{
	const TCHAR* Cmd = FCommandLine::Get();
	FString V;
	if (FParse::Value(Cmd, TEXT("time="), V))   // HH or HH:MM, 24 h, site local time
	{
		FString Hh = V, Mm;
		V.Split(TEXT(":"), &Hh, &Mm);
		SetHour(FCString::Atod(*Hh) + FCString::Atod(*Mm) / 60.0);
	}
	FParse::Value(Cmd, TEXT("daylength="), DayLength);
	DayLength = FMath::Max(DayLength, 4.0);   // never a strobe
	if (FParse::Param(Cmd, TEXT("no-cycle"))) { bCycleDay = false; }
}

void AHabersham4DGameMode::TickDay(float DeltaSeconds)
{
	if (bPlaying && bCycleDay)
	{
		// One day and night every DayLength seconds of playing, whatever the timelapse speed: at a
		// week a second the real days would strobe seven times a second.
		SetHour(Hour + DeltaSeconds * 24.0 / DayLength);
	}
	if (bLightDirty) { ApplyLighting(); }
}

/** Sets SunNow, DayK (sunlight, 0 to 1) and SkyK (sky light, 0 to 1) and the time line for the panels. */
void AHabersham4DGameMode::UpdateSun()
{
	if (!bSunClock)
	{
		SunNow = FHabershamSun();
		SunNow.ToSun = -StandardSun;
		SunNow.Elevation = 52.0;
		DayK = 1.0f;
		SkyK = 1.0f;
		TimeLine = bEvening ? TEXT("Evening light") : TEXT("Standard daylight");
		return;
	}
	SunNow = SunAt(T, Hour);
	const double El = SunNow.Elevation;
	DayK = (float)FMath::SmoothStep(-0.8, 6.0, El);
	// Sky light: full by day, a third at sunset, gone by the end of nautical twilight.
	SkyK = El >= 0.0 ? (float)FMath::Lerp(0.33, 1.0, FMath::SmoothStep(0.0, 20.0, El)) : 0.33f * (float)FMath::Pow(FMath::Clamp(1.0 + El / 12.0, 0.0, 1.0), 2.0);
	TimeLine = FString::Printf(TEXT("%s %s   ·   sunrise %s, sunset %s"), *ClockText(Hour), SunNow.bDaylightTime ? TEXT("EDT") : TEXT("EST"),
		*ClockText(SunNow.Sunrise), *ClockText(SunNow.Sunset));
}
