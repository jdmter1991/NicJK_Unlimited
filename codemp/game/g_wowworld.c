/*
===========================================================================
WoW maps (wow.export exports with a maps/<name>.twlight): WoW's day/night and weather following real life at the
server host, as WoW follows the realm's clock and weather.

Time (g_wowRealTime 1): the host's local clock, sent to the clients in the server info value g_wowClock
("<time of day in half-minutes> <level time>"); cgame turns it into r_tworldWoWServerTime, which the renderer follows
while r_tworldWoWTime is -2 (its default).

Weather (g_wowWeather real): every g_wowWeatherRefresh minutes a background thread asks open-meteo.com for the
current weather at the host (g_wowLocation "lat,lon", or "auto": the host's approximate place from its public address,
by ip-api.com) and turns the WMO weather code and the wind into a kind of weather (fog, drizzle, rain, snow, thunder,
wind) and a grade (1 light, 2 medium, 3 heavy). Plain HTTP, no keys. G_WoWWeatherFrame (g_main.c) turns that into
WoW's weather state for the map's climate and sends it to the clients. Nothing is fetched on other maps or with
g_wowWeather set otherwise.
===========================================================================
*/

#include "g_local.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#pragma comment( lib, "ws2_32.lib" )
typedef SOCKET wowSock_t;
#define WOW_BADSOCK INVALID_SOCKET
#define wowclosesock closesocket
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/time.h>
typedef int wowSock_t;
#define WOW_BADSOCK ( -1 )
#define wowclosesock close
#endif
#include <time.h>

// the fetch result, written by the thread, read by the game frame
static volatile int	s_wowFetchBusy;			// a fetch is running
static volatile int	s_wowFetchDone;			// a result is waiting to be taken
static char			s_wowFetchKind[16];		// none, fog, drizzle, rain, snow, thunder, wind
static float		s_wowFetchIntensity;	// the grade: 1 light, 2 medium, 3 heavy
static int			s_wowFetchCode;			// the WMO weather code, -1 = failed
static char			s_wowFetchError[128];
static char			s_wowFetchLocation[64];	// "lat,lon" or "auto"

// a plain HTTP GET of host + path; the body into out (at most outLen - 1 bytes). qfalse on failure.
static qboolean WoW_HttpGet( const char *host, const char *path, char *out, int outLen ) {
	struct addrinfo hints, *res = NULL;
	wowSock_t s;
	char req[512];
	int got = 0, n;
	char *body;

	memset( &hints, 0, sizeof( hints ) );
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if ( getaddrinfo( host, "80", &hints, &res ) != 0 || !res )
		return qfalse;
	s = socket( res->ai_family, res->ai_socktype, res->ai_protocol );
	if ( s == WOW_BADSOCK ) {
		freeaddrinfo( res );
		return qfalse;
	}
	{
#ifdef _WIN32
		DWORD tv = 10000;
#else
		struct timeval tv = { 10, 0 };
#endif
		setsockopt( s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof( tv ) );
		setsockopt( s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof( tv ) );
	}
	if ( connect( s, res->ai_addr, (int)res->ai_addrlen ) != 0 ) {
		wowclosesock( s );
		freeaddrinfo( res );
		return qfalse;
	}
	freeaddrinfo( res );
	Com_sprintf( req, sizeof( req ), "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: NicJK\r\nConnection: close\r\n\r\n", path, host );
	if ( send( s, req, (int)strlen( req ), 0 ) <= 0 ) {
		wowclosesock( s );
		return qfalse;
	}
	while ( got < outLen - 1 && ( n = recv( s, out + got, outLen - 1 - got, 0 ) ) > 0 )
		got += n;
	wowclosesock( s );
	out[got] = 0;
	if ( Q_strncmp( out, "HTTP/1.", 7 ) || !strstr( out, " 200" ) )
		return qfalse;
	body = strstr( out, "\r\n\r\n" );
	if ( !body )
		return qfalse;
	memmove( out, body + 4, strlen( body + 4 ) + 1 );
	return qtrue;
}

// the number after "key": in a JSON text (the first one), or qfalse
static qboolean WoW_JsonNumber( const char *json, const char *key, float *v ) {
	char pat[64];
	const char *p;
	Com_sprintf( pat, sizeof( pat ), "\"%s\":", key );
	p = strstr( json, pat );
	if ( !p )
		return qfalse;
	p += strlen( pat );
	while ( *p == ' ' )
		p++;
	if ( !( ( *p >= '0' && *p <= '9' ) || *p == '-' || *p == '.' ) )
		return qfalse;
	*v = (float)atof( p );
	return qtrue;
}

