#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include "lf_common.h"
#include "lf_service.h"
#include "lf_util.h"

typedef struct _timer_node
{
	TTimerData         *td;
	void               *plugin_id;
	unsigned int        interval;
	struct timespec     next_fire;
	struct _timer_node *next;
} timer_node;

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cond;
static int             g_cond_initialized = 0;
#ifndef __APPLE__
static int             g_cond_monotonic = 0;
#endif

static pthread_t   g_thread_id;
static timer_node *g_head = NULL;
static int         g_ref_cnt = 0;
static int         g_stop = 0;

static void ts_now(struct timespec *ts)
{
	clock_gettime(CLOCK_MONOTONIC, ts);
}

static void ts_add_msec(struct timespec *ts, unsigned int msec)
{
	ts->tv_sec += (time_t)(msec / 1000);
	ts->tv_nsec += (long)(msec % 1000) * 1000000L;
	if (ts->tv_nsec >= 1000000000L) {
		ts->tv_sec += 1;
		ts->tv_nsec -= 1000000000L;
	}
}

static int ts_cmp(const struct timespec *a, const struct timespec *b)
{
	if (a->tv_sec != b->tv_sec)
		return (a->tv_sec < b->tv_sec) ? -1 : 1;
	if (a->tv_nsec != b->tv_nsec)
		return (a->tv_nsec < b->tv_nsec) ? -1 : 1;
	return 0;
}

static void ts_diff(const struct timespec *end, const struct timespec *start, struct timespec *out)
{
	if (ts_cmp(end, start) <= 0) {
		out->tv_sec = 0;
		out->tv_nsec = 0;
		return;
	}
	out->tv_sec = end->tv_sec - start->tv_sec;
	out->tv_nsec = end->tv_nsec - start->tv_nsec;
	if (out->tv_nsec < 0) {
		out->tv_sec -= 1;
		out->tv_nsec += 1000000000L;
	}
}

#define TIMER_BATCH_SIZE 64

typedef struct {
	INT_PTR     module_number;
	TTimerData *td;
	int         is_close;
} pending_fire;

static void *_timer_thread(void *data)
{
	(void)data;

	pthread_mutex_lock(&g_mutex);
	while (!g_stop)
	{
		struct timespec now;
		ts_now(&now);

		pending_fire batch[TIMER_BATCH_SIZE];
		int batch_cnt = 0;
		int more_pending = 0;

		int has_next = 0;
		struct timespec min_fire = {0, 0};

		timer_node **pp = &g_head;
		while (*pp)
		{
			timer_node *cur = *pp;
			TTimerData *td = cur->td;

			if (td->closeStage != 0)
			{
				if (batch_cnt == TIMER_BATCH_SIZE)
				{
					more_pending = 1;
					break;
				}
				*pp = cur->next;
				td->timer_id = NULL;
				batch[batch_cnt].module_number = td->plugin_data->ModuleNumber;
				batch[batch_cnt].td = td;
				batch[batch_cnt].is_close = 1;
				++batch_cnt;
				free(cur);
				continue;
			}

			if (cur->interval > 0)
			{
				if (ts_cmp(&now, &cur->next_fire) >= 0)
				{
					if (td->enabled)
					{
						if (batch_cnt == TIMER_BATCH_SIZE)
						{
							more_pending = 1;
							break;
						}
						batch[batch_cnt].module_number = td->plugin_data->ModuleNumber;
						batch[batch_cnt].td = td;
						batch[batch_cnt].is_close = 0;
						++batch_cnt;
					}

					ts_add_msec(&cur->next_fire, cur->interval);
					if (ts_cmp(&cur->next_fire, &now) <= 0)
					{
						cur->next_fire = now;
						ts_add_msec(&cur->next_fire, cur->interval);
					}
				}

				if (!has_next || ts_cmp(&cur->next_fire, &min_fire) < 0)
				{
					min_fire = cur->next_fire;
					has_next = 1;
				}
			}

			pp = &cur->next;
		}

		if (batch_cnt > 0)
		{
			pthread_mutex_unlock(&g_mutex);
			for (int i = 0; i < batch_cnt; ++i)
			{
				TSynchroData *sd = CreateSynchroData(SYNCHRO_TIMER, batch[i].is_close, batch[i].td);
				PSInfo.AdvControl(batch[i].module_number, ACTL_SYNCHRO, sd, NULL);
			}
			pthread_mutex_lock(&g_mutex);
			continue;
		}

		if (more_pending)
			continue;

		if (g_stop)
			break;

		if (!has_next)
		{
			pthread_cond_wait(&g_cond, &g_mutex);
		}
		else
		{
			ts_now(&now);
			if (ts_cmp(&min_fire, &now) <= 0)
				continue;

#ifdef __APPLE__
			struct timespec rel;
			ts_diff(&min_fire, &now, &rel);
			pthread_cond_timedwait_relative_np(&g_cond, &g_mutex, &rel);
#else
			if (g_cond_monotonic)
			{
				pthread_cond_timedwait(&g_cond, &g_mutex, &min_fire);
			}
			else
			{
				struct timespec rel, rt;
				ts_diff(&min_fire, &now, &rel);
				clock_gettime(CLOCK_REALTIME, &rt);
				rt.tv_sec += rel.tv_sec;
				rt.tv_nsec += rel.tv_nsec;
				if (rt.tv_nsec >= 1000000000L) {
					rt.tv_sec += 1;
					rt.tv_nsec -= 1000000000L;
				}
				pthread_cond_timedwait(&g_cond, &g_mutex, &rt);
			}
#endif
		}
	}
	pthread_mutex_unlock(&g_mutex);
	return NULL;
}

