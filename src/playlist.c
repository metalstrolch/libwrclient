
/*
 * libwrclient - webradio client library
 *
 * Released under MIT license, see LICENSE.txt
 */

// AAC (ADTS) decoder, using libfaad

#include "internal.h"

static void WRC__clear_playlist(struct WRC__Playlist * playlist);

/* Count the number of lines in given text buffer */
static size_t line_count (void * data, size_t size)
{
    size_t count = (size > 0)? 1 : 0;
    size_t a;
    for(a = 0; a < size; a++)
    {
        if(((char*)data)[a] == '\n')
	    count ++;
    }
    return count;
}

static size_t find_tag (char ** array, size_t lines, const char * tag, size_t offset)
{
    for(size_t a = offset; a < lines; a++)
    {
        if(array[a] != NULL)
	{
	   if( strstr(array[a], tag) != NULL)
	   {
	       /*found it*/
	       return a;
	   }
	}
    }
    return -1;
}

static size_t get_lines (void * data, size_t size, char** array, size_t lines)
{
    size_t str_found = 0;
    if((array == NULL) || (lines == 0))
    {
        return str_found;
    }
    char * start = (char *) data;
    size_t a = 0;
    for(a = 0; (a < size) && (str_found < lines); a++)
    {
        if(((char *) data)[a] == '\n')
	{
	    size_t s_size = &((char*)data)[a] - start;
	    array[str_found] = (char*) malloc (s_size +1);
	    memcpy(array[str_found], start, s_size);
	    array[str_found][s_size] = 0;
	    // eliminate CR if present
	    if(array[str_found][s_size - 1] == 0x0D)
	    {
                array[str_found][s_size - 1] = 0;
            }
	    str_found ++;
	    start = &((char*) data)[a + 1];
	}
    }
    /* Last string does not end with newline */
    if((a == size) && (str_found < lines))
    {
	size_t s_size = &((char*)data)[a] - start;
	array[str_found] = (char*) malloc (s_size +1);
	memcpy(array[str_found], start, s_size);
	array[str_found][s_size] = 0;
	// eliminate CR if present
	if(array[str_found][s_size - 1] == 0x0D)
	{
            array[str_found][s_size - 1] = 0;
        }
	str_found ++;
    }
    return str_found;
}

static char * decodeMapTag(const char * tag)
{
    char * buffer = NULL;
    const char * URI = strstr(tag, "URI=\"");
    if(URI != NULL)
    {
        URI += 5; /* Skip "URI=\"" */
        buffer = malloc(strlen(URI) +1);
	size_t a = 0;
	for(; (URI[a] != 0) && (URI[a] != '\"') ; a ++)
	{
	    buffer[a] = URI[a];
	    buffer[a+1] = 0;
	}
    }

    return buffer;
}

static char * decodeExtinfTag(const char * tag)
{
    char * buffer = NULL;
    /* find first ',' in tag */
    size_t a = 0;
    for(a = 0; tag[a] != 0; a++)
    {
        if(tag[a] == ',')
	{
	    buffer=(char *) malloc(strlen(&(tag[a +1])));
	    sprintf(buffer, "%s", &(tag[a +1]));
	    return buffer;
	}
    }
    return buffer;
}

static char * handleRootRelativeUrl(WRC_Stream* ctx, const char * url)
{
    /* get base url from playlist */
    if(ctx->playlist.last_url == NULL)
        return NULL;

    /* copy the stream to make it editable */
    char * buffer = (char *) malloc(strlen(ctx->playlist.last_url) + strlen(url) +1);
    sprintf(buffer, "%s", ctx->playlist.last_url);

    /* find the "//" */
    size_t a = 0;
    while(buffer[a] != 0)
    {
        if((buffer[a] == '/') && (buffer[a+1] == '/'))
	{
	    /* got "//". Find next / */
	    a += 2; /* skip the // */
	    while(buffer[a] != 0)
	    {
	        if(buffer[a] == '/')
		{
		    buffer[a] = 0;
		}
		else
		{
		    a ++;
		}
	    }
	}
	else
	{
	    a ++;
	}
    }
    /* add relative url */
    sprintf(&buffer[strlen(buffer)],"%s", url);
    return buffer;

}