// WMO weather code (open-meteo) and the wind (km/h) -> a kind of weather and its grade (1 light, 2 medium, 3 heavy):
// fog (45, 48), drizzle (51-57), rain (61-67, 80-82), snow (71-77, 85, 86), thunder (95-99), else wind when it blows
// at 30 km/h or more (a sandstorm where the zone has them), else none
static void WoW_FromWMO( int code, float wind, char *kind, int kindLen, float *grade ) {
	Q_strncpyz( kind, "none", kindLen );
	*grade = 0.0f;
	if ( code == 45 || code == 48 ) {
		Q_strncpyz( kind, "fog", kindLen ); *grade = 2.0f;
	} else if ( code >= 51 && code <= 57 ) {
		Q_strncpyz( kind, "drizzle", kindLen ); *grade = 1.0f;
	} else if ( code >= 61 && code <= 67 ) {		// 61 slight, 63 moderate, 65 heavy; 66, 67 freezing
		Q_strncpyz( kind, "rain", kindLen ); *grade = ( code == 61 || code == 66 ) ? 1.0f : ( code == 63 ) ? 2.0f : 3.0f;
	} else if ( code >= 80 && code <= 82 ) {		// rain showers
		Q_strncpyz( kind, "rain", kindLen ); *grade = (float)( code - 79 );
	} else if ( code >= 95 ) {						// thunderstorm
		Q_strncpyz( kind, "thunder", kindLen ); *grade = 3.0f;
	} else if ( code >= 71 && code <= 77 ) {		// snow 71 slight, 73 moderate, 75 heavy, 77 grains
		Q_strncpyz( kind, "snow", kindLen ); *grade = ( code == 71 || code == 77 ) ? 1.0f : ( code == 73 ) ? 2.0f : 3.0f;
	} else if ( code == 85 || code == 86 ) {		// snow showers
		Q_strncpyz( kind, "snow", kindLen ); *grade = ( code == 85 ) ? 1.0f : 3.0f;
	} else if ( wind >= 30.0f ) {
		Q_strncpyz( kind, "wind", kindLen ); *grade = ( wind >= 60.0f ) ? 3.0f : ( wind >= 45.0f ) ? 2.0f : 1.0f;
	}
}

#ifdef _WIN32
static DWORD WINAPI WoW_FetchThread( LPVOID arg )
#else
static void *WoW_FetchThread( void *arg )
#endif
{
	static char buf[16384];
	float lat = 0.0f, lon = 0.0f, code = -1.0f, wind = 0.0f;
	qboolean have = qfalse;
	(void)arg;

	s_wowFetchError[0] = 0;
	if ( Q_stricmp( s_wowFetchLocation, "auto" ) ) {
		have = ( sscanf( s_wowFetchLocation, "%f , %f", &lat, &lon ) == 2 ) ? qtrue : qfalse;
		if ( !have )
			Q_strncpyz( s_wowFetchError, "g_wowLocation is not \"lat,lon\" or \"auto\"", sizeof( s_wowFetchError ) );
	} else if ( WoW_HttpGet( "ip-api.com", "/json/?fields=lat,lon", buf, sizeof( buf ) )
		&& WoW_JsonNumber( buf, "lat", &lat ) && WoW_JsonNumber( buf, "lon", &lon ) ) {
		have = qtrue;
	} else {
		Q_strncpyz( s_wowFetchError, "the host's place could not be found (ip-api.com)", sizeof( s_wowFetchError ) );
	}
	if ( have ) {
		char path[256];
		Com_sprintf( path, sizeof( path ), "/v1/forecast?latitude=%.2f&longitude=%.2f&current=weather_code,wind_speed_10m", lat, lon );
		if ( WoW_HttpGet( "api.open-meteo.com", path, buf, sizeof( buf ) ) ) {
			const char *cur = strstr( buf, "\"current\":" );
			if ( !cur || !WoW_JsonNumber( cur, "weather_code", &code ) )
				code = -1.0f;
			if ( cur && !WoW_JsonNumber( cur, "wind_speed_10m", &wind ) )
				wind = 0.0f;
		}
		if ( code < 0.0f )
			Q_strncpyz( s_wowFetchError, "no current weather from open-meteo.com", sizeof( s_wowFetchError ) );
	}
	s_wowFetchCode = (int)code;
	if ( code >= 0.0f )
		WoW_FromWMO( (int)code, wind, s_wowFetchKind, sizeof( s_wowFetchKind ), &s_wowFetchIntensity );
	s_wowFetchDone = 1;
	s_wowFetchBusy = 0;
#ifdef _WIN32
	return 0;
#else
	return NULL;
#endif
}

