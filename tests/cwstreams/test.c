#include "core/app.h"
#include "screens/player.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define LIVE_ALL_ID "live:all"
static cJSON *streams, *addons;
static const char *account = "account-a";
static int autoBest = 1, autoNext = 1;
static enum { NOTHING, KEPT_FILE, REFRESH_FILE, BEST_FIT, SAME_RELEASE, DETAILS } action;
static int fallback, fromStart;
static char picked[SB_VID], pickedAddon[96], pickedBinge[96];
static double test_now = 1700000000.0;
Scr SCR = SCR_HOME;

const char *sb_user_id(void) { return account; }
cJSON *sb_addons(void) { return addons; }
int sb_addon_on(const cJSON *ad) { return !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(ad, "enabled")); }
static const char *js_str(const cJSON *o, const char *k, const char *def) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : def; }
static double js_num(const cJSON *o, const char *k, double def) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : def; }
const char *addon_name(const cJSON *ad) { return js_str(ad, "name", ""); }
static unsigned storeSer = 1;
unsigned store_serial(void) { return storeSer; }
static void copy_str(char *out, size_t n, const char *s) { snprintf(out, n, "%s", s); }
cJSON *store_node(const char *key) { assert(!strcmp(key, "streams")); return streams; }
void store_set_node(const char *key, cJSON *v) { assert(!strcmp(key, "streams")); streams = v; storeSer++; }
const char *store_get(const char *key, const char *def) {
  if (!strcmp(key, "bingeWatch") || !strcmp(key, "enableNextVideo")) return autoNext ? "true" : "false";
  return def;
}
int best_on(void) { return autoBest; }
int player_open(void) { return 0; }
static int live_type(const char *type) { (void)type; return 0; }
static void hub_open(int k, const Item *it) { (void)k; (void)it; assert(0); }
static int board_row_items(const char *id, const Item **row) { (void)id; (void)row; return 0; }
static void live_start(const Item *it, const Item *row, int n, int zap) { (void)it; (void)row; (void)n; (void)zap; assert(0); }
void app_go(Scr scr, const void *p, int noStack) { (void)p; (void)noStack; assert(scr == SCR_DETAIL); action = DETAILS; }
void app_play(const Stream *s, const char *type, const char *id, const char *vid, int restart) {
  (void)s; (void)type; (void)id; action = KEPT_FILE; fromStart = restart; copy_str(picked, sizeof picked, vid);
}
void player_choose_best(const char *type, const char *id, const char *vid) { (void)type; (void)id; action = BEST_FIT; copy_str(picked, sizeof picked, vid); }
void player_choose_binge(const char *type, const char *id, const char *vid, const char *addon, const char *binge, int allowFallback) {
  assert(!strcmp(type, "series") && !strcmp(id, "catalog:show_one")); action = SAME_RELEASE; fallback = allowFallback;
  copy_str(picked, sizeof picked, vid); copy_str(pickedAddon, sizeof pickedAddon, addon); copy_str(pickedBinge, sizeof pickedBinge, binge);
}
void player_refresh_stream(const Stream *want, const char *type, const char *id, const char *vid, int restart) {
  (void)type; (void)id; action = REFRESH_FILE; fromStart = restart;
  copy_str(picked, sizeof picked, vid); copy_str(pickedAddon, sizeof pickedAddon, want->addon);
}

#define SB_RESUME_NOW() test_now
#include "resume.inc"
#include "open.inc"

static const Item next = { .id = "catalog:show_one", .type = "series", .videoId = "opaque_target", .cw = 1 };
static const Stream release = { .addon = "AIOStreams", .binge = "aio|1080p|WEB-DL|playWEB", .url = "https://fixture.invalid/previous" };
static void reset(void) { cJSON_Delete(streams); streams = NULL; storeSer++; action = NOTHING; autoNext = autoBest = 1; account = "account-a"; }

