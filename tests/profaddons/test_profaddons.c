/* tests/profaddons: per-profile AIOStreams manifest URL normalization, manifest validation,
   addon composition/segregation, metadata cache isolation, profsync exclusion, and phone flow. */
#include <SDL2/SDL.h>
#include "core/addons.h"
#include "core/httpd.h"
#include "core/json.h"
#include "core/net.h"
#include "core/notify.h"
#include "core/profaddon.h"
#include "core/profcarry.h"
#include "core/profiles.h"
#include "core/profsync.h"
#include "core/sbrand.h"
#include "core/store.h"
#include "core/stremio.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static Uint32 gMockTicks = 10000;
Uint32 SDL_GetTicks(void) { return gMockTicks; }
void plat_thread_background(int n) { (void)n; }
const char *T(const char *k) { return k; }
const char *T1(const char *k, const char *a, const char *b) { (void)a; (void)b; return k; }
const char *T2(const char *k, const char *a, const char *b, const char *c, const char *d) { (void)a; (void)b; (void)c; (void)d; return k; }
int sb_random(void *buf, size_t n) {
  unsigned char *b = buf;
  static unsigned x = 0x12345678u;
  for (size_t i = 0; i < n; i++) { x = x * 1664525u + 1013904223u; b[i] = (unsigned char)(x >> 24); }
  return 1;
}

/* ---- stubs for stremio.c's external dependencies ---- */
int  scrobble_state(void) { return 0; }
void scrobble_unlink(void) {}
void scrobble_reload(void) {}
void traktrows_forget(void) {}
int  traktrows_defs(CatalogDef *out, int max) { (void)out; (void)max; return 0; }
int  traktrows_is(const char *url) { (void)url; return 0; }
void traktrows_fetch(const char *url, NetCb cb, void *ud) { (void)url; (void)cb; (void)ud; }
void tw_forget(void) {}
void tw_reload(void) {}
int  tw_plays(const void **out) { *out = NULL; return 0; }
const void *tw_play_of(const char *id) { (void)id; return NULL; }
int  tw_show_known(const char *id) { (void)id; return 0; }
int  tw_ep(const char *id, int s, int e) { (void)id; (void)s; (void)e; return 0; }
int  tw_movie(const char *id) { (void)id; return 0; }
unsigned tw_ver(void) { return 1; }
int  tw_on(void) { return 0; }
void tw_mark_movie(const char *id, int on) { (void)id; (void)on; }
void tw_mark_eps(const char *id, const int *se, int n, int on) { (void)id; (void)se; (void)n; (void)on; }
int  forcedsubs_entry(const cJSON *s, const char *label) { (void)s; (void)label; return 0; }
void profcarry_lib_changed(const cJSON *it) { (void)it; }
int  profcarry_ours(const char *id) { (void)id; return 0; }
void profcarry_fetch(void) {}
void profcarry_seen(const char *id, double mt) { (void)id; (void)mt; }

static int (*gAddonFn)(const char *, const char *, const char *, int, char *, size_t);
static int (*gAddonInfo)(const char *, const char *, char *, size_t, char *, size_t, int *);
void httpd_set_addon_handler(int (*fn)(const char *, const char *, const char *, int, char *, size_t)) { gAddonFn = fn; }
void httpd_set_addon_info(int (*fn)(const char *, const char *, char *, size_t, char *, size_t, int *)) { gAddonInfo = fn; }

static char gMockMetaResp[4096];
static char gLastMetaUrl[1024];
static char gMockStreamResp[4096];
static char gMockNotifyResp[4096];
static char gMockSyncResp[8192];
static char gMockProfSyncResp[4096];

typedef struct { char url[1024]; NetCb cb; void *ud; } DeferNet;
static DeferNet gDeferNet[8]; static int gNDeferNet, gDeferNetOn;
static DeferNet gDeferFile[8]; static int gNDeferFile, gDeferFileOn;
static char gMockFileResp[4096];

static void flush_deferred_net(int status, const char *body) {
  int n = gNDeferNet; gNDeferNet = 0;
  for (int i = 0; i < n; i++) {
    if (gDeferNet[i].cb) gDeferNet[i].cb(status, (const unsigned char *)body, body ? strlen(body) : 0, gDeferNet[i].ud);
  }
}
static void flush_deferred_file(int status, const char *body) {
  int n = gNDeferFile; gNDeferFile = 0;
  for (int i = 0; i < n; i++) {
    if (gDeferFile[i].cb) gDeferFile[i].cb(status, (const unsigned char *)body, body ? strlen(body) : 0, gDeferFile[i].ud);
  }
}

