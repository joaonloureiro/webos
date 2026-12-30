#include "core/profaddon.h"
#include "core/addons.h"
#include "core/httpd.h"
#include "core/json.h"
#include "core/net.h"
#include "core/profiles.h"
#include "core/sbrand.h"
#include "core/store.h"
#include "core/stremio.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int eq_ci_n(const char *a, const char *b, size_t n) {
  for (size_t i = 0; i < n; i++) {
    unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
    if (!x || !y) return x == y;
    if (tolower(x) != tolower(y)) return 0;
  }
  return 1;
}
static int has_ci(const char *hay, const char *needle) {
  if (!hay || !needle || !*needle) return 0;
  size_t nl = strlen(needle);
  for (; *hay; hay++) if (eq_ci_n(hay, needle, nl)) return 1;
  return 0;
}
static void copy_str(char *dst, size_t cap, const char *s) {
  if (!cap) return;
  if (!s) { dst[0] = 0; return; }
  size_t n = strlen(s); if (n >= cap) n = cap - 1;
  memmove(dst, s, n); dst[n] = 0;
}

int profaddon_normalize_url(const char *raw, char *out, size_t cap) {
  if (!out || !cap) return -1;
  out[0] = 0;
  if (!raw) return 0;
  while (*raw && (*raw == ' ' || *raw == '\t' || *raw == '\r' || *raw == '\n')) raw++;
  size_t len = strlen(raw);
  while (len && (raw[len - 1] == ' ' || raw[len - 1] == '\t' || raw[len - 1] == '\r' || raw[len - 1] == '\n')) len--;
  if (!len) return 0;
  if (len >= cap) return -1;
  for (size_t i = 0; i < len; i++) {
    unsigned char c = (unsigned char)raw[i];
    if (c < 0x20 || c == ' ' || c == '\t' || c == '\r' || c == '\n') return -1;
  }

  char *tmp = malloc(cap);
  if (!tmp) return -1;
  if (len >= 10 && eq_ci_n(raw, "stremio://", 10)) {
    if (8 + (len - 10) >= cap) { free(tmp); return -1; }
    memcpy(tmp, "https://", 8);
    memcpy(tmp + 8, raw + 10, len - 10);
    tmp[8 + len - 10] = 0;
  } else {
    memcpy(tmp, raw, len);
    tmp[len] = 0;
  }

  const char *after = NULL;
  if (eq_ci_n(tmp, "https://", 8)) { memcpy(tmp, "https://", 8); after = tmp + 8; }
  else if (eq_ci_n(tmp, "http://", 7)) { memcpy(tmp, "http://", 7); after = tmp + 7; }
  if (!after || !*after || *after == '/' || *after == '?' || *after == '#') { free(tmp); return -1; }

  char *hash = strchr(tmp, '#');
  if (hash) *hash = 0;

  char *q = strchr(tmp, '?');
  char *qdup = (q && q[1]) ? strdup(q) : NULL;
  if (q) *q = 0;

  size_t plen = strlen(tmp);
  const char *suffix = "/manifest.json";
  size_t slen = strlen(suffix);
  int hasMan = plen >= slen && eq_ci_n(tmp + plen - slen, suffix, slen);
  if (!hasMan) {
    while (plen > (size_t)(after - tmp) && tmp[plen - 1] == '/') tmp[--plen] = 0;
    if (plen + slen >= cap) { free(qdup); free(tmp); return -1; }
    memcpy(tmp + plen, suffix, slen + 1);
    plen += slen;
  }
  size_t qlen = qdup ? strlen(qdup) : 0;
  if (plen + qlen >= cap) { free(qdup); free(tmp); return -1; }
  if (qdup && qlen) memcpy(tmp + plen, qdup, qlen + 1);
  copy_str(out, cap, tmp);
  free(qdup);
  free(tmp);
  return 1;
}

int profaddon_manifest_valid(const cJSON *m) {
  if (!cJSON_IsObject(m)) return 0;
  const char *id = js_str(m, "id", "");
  const char *nm = js_str(m, "name", "");
  if (!*id || strlen(id) > 200 || !*nm || strlen(nm) > 128) return 0;
  const cJSON *res = js_arr(m, "resources"), *cats = js_arr(m, "catalogs");
  return (res && cJSON_GetArraySize(res) > 0) || (cats && cJSON_GetArraySize(cats) > 0);
}