static char * handleRelativeUrl(WRC_Stream* ctx, const char * url)
{
    /* get base url from playlist */
    if(ctx->playlist.last_url == NULL)
        return NULL;

    /* copy the stream to make it editable */
    char * buffer = (char *) malloc(strlen(ctx->playlist.last_url) + strlen(url) +1);
    sprintf(buffer, "%s", ctx->playlist.last_url);
    /* cut off all parameters if any */
    for(size_t a=0; buffer[a] != 0; a ++)
    {
        if(buffer[a] == '?')
	{
	    buffer[a] = 0;
	    break;
	}
    }
    /* find first / from behind */
    for(size_t a= strlen(buffer) - 1; a > 0; a--)
    {
        if(buffer[a] == '/')
	{
	    buffer[a+1] = 0;
	    break;
	}
    }

    /* add relative url */
    sprintf(&buffer[strlen(buffer)],"%s", url);
    return buffer;
}

static bool updateUrls(WRC_Stream* ctx, const char * url, const char * title, int sequence)
{
    if((strstr(url, "http://") == NULL)
        && (strstr(url, "HTTP://") == NULL)
        && (strstr(url, "https://") == NULL)
        && (strstr(url, "HTTPS://") == NULL))
    {
        char * fixed_url = NULL;
        if(url[0] == '/')
            fixed_url=handleRootRelativeUrl(ctx, url);
        else
            fixed_url=handleRelativeUrl(ctx, url);
        //printf("Found relative URL \"%s\"\n", fixed_url);
	WRC__playlist_add(&(ctx->playlist), fixed_url, title, sequence);
	if(fixed_url != NULL)
	    free(fixed_url);
    }
    else
    {
        //printf("Found URL \"%s\"\n", url);
	WRC__playlist_add(&(ctx->playlist), url, title, sequence);
    }
    return true;
}

static void playlistUpdateLast(struct WRC__Playlist * playlist, const char * url)
{
    if(playlist->last_url != NULL)
        free(playlist->last_url);
    playlist->last_url=NULL;
    if(url == NULL)
        return;
    playlist->last_url = (char *) malloc(strlen(url) +1);
    sprintf(playlist->last_url, "%s", url);
}

static void playlistUpdatePlaylistUrl(struct WRC__Playlist * playlist, const char * url)
{
    if(playlist->playlist_url != NULL)
        free(playlist->playlist_url);
    playlist->playlist_url=NULL;
    if(url == NULL)
        return;
    playlist->playlist_url = (char *) malloc(strlen(url) +1);
    sprintf(playlist->playlist_url, "%s", url);
}

bool WRC__decodePlaylistDefer(WRC_Stream* ctx, void* data, size_t size)
{
	/* We need to wait until playlist strem, finishes and just collect all data
	 * until then in buffer*/
	if(ctx->playlist.buffer == NULL)
	{
		ctx->playlist.buffer = malloc(size +1);
		if(ctx->playlist.buffer == NULL)
			return false;
		memcpy(ctx->playlist.buffer, data, size);
		/* Paranoia. Ensure trailing 0 */
		((char *)data)[size] = 0;
		ctx->playlist.buffer_size=size;
	}
	else
	{
		ctx->playlist.buffer = realloc(ctx->playlist.buffer, ctx->playlist.buffer_size + size +1);
		if(ctx->playlist.buffer == NULL)
			return false;
		memcpy(ctx->playlist.buffer + ctx->playlist.buffer_size, data, size);
		/* Paranoia. Ensure trailing 0 */
		((char *)data)[ctx->playlist.buffer_size + size] = 0;
		ctx->playlist.buffer_size+=size;
	}
	return true;
}

