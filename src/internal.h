/*
 * libwrclient - webradio client library
 *
 * Copyright (C) 2015-2017 Masterbrain Bytes GmbH & Co. KG
 *
 * Released under MIT license, see LICENSE.txt
 */

// internal declarations shared between .c files
#ifndef SRC_INTERNAL_H_
#define SRC_INTERNAL_H_

#include "webradioclient.h"

#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <curl/curl.h>

#define WRC_OGG 1
#define WRC_MP3 1
#define WRC_AAC 1

#define eprintf(...) fprintf(stderr, __VA_ARGS__) // TODO: remove

#ifdef _WIN32
#define inline __inline
#define strncasecmp _strnicmp
#endif

enum WRC__CONTENT_TYPE {
	WRC_CONTENT_UNKNOWN = 0,
	WRC_CONTENT_PLAYLIST,
	WRC_CONTENT_MP3,
	WRC_CONTENT_OGGVORBIS,
	WRC_CONTENT_AAC,
	WRC_CONTENT_MPEGTS,
	// TODO: other formats?
};

enum WRC__STREAM_STATE {
	WRC__STREAM_FRESH = 0,
	WRC__STREAM_ICY_HEADER_IN_BODY,
	WRC__STREAM_MUSIC,
	WRC__STREAM_PLAYLIST,
	WRC__STREAM_ABORT_GRACEFULLY,
	WRC__STREAM_ABORT_ERROR
};

enum WRC__OGG_DECODE_STATE {
	WRC_OGGDEC_PREINIT = 0,
	WRC_OGGDEC_VORBISINFO,
	WRC_OGGDEC_COMMENT,
	WRC_OGGDEC_SETUP,
	WRC_OGGDEC_STREAMDEC,
	WRC_OGGDEC_OPUSTAGS // opus only: waiting for the OpusTags header
};


// number of samples in the temporary decoding buffer that is then passed to WRC_playbackCB()
// => not more than WRC__decBufSize samples will be sent to the user at once
//static const int WRC__decBufSize = 4096;
#define WRC__decBufSize 4096

#ifdef WRC_MP3
#include <mpg123.h>

struct WRC__mp3Context
{
	mpg123_handle* handle;
	char * id3_title;
	char * id3_artist;
	char * id3_album;
};

bool WRC__decodeMP3(WRC_Stream* ctx, void* data, size_t size);
#endif // WRC_MP3

#ifdef WRC_OGG
#include <vorbis/codec.h>
#include <opus/opus.h>

bool WRC__decodeOGG(WRC_Stream* ctx, void* data, size_t size);

struct WRC__oggVorbisContext
{
	ogg_sync_state   oy; // handles incoming data (bitstream)
	ogg_page         og; // one Ogg page. ogg_packets containing the vorbis data are retrieved from this
	ogg_stream_state os; // tracks decoding pages into packets
	ogg_packet       op; // a single raw packet of data, passed to the (vorbis) codec

	vorbis_info      vi; // contains basic information about the audio, from the vorbis headers
	vorbis_comment   vc; // contains the info from the comment header (artist, title etc)
	vorbis_dsp_state vd; // contains the state of the vorbis (packet to PCM) decoder
	vorbis_block     vb; // local working space for packet->PCM decode

	OpusDecoder*     opusDec; // non-NULL if the current logical stream is ogg/opus
	int              opusPreSkip; // samples (at 48kHz) still to be discarded

	enum WRC__OGG_DECODE_STATE state;
	int maxBufSamplesPerChan;
	bool             audioInited;
};

#endif // WRC_OGG

#ifdef WRC_AAC
#include <neaacdec.h>

bool WRC__decodeAAC(WRC_Stream* ctx, void* data, size_t size);

struct WRC__aacContext
{
	NeAACDecHandle dec;
	bool initialized;
	unsigned char* buf; // unconsumed input (ADTS frames may span chunks)
	size_t bufSize;
	size_t bufCap;

	bool audioInited;
};
#endif // WRC_AAC

static inline int WRC__min(int a, int b) { return a < b ? a : b; }

void WRC__errorReset(WRC_Stream* ctx, int errorCode, const char* format, ...);

#ifdef _WIN32
int WRC__vsnprintf(char *dst, size_t size, const char *format, va_list ap);
int WRC__snprintf(char *dst, size_t size, const char *format, ...);
#else // a platform that has a working (v)snprintf..
#define WRC__vsnprintf vsnprintf
#define WRC__snprintf snprintf
#endif // _WIN32

struct WRC__Playlist_Entry
{
    struct WRC__Playlist_Entry * next;
    struct WRC__Playlist_Entry * last;
    char * url;