unsigned net_get(const char *url, NetCb cb, void *ud) {
  if (gDeferNetOn && gNDeferNet < 8) {
    DeferNet *d = &gDeferNet[gNDeferNet++];
    snprintf(d->url, sizeof d->url, "%s", url);
    d->cb = cb; d->ud = ud;
    return 1;
  }
  if (strstr(url, "/meta/") && cb) {
    snprintf(gLastMetaUrl, sizeof gLastMetaUrl, "%s", url);
    cb(200, (const unsigned char *)gMockMetaResp, strlen(gMockMetaResp), ud);
  } else if (strstr(url, "/stream/") && cb) {
    cb(200, (const unsigned char *)gMockStreamResp, strlen(gMockStreamResp), ud);
  } else if ((strstr(url, "lastVideosIds") || strstr(url, "calendarVideosIds")) && cb) {
    cb(200, (const unsigned char *)gMockNotifyResp, strlen(gMockNotifyResp), ud);
  } else if (strstr(url, "kids-aio.example") && cb) {
    cb(200, (const unsigned char *)gMockProfSyncResp, strlen(gMockProfSyncResp), ud);
  } else if (cb) {
    cb(404, (const unsigned char *)"", 0, ud);
  }
  return 1;
}
unsigned net_get_first(const char *url, NetCb cb, void *ud) { return net_get(url, cb, ud); }
unsigned net_get_timeout(const char *url, int ms, NetCb cb, void *ud) { (void)ms; return net_get(url, cb, ud); }
unsigned net_file(const char *path, NetCb cb, void *ud) {
  if (gDeferFileOn && gNDeferFile < 8) {
    DeferNet *d = &gDeferFile[gNDeferFile++];
    snprintf(d->url, sizeof d->url, "%s", path);
    d->cb = cb; d->ud = ud;
    return 1;
  }
  if (gMockFileResp[0] && cb) {
    cb(200, (const unsigned char *)gMockFileResp, strlen(gMockFileResp), ud);
  } else if (cb) {
    cb(404, (const unsigned char *)"", 0, ud);
  }
  return 1;
}
static DeferNet gDeferPost[4]; static int gNDeferPost, gDeferPostOn;
static void flush_deferred_post(int status, const char *body) {
  int n = gNDeferPost; gNDeferPost = 0;
  for (int i = 0; i < n; i++) {
    if (gDeferPost[i].cb) gDeferPost[i].cb(status, (const unsigned char *)body, body ? strlen(body) : 0, gDeferPost[i].ud);
  }
}
unsigned net_post_json(const char *url, const char *json, NetCb cb, void *ud) {
  (void)json;
  if (strstr(url, "addonCollectionGet") && cb) {
    if (gDeferPostOn && gNDeferPost < 4) {
      DeferNet *d = &gDeferPost[gNDeferPost++];
      snprintf(d->url, sizeof d->url, "%s", url);
      d->cb = cb; d->ud = ud;
      return 1;
    }
    cb(200, (const unsigned char *)gMockSyncResp, strlen(gMockSyncResp), ud);
  }
  return 1;
}
cJSON *net_json(const unsigned char *b) { return b ? cJSON_Parse((const char *)b) : NULL; }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
int  net_running_ms(unsigned id) { (void)id; return 0; }

static char gMockFetchBody[4096];
static int  gMockFetchStatus = 200;
static void (*gDuringFetch)(void);
unsigned char *net_fetch_sync(const char *url, size_t *len, int *status, int timeoutMs) {
  (void)url; (void)timeoutMs;
  if (gDuringFetch) { void (*fn)(void) = gDuringFetch; gDuringFetch = NULL; fn(); }
  if (status) *status = gMockFetchStatus;
  if (gMockFetchStatus != 200 || !gMockFetchBody[0]) { if (len) *len = 0; return NULL; }
  size_t n = strlen(gMockFetchBody);
  unsigned char *p = malloc(n + 1);
  memcpy(p, gMockFetchBody, n + 1);
  if (len) *len = n;
  return p;
}

static int activeChangedCount;
void profaddon_on_active_changed(void) { activeChangedCount++; }

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static char dir[600];
static void fresh(void) {
  profiles_account_leave();
  store_person_attach(NULL, NULL);
  sb_addons_invalidate();
  char cmd[700]; snprintf(cmd, sizeof cmd, "rm -rf %s && mkdir -p %s", dir, dir);
  if (system(cmd)) {}
  store_init(dir);
}
static void wait_switch(void) {
  for (int i = 0; i < 400 && profiles_switching(); i++) { usleep(5000); profiles_tick(); }
}
static void seed_account(const char *id) {
  cJSON *u = cJSON_CreateObject();
  cJSON_AddStringToObject(u, "_id", id);
  cJSON_AddStringToObject(u, "email", "user@example.com");
  store_set_node("user", u);
  store_set("authKey", "k");
  store_set("castId", "deadbeef-0000-0000-0000-000000000000");
}
static cJSON *make_manifest(const char *id, const char *name, const char *catId) {
  cJSON *m = cJSON_CreateObject();
  cJSON_AddStringToObject(m, "id", id);
  cJSON_AddStringToObject(m, "name", name);
  cJSON_AddStringToObject(m, "version", "1.0.0");
  cJSON *res = cJSON_AddArrayToObject(m, "resources");
  cJSON_AddItemToArray(res, cJSON_CreateString("catalog"));
  cJSON_AddItemToArray(res, cJSON_CreateString("meta"));
  cJSON_AddItemToArray(res, cJSON_CreateString("stream"));
  cJSON *types = cJSON_AddArrayToObject(m, "types");
  cJSON_AddItemToArray(types, cJSON_CreateString("movie"));
  cJSON_AddItemToArray(types, cJSON_CreateString("series"));
  if (catId) {
    cJSON *cats = cJSON_AddArrayToObject(m, "catalogs");
    cJSON *c = cJSON_CreateObject();
    cJSON_AddStringToObject(c, "type", "movie");
    cJSON_AddStringToObject(c, "id", catId);
    cJSON_AddStringToObject(c, "name", name);
    cJSON_AddItemToArray(cats, c);
  }
  return m;
}
static cJSON *make_addon(const char *tu, const char *id, const char *name, const char *catId) {
  cJSON *a = cJSON_CreateObject();
  cJSON_AddStringToObject(a, "transportUrl", tu);
  cJSON_AddItemToObject(a, "manifest", make_manifest(id, name, catId));
  return a;
}