bool WRC__decodePlaylist(WRC_Stream* ctx, void* data, size_t size)
{
	int lines = line_count(data, size);
	char ** line_array;
	int sequence = ++(ctx->playlist.sequence);
	//printf("Got %d lines in playlist\n", lines);
	line_array=(char **) malloc(lines * sizeof(char*));
	memset(line_array, 0, lines * sizeof(char*));

	lines = get_lines(data, size, line_array, lines);
	//for(int a = 0; a < lines; a++)
	//{
	//    printf("Line %d: \"%s\"\n", a, line_array[a]); 
	//}

	ctx->playlist.complete = false;
	/* Now we got the playlist line by line in line_array. Time to check
	 * what kind of playlist we have */
	if(find_tag(line_array, lines, "#EXTM3U", 0) != -1)
	{
	    //printf("Found a M3U Playlist\n");
	    size_t durationtag = -1;
	    if(find_tag(line_array, lines, "#EXT-X-STREAM-INF", 0) != -1)
	    {
	        /* HLS master playlist. Search for #EXT-X-STREAM-INF */
                playlistUpdatePlaylistUrl(&(ctx->playlist), ctx->playlist.last_url);
	        /* Clear pld playlist entries here */
	        WRC__clear_playlist(&ctx->playlist);
		/* part if HLS protol */
		ctx->playlist.hls=true;;
		size_t offset = find_tag(line_array, lines, "#EXT-X-STREAM-INF", 0);
		for(; offset != -1; offset = find_tag(line_array, lines, "#EXT-X-STREAM-INF", offset))
		{
		    if(offset < lines -1)
		    {
		        /* we keep only the last entry of the mater playlist here */
	                WRC__clear_playlist(&ctx->playlist);
			updateUrls(ctx, line_array[offset +1], NULL, sequence);
		    }
		    offset ++;
		}
		ctx->playlist.complete = true;
            }
	    else if((durationtag = find_tag(line_array, lines, "#EXT-X-TARGETDURATION:", 0)) != -1)
	    {
	        /*HLS program playlist. Search for #EXTINF*/
		/*Keep playlst entries, do not free playlist*/
                playlistUpdatePlaylistUrl(&(ctx->playlist), ctx->playlist.last_url);
		/* get sequence number */
		size_t sequencetag = find_tag(line_array, lines, "#EXT-X-MEDIA-SEQUENCE:", 0);
		if(sequencetag != -1)
		{
		    sscanf(line_array[sequencetag], "#EXT-X-MEDIA-SEQUENCE:%u", &sequence);
		}
		//printf("sequence == %d\n", sequence);
		/* get poll time */
		sscanf(line_array[durationtag], "#EXT-X-TARGETDURATION:%u", &(ctx->playlist.polltime));
		//printf("polltime == %d\n", ctx->playlist.polltime);
    		clock_gettime(CLOCK_MONOTONIC, &(ctx->playlist.lastpoll));

	        if(find_tag(line_array, lines, "#EXT-X-ENDLIST", 0) != -1)
		{
		    ctx->playlist.complete = true;
		}

		/* find #EXT-X-MAP URI and add it to playlist */
		size_t maptag = find_tag(line_array, lines, "#EXT-X-MAP:", 0);
		if(maptag != -1)
		{
		    //#EXT-X-MAP:URI="/dyseg/map/es/0:r1-live-1:1:1795679958167-a-1/init.mp4"
		    char * mapUri = decodeMapTag(line_array[maptag]);
		    if(mapUri != NULL)
		    {
			updateUrls(ctx, mapUri, NULL, sequence);
		        free(mapUri);
		    }
		}

		/* find EXTINF tag and add playlist entries */
		size_t offset = find_tag(line_array, lines, "#EXTINF", 0);
		for(; offset != -1; offset = find_tag(line_array, lines, "#EXTINF", offset))
		{
                    char * title = decodeExtinfTag(line_array[offset]);
		    if(offset < lines -1)
		    {
			updateUrls(ctx, line_array[offset +1], title, sequence);
		    }
		    if(title != NULL)
                       free(title);
		    offset ++;
		}
		ctx->playlist.hls=true;
            }
	    else if(find_tag(line_array, lines, "#EXTINF", 0) != -1)
	    {
	        /* Standard playlist. Search for #EXTINF */
	        /* Clear old playlist entries here */
	        WRC__clear_playlist(&ctx->playlist);
		size_t offset = find_tag(line_array, lines, "#EXTINF", 0);
		for(; offset != -1; offset = find_tag(line_array, lines, "#EXTINF", offset))
		{
		    if(offset < lines -1)
		    {
			updateUrls(ctx, line_array[offset +1], NULL, sequence);
		    }
		    offset ++;
		}
		ctx->playlist.hls=false;
		ctx->playlist.complete = true;
            }
	    if(ctx->playlist.hls)
	    {
	        //printf("is HLS\n");
	    }
	}
	else if(find_tag(line_array, lines, "[playlist]", 0) !=-1)
	{
	    //printf("found .pls Playlist\n");
	    /* Clear pld playlist entries here */
	    WRC__clear_playlist(&ctx->playlist);
	    size_t offset = find_tag(line_array, lines, "File", 0);
	    for(; offset != -1; offset = find_tag(line_array, lines, "File", offset))
	    {
                char * equal = NULL;
                equal = strstr(line_array[offset], "=");
                if(equal != NULL)
                {
                    equal ++; // skip "="
		    updateUrls(ctx, equal, NULL, sequence);
                }
		offset ++;
	    }
	    ctx->playlist.complete = true;
	}
	else
	{
	    printf("Undetectable playlist type. Try to guess raw links.\n");
	    /* Clear pld playlist entries here */
	    WRC__clear_playlist(&ctx->playlist);
	    size_t offset = find_tag(line_array, lines, "http://", 0);
	    for(; offset != -1; offset = find_tag(line_array, lines, "http://", offset))
	    {
		updateUrls(ctx, line_array[offset], NULL, sequence);
		offset ++;
	    }
	    ctx->playlist.complete = true;
	}
	

        for(size_t a = 0; a < lines; a++)
	{
	    if(line_array[a] != NULL)
	        free(line_array[a]);
	}
	free(line_array);

	if(lines == 0)
	{
		WRC__errorReset(ctx, WRC_ERR_UNSUPPORTED_FORMAT, "playlist contains no url");
		return false;
	}
	WRC__playlist_remove_not_seqence(&(ctx->playlist), sequence);
	return true;
}

