/*
 * qmate - terminal sharing server
 * Derived from tmate-ssh-server (MIT); see the NOTICE file.
 * Copyright (c) jim-c
 * ISC licensed; see the LICENSE file.
 */

#include "qmate.h"
#include "qmate-protocol.h"

static void on_encoder_buffer_ready(__unused evutil_socket_t fd,
				    __unused short what, void *arg)
{
	struct qmate_encoder *encoder = arg;

	encoder->ev_active = false;
	encoder->ready_callback(encoder->userdata, encoder->buffer);
}

static int on_encoder_write(void *userdata, const char *buf, size_t len)
{
	struct qmate_encoder *encoder = userdata;

	if (evbuffer_add(encoder->buffer, buf, len) < 0)
		qmate_fatal("Cannot buffer encoded data");

	if (!encoder->ev_active) {
		event_active(&encoder->ev_buffer, EV_READ, 0);
		encoder->ev_active = true;
	}

	return 0;
}

/* Really sad hack, but we can get away with it */
#define qmate_encoder_from_pk(pk) ((struct qmate_encoder *)pk)

void msgpack_pack_string(msgpack_packer *pk, const char *str)
{
	size_t len = strlen(str);

	if (qmate_encoder_from_pk(pk)->mpac_version >= 5) {
		msgpack_pack_str(pk, len);
		msgpack_pack_str_body(pk, str, len);
	} else {
		msgpack_pack_v4raw(pk, len);
		msgpack_pack_v4raw_body(pk, str, len);
	}
}

void msgpack_pack_boolean(msgpack_packer *pk, bool value)
{
	if (value)
		msgpack_pack_true(pk);
	else
		msgpack_pack_false(pk);
}

/* Copy/pasted from msgpack sources, except we include the v4 support */
int _msgpack_pack_object(msgpack_packer* pk, msgpack_object d)
{
	switch(d.type) {
		case MSGPACK_OBJECT_NIL:
			return msgpack_pack_nil(pk);

		case MSGPACK_OBJECT_BOOLEAN:
			if(d.via.boolean) {
				return msgpack_pack_true(pk);
			} else {
				return msgpack_pack_false(pk);
			}

		case MSGPACK_OBJECT_POSITIVE_INTEGER:
			return msgpack_pack_uint64(pk, d.via.u64);

		case MSGPACK_OBJECT_NEGATIVE_INTEGER:
			return msgpack_pack_int64(pk, d.via.i64);

		case MSGPACK_OBJECT_FLOAT:
			return msgpack_pack_double(pk, d.via.f64);

		case MSGPACK_OBJECT_STR:
			{
				/* XXX using bin types anyway! */
				if (qmate_encoder_from_pk(pk)->mpac_version >= 5) {
					int ret = msgpack_pack_bin(pk, d.via.str.size);
					if(ret < 0) { return ret; }
					return msgpack_pack_bin_body(pk, d.via.str.ptr, d.via.str.size);
				} else {
					int ret = msgpack_pack_v4raw(pk, d.via.str.size);
					if(ret < 0) { return ret; }
					return msgpack_pack_v4raw_body(pk, d.via.str.ptr, d.via.str.size);
				}
			}

		case MSGPACK_OBJECT_BIN:
			{
				if (qmate_encoder_from_pk(pk)->mpac_version >= 5) {
					int ret = msgpack_pack_bin(pk, d.via.bin.size);
					if(ret < 0) { return ret; }
					return msgpack_pack_bin_body(pk, d.via.bin.ptr, d.via.bin.size);
				} else {
					int ret = msgpack_pack_v4raw(pk, d.via.bin.size);
					if(ret < 0) { return ret; }
					return msgpack_pack_v4raw_body(pk, d.via.bin.ptr, d.via.bin.size);
				}
			}

		case MSGPACK_OBJECT_EXT:
			{
				int ret = msgpack_pack_ext(pk, d.via.ext.size, d.via.ext.type);
				if(ret < 0) { return ret; }
				return msgpack_pack_ext_body(pk, d.via.ext.ptr, d.via.ext.size);
			}

		case MSGPACK_OBJECT_ARRAY:
			{
				int ret = msgpack_pack_array(pk, d.via.array.size);
				if(ret < 0) {
					return ret;
				}
				else {
					msgpack_object* o = d.via.array.ptr;
					msgpack_object* const oend = d.via.array.ptr + d.via.array.size;
					for(; o != oend; ++o) {
						ret = msgpack_pack_object(pk, *o);
						if(ret < 0) { return ret; }
					}

					return 0;
				}
			}

		case MSGPACK_OBJECT_MAP:
			{
				int ret = msgpack_pack_map(pk, d.via.map.size);
				if(ret < 0) {
					return ret;
				}
				else {
					msgpack_object_kv* kv = d.via.map.ptr;
					msgpack_object_kv* const kvend = d.via.map.ptr + d.via.map.size;
					for(; kv != kvend; ++kv) {
						ret = msgpack_pack_object(pk, kv->key);
						if(ret < 0) { return ret; }
						ret = msgpack_pack_object(pk, kv->val);
						if(ret < 0) { return ret; }
					}

					return 0;
				}
			}

		default:
			return -1;
	}
}