static int looks_aiostreams(const cJSON *ad) {
  if (!ad) return 0;
  const cJSON *man = js_obj(ad, "manifest");
  const char *id = js_str(man, "id", "");
  const char *nm = js_str(man, "name", "");
  const char *tu = js_str(ad, "transportUrl", "");
  if (has_ci(id, "aiostreams") || has_ci(nm, "aiostreams")) return 1;
  return has_ci(tu, "/stremio/") && has_ci(tu, "/manifest.json");
}

int profaddon_is_replaced(const cJSON *accAd, const cJSON *profAd) {
  if (!accAd || !profAd) return 0;
  const char *aid = js_str(js_obj(accAd, "manifest"), "id", "");
  const char *pid = js_str(js_obj(profAd, "manifest"), "id", "");
  if (*aid && *pid && !strcmp(aid, pid)) return 1;
  const char *atu = js_str(accAd, "transportUrl", "");
  const char *ptu = js_str(profAd, "transportUrl", "");
  if (*atu && *ptu && !strcmp(atu, ptu)) return 1;
  return looks_aiostreams(accAd) && looks_aiostreams(profAd);
}

cJSON *profaddon_compose(const cJSON *acctAddons, const cJSON *profAddon) {
  cJSON *out = cJSON_CreateArray();
  if (!out || !cJSON_IsObject(profAddon)) return out;
  const char *tu = js_str(profAddon, "transportUrl", "");
  const cJSON *man = js_obj(profAddon, "manifest");
  if (!*tu || !man) return out;
  cJSON *entry = cJSON_CreateObject();
  cJSON_AddStringToObject(entry, "transportUrl", tu);
  cJSON_AddItemToObject(entry, "manifest", cJSON_Duplicate(man, 1));
  cJSON_AddBoolToObject(entry, "_profAddon", 1);
  cJSON_AddItemToArray(out, entry);
  if (!js_bool(profAddon, "only", 1) && cJSON_IsArray(acctAddons)) {
    const cJSON *ad;
    cJSON_ArrayForEach(ad, acctAddons) {
      if (!profaddon_is_replaced(ad, profAddon)) cJSON_AddItemToArray(out, cJSON_Duplicate(ad, 1));
    }
  }
  return out;
}

/* ---- shared state between UI/main thread and httpd phone thread --------------------------------- */
static pthread_mutex_t paMu = PTHREAD_MUTEX_INITIALIZER;
static unsigned paGen = 1;
static struct {
  int active;
  unsigned reqSeq;
  char sess[24], acctId[64];
  char targetId[12], targetName[64], curName[64], lastName[64];
  int curHas, curOnly, lastCleared;
  int pending, pendClear, pendOnly;
  char pendTarget[12], pendAcct[64], pendSess[24], pendUrl[SB_ADDON_BASE];
  cJSON *pendManifest;
} PA = { .curOnly = 1 };

/* summary cache for draw(): never reads disk in a frame */
#define IC_N 8
static struct {
  char id[12], name[64];
  int valid, has, only;
  unsigned gen, ser, lhash;
} icache[IC_N];
static int icNext;

unsigned profaddon_gen(void) { return paGen; }

__attribute__((weak)) void profaddon_on_active_changed(void) {}

static void icache_invalidate(void) {
  for (int i = 0; i < IC_N; i++) icache[i].valid = 0;
}

static const cJSON *read_pa_node(const char *pid, cJSON **ownOut) {
  *ownOut = NULL;
  if (!pid || !*pid) return NULL;
  if (!strcmp(pid, profiles_active())) return store_node("profAddon");
  if (!strcmp(pid, PROF_MAIN)) return store_root_node("profAddon");
  const Profile *p = profiles_get(pid);
  if (!p || p->del) return NULL;
  store_writes_wait();
  char f[1200]; profiles_file_of(pid, f, sizeof f);
  *ownOut = store_read_json(f, NULL);
  return cJSON_IsObject(*ownOut) ? cJSON_GetObjectItemCaseSensitive(*ownOut, "profAddon") : NULL;
}

