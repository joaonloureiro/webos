/* Offline regression tests for file-aware automatic subtitle selection (subpick). */
#include "core/subpick.h"
#include "core/forcedsubs.h"
#include "core/subs.h"
#include <stdio.h>
#include <string.h>

static int bad;
#define CHK(cond, msg) do { if (!(cond)) { bad++; fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); } } while (0)

static SubEntry mk_ext(int list, const char *lang, const char *label, const char *rel, int hm, int forced, const char *addon) {
  SubEntry e; memset(&e, 0, sizeof e);
  snprintf(e.lang, sizeof e.lang, "%s", lang);
  snprintf(e.label, sizeof e.label, "%s", label ? label : "");
  snprintf(e.rel, sizeof e.rel, "%s", rel ? rel : "");
  snprintf(e.addon, sizeof e.addon, "%s", addon ? addon : "OpenSubtitles");
  snprintf(e.url, sizeof e.url, "http://sub.test/%d/%s", hm, rel && *rel ? rel : "id.srt");
  e.hm = hm; e.forced = forced;
  e.from = list == 2 ? SUB_ADDON : SUB_FALLBACK;
  return e;
}

static SubPickEmb mk_emb(int idx, const char *lang, const char *name, int kind, int forced, int sdh, int playable) {
  SubPickEmb t; memset(&t, 0, sizeof t);
  snprintf(t.lang, sizeof t.lang, "%s", lang);
  snprintf(t.name, sizeof t.name, "%s", name ? name : "");
  t.idx = idx; t.kind = kind; t.forced = forced; t.sdh = sdh; t.playable = playable;
  return t;
}

static SubPickInput base_in(void) {
  SubPickInput in; memset(&in, 0, sizeof in);
  in.mode = SUBPICK_SAFE;
  in.wantLang = "pob";
  in.fallbackLang = "";
  in.streamFile = "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.mkv";
  in.streamUrl = "https://debrid.test/d/The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.mkv";
  return in;
}