int main(void) {
  addons = cJSON_Parse("[{\"name\":\"AIOStreams\",\"transportUrl\":\"https://fixture.invalid/manifest.json\"}]");
  assert(addons);
  sb_remember_stream(next.id, "opaque_previous", &release);
  app_open_item(&next);
  if (action != SAME_RELEASE) { fprintf(stderr, "Continue Watching did not try the prior episode's release (action %d)\n", action); return 1; }
  assert(fallback && !strcmp(picked, next.videoId) && !strcmp(pickedAddon, release.addon) && !strcmp(pickedBinge, release.binge));
  autoBest = 0;
  assert(app_ok_plays(&next));
  app_open_item(&next);
  assert(action == SAME_RELEASE && !fallback);
  autoNext = 0;
  app_open_item(&next);
  assert(action == DETAILS);
  autoNext = autoBest = 1;
  sb_remember_stream(next.id, next.videoId, &release);
  app_open_item(&next);
  assert(action == KEPT_FILE && !fromStart && !strcmp(picked, next.videoId));

  reset();
  sb_remember_stream("catalog:show_one_other", "opaque_previous", &release);
  app_open_item(&next);
  assert(action == BEST_FIT);
  sb_remember_stream(next.id, "opaque_previous", &release);
  account = "account-b";
  app_open_item(&next);
  assert(action == BEST_FIT);
  account = "account-a";
  cJSON *addon = cJSON_GetArrayItem(addons, 0);
  cJSON_ReplaceItemInObject(addon, "transportUrl", cJSON_CreateString("https://fixture.invalid/changed.json"));
  app_open_item(&next);
  assert(action == BEST_FIT);
  sb_remember_stream(next.id, "opaque_previous", &release);
  Stream latest = release; copy_str(latest.binge, sizeof latest.binge, "aio|1080p|WEB-DL|Other");
  sb_remember_stream(next.id, "opaque_later", &latest);
  app_open_item(&next);
  assert(action == SAME_RELEASE && !strcmp(pickedBinge, latest.binge));
  latest.binge[0] = 0;
  sb_remember_stream(next.id, "opaque_later", &latest);
  app_open_item(&next);
  assert(action == BEST_FIT);

  /* TTL & expiry behavior for remembered HTTP streams */
  reset();
  test_now = 1700000000.0;
  Stream out;
  sb_remember_stream(next.id, next.videoId, &release);
  assert(sb_resume_stream_state(next.id, next.videoId, &out) == 1);
  assert(sb_resume_stream(next.id, next.videoId, &out) == 1);

  /* Re-saving the exact same URL within TTL must NOT extend savedAt */
  test_now += SB_RESUME_URL_TTL - 600;
  sb_remember_stream(next.id, next.videoId, &release);
  test_now += 700; /* 100 s past original savedAt */
  assert(sb_resume_stream_state(next.id, next.videoId, &out) == 2);
  assert(sb_resume_stream(next.id, next.videoId, &out) == 0);
  assert(app_ok_plays(&next) == 1);
  action = NOTHING;
  app_open_item(&next);
  assert(action == REFRESH_FILE && !fromStart && !strcmp(picked, next.videoId) && !strcmp(pickedAddon, release.addon));

  /* binge hint from an expired stream must still work for the next episode */
  char ba[96], bb[96];
  assert(sb_recent_binge(next.id, "another_ep", ba, bb) == 1);
  assert(!strcmp(ba, release.addon) && !strcmp(bb, release.binge));

  /* Legacy entry missing savedAt must be treated as expired (state == 2) */
  reset();
  test_now = 1700000000.0;
  sb_remember_stream(next.id, next.videoId, &release);
  {
    char key[200]; snprintf(key, sizeof key, "%s_%s", next.id, next.videoId);
    cJSON *row = cJSON_GetObjectItemCaseSensitive(streams, key);
    cJSON_DeleteItemFromObjectCaseSensitive(row, "savedAt");
  }
  assert(sb_resume_stream_state(next.id, next.videoId, &out) == 2);
  action = NOTHING;
  app_open_item(&next);
  assert(action == REFRESH_FILE);

  /* sb_expire_stream marks URL stale while keeping metadata; re-saving sets fresh savedAt */
  reset();
  test_now = 1700000000.0;
  sb_remember_stream(next.id, next.videoId, &release);
  assert(sb_resume_stream_state(next.id, next.videoId, &out) == 1);
  sb_expire_stream(next.id, next.videoId);
  assert(sb_resume_stream_state(next.id, next.videoId, &out) == 2);
  assert(!strcmp(out.binge, release.binge) && !strcmp(out.addon, release.addon));
  sb_remember_stream(next.id, next.videoId, &release);
  assert(sb_resume_stream_state(next.id, next.videoId, &out) == 1);

  /* p2p:// streams do not expire past the HTTP TTL */
  reset();
  test_now = 1700000000.0;
  Stream p2p = release; copy_str(p2p.url, sizeof p2p.url, "p2p://deadbeef/0");
  sb_remember_stream(next.id, next.videoId, &p2p);
  test_now += SB_RESUME_URL_TTL * 10;
  assert(sb_resume_stream_state(next.id, next.videoId, &out) == 1);

  reset(); cJSON_Delete(addons);
  puts("cwstreams: all passed");
  return 0;
}