int profaddon_info(const char *profileId, char *addonName, size_t cap, int *onlyOut) {
  if (addonName && cap) addonName[0] = 0;
  if (onlyOut) *onlyOut = 1;
  if (!profileId || !*profileId) return 0;
  unsigned g = paGen, sr = store_serial(), lh = profiles_list_hash();
  for (int i = 0; i < IC_N; i++) {
    if (icache[i].valid && icache[i].gen == g && icache[i].ser == sr && icache[i].lhash == lh && !strcmp(icache[i].id, profileId)) {
      if (addonName && cap) copy_str(addonName, cap, icache[i].name);
      if (onlyOut) *onlyOut = icache[i].only;
      return icache[i].has;
    }
  }
  cJSON *own = NULL;
  const cJSON *pa = read_pa_node(profileId, &own);
  int has = cJSON_IsObject(pa) && js_str(pa, "transportUrl", "")[0] && profaddon_manifest_valid(js_obj(pa, "manifest"));
  int only = has ? js_bool(pa, "only", 1) : 1;
  char nm[64] = "";
  if (has) copy_str(nm, sizeof nm, js_str(js_obj(pa, "manifest"), "name", "Addon"));
  cJSON_Delete(own);

  int s = icNext; icNext = (icNext + 1) % IC_N;
  icache[s].valid = 1; icache[s].gen = g; icache[s].ser = sr; icache[s].lhash = lh;
  copy_str(icache[s].id, sizeof icache[s].id, profileId);
  copy_str(icache[s].name, sizeof icache[s].name, nm);
  icache[s].has = has; icache[s].only = only;
  if (addonName && cap) copy_str(addonName, cap, nm);
  if (onlyOut) *onlyOut = only;
  return has;
}

int profaddon_set(const char *profileId, const char *normUrl, cJSON *manifestOwn, int only) {
  int clear = !normUrl || !*normUrl;
  if (!profileId || !*profileId || (!clear && !profaddon_manifest_valid(manifestOwn))) {
    cJSON_Delete(manifestOwn);
    return 0;
  }
  cJSON *obj = NULL;
  char nm[64] = "";
  if (!clear) {
    copy_str(nm, sizeof nm, js_str(manifestOwn, "name", "Addon"));
    obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "transportUrl", normUrl);
    cJSON_AddItemToObject(obj, "manifest", manifestOwn);
    cJSON_AddBoolToObject(obj, "only", only ? 1 : 0);
    manifestOwn = NULL;
  } else {
    cJSON_Delete(manifestOwn);
    manifestOwn = NULL;
  }

  int active = !strcmp(profileId, profiles_active());
  int ok = 1;
  if (active) {
    if (clear) store_remove("profAddon");
    else { store_set_node("profAddon", obj); obj = NULL; store_remove("adOn__profAddon"); }
    store_flush();
  } else if (!strcmp(profileId, PROF_MAIN)) {
    if (clear) store_root_remove("profAddon");
    else { store_root_set_node("profAddon", obj); obj = NULL; store_root_remove("adOn__profAddon"); }
    store_flush();
  } else {
    const Profile *p = profiles_get(profileId);
    if (!p || p->del) { cJSON_Delete(obj); return 0; }
    store_writes_wait();
    char f[1200]; profiles_file_of(profileId, f, sizeof f);
    cJSON *t = store_read_json(f, NULL);
    if (!cJSON_IsObject(t)) { cJSON_Delete(t); t = cJSON_CreateObject(); }
    cJSON_DeleteItemFromObjectCaseSensitive(t, "profAddon");
    if (!clear) { cJSON_AddItemToObject(t, "profAddon", obj); obj = NULL; cJSON_DeleteItemFromObjectCaseSensitive(t, "adOn__profAddon"); }
    ok = store_write_json(f, t);
    cJSON_Delete(t);
  }
  cJSON_Delete(obj);
  if (!ok) return 0;

  paGen++;
  icache_invalidate();
  if (clear) fprintf(stderr, "[profaddon] %s: cleared\n", profileId);
  else fprintf(stderr, "[profaddon] %s: set %s (%s, %s)\n", profileId, nm, sb_host_class(normUrl), only ? "isolated" : "merged");

  if (active) {
    sb_addons_invalidate();
    profaddon_on_active_changed();
  }
  return 1;
}

static void make_sess_tok(char *out, size_t cap) {
  static unsigned seq;
  unsigned s = ++seq;
  unsigned char rnd[6] = { 0 };
  if (!sb_random(rnd, sizeof rnd)) {
    for (int i = 0; i < 6; i++) rnd[i] = (unsigned char)((s * 37u + (unsigned)i * 73u) & 0xffu);
  }
  snprintf(out, cap, "%04x%02x%02x%02x%02x%02x%02x", s & 0xffffu, rnd[0], rnd[1], rnd[2], rnd[3], rnd[4], rnd[5]);
}