int main(void) {
  /* 1. Variant classification & tiering */
  CHK(subpick_variant("pt-BR", NULL) == SUBVAR_PT_BR, "pt-BR code -> PT_BR");
  CHK(subpick_variant("pob", NULL) == SUBVAR_PT_BR, "pob code -> PT_BR");
  CHK(subpick_variant("por", "Brazil") == SUBVAR_PT_BR, "por + Brazil -> PT_BR");
  CHK(subpick_variant("por", "Português (Brasil)") == SUBVAR_PT_BR, "por + Brasil -> PT_BR");
  CHK(subpick_variant("pt-PT", NULL) == SUBVAR_PT_PT, "pt-PT code -> PT_PT");
  CHK(subpick_variant("por", "Portugal") == SUBVAR_PT_PT, "por + Portugal -> PT_PT");
  CHK(subpick_variant("por", "Portuguese") == SUBVAR_NONE, "por + generic Portuguese -> NONE");
  CHK(subpick_variant_tier("pt-PT", "Portugal", "pob") == 0, "pt-PT rejected when pob wanted");
  CHK(subpick_variant_tier("por", "Portugal", "pob") == 0, "por+Portugal rejected when pob wanted");
  CHK(subpick_variant_tier("por", "Portuguese", "pob") == 1, "generic por allowed at tier 1 for pob");
  CHK(subpick_variant_tier("por", "Brazil", "pob") == 2, "por+Brazil gets tier 2 for pob");
  CHK(subpick_variant_tier("pt-BR", "", "pob") == 2, "pt-BR gets tier 2 for pob");
  CHK(subpick_variant_tier("pt-BR", "", "pt-PT") == 0, "pt-BR rejected when pt-PT wanted");
  CHK(subpick_variant_tier("es-ES", "", "spl") == 0, "es-ES rejected when spl wanted");

  /* 2. Commentary detection */
  CHK(subpick_commentary("Director's Commentary") == 1, "commentary detected");
  CHK(subpick_commentary("Comentário do Diretor") == 1, "Portuguese commentary detected");
  CHK(subpick_commentary("Brazil") == 0, "normal track not commentary");

  /* 3. Release matching: Local Ad vs Dinner Party, Launch Party Part 1 vs Combined, codec normalization */
  const char *localAd = "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.mkv";
  CHK(subpick_release_match(localAd, NULL, "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.pt-BR.srt") == 1,
      "exact Local Ad release with .pt-BR.srt matches");
  CHK(subpick_release_match(localAd, NULL, "The Office US S04E09 Local Ad 1080p AMZN WEB DL DDP2 0 H264-playWEB.srt") == 1,
      "space/dot/H264 normalized Local Ad matches");
  CHK(subpick_release_match(localAd, NULL, "The.Office.US.S04E09.Dinner.Party.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt") == 0,
      "same S04E09 with Dinner Party title must NOT match Local Ad");
  CHK(subpick_release_match(localAd, NULL, "The.Office.US.S04E09.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt") == 0,
      "titleless S04E09 must NOT match Local Ad");
  CHK(subpick_release_match(localAd, NULL, "The.Office.US.S04E09.Local.Ad.1080p.BluRay.x264-DEMAND.srt") == 0,
      "different source/group must NOT match");
  CHK(subpick_release_match(localAd, NULL, "The.Office.US.S04E09.Local.Ad.Extended.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt") == 0,
      "Extended cut must NOT match standard release");

  const char *lp1 = "The.Office.US.S04E05.Launch.Party.Part.1.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.mkv";
  CHK(subpick_release_match(lp1, NULL, "The.Office.US.S04E05E06.Launch.Party.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt") == 0,
      "combined S04E05E06 must NOT match Part 1");
  CHK(subpick_release_match(lp1, NULL, "The.Office.US.S04E05-E06.Launch.Party.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt") == 0,
      "combined S04E05-E06 must NOT match Part 1");
  CHK(subpick_release_match(lp1, NULL, "The.Office.US.S04E05.Launch.Party.Part.2.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt") == 0,
      "Part 2 must NOT match Part 1");
  CHK(subpick_release_match(lp1, NULL, "The.Office.US.S04E05.Launch.Party.Part.1.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.por.srt") == 1,
      "exact Part 1 matches");
  CHK(subpick_release_match(localAd, NULL, "The.Office.US.S04E09.Local.Ad") == 0,
      "missing release group/tech fingerprint must NOT match");
  CHK(subpick_release_match("", "https://cdn.test/dl/The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.mkv?token=1",
      "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt") == 1,
      "falls back to URL basename when streamFile empty");

  /* 4. Embedded >16 tracks (28 tracks) + wrong ID-only returned first */
  {
    SubPickEmb emb[28];
    for (int i = 0; i < 28; i++) {
      if (i == 18) emb[i] = mk_emb(i, "pt-PT", "Portugal", 1, 0, 0, 1);
      else if (i == 19) emb[i] = mk_emb(i, "por", "Brazil Forced", 1, 1, 0, 1);
      else if (i == 20) emb[i] = mk_emb(i, "por", "Portuguese", 1, 0, 0, 1);
      else if (i == 21) emb[i] = mk_emb(i, "por", "Brazil", 1, 0, 0, 1);
      else if (i == 22) emb[i] = mk_emb(i, "por", "Brazil Commentary", 1, 0, 0, 1);
      else emb[i] = mk_emb(i, "spa", "Spanish", 1, 0, 0, 1);
    }
    SubEntry wrongExt = mk_ext(1, "pob", "", "The.Office.S04E09.Dinner.Party.srt", 0, 0, "OpenSubtitles");
    SubPickInput in = base_in();
    in.emb = NULL; in.nEmb = 0;
    in.ext = &wrongExt; in.nExt = 1;
    in.embKnown = 0;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_WAIT_EMB && !res.done, "waits for embedded list before selecting wrong ID-only external");

    in.emb = emb; in.nEmb = 28;
    in.embKnown = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EMB && res.embIdx == 21 && res.done, "selects late #22 full Brazil text track over generic/PT-PT/forced/commentary/wrong-external");
  }

  /* 5. Embedded PT-PT + Forced PT-BR only: must NOT select PT-PT or Forced for full dialogue */
  {
    SubPickEmb emb[2] = {
      mk_emb(0, "pt-PT", "Portugal", 1, 0, 0, 1),
      mk_emb(1, "pt-BR", "Brazil Forced", 1, 1, 0, 1)
    };
    SubPickInput in = base_in();
    in.emb = emb; in.nEmb = 2; in.embKnown = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done, "rejects PT-PT and forced PT-BR when full PT-BR wanted");

    in.wantForced = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EMB && res.embIdx == 1 && res.done, "wantForced=1 selects forced PT-BR");
  }

  /* 6. External: verified addon beats wrong ID-only built-in (even when built-in returned first) */
  {
    SubEntry wrongBuiltin = mk_ext(1, "pob", "", "The.Office.S04E09.Dinner.Party.720p.srt", 0, 0, "OpenSubtitles");
    SubEntry goodAddon = mk_ext(2, "pob", "PT-BR", "The.Office.S04E09.Local.Ad.1080p.WEB-DL.srt", 1, 0, "SubAddon");
    SubPickInput in = base_in();
    in.embKnown = 1;
    in.ext = &wrongBuiltin; in.nExt = 1;
    in.adxLoading = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_WAIT_EXT && !res.done, "waits while addon loading when built-in only has unverified ID-only");

    in.adx = &goodAddon; in.nAdx = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EXT && res.extList == 2 && res.extIdx == 0 && res.ev == SUBEV_HASH && res.done,
        "selects hash-matched PT-BR addon immediately over wrong ID-only built-in");
  }

  /* 7. Unmarked response to hash request, same SxxEyy, same FPS, stream-attached (SUB_STREAM) are STILL unverified */
  {
    SubEntry cands[3] = {
      mk_ext(2, "pob", "Stream sub", "The.Office.US.S04E09.srt", 0, 0, "StreamAddon"),
      mk_ext(2, "pob", "FPS match", "", 0, 0, "SubAddon"),
      mk_ext(1, "pob", "", "The.Office.US.S04E09.Dinner.Party.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt", 0, 0, "OpenSubtitles")
    };
    cands[0].from = SUB_STREAM;
    cands[1].fps = 23.976;
    SubPickInput in = base_in();
    in.embKnown = 1;
    in.adx = cands; in.nAdx = 2;
    in.ext = &cands[2]; in.nExt = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done, "rejects unmarked/SxxEyy/FPS/SUB_STREAM in safe mode");

    /* Explicit legacy mode falls back only when requested */
    in.mode = SUBPICK_LEGACY;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EXT && res.ev == SUBEV_NONE && res.done, "legacy mode falls back when configured");
  }

  /* 8. Release match (hm=0) when exact release matches */
  {
    SubEntry relMatch = mk_ext(2, "pob", "", "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.pt-BR.srt", 0, 0, "SubAddon");
    SubPickInput in = base_in();
    in.embKnown = 1;
    in.adx = &relMatch; in.nAdx = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EXT && res.extList == 2 && res.ev == SUBEV_RELEASE && res.done,
        "exact normalized release match accepted in safe mode");
  }

  /* 9. English fallback when configured: verified English chosen only when PT-BR is verified-empty; unverified English rejected */
  {
    SubEntry extList[2] = {
      mk_ext(1, "pob", "", "Dinner.Party.ptbr.srt", 0, 0, "OpenSubtitles"),
      mk_ext(1, "eng", "", "Dinner.Party.eng.srt", 0, 0, "OpenSubtitles")
    };
    SubPickInput in = base_in();
    in.embKnown = 1; in.fallbackLang = "eng";
    in.ext = extList; in.nExt = 2;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done, "unverified English fallback rejected in safe mode");

    extList[1].hm = 1;
    in.adxLoading = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_WAIT_EXT && !res.done, "waits for PT-BR addon before settling on English fallback");

    in.adxLoading = 0;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EXT && res.extList == 1 && res.extIdx == 1 && res.isFallback == 1 && res.done,
        "uses hash-verified English fallback once PT-BR sources finish with no verified match");

    /* Embedded English fallback beats external verified English */
    SubPickEmb engEmb = mk_emb(0, "eng", "English", 1, 0, 0, 1);
    in.emb = &engEmb; in.nEmb = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EMB && res.embIdx == 0 && res.isFallback == 1 && res.done,
        "uses embedded English fallback when no PT-BR track exists");
  }

  /* 10. No file hints / no range response -> no auto-sub in safe mode */
  {
    SubEntry unverified = mk_ext(1, "pob", "", "Some.File.srt", 0, 0, "OpenSubtitles");
    SubPickInput in = base_in();
    in.embKnown = 1; in.streamFile = ""; in.streamUrl = "http://stream.test/video";
    in.ext = &unverified; in.nExt = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done, "no file hints + hm=0 stays off in safe mode");
  }

  /* 11. Show preferences: Off, Emb, Ext (ext still requires verification in safe mode) */
  {
    SubPickEmb emb = mk_emb(0, "eng", "English", 1, 0, 0, 1);
    SubPickInput in = base_in();
    in.emb = &emb; in.nEmb = 1; in.embKnown = 1;
    in.pref.kind = SUBPREF_OFF;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done, "remembered show Off keeps subtitles off");

    in.pref.kind = SUBPREF_EXT;
    snprintf(in.pref.lang, sizeof in.pref.lang, "spa");
    snprintf(in.pref.name, sizeof in.pref.name, "PrefAddon");
    SubEntry spaUnv = mk_ext(2, "spa", "", "Wrong.srt", 0, 0, "PrefAddon");
    in.adx = &spaUnv; in.nAdx = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done, "remembered show ext still enforces file verification in safe mode");

    spaUnv.hm = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EXT && res.extList == 2 && res.done, "remembered show verified ext selects preferred addon");

    /* Show ext preference in same language as embedded: reject unverified, prefer verified over embedded */
    SubPickEmb ptEmb = mk_emb(3, "pt-BR", "Portuguese (Brazil)", 1, 0, 0, 1);
    in.emb = &ptEmb; in.nEmb = 1;
    in.pref.kind = SUBPREF_EXT;
    snprintf(in.pref.lang, sizeof in.pref.lang, "pt-BR");
    snprintf(in.pref.name, sizeof in.pref.name, "PrefAddon");
    SubEntry ptAddon = mk_ext(2, "pt-BR", "Portuguese (Brazil)", "Wrong.Release.srt", 0, 0, "PrefAddon");
    in.adx = &ptAddon; in.nAdx = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EMB && res.embIdx == 3 && res.done,
        "remembered show ext rejects unverified addon in safe mode and falls back to embedded");

    ptAddon.hm = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EXT && res.extList == 2 && res.done,
        "remembered show verified ext beats embedded track");
  }

  /* 12. External commentary in release name is skipped in all-subtitles mode */
  {
    SubEntry cands[2] = {
      mk_ext(1, "pt-BR", "Portuguese (Brazil)", "Show.S04E09.Director.Commentary.1080p.WEB-DL-GRP.srt", 1, 0, "OpenSubtitles"),
      mk_ext(2, "pt-BR", "Portuguese (Brazil)", "Show.S04E09.1080p.WEB-DL-GRP.srt", 1, 0, "Addon"),
    };
    SubPickInput in = base_in();
    in.embKnown = 1;
    in.ext = cands; in.nExt = 2;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EXT && res.extList == 1 && res.extIdx == 1 && res.done,
        "external commentary in rel is skipped in favor of dialogue track");
  }

  /* 13. Non-ASCII UTF-8 filenames & >64-byte tokens must not false-match */
  {
    const char *jp1 = "Anime.S01E01.\xe7\xac\xac" "1\xe8\xa9\xb1.1080p.WEB-DL-GRP.mkv";
    const char *jp2 = "Anime.S01E01.\xe7\xac\xac" "2\xe8\xa9\xb1.1080p.WEB-DL-GRP.mkv";
    const char *jp1Sub = "Anime.S01E01.\xe7\xac\xac" "1\xe8\xa9\xb1.1080p.WEB-DL-GRP.pt-BR.srt";
    CHK(subpick_release_match(jp1, NULL, jp2) == 0, "different Japanese episode titles must NOT match");
    CHK(subpick_release_match(jp1, NULL, jp1Sub) == 1, "identical Japanese episode title matches");

    char longA[256], longB[256];
    memset(longA, 'a', 70); longA[70] = 0;
    memset(longB, 'a', 70); longB[70] = 0; longB[69] = 'b';
    char fA[384], fB[384];
    snprintf(fA, sizeof fA, "Show.S01E01.%s.1080p.WEB-DL-GRP.mkv", longA);
    snprintf(fB, sizeof fB, "Show.S01E01.%s.1080p.WEB-DL-GRP.srt", longB);
    CHK(subpick_release_match(fA, NULL, fB) == 0, "overlong differing tokens (>63 bytes) must NOT match");
  }

  /* 14. Default subtitles = Off must NOT auto-enable English fallback */
  {
    SubEntry eng = mk_ext(1, "eng", "English", "Show.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt", 1, 0, "OpenSubtitles");
    SubPickInput in = base_in();
    in.embKnown = 1;
    in.wantLang = "";
    in.fallbackLang = "eng";
    in.ext = &eng; in.nExt = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done == 1, "default subs Off ignores verified English fallback");
  }

  /* 15. .pt-PT.srt filename with generic por language rejected for pob; BR-Rip not misclassified */
  {
    SubEntry ptpt = mk_ext(2, "por", "Portuguese", "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.pt-PT.srt", 1, 0, "SubAddon");
    SubPickInput in = base_in();
    in.embKnown = 1;
    in.adx = &ptpt; in.nAdx = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done == 1, ".pt-PT.srt with lang=por rejected when pob wanted");

    SubEntry brrip = mk_ext(2, "por", "Portuguese", "Show.S01E01.1080p.BR-Rip.x264-GRP.srt", 1, 0, "SubAddon");
    in.wantLang = "pt-PT";
    in.streamFile = "Show.S01E01.1080p.BR-Rip.x264-GRP.mkv";
    in.streamUrl = "";
    in.adx = &brrip; in.nAdx = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EXT && res.varTier == 1 && res.done == 1, "BR-Rip in por is not misclassified as PT-BR");
  }

  /* 16. extWaitOver while providers still loading keeps done=0 in safe mode when no fallback */
  {
    SubPickInput in = base_in();
    in.embKnown = 1;
    in.adxLoading = 1;
    in.extWaitOver = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done == 0, "safe mode keeps autoSubDone=0 while slow hash+provider fetch still loading");

    SubEntry eng = mk_ext(1, "eng", "English", "", 1, 0, "OpenSubtitles");
    in.fallbackLang = "eng";
    in.ext = &eng; in.nExt = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EXT && res.isFallback == 1 && res.done == 1, "after wait expires, settles on verified fallback when present");
  }

  /* 17. Explicit pob lang code must NOT mask conflicting *.pt-PT.srt filename or Portugal label */
  {
    SubEntry conflictingRel = mk_ext(2, "pob", "Portuguese (BR)", "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.pt-PT.srt", 1, 0, "SubAddon");
    SubPickInput in = base_in();
    in.embKnown = 1;
    in.adx = &conflictingRel; in.nAdx = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done == 1, "hash-matched pob tagged *.pt-PT.srt disqualified when pob wanted");

    SubEntry conflictingLbl = mk_ext(2, "pob", "Portugal", "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.srt", 1, 0, "SubAddon");
    in.adx = &conflictingLbl; in.nAdx = 1;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_NONE && res.done == 1, "hash-matched pob with Portugal label disqualified when pob wanted");
  }

  /* 18. Playable PT-BR PGS track selected automatically even when unrelated English text exists;
         when both PT-BR text and PT-BR PGS exist, PT-BR text still wins */
  {
    SubPickEmb emb[2] = {
      mk_emb(0, "eng", "English", 1, 0, 0, 1),
      mk_emb(1, "pt-BR", "Brazil PGS", 3, 0, 0, 1)
    };
    SubPickInput in = base_in();
    in.emb = emb; in.nEmb = 2; in.embKnown = 1;
    SubPickResult res;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EMB && res.embIdx == 1 && res.done == 1,
        "playable PT-BR PGS selected automatically despite unrelated English text track");

    in.pref.kind = SUBPREF_EMB;
    snprintf(in.pref.lang, sizeof in.pref.lang, "pob");
    snprintf(in.pref.name, sizeof in.pref.name, "Brazil PGS");
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EMB && res.embIdx == 1 && res.done == 1, "remembered playable PT-BR PGS selected despite unrelated text track");

    SubPickEmb both[3] = {
      mk_emb(0, "eng", "English", 1, 0, 0, 1),
      mk_emb(1, "pt-BR", "Brazil PGS", 3, 0, 0, 1),
      mk_emb(2, "pt-BR", "Brazil SRT", 1, 0, 0, 1)
    };
    in.pref.kind = SUBPREF_NONE; in.pref.lang[0] = 0; in.pref.name[0] = 0;
    in.emb = both; in.nEmb = 3;
    subpick_decide(&in, &res);
    CHK(res.act == SUBPICK_EMB && res.embIdx == 2 && res.done == 1,
        "embedded PT-BR text wins over embedded PT-BR PGS when both exist");
  }

  printf(bad ? "test_subpick: %d FAILED\n" : "test_subpick: all passed\n", bad);
  return bad != 0;
}

/* Minimal stubs so subs.c links for pure language canonicalization calls */
#include "core/net.h"
#include "platform/plat.h"
void plat_thread_background(int nice) { (void)nice; }
cJSON *sb_addons(void) { return NULL; }
int sb_addon_on(const cJSON *ad) { (void)ad; return 0; }
struct NetRange { int d; };
NetRange *net_range_new(void) { return NULL; }
void net_range_free(NetRange *r) { (void)r; }
int net_range_get(NetRange *r, const char *u, long long s, long l, unsigned char **o, long *g, long long *t, int *hs, int tm) {
  (void)r; (void)u; (void)s; (void)l; (void)o; (void)g; (void)t; (void)hs; (void)tm; return NR_NORANGE;
}
unsigned char *net_fetch_sync(const char *u, size_t *l, int *s, int tm) { (void)u; (void)l; (void)s; (void)tm; return NULL; }
cJSON *net_json(const unsigned char *b) { (void)b; return NULL; }
void net_json_free(cJSON *j) { (void)j; }

