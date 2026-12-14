#include "audio-helpers.h"
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <util/platform.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
struct pw_client_entry { uint32_t id; char app[ 128 ]; char bin[ 128 ]; };
struct pw_node_entry { uint32_t id; uint32_t client_id; bool is_audio_out; char app[ 128 ]; char bin[ 128 ]; };
struct pw_port_entry { uint32_t id; uint32_t node_id; bool is_out; int ch; };
struct pw_native_audio {
	obs_source_t *parent;
	char target[ 256 ];
	struct pw_thread_loop *loop;
	struct pw_context *ctx;
	struct pw_core *core;
	struct pw_registry *reg;
	struct spa_hook reg_listener;
	struct pw_stream *stream;
	struct spa_hook stream_listener;
	struct pw_client_entry clients[ 128 ];
	size_t n_clients;
	struct pw_node_entry nodes[ 128 ];
	size_t n_nodes;
	struct pw_port_entry ports[ 256 ];
	size_t n_ports;
	uint32_t linked_ports[ 256 ];
	size_t n_linked;
};
static bool ci_contains(const char *hay, const char *needle) {
	if (!hay || !needle || !*needle) return false;
	size_t nl = strlen(needle);
	for (; *hay; hay++) if (strncasecmp(hay, needle, nl) == 0) return true;
	return false;
}
static bool is_sys_app(const char *s) {
	if (!s || !*s) return true;
	return ci_contains(s, "obs") || ci_contains(s, "encodetron") || ci_contains(s, "pipewire") || ci_contains(s, "wireplumber") || ci_contains(s, "pulse") || ci_contains(s, "speech") || ci_contains(s, "input") || ci_contains(s, "portal") || ci_contains(s, "kwin") || ci_contains(s, "plasma");
}
static bool port_already_linked(struct pw_native_audio *a, uint32_t pid) {
	for (size_t i = 0; i < a->n_linked; i++) if (a->linked_ports[ i ] == pid) return true;
	return false;
}
static void try_link_ports(struct pw_native_audio *a) {
	if (!a->stream || !a->core) return;
	uint32_t my_node = pw_stream_get_node_id(a->stream);
	if (my_node == PW_ID_ANY) return;
	uint32_t my_in[ 2 ] = {0, 0};
	for (size_t i = 0; i < a->n_ports; i++) {
		if (a->ports[ i ].node_id == my_node && !a->ports[ i ].is_out) {
			int idx = a->ports[ i ].ch == 1 ? 1 : 0;
			if (!my_in[ idx ]) my_in[ idx ] = a->ports[ i ].id;
			else if (!my_in[ 1 ]) my_in[ 1 ] = a->ports[ i ].id;
		}
	}
	if (!my_in[ 0 ]) return;
	if (!my_in[ 1 ]) my_in[ 1 ] = my_in[ 0 ];
	for (size_t ni = 0; ni < a->n_nodes; ni++) {
		struct pw_node_entry *nd = &a->nodes[ ni ];
		if (!nd->is_audio_out || nd->id == my_node) continue;
		const char *app = nd->app, *bin = nd->bin;
		for (size_t ci = 0; ci < a->n_clients; ci++) {
			if (a->clients[ ci ].id == nd->client_id) {
				if (!*app) app = a->clients[ ci ].app;
				if (!*bin) bin = a->clients[ ci ].bin;
				break;
			}
		}
		if (is_sys_app(app) && is_sys_app(bin)) continue;
		bool match = false;
		if (!*a->target || strncasecmp(a->target, "Auto", 4) == 0) match = true;
		else if (ci_contains(app, a->target) || ci_contains(bin, a->target)) match = true;
		if (!match) continue;
		for (size_t pi = 0; pi < a->n_ports; pi++) {
			struct pw_port_entry *pt = &a->ports[ pi ];
			if (pt->node_id != nd->id || !pt->is_out || port_already_linked(a, pt->id)) continue;
			uint32_t dst_port = my_in[ pt->ch == 1 ? 1 : 0 ];
			struct pw_properties *props = pw_properties_new(NULL, NULL);
			pw_properties_setf(props, PW_KEY_LINK_OUTPUT_NODE, "%u", nd->id);
			pw_properties_setf(props, PW_KEY_LINK_OUTPUT_PORT, "%u", pt->id);
			pw_properties_setf(props, PW_KEY_LINK_INPUT_NODE, "%u", my_node);
			pw_properties_setf(props, PW_KEY_LINK_INPUT_PORT, "%u", dst_port);
			pw_properties_set(props, PW_KEY_OBJECT_LINGER, "false");
			struct pw_proxy *lx = pw_core_create_object(a->core, "link-factory", PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, &props->dict, 0);
			pw_properties_free(props);
			if (lx && a->n_linked < 256) {
				a->linked_ports[ a->n_linked++ ] = pt->id;
				blog(LOG_INFO, "[pipewire] Linked app '%s' node %u port %u -> capture port %u", *app ? app : bin, nd->id, pt->id, dst_port);
			}
		}
	}
}
static void on_reg_global(void *data, uint32_t id, uint32_t perms, const char *type, uint32_t ver, const struct spa_dict *props) {
	UNUSED_PARAMETER(perms); UNUSED_PARAMETER(ver);
	struct pw_native_audio *a = data;
	if (!props) return;
	if (strcmp(type, PW_TYPE_INTERFACE_Client) == 0 && a->n_clients < 128) {
		struct pw_client_entry *c = &a->clients[ a->n_clients++ ];
		memset(c, 0, sizeof(*c)); c->id = id;
		const char *an = spa_dict_lookup(props, PW_KEY_APP_NAME);
		const char *bn = spa_dict_lookup(props, PW_KEY_APP_PROCESS_BINARY);
		if (an) snprintf(c->app, sizeof(c->app), "%s", an);
		if (bn) snprintf(c->bin, sizeof(c->bin), "%s", bn);
	} else if (strcmp(type, PW_TYPE_INTERFACE_Node) == 0 && a->n_nodes < 128) {
		struct pw_node_entry *n = &a->nodes[ a->n_nodes++ ];
		memset(n, 0, sizeof(*n)); n->id = id;
		const char *mc = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
		const char *cid = spa_dict_lookup(props, PW_KEY_CLIENT_ID);
		const char *an = spa_dict_lookup(props, PW_KEY_APP_NAME);
		const char *bn = spa_dict_lookup(props, PW_KEY_APP_PROCESS_BINARY);
		if (mc && strcmp(mc, "Stream/Output/Audio") == 0) n->is_audio_out = true;
		if (cid) n->client_id = (uint32_t)atoi(cid);
		if (an) snprintf(n->app, sizeof(n->app), "%s", an);
		if (bn) snprintf(n->bin, sizeof(n->bin), "%s", bn);
	} else if (strcmp(type, PW_TYPE_INTERFACE_Port) == 0 && a->n_ports < 256) {
		struct pw_port_entry *pt = &a->ports[ a->n_ports++ ];
		memset(pt, 0, sizeof(*pt)); pt->id = id;
		const char *nid = spa_dict_lookup(props, PW_KEY_NODE_ID);
		const char *dir = spa_dict_lookup(props, PW_KEY_PORT_DIRECTION);
		const char *ch = spa_dict_lookup(props, PW_KEY_AUDIO_CHANNEL);
		if (nid) pt->node_id = (uint32_t)atoi(nid);
		pt->is_out = dir && strcmp(dir, "out") == 0;
		pt->ch = (ch && (strcmp(ch, "FR") == 0 || strcmp(ch, "MONO") == 0)) ? 1 : 0;
	}
	try_link_ports(a);
}
static void on_reg_remove(void *data, uint32_t id) {
	struct pw_native_audio *a = data;
	for (size_t i = 0; i < a->n_linked; i++) if (a->linked_ports[ i ] == id) a->linked_ports[ i ] = a->linked_ports[ --a->n_linked ];
	for (size_t i = 0; i < a->n_ports; i++) if (a->ports[ i ].id == id) a->ports[ i ] = a->ports[ --a->n_ports ];
	for (size_t i = 0; i < a->n_nodes; i++) if (a->nodes[ i ].id == id) a->nodes[ i ] = a->nodes[ --a->n_nodes ];
	for (size_t i = 0; i < a->n_clients; i++) if (a->clients[ i ].id == id) a->clients[ i ] = a->clients[ --a->n_clients ];
}
static const struct pw_registry_events reg_events = { PW_VERSION_REGISTRY_EVENTS, .global = on_reg_global, .global_remove = on_reg_remove };
static void on_stream_state(void *data, enum pw_stream_state old, enum pw_stream_state state, const char *err) {
	UNUSED_PARAMETER(old); UNUSED_PARAMETER(err);
	struct pw_native_audio *a = data;
	if (state == PW_STREAM_STATE_PAUSED || state == PW_STREAM_STATE_STREAMING) try_link_ports(a);
}
static void on_stream_process(void *data) {
	struct pw_native_audio *a = data;
	struct pw_buffer *b = pw_stream_dequeue_buffer(a->stream);
	if (!b) return;
	struct spa_buffer *sb = b->buffer;
	if (sb->n_datas > 0 && sb->datas[ 0 ].data && sb->datas[ 0 ].chunk) {
		uint32_t sz = sb->datas[ 0 ].chunk->size;
		uint32_t frames = sz / (sizeof(float) * 2);
		if (frames > 0) {
			struct obs_source_audio out = {0};
			out.data[ 0 ] = (uint8_t *)sb->datas[ 0 ].data + sb->datas[ 0 ].chunk->offset;
			out.frames = frames;
			out.speakers = SPEAKERS_STEREO;
			out.format = AUDIO_FORMAT_FLOAT;
			out.samples_per_sec = 48000;
			out.timestamp = os_gettime_ns();
			obs_source_output_audio(a->parent, &out);
		}
	}
	pw_stream_queue_buffer(a->stream, b);
}
static const struct pw_stream_events stream_events = { PW_VERSION_STREAM_EVENTS, .state_changed = on_stream_state, .process = on_stream_process };
static void stop_native_pw(struct pw_native_audio *a) {
	if (!a) return;
	if (a->loop) pw_thread_loop_lock(a->loop);
	if (a->stream) { pw_stream_destroy(a->stream); a->stream = NULL; }
	if (a->reg) { spa_hook_remove(&a->reg_listener); pw_proxy_destroy((struct pw_proxy *)a->reg); a->reg = NULL; }
	if (a->core) { pw_core_disconnect(a->core); a->core = NULL; }
	if (a->ctx) { pw_context_destroy(a->ctx); a->ctx = NULL; }
	if (a->loop) { pw_thread_loop_unlock(a->loop); pw_thread_loop_stop(a->loop); pw_thread_loop_destroy(a->loop); a->loop = NULL; }
	bfree(a);
}
void setup_audio_source(obs_source_t *parent, obs_source_t **child, const char *app_target, bool enabled) {
	struct pw_native_audio *a = (struct pw_native_audio *)(*child);
	if (!enabled || !parent) {
		if (parent) obs_source_set_audio_active(parent, false);
		if (a) { stop_native_pw(a); *child = NULL; }
		return;
	}
	char clean[ 256 ] = {0};
	if (app_target && *app_target) {
		if (*app_target == '[') { snprintf(clean, sizeof(clean), "%s", app_target + 1); char *rb = strchr(clean, ']'); if (rb) *rb = 0; }
		else if (strncasecmp(app_target, "Auto", 4) != 0) snprintf(clean, sizeof(clean), "%s", app_target);
	}
	if (a && strcmp(a->target, clean) == 0) return;
	if (a) { stop_native_pw(a); *child = NULL; }
	pw_init(NULL, NULL);
	a = bzalloc(sizeof(struct pw_native_audio));
	a->parent = parent;
	snprintf(a->target, sizeof(a->target), "%s", clean);
	a->loop = pw_thread_loop_new("encodetron-pw-audio", NULL);
	if (!a->loop) { bfree(a); return; }
	pw_thread_loop_lock(a->loop);
	if (pw_thread_loop_start(a->loop) < 0) { pw_thread_loop_unlock(a->loop); stop_native_pw(a); return; }
a->ctx = pw_context_new(pw_thread_loop_get_loop(a->loop), NULL, 0);
a->core = a->ctx ? pw_context_connect(a->ctx, NULL, 0) : NULL;
if (!a->core) { pw_thread_loop_unlock(a->loop); stop_native_pw(a); return; }
a->reg = pw_core_get_registry(a->core, PW_VERSION_REGISTRY, 0);
pw_registry_add_listener(a->reg, &a->reg_listener, & reg_events, a);
struct pw_properties *sp = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Music", PW_KEY_NODE_NAME, "Encodetron Window Audio", PW_KEY_NODE_AUTOCONNECT, "false", NULL);
a->stream = pw_stream_new(a->core, "Encodetron Window Audio", sp);
if (a->stream) {
pw_stream_add_listener(a->stream, &a->stream_listener, &stream_events, a);
uint8_t buf[ 1024 ];
struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
const struct spa_pod *params[ 1 ];
params[ 0 ] = spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &SPA_AUDIO_INFO_RAW_INIT(.format = SPA_AUDIO_FORMAT_F32, .channels = 2, .rate = 48000));
pw_stream_connect(a->stream, PW_DIRECTION_INPUT, PW_ID_ANY, PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS, params, 1);
}
pw_thread_loop_unlock(a->loop);
obs_source_set_audio_active(parent, true);
*child = (obs_source_t *)a;
blog(LOG_INFO, "[pipewire] Native PipeWire app audio started (target='%s')", *clean ? clean : "Auto");
}
void populate_pw_audio_apps(obs_property_t *app_prop) {
obs_property_list_clear(app_prop);
obs_property_list_add_string(app_prop, "Auto (Active Audio App)", "");
char seen[ 64 ][ 128 ]; size_t seen_cnt = 0;
FILE *fp = popen("pw-dump 2>/dev/null", "r");
if (fp) {
char line[ 1024 ];
while (fgets(line, sizeof(line), fp) && seen_cnt < 64) {
char *ap = strstr(line, "\"application.name\": \"");
if (ap) { ap += 21; char *q = strchr(ap, '"'); if (q) { *q = 0; if (!is_sys_app(ap)) { bool dup = false; for (size_t i = 0; i < seen_cnt; i++) if (!strcasecmp(seen[ i ], ap)) dup = true; if (!dup) { snprintf(seen[ seen_cnt++ ], 128, "%s", ap); char lbl[ 256 ]; snprintf(lbl, sizeof(lbl), "[%s]", ap); obs_property_list_add_string(app_prop, lbl, ap); } } } }
}
pclose(fp);
}
}
