/*
 * libwrclient - webradio client library
 *
 * Copyright (C) 2015-2017 Masterbrain Bytes GmbH & Co. KG
 *
 * Released under MIT license, see LICENSE.txt
 */

// mp3 decoder, using libmpg123

#include "internal.h"

#ifdef WRC_MPEGTS

void event_cb(TSDemuxContext *ctx, uint16_t pid, TSDEventId event_id, void *data, void *event_cb_context)
{
	WRC_Stream* c = (WRC_Stream*) event_cb_context;
	if(event_id == TSD_EVENT_PMT) {
		TSDPMTData *pmt = (TSDPMTData*)data;
		/* Check if the ts stream contains something we support. If yes subscripe for the PES events of that */
		//printf("PMT\n");
		/* Iterate all program elements */
		for(size_t i=0; i < pmt->program_elements_length; ++i) {
			bool reg = false;
			TSDProgramElement *prog = &pmt->program_elements[i];
			//printf("Stream type %04x\n", prog->stream_type);
#ifdef WRC_AAC
			if(prog->stream_type == 0x0F)
			{
				//printf("ISO/IEC 13818-7 Audio (AAC) with ADTS transport\n");
				reg = true;
				/* remeber we found AAC */
				printf("Got AAC\n");
				c->mpegts.contentType = WRC_CONTENT_AAC;
			}
#endif
#ifdef WRC_MP3
			if(prog->stream_type == 0x03)
			{
				//printf("iISO/IEC 11172 Audio\n");
				reg = true;
				/* remeber we found MP3 */
				printf("Got MP3\n");
				c->mpegts.contentType = WRC_CONTENT_MP3;
			}
#endif
			if(reg)
			{
			        // we'll register to listen to the PES data for this program.
				int reg_types = TSD_REG_PES;
				// register all the PIDs we come across.
				tsd_register_pid(ctx, prog->elementary_pid, reg_types);
			}
		}
	}
	else if(event_id == TSD_EVENT_PES) {
		TSDPESPacket *pes = (TSDPESPacket*) data;
		// This is where we would write the PES data into our buffer.
		//printf("\n====================\n");
		//printf("PID 0x%x PES Packet, Size: %ld, stream_id=%u, pts=%lu, dts=%lu\n", pid, pes->data_bytes_length, pes->stream_id, pes->pts, pes->dts);
#ifdef WRC_AAC
		if(c->mpegts.contentType == WRC_CONTENT_AAC)
		{
			WRC__decodeAAC(c, (void*)pes->data_bytes, pes->data_bytes_length);
		}
#endif
#ifdef WRC_MP3
		if(c->mpegts.contentType == WRC_CONTENT_MP3)
		{
			WRC__decodeMP3(c, (void*)pes->data_bytes, pes->data_bytes_length);
		}
#endif
	}
}

static void shutdownMpegts(WRC_Stream* ctx)
{
	//printf("shutdown mpegts\n");
	// finally end the demux process which will flush any remaining PES data.
	tsd_demux_end(&(ctx->mpegts.ctx));

	// destroy context
	tsd_context_destroy(&(ctx->mpegts.ctx));
	ctx->mpegts.initialized=false;
}

static bool initMpegts(WRC_Stream* ctx)
{
	ctx->mpegts.buffer_size = WRC__MPEGTS_BUFFER_SIZE;
	ctx->mpegts.buffer_remaining = 0;
	ctx->mpegts.contentType = WRC_CONTENT_UNKNOWN;
	/* set default values onto the context. */
	tsd_context_init(&(ctx->mpegts.ctx));
	/* add a callback.
	   the callback is used to determine which PIDs contain the data we want
	   to demux. We also receive PES data for any PIDs that we register later on.
	*/
	tsd_set_event_callback(&(ctx->mpegts.ctx), event_cb, (void *) ctx);
	ctx->shutdown_mpegts = shutdownMpegts;
	ctx->mpegts.initialized = true;
}

bool WRC__decodeMpegts(WRC_Stream* ctx, void* data, size_t size)
{
	struct WRC__mpegtsContext *c = &(ctx->mpegts);
	size_t consumed = 0;
	if(!ctx->mpegts.initialized)
	{
	    initMpegts(ctx);
	}
	/* here data is consumed as soon as it was written to the buffer.
	 * if it cannot be decoded it remains there. */
	while(consumed < size)
	{
		size_t available = c->buffer_size - c->buffer_remaining;
		size_t consume = (available < (size - consumed))? available: (size - consumed);
		//printf("availabe %ld, consume %ld, consumed %ld, remaining %ld\n", available, consume, consumed, c->buffer_remaining);
		memcpy(&(c->buffer[c->buffer_remaining]), data + consumed, consume);
		size_t decoded = 0;
		TSDCode res = tsd_demux(&(c->ctx), c->buffer, c->buffer_remaining + consume, &decoded);
		if(res != TSD_OK)
		{
		    printf("mpegts decoding erros %d\n", res);
		    return false;
		}
		//printf("decoded %ld %ld\n", decoded, c->buffer_remaining + consume);
		if(decoded < (c->buffer_remaining + consume))
		{
			/*Move the remaining bytes first in buffer*/
			size_t remaining = (c->buffer_remaining + consume) - decoded;
			memmove(c->buffer, c->buffer + decoded, remaining);
			/*Remember the amount of remaining data*/
			c->buffer_remaining = remaining;
		}
		else
		{
		    c->buffer_remaining = 0;
		}
		//printf("now remaining %ld\n", c->buffer_remaining);
		consumed += consume;
	}
	return true;

}

#endif