void qmate_encoder_init(struct qmate_encoder *encoder,
			qmate_encoder_write_cb *callback,
			void *userdata)
{
	msgpack_packer_init(&encoder->pk, encoder, &on_encoder_write);
	encoder->mpac_version = 5;
	encoder->buffer = evbuffer_new();
	encoder->ready_callback = callback;
	encoder->userdata = userdata;

	if (!encoder->buffer)
		qmate_fatal("Can't allocate buffer");

	event_set(&encoder->ev_buffer, -1,
		  EV_READ | EV_PERSIST, on_encoder_buffer_ready, encoder);

	event_add(&encoder->ev_buffer, NULL);

	encoder->ev_active = false;
}

void qmate_decoder_error(void)
{
	qmate_print_stack_trace();
	qmate_fatal("Received a bad message");
}

void init_unpacker(struct qmate_unpacker *uk, msgpack_object obj)
{
	if (obj.type != MSGPACK_OBJECT_ARRAY)
		qmate_decoder_error();

	uk->argv = obj.via.array.ptr;
	uk->argc = obj.via.array.size;
}

int64_t unpack_int(struct qmate_unpacker *uk)
{
	int64_t val;

	if (uk->argc == 0)
		qmate_decoder_error();

	if (uk->argv[0].type != MSGPACK_OBJECT_POSITIVE_INTEGER &&
	    uk->argv[0].type != MSGPACK_OBJECT_NEGATIVE_INTEGER)
		qmate_decoder_error();

	val = uk->argv[0].via.i64;

	uk->argv++;
	uk->argc--;

	return val;
}

bool unpack_bool(struct qmate_unpacker *uk)
{
	bool val;

	if (uk->argc == 0)
		qmate_decoder_error();

	if (uk->argv[0].type != MSGPACK_OBJECT_BOOLEAN)
		qmate_decoder_error();

	val = uk->argv[0].via.boolean;

	uk->argv++;
	uk->argc--;

	return val;
}

void unpack_buffer(struct qmate_unpacker *uk, const char **buf, size_t *len)
{
	if (uk->argc == 0)
		qmate_decoder_error();

	if (uk->argv[0].type != MSGPACK_OBJECT_STR &&
	    uk->argv[0].type != MSGPACK_OBJECT_BIN)
		qmate_decoder_error();

	*len = uk->argv[0].via.str.size;
	*buf = uk->argv[0].via.str.ptr;

	uk->argv++;
	uk->argc--;
}

char *unpack_string(struct qmate_unpacker *uk)
{
	const char *buf;
	char *alloc_buf;
	size_t len;

	unpack_buffer(uk, &buf, &len);

	alloc_buf = xmalloc(len + 1);
	memcpy(alloc_buf, buf, len);
	alloc_buf[len] = '\0';

	return alloc_buf;
}

void unpack_array(struct qmate_unpacker *uk, struct qmate_unpacker *nested)
{
	if (uk->argc == 0)
		qmate_decoder_error();

	init_unpacker(nested, uk->argv[0]);

	uk->argv++;
	uk->argc--;
}

msgpack_object_type unpack_peek_type(struct qmate_unpacker *uk)
{
	if (uk->argc == 0)
		qmate_decoder_error();
	return uk->argv[0].type;
}

#define UNPACKER_RESERVE_SIZE 1024

void qmate_decoder_init(struct qmate_decoder *decoder, qmate_decoder_reader *reader,
			void *userdata)
{
	if (!msgpack_unpacker_init(&decoder->unpacker, UNPACKER_RESERVE_SIZE))
		qmate_fatal("Cannot initialize the unpacker");
	decoder->reader = reader;
	decoder->userdata = userdata;
}

void qmate_decoder_get_buffer(struct qmate_decoder *decoder,
			      char **buf, size_t *len)
{
	if (msgpack_unpacker_message_size(&decoder->unpacker) > QMATES_MAX_MESSAGE_SIZE) {
		qmate_fatal("Incoming message is too large");
		return;
	}

	if (!msgpack_unpacker_reserve_buffer(&decoder->unpacker, UNPACKER_RESERVE_SIZE))
		qmate_fatal("cannot expand decoder buffer");

	*buf = msgpack_unpacker_buffer(&decoder->unpacker);
	*len = msgpack_unpacker_buffer_capacity(&decoder->unpacker);
}

void qmate_decoder_commit(struct qmate_decoder *decoder, size_t len)
{
	struct qmate_unpacker _uk, *uk = &_uk;
	msgpack_unpacked result;

	msgpack_unpacker_buffer_consumed(&decoder->unpacker, len);

	msgpack_unpacked_init(&result);
	while (msgpack_unpacker_next(&decoder->unpacker, &result)) {
		init_unpacker(uk, result.data);
		decoder->reader(decoder->userdata, uk);
	}
	msgpack_unpacked_destroy(&result);
}