void WRC__init_playlist(struct WRC__Playlist * playlist)
{
    playlist->first=NULL;
    playlist->end=NULL;
    playlist->playlist_url=NULL;
    playlist->last_url=NULL;
    playlist->hls=false;
    playlist->complete=false;
    playlist->polltime = 0;
    playlist->buffer=NULL;
    playlist->buffer_size=0;
    playlist->sequence=0;
}

static void WRC__clear_playlist(struct WRC__Playlist * playlist)
{
    struct WRC__Playlist_Entry* entry = playlist->first;
    int count = 0;
    while(entry != NULL)
    {
        struct WRC__Playlist_Entry* to_free = entry;
        
        if(entry != playlist->end)
	{
	    entry = entry->next;
	}
	else
	{
	    entry = NULL;
	}
	/* as we clear everything, no need to adjust the linkage */
	if(to_free->url != NULL)
	{
	    free (to_free->url);
	}
	if(to_free->title != NULL)
	{
	    free (to_free->title);
	}
	free(to_free);
	count ++;
    }
    //printf("Removed %d entries from playlist\n", count);
    if(playlist->buffer != NULL)
    {
        free(playlist->buffer);
    }
    playlist->first=NULL;
    playlist->end=NULL;
    playlist->hls=false;
    playlist->complete=false;
    playlist->polltime = 0;
    playlist->buffer=NULL;
    playlist->buffer_size=0;
    playlist->sequence=0;
}