void profaddon_begin_phone(const char *profileId, char *sessOut, size_t sessCap) {
  const Profile *p = profileId && *profileId ? profiles_get(profileId) : profiles_get(profiles_active());
  const char *pid = p ? p->id : (profileId && *profileId ? profileId : profiles_active());
  const char *acct = sb_user_id();
  char pname[64] = "", aname[64] = "", tok[24] = "";
  int only = 1, has = profaddon_info(pid, aname, sizeof aname, &only);
  if (p && p->name[0]) profiles_short(p->name, pname, sizeof pname);
  else if (!strcmp(pid, PROF_MAIN)) copy_str(pname, sizeof pname, "Main");
  make_sess_tok(tok, sizeof tok);
  pthread_mutex_lock(&paMu);
  PA.active = 1;
  PA.reqSeq = 0;
  copy_str(PA.sess, sizeof PA.sess, tok);
  copy_str(PA.acctId, sizeof PA.acctId, acct ? acct : "");
  copy_str(PA.targetId, sizeof PA.targetId, pid);
  copy_str(PA.targetName, sizeof PA.targetName, pname[0] ? pname : pid);
  copy_str(PA.curName, sizeof PA.curName, has ? aname : "");
  PA.curHas = has;
  PA.curOnly = has ? only : 1;
  pthread_mutex_unlock(&paMu);
  if (sessOut && sessCap) copy_str(sessOut, sessCap, tok);
}

void profaddon_end_phone(const char *sess) {
  pthread_mutex_lock(&paMu);
  if (PA.active && (!sess || !*sess || !strcmp(PA.sess, sess))) {
    PA.active = 0;
    PA.sess[0] = 0;
  }
  pthread_mutex_unlock(&paMu);
}

void profaddon_reset(void) {
  pthread_mutex_lock(&paMu);
  PA.active = 0;
  PA.sess[0] = 0;
  PA.acctId[0] = 0;
  PA.pending = 0;
  cJSON_Delete(PA.pendManifest);
  PA.pendManifest = NULL;
  PA.pendUrl[0] = 0;
  PA.pendTarget[0] = 0;
  PA.pendAcct[0] = 0;
  PA.pendSess[0] = 0;
  PA.curHas = 0;
  PA.curName[0] = 0;
  PA.curOnly = 1;
  pthread_mutex_unlock(&paMu);
  paGen++;
  icache_invalidate();
}

void profaddon_last_result(char *addonName, size_t cap, int *cleared) {
  pthread_mutex_lock(&paMu);
  if (addonName && cap) copy_str(addonName, cap, PA.lastName);
  if (cleared) *cleared = PA.lastCleared;
  pthread_mutex_unlock(&paMu);
}

static int on_phone_info(const char *pid, const char *sess, char *profName, size_t ncap, char *curAddon, size_t acap, int *only) {
  if (profName && ncap) profName[0] = 0;
  if (curAddon && acap) curAddon[0] = 0;
  if (only) *only = 1;
  pthread_mutex_lock(&paMu);
  int ok = PA.active && pid && *pid && sess && *sess && !strcmp(PA.targetId, pid) && !strcmp(PA.sess, sess);
  if (ok) {
    if (profName && ncap) copy_str(profName, ncap, PA.targetName);
    if (curAddon && acap) copy_str(curAddon, acap, PA.curHas ? PA.curName : "");
    if (only) *only = PA.curOnly;
  }
  pthread_mutex_unlock(&paMu);
  return ok;
}

