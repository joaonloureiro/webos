/* Per-profile custom addon binding (e.g. an AIOStreams profile manifest URL per Origin profile).
   Stored under "profAddon" in the person's own tree (root for main, profile-<acct>-<id>.json for
   extra profiles), never synced through profsync/profcarry. */
#ifndef SB_PROFADDON_H
#define SB_PROFADDON_H
#include <stddef.h>
#include "cJSON.h"

/* Normalizes a raw user-supplied URL into a /manifest.json URL:
   - returns 0 and sets out="" when raw is empty/whitespace (meaning: clear / use account addons)
   - returns 1 on success (stremio:// rewritten to https://, /manifest.json appended if absent, #fragment stripped)
   - returns -1 on invalid scheme/syntax/length */
int profaddon_normalize_url(const char *raw, char *out, size_t cap);

/* Returns 1 when m looks like a usable Stremio addon manifest object. */
int profaddon_manifest_valid(const cJSON *m);

/* Returns 1 when account addon accAd is replaced by profile addon profAd in merged mode (same manifest id,
   same transportUrl, or both are AIOStreams instances). */
int profaddon_is_replaced(const cJSON *accAd, const cJSON *profAd);

/* Builds the effective addon array for a profile with profAddon set (caller owns returned array).
   When profAddon.only is true, returns only the profile addon; otherwise places it first followed
   by account addons not replaced by profaddon_is_replaced(). */
cJSON *profaddon_compose(const cJSON *acctAddons, const cJSON *profAddon);

void profaddon_init(void);
void profaddon_pump(void);
unsigned profaddon_gen(void);

/* Main-thread setter: normUrl NULL or "" clears profAddon; otherwise consumes manifestOwn and sets it.
   Returns 1 on success, 0 on failure (always consumes/frees manifestOwn). */
int profaddon_set(const char *profileId, const char *normUrl, cJSON *manifestOwn, int only);

/* Cached summary lookup safe for draw(): returns 1 when profileId has a bound addon. */
int profaddon_info(const char *profileId, char *addonName, size_t cap, int *onlyOut);

/* Snapshots profile metadata and issues a single-session token for the /addon phone page. */
void profaddon_begin_phone(const char *profileId, char *sessOut, size_t sessCap);
void profaddon_end_phone(const char *sess);
void profaddon_reset(void);
void profaddon_last_result(char *addonName, size_t cap, int *cleared);

/* Weak hook invoked when the active profile's bound addon changes on the main thread. */
void profaddon_on_active_changed(void);
#endif