void WRC__free_playlist(struct WRC__Playlist * playlist)
{
    WRC__clear_playlist(playlist);
    if(playlist->playlist_url != NULL)
    {
        free(playlist->playlist_url);
    }
    if(playlist->last_url != NULL)
    {
        free(playlist->last_url);
    }
    /* reset content */
    WRC__init_playlist(playlist);
}

bool WRC__playlist_add(struct WRC__Playlist * playlist, const char * url, const char * title, int sequence)
{
    /* check if we already have that entry */
    struct WRC__Playlist_Entry* entry = playlist->first;
    while(entry != NULL)
    {
        if(strcmp(entry->url, url) == 0)
	{
	    /* already known. Update sequence and title and bail out */
	    if(title != NULL)
	    {
                if(entry->title != NULL)
                    free(entry->title);
                entry->title = (char *) malloc(strlen(title) +1);
		sprintf(entry->title, "%s", title);
	    }
	    entry->sequence = sequence;
	    return false;
	}
        if(entry != playlist->end)
	{
	    entry = entry->next;
	}
	else
	{
	    entry = NULL;
	}
    }

    /* still there, add at the end */
    /* allocate a new playlist entry */
    entry = (struct WRC__Playlist_Entry *) malloc (sizeof(struct WRC__Playlist_Entry));
    entry->url = (char *) malloc(strlen(url) +1);
    if(title != NULL)
    {
        entry->title = (char *) malloc(strlen(title) +1);
        sprintf(entry->title, "%s", title);
    }
    else
    {
        entry->title = (char *) malloc(1);
        entry->title[0] = 0;
    }
    sprintf(entry->url, "%s", url);
    entry->sequence = sequence;
    entry->next = NULL;
    entry->last = NULL;
    entry->played=false;
    //printf("Add playlist entry: %s \"%s\"\n", entry->url, entry->title);
    /* add it last in list */
    if(playlist->first == NULL || playlist->end == NULL)
    {
        playlist->first=entry;
	playlist->end=entry;
    }
    else
    {
        entry->last = playlist->end;
        entry->last->next = entry;
        playlist->end = entry;
    }
}

const char * WRC__playlist_get_playlist_url( struct WRC__Playlist* playlist)
{
    playlistUpdateLast(playlist, playlist->playlist_url);

    return playlist->playlist_url;
}

const char * WRC__playlist_get_next(WRC_Stream* ctx)
{
    struct WRC__Playlist_Entry* entry = ctx->playlist.first;
    while(entry != NULL)
    {
        if(!entry->played)
	{
	    entry->played = true;
	    /* remember last url */
            playlistUpdateLast(&(ctx->playlist), entry->url);
            if(entry->title[0] != 0)
                WRC_currentTitle(ctx, entry->title, WRC_TITLE_SOURCE_PLAYLIST);
	    return entry->url;
	}
        if(entry != ctx->playlist.end)
	{
	    entry = entry->next;
	}
	else
	{
	    entry = NULL;
	}
    }
    return NULL;
}

void WRC__playlist_remove_not_seqence(struct WRC__Playlist * playlist, int sequence)
{
    /*Iterate through all entries, and clear all with not matching sequence number */
    int count = 0;
    struct WRC__Playlist_Entry* entry = playlist->first;
    while(entry != NULL)
    {
        if((entry->sequence != sequence) && (entry->played))
	{
	    /* remove entry */
            struct WRC__Playlist_Entry* to_free = entry;
	    if(entry->next != NULL)
	    {
	        /* there is one behind to_delete */
		entry->next->last = entry->last;
	    }
	    else
	    {
	        playlist->end = entry->last;
	    }

	    if(entry->last != NULL)
	    {
	        /* there is one in front of  to_delete */
		entry->last->next = entry->next;
	    }
	    else
	    {
	        playlist->first = entry->next;
	    }

	    entry = entry->next;


	    /* go away */
	    if(to_free->url != NULL)
	    {
	        free (to_free->url);
            }
	    free(to_free);
	    count ++;
	}
	else
	{
	    entry = entry->next;
	}
    }
    //printf("Removed %d entries from playlist\n", count);
}