static int initialize(void)
{
	pthread_mutex_lock(&g_mutex);
	if (g_ref_cnt == 0)
	{
		if (!g_cond_initialized)
		{
#ifdef __APPLE__
			pthread_cond_init(&g_cond, NULL);
#else
			pthread_condattr_t attr;
			pthread_condattr_init(&attr);
			if (pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0)
				g_cond_monotonic = 1;
			pthread_cond_init(&g_cond, &attr);
			pthread_condattr_destroy(&attr);
#endif
			g_cond_initialized = 1;
		}

		g_stop = 0;
		if (pthread_create(&g_thread_id, NULL, _timer_thread, NULL) != 0)
		{
			pthread_mutex_unlock(&g_mutex);
			return 0;
		}
	}

	++g_ref_cnt;
	pthread_mutex_unlock(&g_mutex);
	return 1;
}

static timer_node *start_timer(unsigned int interval, TTimerData *td, void *plugin_id)
{
	timer_node *new_node = (timer_node *)malloc(sizeof(timer_node));
	if (new_node == NULL)
		return NULL;

	new_node->td        = td;
	new_node->plugin_id = plugin_id;
	new_node->interval  = interval;
	if (interval > 0)
	{
		ts_now(&new_node->next_fire);
		ts_add_msec(&new_node->next_fire, interval);
	}

	pthread_mutex_lock(&g_mutex);
	new_node->next = g_head;
	g_head = new_node;
	pthread_cond_signal(&g_cond);
	pthread_mutex_unlock(&g_mutex);

	return new_node;
}

static void finalize(void *plugin_id)
{
	int need_join = 0;

	pthread_mutex_lock(&g_mutex);
	timer_node **pp = &g_head;
	while (*pp)
	{
		timer_node *cur = *pp;
		if (cur->plugin_id == plugin_id)
		{
			*pp = cur->next;
			free(cur);
		}
		else
		{
			pp = &cur->next;
		}
	}

	if (g_ref_cnt > 0 && --g_ref_cnt == 0)
	{
		g_stop = 1;
		pthread_cond_signal(&g_cond);
		need_join = 1;
	}
	pthread_mutex_unlock(&g_mutex);

	if (need_join)
		pthread_join(g_thread_id, NULL);
}

static int far_Timer(lua_State *L)
{
	TTimerData *td;
	int index;
	int tabSize = lua_gettop(L);
	unsigned interval = (unsigned)luaL_checkinteger(L, 1); //arg #1
	luaL_checktype(L, 2, LUA_TFUNCTION);                   //arg #2

	lua_createtable(L, tabSize, 2);

	lua_pushthread(L);
	lua_setfield(L, -2, "thread");    //not used but prevented from being gc'ed

	td = (TTimerData*)lua_newuserdata(L, sizeof(TTimerData));
	td->interval = interval;
	td->plugin_data = GetPluginData(L);
	td->closeStage = 0;
	td->enabled = 1;
	td->interval_changed = 0;

	lua_pushvalue(L, 2);
	lua_rawseti(L, -3, 1);  //[1] -> function

	lua_pushvalue(L, -1);
	lua_rawseti(L, -3, 2);  //[2] -> object

	for (index = 3; index <= tabSize; index++) {
		lua_pushvalue(L, index);
		lua_rawseti(L, -3, index);  // [3]... -> arguments
	}
	lua_pushinteger(L, tabSize - 2);
	lua_setfield(L, -3, "n");

	lua_pushvalue(L, -2);
	td->tabRef = luaL_ref(L, LUA_REGISTRYINDEX); // put the table in the registry

	td->timer_id = start_timer(td->interval, td, td->plugin_data);
	if (td->timer_id) {
		luaL_getmetatable(L, TYPE_TIMER);
		lua_setmetatable(L, -2);
		return 1;
	}
	else {
		luaL_unref(L, LUA_REGISTRYINDEX, td->tabRef);
		return lua_pushnil(L), 1;
	}
}

static TTimerData *CheckTimer(lua_State *L, int pos)
{
	return (TTimerData*)luaL_checkudata(L, pos, TYPE_TIMER);
}