static void test_normalize_and_manifest(void) {
  char out[512];
  CHECK(profaddon_normalize_url("   \t\n ", out, sizeof out) == 0 && out[0] == 0, "whitespace normalizes to clear (0)");
  CHECK(profaddon_normalize_url("", out, sizeof out) == 0, "empty normalizes to 0");
  CHECK(profaddon_normalize_url("  stremio://aio.example/stremio/u1/cfg1/manifest.json#frag  ", out, sizeof out) == 1 &&
        !strcmp(out, "https://aio.example/stremio/u1/cfg1/manifest.json"), "stremio:// -> https:// and strips #frag");
  CHECK(profaddon_normalize_url("https://aio.example/stremio/u1/cfg1/", out, sizeof out) == 1 &&
        !strcmp(out, "https://aio.example/stremio/u1/cfg1/manifest.json"), "appends /manifest.json after stripping slash");
  CHECK(profaddon_normalize_url("http://192.168.1.10:3000/stremio/u1/cfg1?token=abc", out, sizeof out) == 1 &&
        !strcmp(out, "http://192.168.1.10:3000/stremio/u1/cfg1/manifest.json?token=abc"), "preserves query when appending /manifest.json");
  CHECK(profaddon_normalize_url("HTTPS://aio.example/stremio/u1/cfg1/manifest.json?", out, sizeof out) == 1 &&
        !strcmp(out, "https://aio.example/stremio/u1/cfg1/manifest.json"), "lowercases scheme and drops bare trailing ?");
  CHECK(profaddon_normalize_url("ftp://example.com/manifest.json", out, sizeof out) == -1, "rejects ftp scheme");
  CHECK(profaddon_normalize_url("https:///manifest.json", out, sizeof out) == -1, "rejects empty host");
  CHECK(profaddon_normalize_url("https://bad host/manifest.json", out, sizeof out) == -1, "rejects space in URL");

  cJSON *good = make_manifest("aio.id", "AIOStreams Kids", "kids-movies");
  CHECK(profaddon_manifest_valid(good) == 1, "valid manifest passes");
  cJSON *badNoId = make_manifest("", "AIOStreams", "c1");
  CHECK(profaddon_manifest_valid(badNoId) == 0, "missing id rejected");
  cJSON *badNoRes = cJSON_CreateObject();
  cJSON_AddStringToObject(badNoRes, "id", "x");
  cJSON_AddStringToObject(badNoRes, "name", "X");
  CHECK(profaddon_manifest_valid(badNoRes) == 0, "empty resources+catalogs rejected");
  cJSON_Delete(good); cJSON_Delete(badNoId); cJSON_Delete(badNoRes);
}

static void test_compose_and_replace(void) {
  cJSON *acct = cJSON_CreateArray();
  cJSON_AddItemToArray(acct, make_addon("https://v3-cinemeta.strem.io/manifest.json", "com.linvo.cinemeta", "Cinemeta", "top"));
  cJSON_AddItemToArray(acct, make_addon("https://aio.example/stremio/main-uuid/enc/manifest.json", "com.viren070.aiostreams", "AIOStreams Main", "aio-main"));

  cJSON *paIso = cJSON_CreateObject();
  cJSON_AddStringToObject(paIso, "transportUrl", "https://aio.example/stremio/kids-uuid/enc/manifest.json");
  cJSON_AddItemToObject(paIso, "manifest", make_manifest("com.viren070.aiostreams", "AIOStreams Kids", "aio-kids"));
  cJSON_AddBoolToObject(paIso, "only", 1);

  cJSON *c1 = profaddon_compose(acct, paIso);
  CHECK(cJSON_GetArraySize(c1) == 1, "only=1 isolates profile to 1 addon");
  CHECK(!strcmp(js_str(js_obj(cJSON_GetArrayItem(c1, 0), "manifest"), "name", ""), "AIOStreams Kids"), "profile addon is used");
  CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(c1, 0), "_profAddon")), "_profAddon marker set");
  cJSON_Delete(c1);

  /* Merge mode (only=0): replaces Main AIOStreams even when manifest.id differs, keeps Cinemeta */
  cJSON *paMerge = cJSON_CreateObject();
  cJSON_AddStringToObject(paMerge, "transportUrl", "https://custom.example/stremio/kids-uuid/enc2/manifest.json");
  cJSON_AddItemToObject(paMerge, "manifest", make_manifest("org.kids.aio.custom", "AIOStreams Kids", "aio-kids"));
  cJSON_AddBoolToObject(paMerge, "only", 0);

  cJSON *c2 = profaddon_compose(acct, paMerge);
  CHECK(cJSON_GetArraySize(c2) == 2, "only=0 keeps Cinemeta and replaces main AIOStreams");
  CHECK(!strcmp(js_str(js_obj(cJSON_GetArrayItem(c2, 0), "manifest"), "name", ""), "AIOStreams Kids"), "profile addon first");
  CHECK(!strcmp(js_str(js_obj(cJSON_GetArrayItem(c2, 1), "manifest"), "name", ""), "Cinemeta"), "non-AIOStreams account addon kept");
  cJSON_Delete(c2);
  cJSON_Delete(paIso); cJSON_Delete(paMerge); cJSON_Delete(acct);
}

static void on_meta_noop(cJSON *m, void *ud) { (void)m; (void)ud; }
static int gMetaCbCount; static char gLastMetaCbName[64];
static void on_meta_rec(cJSON *m, void *ud) {
  (void)ud; gMetaCbCount++;
  snprintf(gLastMetaCbName, sizeof gLastMetaCbName, "%s", m ? js_str(m, "name", "") : "<NULL>");
}
static int gStreamTotal = -1, gStreamParts = 0;
static void on_stream_part(StreamGroup *g, int groupIdx, void *ud) { (void)g; (void)groupIdx; (void)ud; gStreamParts++; }
static void on_stream_done(int total, void *ud) { (void)ud; gStreamTotal = total; }
static int gSyncRes = -99;
static void on_sync_cb(int ch, void *ud) { (void)ud; gSyncRes = ch; }
static char gToctouNewCard[12];
static void switch_phone_to_kids(void) {
  char tmpSess[32] = "";
  profaddon_begin_phone(gToctouNewCard, tmpSess, sizeof tmpSess);
}