static void WoW_StartFetch( void ) {
	if ( s_wowFetchBusy )
		return;
	Q_strncpyz( s_wowFetchLocation, g_wowLocation.string[0] ? g_wowLocation.string : "auto", sizeof( s_wowFetchLocation ) );
	s_wowFetchBusy = 1;
	s_wowFetchDone = 0;
#ifdef _WIN32
	{
		static qboolean wsa = qfalse;
		HANDLE h;
		if ( !wsa ) {
			WSADATA d;
			wsa = ( WSAStartup( MAKEWORD( 2, 2 ), &d ) == 0 ) ? qtrue : qfalse;
		}
		h = CreateThread( NULL, 0, WoW_FetchThread, NULL, 0, NULL );
		if ( h )
			CloseHandle( h );
		else
			s_wowFetchBusy = 0;
	}
#else
	{
		pthread_t t;
		if ( pthread_create( &t, NULL, WoW_FetchThread, NULL ) == 0 )
			pthread_detach( t );
		else
			s_wowFetchBusy = 0;
	}
#endif
}

/*
================
G_WoWRealWeather

g_wowWeather "real": the last fetched real weather at the host into kind / grade (WoW_FromWMO); starts a new fetch every
g_wowWeatherRefresh minutes (the first at once). qtrue when the weather changed since the last call.
================
*/
qboolean G_WoWRealWeather( char *kind, int kindLen, float *intensity ) {
	static int nextFetch = 0, forLevel = -1;
	static char lastKind[16] = "none";
	static float lastIntensity = 0.0f;
	qboolean changed = qfalse;

	if ( forLevel != level.startTime ) {
		forLevel = level.startTime;
		nextFetch = level.time;
		changed = qtrue;
	}
	if ( s_wowFetchDone ) {
		s_wowFetchDone = 0;
		if ( s_wowFetchCode >= 0 ) {
			if ( Q_stricmp( lastKind, s_wowFetchKind ) || lastIntensity != s_wowFetchIntensity )
				changed = qtrue;
			Q_strncpyz( lastKind, s_wowFetchKind, sizeof( lastKind ) );
			lastIntensity = s_wowFetchIntensity;
			trap->Print( "WoW weather: real weather at the host: WMO code %i -> %s, grade %.0f\n", s_wowFetchCode, lastKind, lastIntensity );
		} else {
			trap->Print( "WoW weather: %s; keeping %s\n", s_wowFetchError, lastKind );
		}
	}
	if ( level.time >= nextFetch ) {
		nextFetch = level.time + 60000 * ( g_wowWeatherRefresh.integer > 1 ? g_wowWeatherRefresh.integer : 1 );
		WoW_StartFetch();
	}
	Q_strncpyz( kind, lastKind, kindLen );
	*intensity = lastIntensity;
	return changed;
}

/*
================
G_WoWClockFrame

g_wowRealTime 1: the host's local time of day in WoW's half-minutes (0-2880) with the level time it was taken at,
in the server info (g_wowClock), renewed every minute; cgame keeps it running in between (CG_WoWClockFrame).
================
*/
void G_WoWClockFrame( void ) {
	static int next = 0, forLevel = -1;
	time_t now;
	struct tm *lt;
	float hm;

	if ( forLevel != level.startTime ) {
		forLevel = level.startTime;
		next = 0;
	}
	if ( !g_wowRealTime.integer ) {
		if ( g_wowClock.string[0] )
			trap->Cvar_Set( "g_wowClock", "" );
		return;
	}
	if ( level.time < next )
		return;
	next = level.time + 60000;
	now = time( NULL );
	lt = localtime( &now );
	if ( !lt )
		return;
	hm = ( lt->tm_hour * 60.0f + lt->tm_min + lt->tm_sec / 60.0f ) * 2.0f;
	trap->Cvar_Set( "g_wowClock", va( "%.2f %i", hm, level.time ) );
}