static TTimerData *CheckValidTimer(lua_State *L, int pos)
{
	TTimerData *td = CheckTimer(L, pos);
	pthread_mutex_lock(&g_mutex);
	int closed = (td->closeStage != 0);
	pthread_mutex_unlock(&g_mutex);
	luaL_argcheck(L, !closed, pos, "attempt to access closed timer");
	return td;
}

static int timer_Close(lua_State *L)
{
	TTimerData *td = CheckTimer(L, 1);
	pthread_mutex_lock(&g_mutex);
	if (td->closeStage == 0) {
		td->closeStage = 1;
		pthread_cond_signal(&g_cond);
	}
	pthread_mutex_unlock(&g_mutex);
	return 0;
}

static int timer_tostring(lua_State *L)
{
	TTimerData *td = CheckTimer(L, 1);
	pthread_mutex_lock(&g_mutex);
	int closed = (td->closeStage != 0);
	pthread_mutex_unlock(&g_mutex);
	if (!closed)
		lua_pushfstring(L, "%s (%p)", TYPE_TIMER, td);
	else
		lua_pushfstring(L, "%s (closed)", TYPE_TIMER);
	return 1;
}

static int timer_index(lua_State *L)
{
	TTimerData *td = CheckTimer(L, 1);
	const char *method = luaL_checkstring(L, 2);

	if (!strcmp(method, "Close")) {
		lua_pushcfunction(L, timer_Close);
	}
	else if (!strcmp(method, "OnTimer")) {
		if (td->tabRef != LUA_NOREF) {
			lua_rawgeti(L, LUA_REGISTRYINDEX, td->tabRef);
			lua_rawgeti(L, -1, 1);
		}
		else {
			lua_pushnil(L);
		}
	}
	else if (!strcmp(method, "Enabled")) {
		pthread_mutex_lock(&g_mutex);
		int enabled = td->enabled;
		pthread_mutex_unlock(&g_mutex);
		lua_pushboolean(L, enabled);
	}
	else if (!strcmp(method, "Interval")) {
		pthread_mutex_lock(&g_mutex);
		unsigned int interval = td->interval;
		pthread_mutex_unlock(&g_mutex);
		lua_pushinteger(L, interval);
	}
	else if (!strcmp(method, "Closed")) {
		pthread_mutex_lock(&g_mutex);
		int closed = td->closeStage;
		pthread_mutex_unlock(&g_mutex);
		lua_pushboolean(L, closed);
	}
	else {
		luaL_error(L, "attempt to call non-existent method");
	}
	return 1;
}

static int timer_newindex(lua_State *L)
{
	TTimerData *td = CheckValidTimer(L, 1);
	const char *method = luaL_checkstring(L, 2);

	if (!strcmp(method, "Enabled")) {
		luaL_checkany(L, 3);
		int enabled = lua_toboolean(L, 3);
		pthread_mutex_lock(&g_mutex);
		td->enabled = enabled;
		pthread_mutex_unlock(&g_mutex);
	}
	else if (!strcmp(method, "OnTimer")) {
		luaL_checktype(L, 3, LUA_TFUNCTION);
		lua_rawgeti(L, LUA_REGISTRYINDEX, td->tabRef);
		lua_pushvalue(L, 3);
		lua_rawseti(L, -2, 1);
	}
	else if (!strcmp(method, "Interval")) {
		unsigned int interval = (unsigned int)luaL_checkinteger(L, 3);
		pthread_mutex_lock(&g_mutex);
		td->interval = interval;
		timer_node *node = (timer_node *)td->timer_id;
		if (node) {
			node->interval = interval;
			if (interval > 0) {
				ts_now(&node->next_fire);
				ts_add_msec(&node->next_fire, interval);
			}
			pthread_cond_signal(&g_cond);
		}
		pthread_mutex_unlock(&g_mutex);
	}
	else {
		luaL_error(L, "attempt to call non-existent method");
	}
	return 0;
}

static const luaL_Reg timer_methods[] = {
	{"__gc",       timer_Close},
	{"__tostring", timer_tostring},
	{"__index",    timer_index},
	{"__newindex", timer_newindex},
	{NULL, NULL},
};

static int finalize_timer_system(lua_State *L)
{
	finalize(GetPluginData(L));
	return 0;
}

int luaopen_timer(lua_State *L)
{
	if (initialize()) {
		lua_newuserdata(L, 4);             //+1 create a userdatum whose __gc will be called on destroying the lua_State
		lua_newtable(L);                   //+2 create a metatable
		lua_pushcfunction(L, finalize_timer_system); //+3
		lua_setfield(L, -2, "__gc");       //+2
		lua_setmetatable(L, -2);           //+1
		lua_pushvalue(L, -1);              //+2
		lua_rawset(L, LUA_REGISTRYINDEX);  //+0 place it in Lua registry (both as the key and the value)
		luaL_newmetatable(L, TYPE_TIMER);
		luaL_register(L, NULL, timer_methods);
		lua_pushcfunction(L, far_Timer);
	}
	else {
		lua_pushnil(L);
	}
	return 1;
}