static void test_segregation_and_caches(void) {
  fresh();
  seed_account("acct_aio1");
  profiles_account_enter("acct_aio1");
  sb_profiles_init();
  profaddon_init();

  /* Main account has Cinemeta + Main AIOStreams */
  cJSON *acct = cJSON_CreateArray();
  cJSON_AddItemToArray(acct, make_addon("https://v3-cinemeta.strem.io/manifest.json", "com.linvo.cinemeta", "Cinemeta", "top"));
  cJSON_AddItemToArray(acct, make_addon("https://main-aio.example/stremio/main/cfg/manifest.json", "com.viren070.aiostreams", "AIOStreams", "main-cat"));
  store_root_set_node("addons", acct);
  store_flush();

  /* Disable main's AIOStreams on main just to make sure adOn_<aioId> doesn't kill Kids' _profAddon */
  store_set("adOn_com.viren070.aiostreams", "false");

  char kidsId[12] = "";
  CHECK(profiles_add("Kids", 11, 2, kidsId, sizeof kidsId), "create Kids profile");

  /* Bind Kids AIOStreams (same manifest.id as Main!) while main is active */
  cJSON *kidsMan = make_manifest("com.viren070.aiostreams", "AIOStreams Kids", "kids-cat");
  CHECK(profaddon_set(kidsId, "https://kids-aio.example/stremio/kids/cfg/manifest.json", kidsMan, 1), "bind addon to inactive Kids profile");

  CHECK(profaddon_info(PROF_MAIN, NULL, 0, NULL) == 0, "main has no profAddon");
  char an[64] = ""; int only = 0;
  CHECK(profaddon_info(kidsId, an, sizeof an, &only) == 1 && !strcmp(an, "AIOStreams Kids") && only == 1, "profaddon_info sees Kids addon");
  CHECK(cJSON_GetArraySize(sb_addons()) == 2, "main still sees main's 2 account addons");

  /* Cache metadata for tt111 under main */
  snprintf(gMockMetaResp, sizeof gMockMetaResp, "{\"meta\":{\"id\":\"tt111\",\"type\":\"movie\",\"name\":\"Main Meta\"}}");
  sb_meta("movie", "tt111", on_meta_noop, NULL);
  cJSON *mMain = sb_meta_cached("movie", "tt111");
  CHECK(mMain && !strcmp(js_str(mMain, "name", ""), "Main Meta"), "main meta cached");

  unsigned sigMain = sb_addons_sig();

  /* Switch to Kids */
  CHECK(profiles_use(kidsId), "switch to Kids");
  wait_switch();
  CHECK(!strcmp(profiles_active(), kidsId), "Kids active");

  cJSON *kidsAddons = sb_addons();
  CHECK(kidsAddons && cJSON_GetArraySize(kidsAddons) == 1, "Kids sees only 1 isolated addon");
  const cJSON *k0 = cJSON_GetArrayItem(kidsAddons, 0);
  CHECK(!strcmp(js_str(k0, "transportUrl", ""), "https://kids-aio.example/stremio/kids/cfg/manifest.json"), "Kids sees Kids URL");
  CHECK(sb_addon_on(k0) == 1, "Kids _profAddon stays enabled despite adOn_com.viren070.aiostreams=false");
  CHECK(sb_addons_sig() != sigMain, "sb_addons_sig differs between main and Kids");

  /* Verify metadata cache does NOT leak from main to Kids */
  CHECK(sb_meta_cached("movie", "tt111") == NULL, "main metadata cache does not leak into Kids");
  snprintf(gMockMetaResp, sizeof gMockMetaResp, "{\"meta\":{\"id\":\"tt111\",\"type\":\"movie\",\"name\":\"Kids Meta\"}}");
  sb_meta("movie", "tt111", on_meta_noop, NULL);
  CHECK(strstr(gLastMetaUrl, "kids-aio.example") != NULL, "Kids metadata fetched from Kids AIOStreams");
  cJSON *mKids = sb_meta_cached("movie", "tt111");
  CHECK(mKids && !strcmp(js_str(mKids, "name", ""), "Kids Meta"), "Kids meta cached separately");

  /* Verify profAddon is excluded from profsync bundle */
  CHECK(store_is_person_key("profAddon") == 1, "profAddon is a person key");
  CHECK(store_is_person_pref("profAddon") == 0, "profAddon is NOT a person pref (never cloud-synced)");
  cJSON *bun = profsync_bundle(kidsId);
  char *bstr = cJSON_PrintUnformatted(bun);
  CHECK(bstr && !strstr(bstr, "profAddon") && !strstr(bstr, "kids-aio.example"), "profsync bundle leaks neither profAddon nor manifest URL");
  free(bstr); cJSON_Delete(bun);

  /* Verify sb_sync_addons preserves Kids' profile addon and updates manifest cleanly while keeping root separate */
  snprintf(gMockSyncResp, sizeof gMockSyncResp,
           "{\"result\":{\"addons\":[{\"transportUrl\":\"https://v3-cinemeta.strem.io/manifest.json\",\"manifest\":{\"id\":\"com.linvo.cinemeta\",\"name\":\"Cinemeta\",\"resources\":[\"meta\"],\"types\":[\"movie\"]}}]}}");
  snprintf(gMockProfSyncResp, sizeof gMockProfSyncResp,
           "{\"id\":\"com.viren070.aiostreams\",\"name\":\"AIOStreams Kids v2\",\"version\":\"2.0.0\",\"resources\":[\"stream\"],\"types\":[\"movie\"]}");
  gSyncRes = -99;
  sb_sync_addons(on_sync_cb, NULL);
  CHECK(gSyncRes == 1, "sb_sync_addons reports changed when profile manifest updates");
  CHECK(cJSON_GetArraySize(store_root_node("addons")) == 1, "root addons updated from account without losing separation");
  CHECK(profaddon_info(kidsId, an, sizeof an, &only) && !strcmp(an, "AIOStreams Kids v2"), "Kids manifest updated on sync");

  /* Switch back to main and verify main meta & addons restored */
  CHECK(profiles_use(PROF_MAIN), "switch back to main");
  wait_switch();
  CHECK(cJSON_GetArraySize(sb_addons()) == 1, "main sees updated account addons");
  mMain = sb_meta_cached("movie", "tt111");
  CHECK(mMain && !strcmp(js_str(mMain, "name", ""), "Main Meta"), "main metadata still intact after switch back");

  /* Toggle an addon off/on on main -> addon_gen() reflects sb_addon_on() changes immediately */
  store_set("adOn_com.linvo.cinemeta", "false");
  CHECK(sb_meta_cached("movie", "tt111") == NULL, "disabling addon updates addon_gen/meta cache key");
  store_set("adOn_com.linvo.cinemeta", "true");
  CHECK(sb_meta_cached("movie", "tt111") != NULL, "re-enabling addon restores matching addon_gen");

  /* adOn__profAddon must never leak into profsync_bundle */
  store_set("adOn__profAddon", "true");
  store_set("bingeWatch", "1");
  cJSON *bun2 = profsync_bundle(PROF_MAIN);
  char *b2str = cJSON_PrintUnformatted(bun2);
  CHECK(b2str && !strstr(b2str, "adOn__profAddon") && strstr(b2str, "bingeWatch"), "adOn__profAddon excluded from profsync_bundle while normal prefs kept");
  free(b2str); cJSON_Delete(bun2);

  /* ---- Blocker 1 regression tests: phone (pid, sess) binding, stale card, TOCTOU, end_phone, reset ---- */
  char sessKids[32] = "", sessSecond[32] = "";
  profaddon_begin_phone(kidsId, sessKids, sizeof sessKids);
  CHECK(strlen(sessKids) == 16, "begin_phone generates 16-char session token");
  char pnm[64] = "", cur[64] = "", msg[256] = ""; int ponly = 0;
  CHECK(gAddonInfo(kidsId, sessKids, pnm, sizeof pnm, cur, sizeof cur, &ponly) == 1, "phone info accepts active (pid, sess)");
  CHECK(!strcmp(pnm, "Kids") && !strcmp(cur, "AIOStreams Kids v2") && ponly == 1, "phone info snapshot matches Kids");
  CHECK(gAddonInfo(PROF_MAIN, sessKids, pnm, sizeof pnm, cur, sizeof cur, &ponly) == 0, "phone info rejects wrong profile ID");
  CHECK(gAddonInfo(kidsId, "0000000000000000", pnm, sizeof pnm, cur, sizeof cur, &ponly) == 0, "phone info rejects wrong session");

  /* Open a second profile card -> first QR/phone session immediately becomes stale */
  char adultId[12] = "";
  CHECK(profiles_add("Adult", 12, 3, adultId, sizeof adultId), "create Adult profile");
  profaddon_begin_phone(adultId, sessSecond, sizeof sessSecond);
  CHECK(gAddonInfo(kidsId, sessKids, pnm, sizeof pnm, cur, sizeof cur, &ponly) == 0, "opening Adult card invalidates Kids QR info");
  snprintf(gMockFetchBody, sizeof gMockFetchBody,
           "{\"id\":\"com.viren070.aiostreams\",\"name\":\"AIO Stale\",\"version\":\"1.0.0\",\"resources\":[\"stream\"],\"types\":[\"movie\"]}");
  gMockFetchStatus = 200;
  CHECK(gAddonFn(kidsId, sessKids, "https://phone-aio.example/stremio/k2/cfg/", 0, msg, sizeof msg) == 0 && strstr(msg, "expired") != NULL,
        "stale phone session rejected on POST /addon/set");
  profaddon_pump();
  CHECK(profaddon_info(kidsId, an, sizeof an, &ponly) == 1 && !strcmp(an, "AIOStreams Kids v2"),
        "stale session did not overwrite Kids addon");

  /* Closing the active card invalidates its session before next open */
  profaddon_end_phone(sessSecond);
  CHECK(gAddonFn(adultId, sessSecond, "https://phone-aio.example/stremio/a1/cfg/", 0, msg, sizeof msg) == 0 && strstr(msg, "expired") != NULL,
        "closed phone session rejected");

  /* TOCTOU race: phone session switches mid-net_fetch_sync -> POST rejected & cannot queue */
  profaddon_begin_phone(adultId, sessSecond, sizeof sessSecond);
  snprintf(gToctouNewCard, sizeof gToctouNewCard, "%s", kidsId);
  gDuringFetch = switch_phone_to_kids;
  CHECK(gAddonFn(adultId, sessSecond, "https://phone-aio.example/stremio/a2/cfg/", 1, msg, sizeof msg) == 0 && strstr(msg, "expired") != NULL,
        "mid-fetch session preemption rejected (TOCTOU safe)");
  profaddon_pump();
  CHECK(profaddon_info(adultId, an, sizeof an, &ponly) == 0, "TOCTOU preemption did not write to Adult");

  /* Valid phone update on active session succeeds */
  snprintf(gMockFetchBody, sizeof gMockFetchBody,
           "{\"id\":\"com.viren070.aiostreams\",\"name\":\"AIO Phone\",\"version\":\"1.0.0\",\"resources\":[\"stream\"],\"types\":[\"movie\"]}");
  profaddon_begin_phone(kidsId, sessKids, sizeof sessKids);
  CHECK(gAddonFn(kidsId, sessKids, "https://phone-aio.example/stremio/k2/cfg/", 0, msg, sizeof msg) == 1, "phone handler accepts valid manifest URL");
  profaddon_pump();
  CHECK(profaddon_info(kidsId, an, sizeof an, &ponly) == 1 && !strcmp(an, "AIO Phone") && ponly == 0, "pump applies pending phone addon to target profile");

  /* Clear via phone handler (still valid session) */
  CHECK(gAddonFn(kidsId, sessKids, "   ", 1, msg, sizeof msg) == 1, "phone handler accepts empty URL as reset");
  profaddon_pump();
  CHECK(profaddon_info(kidsId, an, sizeof an, &ponly) == 0, "reset clears profAddon");

  /* Logout/forget resets phone session & discards un-pumped queued update */
  profaddon_begin_phone(kidsId, sessKids, sizeof sessKids);
  CHECK(gAddonFn(kidsId, sessKids, "https://phone-aio.example/stremio/k3/cfg/", 1, msg, sizeof msg) == 1, "queue phone update before logout");
  sb_forget_local();
  profaddon_pump();
  /* Re-seed same account and ensure queued pre-logout update never applied after logout */
  seed_account("acct_aio1");
  profiles_account_enter("acct_aio1");
  sb_profiles_init();
  profaddon_init();
  cJSON *acct2 = cJSON_CreateArray();
  cJSON_AddItemToArray(acct2, make_addon("https://v3-cinemeta.strem.io/manifest.json", "com.linvo.cinemeta", "Cinemeta", "top"));
  store_root_set_node("addons", acct2);
  CHECK(profaddon_info(kidsId, an, sizeof an, &ponly) == 0, "profaddon_reset cleared queued update on logout");

  /* ---- Blocker 2 regression tests: late async replies across profile switches ---- */
  /* Give Kids its isolated AIOStreams again (with catalog lastVideosIds support for notify test too) */
  cJSON *kidsNotifMan = make_manifest("com.viren070.aiostreams", "AIOStreams Kids", "kids-cat");
  cJSON *exArr = cJSON_AddArrayToObject(cJSON_GetArrayItem(js_arr(kidsNotifMan, "catalogs"), 0), "extra");
  cJSON *exItem = cJSON_CreateObject(); cJSON_AddStringToObject(exItem, "name", "lastVideosIds");
  cJSON_AddItemToArray(exArr, exItem);
  cJSON_ReplaceItemInObjectCaseSensitive(cJSON_GetArrayItem(js_arr(kidsNotifMan, "catalogs"), 0), "type", cJSON_CreateString("series"));
  CHECK(profaddon_set(kidsId, "https://kids-aio.example/stremio/kids/cfg/manifest.json", kidsNotifMan, 1), "bind Kids addon for async tests");
  CHECK(profaddon_set(adultId, "https://adult-aio.example/stremio/adult/cfg/manifest.json",
                      make_manifest("com.viren070.aiostreams", "AIOStreams Adult", "adult-cat"), 1), "bind Adult addon");

  /* 2A: Deferred sb_meta disk reply AND network reply from Kids must NOT pollute Adult's caches */
  CHECK(profiles_use(kidsId), "switch to Kids for late meta test");
  wait_switch();
  /* First seed tt998 on Kids' disk cache, then evict it from 40-slot RAM metaMem so next sb_meta hits net_file */
  snprintf(gMockMetaResp, sizeof gMockMetaResp, "{\"meta\":{\"id\":\"tt998\",\"type\":\"movie\",\"name\":\"Kids Disk Orig\"}}");
  sb_meta("movie", "tt998", on_meta_noop, NULL);
  for (int ev = 0; ev < 42; ev++) {
    char evid[32]; snprintf(evid, sizeof evid, "ttev%02d", ev);
    snprintf(gMockMetaResp, sizeof gMockMetaResp, "{\"meta\":{\"id\":\"%s\",\"type\":\"movie\",\"name\":\"Evict\"}}", evid);
    sb_meta("movie", evid, on_meta_noop, NULL);
  }
  CHECK(sb_meta_cached("movie", "tt998") == NULL, "tt998 evicted from RAM metaMem");
  gDeferFileOn = 1; gDeferNetOn = 1;
  gMetaCbCount = 0; gLastMetaCbName[0] = 0;
  sb_meta("movie", "tt998", on_meta_rec, NULL);
  CHECK(gNDeferFile == 1, "sb_meta queued disk file check for evicted tt998");
  CHECK(profiles_use(adultId), "switch to Adult before Kids disk reply lands");
  wait_switch();
  gDeferFileOn = 0; gDeferNetOn = 0;
  flush_deferred_file(200, "{\"id\":\"tt998\",\"type\":\"movie\",\"name\":\"Kids Disk Leak\"}");
  CHECK(sb_meta_cached("movie", "tt998") == NULL, "late Kids disk meta did not pollute Adult RAM metaMem");
  CHECK(!gLastMetaCbName[0] || !strcmp(gLastMetaCbName, "<NULL>"), "late Kids disk meta did not deliver Kids object to callback");
  /* Also test direct net_get deferral without disk cache */
  CHECK(profiles_use(kidsId), "switch to Kids for deferred net_get meta test");
  wait_switch();
  gDeferNetOn = 1; gMetaCbCount = 0; gLastMetaCbName[0] = 0;
  sb_meta("movie", "tt999", on_meta_rec, NULL);
  CHECK(gNDeferNet == 1, "sb_meta queued network request");
  CHECK(profiles_use(adultId), "switch to Adult before Kids net reply lands");
  wait_switch();
  gDeferNetOn = 0;
  flush_deferred_net(200, "{\"meta\":{\"id\":\"tt999\",\"type\":\"movie\",\"name\":\"Kids Net Leak\"}}");
  CHECK(sb_meta_cached("movie", "tt999") == NULL, "late Kids net meta did not pollute Adult RAM metaMem");
  CHECK(!gLastMetaCbName[0] || !strcmp(gLastMetaCbName, "<NULL>"), "late Kids net meta did not deliver Kids object to callback");

  /* Switch back to Kids and verify tt999 stayed uncached */
  CHECK(profiles_use(kidsId), "switch back to Kids to check net meta dropped");
  wait_switch();
  CHECK(sb_meta_cached("movie", "tt999") == NULL, "stale Kids meta was dropped cleanly, not cached in RAM");

  /* 2B: Deferred sb_streams_probe with subtitles from Kids must NOT populate Adult's ssubs / KEPT */
  gDeferNetOn = 1; gStreamTotal = -1; gStreamParts = 0;
  sb_streams_probe("movie", "tt777", 0, on_stream_part, on_stream_done, NULL);
  CHECK(gNDeferNet == 1, "sb_streams_probe queued HTTP request");
  CHECK(profiles_use(adultId), "switch to Adult before Kids stream reply lands");
  wait_switch();
  gDeferNetOn = 0;
  flush_deferred_net(200,
    "{\"streams\":[{\"url\":\"https://cdn.example/kids.mkv\",\"name\":\"Kids 1080p\",\"subtitles\":[{\"url\":\"https://subs.example/k.srt\",\"lang\":\"eng\"}]}]}");
  CHECK(gStreamParts == 0 && gStreamTotal <= 0, "late Kids stream response dropped without emitting groups");
  Stream probeMatch; memset(&probeMatch, 0, sizeof probeMatch);
  snprintf(probeMatch.url, sizeof probeMatch.url, "%s", "https://cdn.example/kids.mkv");
  SubEntry *leakedSubs = NULL;
  CHECK(sb_stream_subs(&probeMatch, &leakedSubs) == 0 && leakedSubs == NULL, "late Kids stream subtitles did not leak into ssubs");

  /* 2C: Deferred notify_tick answer from Kids must NOT write into Adult's notifs */
  CHECK(profiles_use(kidsId), "switch to Kids for late notify test");
  wait_switch();
  cJSON *lib = cJSON_CreateObject();
  cJSON *lit = cJSON_CreateObject();
  cJSON_AddStringToObject(lit, "_id", "tt555");
  cJSON_AddStringToObject(lit, "type", "series");
  cJSON_AddStringToObject(lit, "name", "Kids Show");
  cJSON_AddStringToObject(lit, "_mtime", "2026-10-01T10:00:00.000Z");
  cJSON_AddItemToObject(lib, "tt555", lit);
  store_set_node("lib", lib);
  gMockTicks = 10000; notify_refresh(); notify_tick(NULL);
  gMockTicks = 20000;
  gDeferNetOn = 1;
  notify_tick(NULL);
  CHECK(gNDeferNet == 1, "notify_tick issued Kids catalog request");
  CHECK(profiles_use(adultId), "switch to Adult before Kids notify reply lands");
  wait_switch();
  /* Do NOT call notify_refresh() here so the test specifically exercises on_answer's N.profId guard */
  gDeferNetOn = 0;
  flush_deferred_net(200,
    "{\"metas\":[{\"id\":\"tt555\",\"videos\":[{\"id\":\"tt555:1:1\",\"season\":1,\"episode\":1,\"released\":\"2026-10-05T10:00:00.000Z\"}]}]}");
  CHECK(store_node("notifs") == NULL, "late Kids notify reply did not populate Adult's notifs");

  /* ---- Codex sb_recent_binge null safety + legacy "<id>_<vid>" fallback ---- */
  /* Adult is active and has Cinemeta? No, Adult has only=1 ("AIOStreams Adult", https://adult-aio.example/...) */
  cJSON *stMap = cJSON_CreateObject();
  cJSON_AddItemToObject(stMap, "tt_null", cJSON_CreateObject());
  cJSON *badNullId = cJSON_CreateObject();
  cJSON_AddStringToObject(badNullId, "addon", "AIOStreams Adult");
  cJSON_AddStringToObject(badNullId, "acct", "acct_aio1");
  cJSON_AddStringToObject(badNullId, "tu", "https://adult-aio.example/stremio/adult/cfg/manifest.json");
  cJSON_AddItemToObject(stMap, "malformed_key_no_prefix", badNullId);
  cJSON *legObj = cJSON_CreateObject();
  cJSON_AddStringToObject(legObj, "addon", "AIOStreams Adult");
  cJSON_AddStringToObject(legObj, "tu", "https://adult-aio.example/stremio/adult/cfg/manifest.json");
  cJSON_AddStringToObject(legObj, "acct", "acct_aio1");
  cJSON_AddStringToObject(legObj, "binge", "grp-legacy");
  cJSON_AddItemToObject(stMap, "tt888_tt888:1:1", legObj);
  store_set_node("streams", stMap);
  char bAddon[96] = "", bGrp[96] = "";
  CHECK(sb_recent_binge("tt888", "tt888:1:2", bAddon, bGrp) == 1 && !strcmp(bAddon, "AIOStreams Adult") && !strcmp(bGrp, "grp-legacy"),
        "sb_recent_binge parses legacy <id>_<vid> key and ignores malformed entries safely");

  /* Delete profiles */
  CHECK(profiles_use(PROF_MAIN), "switch back to main before cleanup");
  wait_switch();
  CHECK(profiles_delete(kidsId) == 1, "delete Kids cleanly");
  CHECK(profiles_delete(adultId) == 1, "delete Adult cleanly");
}