    /* HLS meta data */
    char * title;

    bool played;
    int sequence;
};

struct WRC__Playlist
{
    bool hls;
    bool complete;
    int polltime;
    struct timespec lastpoll;
    char * last_url;
    char * playlist_url;
    int sequence;
    struct WRC__Playlist_Entry *first;
    struct WRC__Playlist_Entry *end;

    void * buffer;
    size_t buffer_size;
};

void WRC__init_playlist(struct WRC__Playlist * playlist);
void WRC__free_playlist(struct WRC__Playlist * playlist);
void WRC__playlist_remove_not_seqence(struct WRC__Playlist * playlist, int sequence);
bool WRC__playlist_add(struct WRC__Playlist * playlist, const char * url, const char * title, int sequence);
const char * WRC__playlist_get_next(struct WRC__Stream* ctx);
const char * WRC__playlist_get_playlist_url( struct WRC__Playlist* playlist);

bool WRC__decodePlaylist(WRC_Stream* ctx, void* data, size_t size);
bool WRC__decodePlaylistDefer(WRC_Stream* ctx, void* data, size_t size);

#ifdef WRC_MPEGTS
#include <tsdemux.h>

bool WRC__decodeMpegts(WRC_Stream* ctx, void* data, size_t size);

/* Buffer size is 10 TS packages */
#define WRC__MPEGTS_BUFFER_SIZE 1880
struct WRC__mpegtsContext
{
	bool initialized;
	size_t buffer_size;
	size_t buffer_remaining; /*It's possible not everything can be parsed at once. So somethig may
	                          *be left over in buffer*/
	char buffer[WRC__MPEGTS_BUFFER_SIZE];
	TSDemuxContext ctx;
	enum WRC__CONTENT_TYPE contentType;
};
#endif

/* higher value means higher priority. Order enum accordingly */
enum WRC__TITLE_SOURCE
{
	WRC_TITLE_SOURCE_NONE = 0,
	WRC_TITLE_SOURCE_PLAYLIST,
	WRC_TITLE_SOURCE_ID3,
	WRC_TITLE_SOURCE_OGG,
	WRC_TITLE_SOURCE_ICY
};

void WRC_currentTitle(WRC_Stream* ctx, const char* currentTitle, enum WRC__TITLE_SOURCE source);

struct WRC__Stream
{
	char url[2048];
	struct WRC__Playlist playlist;

	CURL* curl;
	struct curl_slist* headers;
	enum WRC__CONTENT_TYPE contentType;
	char* contentTypeHeaderVal;

	enum WRC__STREAM_STATE streamState;
	bool userAbort;

	char headerBuf[8192];
	int headerBufAfterEndIdx;

	/* icecast meta data */
	int  icyMetaInt;
	// the metadata sent periodically, cannot be more than this
	// two buffers to swap between them (metadata could be split up into multiple packets)
	char icyMetadata[2][256*16];
	char icyMetadataIdx; // 0 or 1 - the currently valid index, will write to the other one, then swap
	int  icyMetaBytesMissing;
	int  icyMetaBytesWritten;
	int  dataReadSinceLastIcyMeta;

	int sampleRate;
	int numChannels;

	char* icyName;
	char* icyGenre;
	char* icyURL;
	char* icyDescription;

#ifdef WRC_MP3
	struct WRC__mp3Context mp3;
#endif

#ifdef WRC_OGG
	struct WRC__oggVorbisContext ogg;
#endif

#ifdef WRC_AAC
	struct WRC__aacContext aac;
#endif

#ifdef WRC_MPEGTS
	struct WRC__mpegtsContext mpegts;
#endif

	// function pointers for the implementation of the current format

	// decode returns true if decoding was successful or if it just needs more data
	//    and false, if there was a non-recoverable error
	bool (*decode)(struct WRC__Stream* ctx, void* data, size_t size);
	void (*shutdown)(struct WRC__Stream* ctx);
#ifdef WRC_MPEGTS
	void (*shutdown_mpegts)(struct WRC__Stream* ctx);
#endif
	char * lastTitle;
	enum WRC__TITLE_SOURCE lastTitleSource;

	// function pointers for callbacks to user-code, so the user can play the decoded music
	// and display (changed) metadata etc

	void* userdata; // this will be passed to the user-specified callbacks

	WRC_playbackCB playbackCB;
	WRC_initAudioCB initAudioCB;

	WRC_stationInfoCB stationInfoCB;
	WRC_currentTitleCB currentTitleCB;
	WRC_reportErrorCB reportErrorCB;
};


#endif /* SRC_INTERNAL_H_ */
