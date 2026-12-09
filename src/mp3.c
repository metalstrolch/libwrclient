/*
 * libwrclient - webradio client library
 *
 * Copyright (C) 2015-2017 Masterbrain Bytes GmbH & Co. KG
 *
 * Released under MIT license, see LICENSE.txt
 */

// mp3 decoder, using libmpg123

#include "internal.h"

#ifdef WRC_MP3

static void shutdownMP3(WRC_Stream* ctx)
{
	if(ctx->mp3.handle != NULL)
	{
		mpg123_close(ctx->mp3.handle);
		mpg123_delete(ctx->mp3.handle);
		ctx->mp3.handle = NULL;
		if(ctx->mp3.id3_title != NULL)
			free (ctx->mp3.id3_title);
		if(ctx->mp3.id3_artist != NULL)
			free (ctx->mp3.id3_artist);
		if(ctx->mp3.id3_album != NULL)
			free (ctx->mp3.id3_album);
		ctx->mp3.id3_title = NULL;
		ctx->mp3.id3_artist = NULL;
		ctx->mp3.id3_album = NULL;
	}
}

static bool initMP3(WRC_Stream* ctx)
{
	mpg123_handle* h = mpg123_new(NULL, NULL);
	ctx->mp3.handle = h;
	ctx->shutdown = shutdownMP3;
	ctx->mp3.id3_title = (char *) malloc(1);
	ctx->mp3.id3_title[0] = 0;
	ctx->mp3.id3_album = (char *) malloc(1);
	ctx->mp3.id3_album[0] = 0;
	ctx->mp3.id3_artist = (char *) malloc(1);
	ctx->mp3.id3_artist[0] = 0;

	if(h == NULL)
	{
		eprintf("WTF, mpg123_new() failed!\n");
		return false;
	}

	mpg123_format_none(h);
	if(mpg123_format(h, 44100, MPG123_STEREO, MPG123_ENC_SIGNED_16) != MPG123_OK)
	{
		eprintf("setting ouput format for mpg123 failed!\n");
		return false;
	}

	ctx->numChannels = 2;
	ctx->sampleRate = 44100;

	if(!ctx->initAudioCB(ctx->userdata, ctx->sampleRate, ctx->numChannels))
	{
		WRC__errorReset(ctx, WRC_ERR_INIT_AUDIO_FAILED,
				"calling initAudioCB(userdata, %d, %d) failed - samplerate/numchannels not supported?!",
				ctx->sampleRate, ctx->numChannels);

		return false;
	}

	mpg123_open_feed(h);

	return true;
}
// Helper to safely print fixed-length ID3v1 strings (not null-terminated)
void print_v1_field(const char *label, const char *data, size_t size) {
    char buf[31] = {0};
    if (size > 30) size = 30;
    for (size_t i = 0; i < size; ++i) buf[i] = data[i];
    printf("  %s: %s\n", label, buf);
}

void print_id3(WRC_Stream* ctx) {
    bool changed = false;
    mpg123_id3v1 *v1 = NULL;
    mpg123_id3v2 *v2 = NULL;

    if (mpg123_id3(ctx->mp3.handle, &v1, &v2) == MPG123_OK) {
        if (v2 != NULL) {
            //printf("--- ID3v2 Metadata ---\n");
            if (v2->title)
	    {
		if(ctx->mp3.id3_title != NULL)
		{
		    if(strcmp(v2->title->p, ctx->mp3.id3_title) != 0)
                       changed = true;
                    free(ctx->mp3.id3_title);
		}
		else
		{
                    changed = true;
		}
		ctx->mp3.id3_title = (char *) malloc(strlen(v2->title->p) +1);
                sprintf(ctx->mp3.id3_title, "%s", v2->title->p);
	    }
            if (v2->artist)
	    {
		if(ctx->mp3.id3_artist != NULL)
		{
		    if(strcmp(v2->artist->p, ctx->mp3.id3_artist) != 0)
                       changed = true;
                    free(ctx->mp3.id3_artist);
		}
		else
		{
                    changed = true;
		}
		ctx->mp3.id3_artist = (char *) malloc(strlen(v2->artist->p) +1);
                sprintf(ctx->mp3.id3_artist, "%s", v2->artist->p);
	    }
            if (v2->album)
	    {
		if(ctx->mp3.id3_album != NULL)
		{
		    if(strcmp(v2->album->p, ctx->mp3.id3_album) != 0)
                       changed = true;
                    free(ctx->mp3.id3_album);
		}
		else
		{
                    changed = true;
		}
		ctx->mp3.id3_album = (char *) malloc(strlen(v2->album->p) +1);
                sprintf(ctx->mp3.id3_album, "%s", v2->album->p);
	    }
        }
        if (v1 != NULL) {
            printf("--- ID3v1 Metadata ---\n");
            print_v1_field("Title",  v1->title,  sizeof(v1->title));
            print_v1_field("Artist", v1->artist, sizeof(v1->artist));
            print_v1_field("Album",  v1->album,  sizeof(v1->album));
	    /* we ignore idv1 meta data for now. Should not be used on web radio */
        }
	if(changed)
	{
            char * buffer = (char *) malloc (strlen(ctx->mp3.id3_artist) + strlen(ctx->mp3.id3_title) + strlen(ctx->mp3.id3_album) + 6 + 1);
            sprintf(buffer, "%s - %s - %s", ctx->mp3.id3_artist, ctx->mp3.id3_title, ctx->mp3.id3_album);
            WRC_currentTitle(ctx, buffer, WRC_TITLE_SOURCE_ID3);
            free (buffer);
	}
    }
}

bool WRC__decodeMP3(WRC_Stream* ctx, void* data, size_t size)
{
	unsigned char decBuf[WRC__decBufSize*sizeof(int16_t)];

	if(ctx->mp3.handle == NULL && !initMP3(ctx))
	{
		return false;
	}

	if(size == 0)
	{
		return true;
	}

	size_t decSize=0;
	int mRet = mpg123_decode(ctx->mp3.handle, data, size, decBuf, sizeof(decBuf), &decSize);
	if(mRet == MPG123_ERR)
	{
		eprintf("mpg123_decode failed: %s\n", mpg123_strerror(ctx->mp3.handle)); // TODO: remove
		return true; // TODO: is there any chance the next try will succeed?
	}

	if(decSize != 0)
	{
		ctx->playbackCB(ctx->userdata, (int16_t*)decBuf, decSize/sizeof(int16_t));
	}

	while(mRet != MPG123_ERR && mRet != MPG123_NEED_MORE)
	{
		// get as much decoded audio as available from last feed
		mRet = mpg123_decode(ctx->mp3.handle, NULL, 0, decBuf, sizeof(decBuf), &decSize);
		if(decSize != 0)
		{
			ctx->playbackCB(ctx->userdata, (int16_t*)decBuf, decSize/sizeof(int16_t));
		}
		// Check if new ID3 metadata was encountered in the stream
		int meta = mpg123_meta_check(ctx->mp3.handle);
		if (meta & MPG123_NEW_ID3) {
			print_id3(ctx);
		}

	}

	/*
	struct mpg123_frameinfo fi;
	mpg123_info(ctx->mp3.handle, &fi);
	printf("# bitrate: %d vbr: %d\n", fi.bitrate, fi.vbr);
	*/
	return true;
}

#endif // WRC_MP3