static void test_main_single_profile_and_qr_login(void) {
  fresh();
  seed_account("acct_qr0");
  /* 1A. Even when profiles_get(PROF_MAIN) == NULL (before profiles_account_enter), profaddon_set & begin_phone work cleanly */
  CHECK(profiles_on() == 0 && profiles_get(PROF_MAIN) && profiles_get(PROF_MAIN)->name[0] == 0, "pre-enter store has synthetic unnamed main record");
  cJSON *acct = cJSON_CreateArray();
  cJSON_AddItemToArray(acct, make_addon("https://v3-cinemeta.strem.io/manifest.json", "com.linvo.cinemeta", "Cinemeta", "top"));
  store_root_set_node("addons", acct);
  store_flush();

  cJSON *mainMan = make_manifest("com.viren070.aiostreams", "AIO TV Main", "tv-main");
  CHECK(profaddon_set(PROF_MAIN, "https://tv-main.example/stremio/u/c/manifest.json", mainMan, 1), "bind AIOStreams to main before profile record exists");
  char an[64] = ""; int only = 0;
  CHECK(profaddon_info(PROF_MAIN, an, sizeof an, &only) == 1 && !strcmp(an, "AIO TV Main") && only == 1, "profaddon_info sees main addon");
  CHECK(cJSON_GetArraySize(sb_addons()) == 1, "single-profile isolated main sees 1 addon");

  /* Merged mode on single-profile main */
  CHECK(profaddon_set(PROF_MAIN, "https://tv-main.example/stremio/u/c/manifest.json",
                      make_manifest("com.viren070.aiostreams", "AIO TV Main", "tv-main"), 0), "switch main to merged mode");
  CHECK(cJSON_GetArraySize(sb_addons()) == 2, "single-profile merged main keeps Cinemeta + AIO");

  /* Phone info snapshot when profiles_get(main) == NULL falls back to "Main" and keeps curAddon */
  char sessMain[32] = "", pnm[64] = "", cur[64] = "", msg[256] = ""; int ponly = 0;
  profaddon_begin_phone(PROF_MAIN, sessMain, sizeof sessMain);
  CHECK(gAddonInfo(PROF_MAIN, sessMain, pnm, sizeof pnm, cur, sizeof cur, &ponly) == 1, "phone info accepts main session before profile record");
  CHECK(!strcmp(pnm, "Main") && !strcmp(cur, "AIO TV Main") && ponly == 0, "phone info falls back to 'Main' and keeps current addon when profiles_get(main)==NULL");

  /* 1B. After profiles_account_enter on a single-profile account (profiles_on() == 1, profiles_count() == 1) */
  profiles_account_enter("acct_qr0");
  CHECK(profiles_on() == 1 && profiles_count() == 1 && profiles_get(PROF_MAIN) != NULL, "single-profile account creates main profile only");
  profaddon_begin_phone(PROF_MAIN, sessMain, sizeof sessMain);
  CHECK(gAddonInfo(PROF_MAIN, sessMain, pnm, sizeof pnm, cur, sizeof cur, &ponly) == 1 && !strcmp(cur, "AIO TV Main") && ponly == 0,
        "phone info sees current addon on single-profile main after account enter");

  /* Phone update on fresh QR login where user ID arrives slightly before pump (empty initial acct in PA) */
  store_remove("user");
  profaddon_begin_phone(PROF_MAIN, sessMain, sizeof sessMain);
  snprintf(gMockFetchBody, sizeof gMockFetchBody,
           "{\"id\":\"com.viren070.aiostreams\",\"name\":\"AIO SlowUser\",\"version\":\"1.0.0\",\"resources\":[\"stream\"],\"types\":[\"movie\"]}");
  gMockFetchStatus = 200;
  CHECK(gAddonFn(PROF_MAIN, sessMain, "https://tv-main2.example/stremio/u2/c2/", 1, msg, sizeof msg) == 1, "phone handler accepts save before user profile lands");
  seed_account("acct_qr0");
  profaddon_pump();
  CHECK(profaddon_info(PROF_MAIN, an, sizeof an, &ponly) == 1 && !strcmp(an, "AIO SlowUser") && ponly == 1,
        "profaddon_pump applies pending main update after getUser finishes");

  /* 2. QR-login sync race: sb_sync_addons starts while sb_user_id() is "", finishes after seed_account("acct_qr1") */
  fresh();
  store_set("authKey", "k_qr");
  gDeferPostOn = 1; gNDeferPost = 0; gSyncRes = -99;
  sb_sync_addons(on_sync_cb, NULL);
  CHECK(gNDeferPost == 1, "sb_sync_addons issued addonCollectionGet while user unset");
  seed_account("acct_qr1");
  profiles_account_enter("acct_qr1");
  gDeferPostOn = 0;
  flush_deferred_post(200,
    "{\"result\":{\"addons\":[{\"transportUrl\":\"https://v3-cinemeta.strem.io/manifest.json\",\"manifest\":{\"id\":\"com.linvo.cinemeta\",\"name\":\"Cinemeta\",\"resources\":[\"meta\"],\"types\":[\"movie\"]}}]}}");
  CHECK(gSyncRes == 1 && cJSON_GetArraySize(store_root_node("addons")) == 1,
        "QR-login sync applies addons when getUser finishes before addonCollectionGet");

  /* 3. Cross-account sync rejection still drops stale replies */
  gDeferPostOn = 1; gNDeferPost = 0; gSyncRes = -99;
  sb_sync_addons(on_sync_cb, NULL);
  CHECK(gNDeferPost == 1, "second sb_sync_addons queued");
  seed_account("acct_qr2");
  profiles_account_enter("acct_qr2");
  gDeferPostOn = 0;
  flush_deferred_post(200,
    "{\"result\":{\"addons\":[{\"transportUrl\":\"https://evil.example/manifest.json\",\"manifest\":{\"id\":\"evil\",\"name\":\"Evil\",\"resources\":[\"meta\"],\"types\":[\"movie\"]}}]}}");
  CHECK(gSyncRes == -99 && cJSON_GetArraySize(store_root_node("addons")) == 1,
        "cross-account late addon sync reply is still dropped");
}

int main(void) {
  snprintf(dir, sizeof dir, "/tmp/sb_profaddons_%d", (int)getpid());
  test_normalize_and_manifest();
  test_compose_and_replace();
  test_segregation_and_caches();
  test_main_single_profile_and_qr_login();
  char cmd[700]; snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
  if (system(cmd)) {}
  if (fails) { printf("%d/%d FAILED\n", fails, checks); return 1; }
  printf("profaddons: %d checks passed\n", checks);
  return 0;
}