static int on_phone_set(const char *pid, const char *sess, const char *rawUrl, int only, char *msg, size_t msgCap) {
  if (msg && msgCap) msg[0] = 0;
  char myAcct[64] = "";
  unsigned myReq = 0;
  pthread_mutex_lock(&paMu);
  int valid = PA.active && pid && *pid && sess && *sess && !strcmp(PA.targetId, pid) && !strcmp(PA.sess, sess);
  if (valid) {
    myReq = ++PA.reqSeq;
    copy_str(myAcct, sizeof myAcct, PA.acctId);
  }
  pthread_mutex_unlock(&paMu);
  if (!valid) {
    if (msg && msgCap) snprintf(msg, msgCap, "%s", "This code has expired. Scan the code on your TV again.");
    return 0;
  }

  char *norm = malloc(SB_ADDON_BASE);
  if (!norm) return 0;
  int rc = profaddon_normalize_url(rawUrl, norm, SB_ADDON_BASE);
  if (rc < 0) {
    free(norm);
    if (msg && msgCap) snprintf(msg, msgCap, "%s", "That doesn\xe2\x80\x99t look like a valid addon URL.");
    return 0;
  }
  if (rc == 0) {
    free(norm);
    pthread_mutex_lock(&paMu);
    if (!PA.active || strcmp(PA.targetId, pid) || strcmp(PA.sess, sess) || strcmp(PA.acctId, myAcct) || PA.reqSeq != myReq) {
      pthread_mutex_unlock(&paMu);
      if (msg && msgCap) snprintf(msg, msgCap, "%s", "This code has expired. Scan the code on your TV again.");
      return 0;
    }
    cJSON_Delete(PA.pendManifest); PA.pendManifest = NULL;
    copy_str(PA.pendTarget, sizeof PA.pendTarget, pid);
    copy_str(PA.pendAcct, sizeof PA.pendAcct, myAcct);
    copy_str(PA.pendSess, sizeof PA.pendSess, sess);
    PA.pendUrl[0] = 0; PA.pendOnly = 1; PA.pendClear = 1; PA.pending = 1;
    PA.curHas = 0; PA.curName[0] = 0; PA.curOnly = 1;
    pthread_mutex_unlock(&paMu);
    if (msg && msgCap) snprintf(msg, msgCap, "%s", "Reset to account addons. You can close this page.");
    return 1;
  }

  size_t blen = 0; int st = 0;
  unsigned char *body = net_fetch_sync(norm, &blen, &st, 15000);
  if (!body || st < 200 || st >= 300) {
    free(body); free(norm);
    if (msg && msgCap) {
      if (st > 0) snprintf(msg, msgCap, "Addon returned HTTP %d.", st);
      else snprintf(msg, msgCap, "%s", "Could not reach addon URL.");
    }
    return 0;
  }
  cJSON *m = cJSON_Parse((const char *)body);
  free(body);
  if (!profaddon_manifest_valid(m)) {
    cJSON_Delete(m); free(norm);
    if (msg && msgCap) snprintf(msg, msgCap, "%s", "Not a valid Stremio addon manifest.");
    return 0;
  }
  char nm[64]; copy_str(nm, sizeof nm, js_str(m, "name", "Addon"));
  pthread_mutex_lock(&paMu);
  if (!PA.active || strcmp(PA.targetId, pid) || strcmp(PA.sess, sess) || strcmp(PA.acctId, myAcct) || PA.reqSeq != myReq) {
    pthread_mutex_unlock(&paMu);
    cJSON_Delete(m); free(norm);
    if (msg && msgCap) snprintf(msg, msgCap, "%s", "This code has expired. Scan the code on your TV again.");
    return 0;
  }
  cJSON_Delete(PA.pendManifest);
  copy_str(PA.pendTarget, sizeof PA.pendTarget, pid);
  copy_str(PA.pendAcct, sizeof PA.pendAcct, myAcct);
  copy_str(PA.pendSess, sizeof PA.pendSess, sess);
  copy_str(PA.pendUrl, sizeof PA.pendUrl, norm);
  PA.pendOnly = only ? 1 : 0;
  PA.pendManifest = m;
  PA.pendClear = 0;
  PA.pending = 1;
  PA.curHas = 1;
  PA.curOnly = PA.pendOnly;
  copy_str(PA.curName, sizeof PA.curName, nm);
  pthread_mutex_unlock(&paMu);
  free(norm);
  if (msg && msgCap) snprintf(msg, msgCap, "Saved: %s. You can close this page.", nm);
  return 1;
}

void profaddon_pump(void) {
  char tid[12] = "", tacct[64] = "", *url = NULL;
  int has = 0, clr = 0, only = 1;
  cJSON *man = NULL;
  pthread_mutex_lock(&paMu);
  if (PA.pending) {
    has = 1;
    PA.pending = 0;
    clr = PA.pendClear;
    only = PA.pendOnly;
    copy_str(tid, sizeof tid, PA.pendTarget);
    copy_str(tacct, sizeof tacct, PA.pendAcct);
    if (!clr) url = strdup(PA.pendUrl);
    man = PA.pendManifest;
    PA.pendManifest = NULL;
    copy_str(PA.lastName, sizeof PA.lastName, clr ? "" : js_str(man, "name", "Addon"));
    PA.lastCleared = clr;
  }
  pthread_mutex_unlock(&paMu);
  if (!has) return;
  const char *curAcct = sb_user_id();
  const Profile *p = profiles_get(tid);
  if (!sb_signed_in() || (tacct[0] && strcmp(tacct, curAcct ? curAcct : "") != 0) || (strcmp(tid, PROF_MAIN) != 0 && (!p || p->del))) {
    cJSON_Delete(man);
    free(url);
    return;
  }
  profaddon_set(tid, clr ? "" : url, man, only);
  free(url);
}

void profaddon_init(void) {
  httpd_set_addon_handler(on_phone_set);
  httpd_set_addon_info(on_phone_info);
}
