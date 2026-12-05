/*
 * QuickJS: the IANA name of the Windows system time zone.
 *
 * Windows names its zones itself ("W. Europe Standard Time"); CLDR's
 * windowsZones.xml maps each name, per territory, to IANA zones. Kept
 * apart from temporal.c because <windows.h> and cutils.h both define
 * BOOL, TRUE and FALSE.
 */
#include <windows.h>
#include <string.h>

#include "tz_windows_generated.h"

#define TZ_WINDOWS_COUNT (sizeof(tz_windows_zones) / sizeof(tz_windows_zones[0]))

static const char *tz_windows_lookup(const char *zone, const char *territory)
{
    size_t i;

    for (i = 0; i < TZ_WINDOWS_COUNT; i++) {
        if (!strcmp(tz_windows_zones[i].windows, zone) &&
            !strcmp(tz_windows_zones[i].territory, territory))
            return tz_windows_zones[i].iana;
    }
    return NULL;
}

static int tz_windows_narrow(char *buf, size_t buf_size, const WCHAR *str)
{
    size_t i;

    for (i = 0; str[i] != 0; i++) {
        if (i + 1 >= buf_size || str[i] >= 128)
            return -1;
        buf[i] = (char)str[i];
    }
    buf[i] = '\0';
    return i > 0 ? 0 : -1;
}

/* the user's territory ("NO"), absent before Windows 10 1709 */
static int tz_windows_territory(char *buf, size_t buf_size)
{
    typedef int WINAPI GetUserDefaultGeoNameFunc(WCHAR *, int);
    GetUserDefaultGeoNameFunc *get_geo_name;
    HMODULE kernel32;
    WCHAR name[16];

    kernel32 = GetModuleHandleW(L"kernel32.dll");
    if (!kernel32)
        return -1;
    get_geo_name = (GetUserDefaultGeoNameFunc *)(void *)
        GetProcAddress(kernel32, "GetUserDefaultGeoName");
    if (!get_geo_name)
        return -1;
    if (get_geo_name(name, sizeof(name) / sizeof(name[0])) <= 0)
        return -1;
    return tz_windows_narrow(buf, buf_size, name);
}

/* Return the IANA names for the system time zone, best first: the one
   of the user's territory, then the zone's primary one. Each is NULL
   when there is none. */
void ti_windows_time_zone(const char **pregional, const char **pprimary)
{
    DYNAMIC_TIME_ZONE_INFORMATION info;
    char zone[sizeof(info.TimeZoneKeyName) / sizeof(info.TimeZoneKeyName[0])];
    char territory[16];

    *pregional = NULL;
    *pprimary = NULL;
    if (GetDynamicTimeZoneInformation(&info) == TIME_ZONE_ID_INVALID)
        return;
    if (tz_windows_narrow(zone, sizeof(zone), info.TimeZoneKeyName) < 0)
        return;
    if (tz_windows_territory(territory, sizeof(territory)) == 0)
        *pregional = tz_windows_lookup(zone, territory);
    *pprimary = tz_windows_lookup(zone, "001");
}
